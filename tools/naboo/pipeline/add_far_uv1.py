"""Blender: add the second UV set to far-object dumps that need it (materials with a mask on the second UV set).
  blender -b file.blend --python add_far_uv1.py -- <abs dump/extras dir> <object name> [...]
The far export (export_extras2.py) wrote only the first set. Loop order is the mesh's own, as in that export; the
first set is compared with the dump before anything is written. Prints the UV layer names of every object given."""
import bpy, sys, os, json, numpy as np
argv = sys.argv[sys.argv.index("--") + 1:]; xdir = argv[0]
far = json.load(open(os.path.join(xdir, "far.json"), encoding="utf-8"))
files = {o["name"]: o["file"] for o in far["objects"]}
for nm in argv[1:]:
    o = bpy.data.objects.get(nm)
    if not o:
        print("FARUV", nm, "not found"); continue
    me = o.data; nl = len(me.loops)
    print("FARUV", nm, "layers", [l.name for l in me.uv_layers], "loops", nl, flush=True)
    for m in me.materials:
        if m and m.node_tree:
            for n in m.node_tree.nodes:
                if n.type == 'UVMAP':
                    print("FARUV   material", m.name, "uv node", repr(n.uv_map))
    if nm not in files or len(me.uv_layers) < 2:
        continue
    p = os.path.join(xdir, files[nm]); a = dict(np.load(p))
    uv0 = np.empty(nl * 2, np.float32); me.uv_layers[0].uv.foreach_get("vector", uv0); uv0 = uv0.reshape(-1, 2)
    if a["uv0"].shape != uv0.shape or np.abs(a["uv0"] - uv0).max() > 1e-6:
        print("FARUV", nm, "first set does not match the dump: nothing written"); continue
    uv1 = np.empty(nl * 2, np.float32); me.uv_layers[1].uv.foreach_get("vector", uv1); a["uv1"] = uv1.reshape(-1, 2)
    np.savez(p, **a); print("FARUV", nm, "uv1 written to", files[nm])
