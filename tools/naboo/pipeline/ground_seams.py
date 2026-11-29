"""How well neighbouring ground tiles agree along their shared edges (the colour seams between terrain tiles).
  py ground_seams.py <ground_dir> [label] [all_borders.json]
Every baked tile holds PAD texels of its neighbours past its edge, so along a border both tiles describe the same
ground: tile A's last PAD columns and tile B's first interior columns. Compared there:
  base   mean difference of the base colour (0-255)
  weight mean difference of each tiling layer's weight (0-255), a layer missing from a tile's pack counting as 0;
         a layer drawn on one side and not on the other shows as a seam
Prints the mean over all borders, how many borders have a weight difference over 8 and over 24, and the worst ones.
"""
import sys, os, json
import numpy as np
from PIL import Image

gd = sys.argv[1]; label = sys.argv[2] if len(sys.argv) > 2 else os.path.basename(gd)
G = json.load(open(os.path.join(gd, "ground.json")))
P = int(G["pad"]); C = int(G["tile_cells"])
T = {tuple(int(v) for v in k.split(",")): v for k, v in G["tiles"].items()}
cache = {}


def maps(t):
    """(base RGB, {layer: weight map}) of a tile, float 0-255"""
    if t["tex"] in cache:
        return cache[t["tex"]]
    base = np.asarray(Image.open(os.path.join(gd, t["tex"] + ".png")).convert("RGB")).astype(np.float32)
    W = {}
    if t.get("weights"):
        w = np.asarray(Image.open(os.path.join(gd, t["weights"] + ".png")).convert("RGBA")).astype(np.float32)
        for c, n in enumerate(t.get("layers", [])):
            W[n] = w[..., c]
    if len(cache) > 64:
        cache.clear()
    cache[t["tex"]] = (base, W)
    return cache[t["tex"]]


rows = []
for (x, y), a in T.items():
    for dx, dy, axis in ((C, 0, "E"), (0, C, "N")):
        b = T.get((x + dx, y + dy))
        if not b:
            continue
        ba, wa = maps(a); bb, wb = maps(b)
        n = ba.shape[0]
        if bb.shape[0] != n:
            continue
        if axis == "E":            # A's east pad columns = B's first interior columns
            sa = (slice(P, n - P), slice(n - P, n)); sb = (slice(P, n - P), slice(P, 2 * P))
        else:                      # north: A's row 0 is its largest y; A's top pad rows = B's last interior rows
            sa = (slice(0, P), slice(P, n - P)); sb = (slice(n - 2 * P, n - P), slice(P, n - P))
        db = float(np.abs(ba[sa] - bb[sb]).mean())
        dw = 0.0
        for L in set(wa) | set(wb):
            ma = wa[L][sa] if L in wa else 0.0
            mb = wb[L][sb] if L in wb else 0.0
            dw += float(np.abs(np.asarray(ma) - np.asarray(mb)).mean())
        rows.append((dw, db, (x, y), axis))
rows.sort(reverse=True)
if len(sys.argv) > 3:                                          # every border, for a list of places
    json.dump([[round(r[0], 2), round(r[1], 2), "%d,%d" % r[2], r[3]] for r in rows], open(sys.argv[3], "w"))
dw = np.array([r[0] for r in rows]); db = np.array([r[1] for r in rows])
print(json.dumps({"label": label, "borders": len(rows), "weight_diff_mean": round(float(dw.mean()), 2),
                  "borders_weight_diff_over_8": int((dw > 8).sum()), "borders_weight_diff_over_24": int((dw > 24).sum()),
                  "base_diff_mean": round(float(db.mean()), 2), "borders_base_diff_over_8": int((db > 8).sum()),
                  "worst": [[round(r[0], 1), round(r[1], 1), "%d,%d" % r[2], r[3]] for r in rows[:6]]}))
