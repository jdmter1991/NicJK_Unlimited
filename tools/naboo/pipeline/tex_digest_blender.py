"""Blender (read-only): what the source's images hold and how its materials use them, read from Blender's own memory.
  blender -b ... --python tex_digest_blender.py -- <out.json>
Per image in use: size, colour space, alpha mode, and the mean of 8 x 8 blocks per channel (0-255, as stored).
Per material in use: every image texture node, which inputs of the surface shader it feeds (traced through the node
graph), its colour space setting, UV map and mapping scale; colour constants on the way (RGB nodes, mix factors)."""
import bpy, sys, json, os
import numpy as np
out = os.path.abspath(sys.argv[sys.argv.index("--") + 1])
sc = bpy.context.scene
used_mats = {}
for o in sc.objects:
    if o.type != "MESH" or o.hide_render: continue
    for s in o.material_slots:
        if s.material: used_mats[s.material.name] = used_mats.get(s.material.name, 0) + 1
imgs_used = set()
def val(i):
    try:
        v = i.default_value
        return [round(float(x), 4) for x in v] if hasattr(v, "__len__") else round(float(v), 4)
    except Exception: return None
M = {}
for name in used_mats:
    m = bpy.data.materials[name]
    if not m.node_tree: continue
    nt = m.node_tree
    outn = [n for n in nt.nodes if n.type == "OUTPUT_MATERIAL" and n.is_active_output]
    feeds = {}                       # image node name -> set of "ShaderNode.Input" it reaches
    consts = []
    def walk(sock, label, depth, seen):
        for l in sock.links:
            n = l.from_node
            key = (n.name, label)
            if key in seen or depth > 12: continue
            seen.add(key)
            if n.type == "TEX_IMAGE":
                feeds.setdefault(n.name, set()).add(label + ":" + l.from_socket.name)
                continue
            lab = label
            if n.type in ("BSDF_PRINCIPLED", "BSDF_DIFFUSE", "BSDF_TRANSLUCENT", "BSDF_TRANSPARENT", "BSDF_GLOSSY", "BSDF_GLASS", "EMISSION", "MIX_SHADER", "ADD_SHADER", "PRINCIPLED_VOLUME"):
                for i in n.inputs:
                    if i.is_linked: walk(i, n.type + "." + i.name, depth + 1, seen)
                    elif n.type in ("BSDF_PRINCIPLED",) and i.name in ("Base Color", "Roughness", "Metallic", "Alpha", "Emission Strength", "Specular IOR Level", "Subsurface Weight", "Transmission Weight"):
                        consts.append([n.type + "." + i.name, val(i)])
                    elif n.type == "MIX_SHADER" and i.name in ("Fac", "Factor"):
                        consts.append([n.type + "." + i.name, val(i)])
                continue
            if n.type == "RGB": consts.append([label + "<-RGB", [round(float(x), 4) for x in n.outputs[0].default_value]])
            if n.type == "VALUE": consts.append([label + "<-VALUE", round(float(n.outputs[0].default_value), 4)])
            if n.type in ("MIX", "MIX_RGB"):
                consts.append([label + "<-MIX", getattr(n, "blend_type", "?"), [val(i) for i in n.inputs if not i.is_linked and i.name in ("Factor", "Fac")][:1]])
            if n.type == "NORMAL_MAP": consts.append([label + "<-NORMAL_MAP", n.space, val(n.inputs[0])])
            for i in n.inputs:
                if i.is_linked: walk(i, lab, depth + 1, seen)
    for on in outn:
        for i in on.inputs:
            if i.is_linked: walk(i, "OUT." + i.name, 0, set())
    nodes = []
    for n in nt.nodes:
        if n.type == "TEX_IMAGE" and n.image:
            imgs_used.add(n.image.name)
            uv = None; scale = None
            vs = n.inputs.get("Vector")
            if vs and vs.is_linked:
                src = vs.links[0].from_node
                if src.type == "MAPPING":
                    scale = val(src.inputs["Scale"]); 
                    if src.inputs["Vector"].is_linked: src = src.inputs["Vector"].links[0].from_node
                if src.type == "UVMAP": uv = src.uv_map
                elif src.type == "TEX_COORD": uv = "texcoord:" + vs.links[0].from_socket.name
                else: uv = src.type
            nodes.append({"node": n.name, "image": n.image.name, "colorspace": n.image.colorspace_settings.name, "alpha_mode": n.image.alpha_mode, "interp": n.interpolation, "extension": n.extension,
                          "uv": uv, "scale": scale, "feeds": sorted(feeds.get(n.name, []))})
    M[name] = {"users": used_mats[name], "blend": getattr(m, "blend_method", None), "images": nodes, "consts": consts[:40]}
I = {}
for nm in sorted(imgs_used):
    im = bpy.data.images[nm]
    r = {"size": list(im.size), "channels": im.channels, "colorspace": im.colorspace_settings.name, "alpha_mode": im.alpha_mode, "float": bool(im.is_float), "source": im.source,
         "packed": im.packed_file is not None, "path": im.filepath}
    try:
        w, h = im.size
        if w * h > 0:
            a = np.empty(w * h * 4, np.float32); im.pixels.foreach_get(a)
            a = a.reshape(h, w, 4)[::-1]                              # top row first, like a PNG
            bh, bw = max(h // 8, 1), max(w // 8, 1)
            blk = a[:bh * 8, :bw * 8].reshape(8, bh, 8, bw, 4).mean((1, 3)) * 255.0
            r["blocks"] = np.round(blk, 2).reshape(-1).tolist(); r["mean"] = np.round(a.reshape(-1, 4).mean(0) * 255.0, 3).tolist()
            r["opaque_share_128"] = round(float((a[..., 3] >= 128 / 255.0).mean()), 4)
            del a
    except Exception as e:
        r["error"] = str(e)
    if not im.packed_file and im.source == "FILE":
        im.buffers_free()
    I[nm] = r
json.dump({"materials": M, "images": I}, open(out, "w"))
print("TD done materials", len(M), "images", len(I), "errors", sum(1 for v in I.values() if "error" in v))
