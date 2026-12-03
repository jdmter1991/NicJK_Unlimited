"""Fidelity audit: surface colour by source object, from the same views as audit_surface_colour.py.
  py audit_surface_by_object.py <blender_pass_dir> <game_shots_dir> <out.json>
Pixels that the source render fills with one object (whole-number object index) and that both pictures show as a
surface: the source's colour pass and the game's colour view are summed per source object (name without its number
suffix). Output: objects ordered by how many pixels differ, with the ratio game / source per channel.
Views whose pictures do not correlate are left out (camera inside a camera-facing card, interiors)."""
import sys, os, glob, json, collections
import numpy as np
from PIL import Image
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import exr_read
bd, gd, outp = sys.argv[1:4]
dec = lambda c: np.where(c <= 0.04045, c / 12.92, ((c + 0.055) / 1.055) ** 2.4)
enc = lambda c: np.where(c <= 0.0031308, c * 12.92, 1.055 * np.maximum(c, 1e-9) ** (1 / 2.4) - 0.055)
names = {int(k): v for k, v in json.load(open(os.path.join(bd, "object_index.json"))).items()}
E = sorted(glob.glob(os.path.join(bd, "*.exr"))); S = sorted(glob.glob(os.path.join(gd, "*.jpg")), key=lambda q: int(os.path.splitext(os.path.basename(q))[0]))
acc = {}; used = 0
for e, s in zip(E, S):
    c = exr_read.read(e); G = lambda n, ch: np.stack([c["ViewLayer.%s.%s" % (n, x)] for x in ch], -1).astype(np.float64)
    A = np.clip(G("Diffuse Color", "RGB"), 0, 1); P = G("Position", "XYZ"); ob = c["ViewLayer.Object Index.X"].astype(np.float64); H, W = ob.shape
    ok = (np.abs(P).max(2) < 1e6) & (A.max(2) > 0.02) & (np.abs(ob - np.round(ob)) < 0.02)
    g = np.asarray(Image.open(s).convert("RGB").resize((W, H), Image.BOX), np.float64) / 255.0
    lum = lambda a: a @ np.array([0.2126, 0.7152, 0.0722])
    if ok.sum() < 3000 or np.corrcoef(lum(enc(A))[ok], lum(g)[ok])[0, 1] < 0.45: continue
    used += 1; gl = dec(g); oi = np.round(ob).astype(np.int64)
    # leave a 2-pixel rim of every object out: the two pictures are not aligned to the pixel
    same = ok.copy()
    for dy, dx in ((0, 2), (0, -2), (2, 0), (-2, 0)):
        same &= np.roll(np.roll(oi, dy, 0), dx, 1) == oi
    for k in np.unique(oi[same]):
        m = same & (oi == k); nm = names.get(int(k), "?").split(".")[0]
        a = acc.setdefault(nm, [np.zeros(3), np.zeros(3), 0, set()]); a[0] += A[m].sum(0); a[1] += gl[m].sum(0); a[2] += int(m.sum()); a[3].add(os.path.basename(e)[6:-4])
rows = []
for nm, (sa, sg, n, vs) in acc.items():
    r = sg / np.maximum(sa, 1e-9); lv = sg.sum() / max(sa.sum(), 1e-9)
    ch = np.abs(sa / sa.sum() - sg / max(sg.sum(), 1e-9)).max()
    rows.append({"object": nm, "pixels": n, "views": len(vs), "level_ratio": round(float(lv), 3), "ratio_rgb": [round(float(x), 3) for x in r], "chroma_diff": round(float(ch), 3),
                 "source_colour": [round(float(x), 3) for x in sa / n], "game_colour": [round(float(x), 3) for x in sg / n], "example_views": sorted(vs)[:4]})
tot = sum(r["pixels"] for r in rows)
off = [r for r in rows if abs(r["level_ratio"] - 1) > 0.15 or r["chroma_diff"] > 0.04]
off.sort(key=lambda r: -r["pixels"] * max(abs(r["level_ratio"] - 1), r["chroma_diff"] * 3))
json.dump({"views_used": used, "objects": len(rows), "pixels": tot, "pixels_on_objects_within_15_percent": tot - sum(r["pixels"] for r in off), "off": off, "all": sorted(rows, key=lambda r: -r["pixels"])}, open(outp, "w"), indent=1)
print("views used", used, "objects", len(rows), "pixels", tot, "| on objects within 15 %% and 0.04 chroma: %.1f %%" % (100.0 * (tot - sum(r["pixels"] for r in off)) / max(tot, 1)))
print("%-46s %8s %5s %6s %-22s %s" % ("object", "pixels", "views", "level", "ratio r g b", "source -> game colour"))
for r in off[:45]: print("%-46s %8d %5d %6.2f %-22s %s -> %s" % (r["object"][:46], r["pixels"], r["views"], r["level_ratio"], r["ratio_rgb"], r["source_colour"], r["game_colour"]))
