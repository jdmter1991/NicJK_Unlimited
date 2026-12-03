"""Fidelity audit, textures against the source file itself.
  py audit_texture_sources.py <blender_digest.json> <game_dir> <export_dir> <out.json>
blender_digest.json: every image the source's rendered materials use, read from Blender's memory (size, colour space,
8 x 8 block means per channel), and per material which image feeds which shader input (scratch script
tex_digest_blender.py, kept beside this file's report). Compared here:
  images     Blender's pixels -> the exported PNG (dump/textures_all ...) -> the game's PNG of the same name
  materials  the image each material's base colour, normal and alpha come from, against the export's material
             records (dump/materials.json), which the cook builds the game's materials from
Block means are in stored values (0-255). 'same' = no block differs by more than 0.6."""
import sys, os, json, collections
import numpy as np
from PIL import Image
Image.MAX_IMAGE_PIXELS = None
dig, game, ed, outp = sys.argv[1:5]
D = json.load(open(dig))
def blocks(p):
    a = np.asarray(Image.open(p).convert("RGBA"), np.float32); h, w = a.shape[:2]; bh, bw = max(h // 8, 1), max(w // 8, 1)
    return a[:bh * 8, :bw * 8].reshape(8, bh, 8, bw, 4).mean((1, 3)), [w, h], float((a[..., 3] >= 128).mean())
src_dirs = [os.path.join(ed, "dump", s) for s in ("textures_all", "textures", "textures_pbr", "extras")]
gd = os.path.join(game, "textures", "naboo")
rows = {}; cnt = collections.Counter()
for name, r in sorted(D["images"].items()):
    e = {"colorspace": r["colorspace"], "size": r["size"]}
    if "blocks" not in r:
        e["blender"] = r.get("error", "no pixels"); cnt["no pixels in Blender"] += 1; rows[name] = e; continue
    B = np.array(r["blocks"], np.float32).reshape(8, 8, 4)
    base = os.path.splitext(name)[0]
    sp = next((os.path.join(d, base + ".png") for d in src_dirs if os.path.exists(os.path.join(d, base + ".png"))), None)
    gp = os.path.join(gd, base.lower() + ".png")
    for tag, p in (("export", sp), ("game", gp if os.path.exists(gp) else None)):
        if p is None:
            e[tag] = "missing"; cnt[tag + " missing"] += 1; continue
        b, size, op = blocks(p)
        if size != r["size"]:
            e[tag] = {"size_differs": size}; cnt[tag + " size differs"] += 1; continue
        d = b - B
        e[tag] = {"max_block_rgb": round(float(np.abs(d[..., :3]).max()), 2), "max_block_alpha": round(float(np.abs(d[..., 3]).max()), 2), "shift_rgb": [round(float(v), 2) for v in d[..., :3].mean((0, 1))]}
        same = e[tag]["max_block_rgb"] <= 0.6 and e[tag]["max_block_alpha"] <= 0.6
        cnt[tag + (" same" if same else (" rgb same, alpha differs" if e[tag]["max_block_rgb"] <= 0.6 else " differs"))] += 1
    rows[name] = e
# materials: the image behind base colour / normal / alpha, against the export's records
MJ = {}
for f in ("materials.json", "materials_objects.json", "materials_scatter.json"):
    p = os.path.join(ed, "dump", f)
    if os.path.exists(p): MJ.update(json.load(open(p)))
mc = collections.Counter(); mrows = {}
for name, m in sorted(D["materials"].items()):
    base = [n["image"] for n in m["images"] if any(f.startswith("BSDF_PRINCIPLED.Base Color") or f.startswith("BSDF_DIFFUSE.Color") for f in n["feeds"])]
    nrm = [n["image"] for n in m["images"] if any(f.startswith("BSDF_PRINCIPLED.Normal") for f in n["feeds"])]
    rec = MJ.get(name)
    e = {"base_images": base, "normal_images": nrm, "base_colorspaces": sorted(set(n["colorspace"] for n in m["images"] if n["image"] in base)),
         "normal_colorspaces": sorted(set(n["colorspace"] for n in m["images"] if n["image"] in nrm))}
    if rec is None:
        e["export"] = "no record"; mc["no export record"] += 1
    else:
        e["export_base"] = rec.get("base_image"); e["builder"] = rec.get("builder")
        if rec.get("base_image") is None and not base: mc["no base image on either side"] += 1
        elif rec.get("base_image") in base: mc["base image agrees" + (" (one of %d)" % len(base) if len(base) > 1 else "")] += 1
        else: mc["BASE IMAGE DIFFERS"] += 1; e["flag"] = "base differs"
    mrows[name] = e
cs = collections.Counter()
for name, m in D["materials"].items():
    for n in m["images"]:
        for f in n["feeds"]:
            k = f.split(":")[0]
            if k in ("BSDF_PRINCIPLED.Base Color", "BSDF_PRINCIPLED.Normal", "BSDF_PRINCIPLED.Roughness", "BSDF_PRINCIPLED.Metallic", "BSDF_PRINCIPLED.Alpha"):
                cs[(k, n["colorspace"])] += 1
out = {"images": dict(cnt), "materials": dict(mc), "colour_space_by_use": {"%s as %s" % k: v for k, v in sorted(cs.items())}, "image_rows": rows, "material_rows": mrows}
json.dump(out, open(outp, "w"), indent=0)
print(json.dumps({k: out[k] for k in ("images", "materials", "colour_space_by_use")}, indent=1))
