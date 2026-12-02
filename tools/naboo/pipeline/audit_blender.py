"""Blender (headless, read-only): ground truth for the fidelity audit, taken from the evaluated scene itself and
independent of export_region.py's dump.
  blender -b --factory-startup --disable-autoexec <file.blend> --python audit_blender.py -- <out_dir>
Walks the evaluated dependency graph, so collection instances, modifiers and geometry-node instances are what the
viewport shows. Nothing is filtered by size, place or name. The .blend is never saved.
Writes <out_dir>/
  objects.json    every object of the scene: type, data, parent, collections, visibility flags, world matrix
  instances.json  every evaluated mesh instance: object, instancer (if any), geometry key, 4x4 world matrix (metres)
  geo/<key>.npz   each distinct evaluated geometry once: pos (object space), tri (vertex indices), tri_loop,
                  uv0..uvN per loop, nrm per loop (corner normals), tri_mat, poly_sizes; attrs: materials
  report.json     counts and timings
"""
import bpy, sys, os, json, time, hashlib
import numpy as np

out = sys.argv[sys.argv.index("--") + 1]
geo_dir = os.path.join(out, "geo"); os.makedirs(geo_dir, exist_ok=True)
t0 = time.time()
sc = bpy.context.scene
vl = bpy.context.view_layer


def mat_list(m):
    return [[float(m[r][c]) for c in range(4)] for r in range(4)]


# ---- every object, whatever its visibility
objs = []
for o in sc.objects:
    try:
        vis = bool(o.visible_get())
    except Exception:
        vis = None
    objs.append({"name": o.name, "type": o.type, "data": o.data.name if o.data else None,
                 "parent": o.parent.name if o.parent else None, "parent_type": o.parent_type if o.parent else None,
                 "collections": [c.name for c in o.users_collection],
                 "instance_type": o.instance_type, "instance_collection": o.instance_collection.name if o.instance_collection else None,
                 "hide_viewport": bool(o.hide_viewport), "hide_render": bool(o.hide_render), "hide_get": bool(o.hide_get()) if o.name in vl.objects else None,
                 "visible": vis, "in_view_layer": o.name in vl.objects,
                 "modifiers": [m.type for m in o.modifiers] if hasattr(o, "modifiers") else [],
                 "matrix_world": mat_list(o.matrix_world),
                 "scale": [float(v) for v in o.matrix_world.to_scale()],
                 "polys": len(o.data.polygons) if o.type == "MESH" and o.data else 0})
json.dump(objs, open(os.path.join(out, "objects.json"), "w"))
print("AUDIT objects", len(objs), "%.0f s" % (time.time() - t0), flush=True)

# ---- evaluated instances
dg = bpy.context.evaluated_depsgraph_get()
GEO = {}            # original object name -> geometry key
KEYS = {}           # digest -> key
insts = []
skipped = {}
n = 0
for it in dg.object_instances:
    ob = it.object
    if ob.type not in ("MESH", "CURVE", "SURFACE", "FONT", "META"):
        skipped[ob.type] = skipped.get(ob.type, 0) + 1
        continue
    oname = ob.original.name if ob.original else ob.name
    if oname not in GEO:
        me = ob.data if ob.type == "MESH" else None
        tmp = False
        if me is None:
            try:
                me = ob.to_mesh(); tmp = True
            except Exception:
                me = None
        if me is None or len(me.polygons) == 0:
            GEO[oname] = None
        else:
            nv = len(me.vertices); nl = len(me.loops)
            pos = np.empty(nv * 3, np.float32); me.vertices.foreach_get("co", pos); pos = pos.reshape(-1, 3)
            me.calc_loop_triangles()
            nt = len(me.loop_triangles)
            tri = np.empty(nt * 3, np.int32); me.loop_triangles.foreach_get("vertices", tri); tri = tri.reshape(-1, 3)
            tl = np.empty(nt * 3, np.int32); me.loop_triangles.foreach_get("loops", tl); tl = tl.reshape(-1, 3)
            tm = np.empty(nt, np.int32); me.loop_triangles.foreach_get("material_index", tm)
            ps = np.empty(len(me.polygons), np.int32); me.polygons.foreach_get("loop_total", ps)
            arrs = {"pos": pos, "tri": tri, "tri_loop": tl, "tri_mat": tm.astype(np.int16), "poly_sizes": ps.astype(np.uint8 if ps.max() < 256 else np.int32)}
            try:
                cn = np.empty(nl * 3, np.float32); me.corner_normals.foreach_get("vector", cn)
                arrs["nrm"] = cn.reshape(-1, 3).astype(np.float16)
            except Exception as e:
                print("AUDIT no corner normals", oname, e)
            for ui, uvl in enumerate(me.uv_layers):
                u = np.empty(nl * 2, np.float32); uvl.uv.foreach_get("vector", u)
                arrs["uv%d" % ui] = u.reshape(-1, 2)
            dig = hashlib.sha1(pos.tobytes() + tri.tobytes() + tm.tobytes()).hexdigest()[:16]
            if dig not in KEYS:
                KEYS[dig] = "g%05d" % len(KEYS)
                mats = [s.material.name if s.material else None for s in ob.material_slots]
                np.savez_compressed(os.path.join(geo_dir, KEYS[dig] + ".npz"), materials=np.array(json.dumps(mats)),
                                    uv_names=np.array(json.dumps([l.name for l in me.uv_layers])), **arrs)
            GEO[oname] = KEYS[dig]
            if tmp:
                ob.to_mesh_clear()
    key = GEO[oname]
    if key is None:
        skipped["empty_mesh"] = skipped.get("empty_mesh", 0) + 1
        continue
    insts.append({"object": oname, "instancer": (it.parent.original.name if it.parent and it.parent.original else None) if it.is_instance else None,
                  "geo": key, "matrix": mat_list(it.matrix_world),
                  "materials": [s.material.name if s.material else None for s in ob.material_slots]})
    n += 1
    if n % 20000 == 0:
        print("AUDIT instances", n, "geometries", len(KEYS), "%.0f s" % (time.time() - t0), flush=True)
json.dump(insts, open(os.path.join(out, "instances.json"), "w"))
rep = {"objects": len(objs), "instances": len(insts), "geometries": len(KEYS), "skipped": skipped,
       "seconds": round(time.time() - t0, 1), "blend": bpy.data.filepath, "blender": bpy.app.version_string,
       "unit_scale": sc.unit_settings.scale_length, "unit_system": sc.unit_settings.system}
json.dump(rep, open(os.path.join(out, "report.json"), "w"), indent=1)
print("AUDIT done", json.dumps(rep), flush=True)
