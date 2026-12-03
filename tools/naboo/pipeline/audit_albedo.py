"""Fidelity audit, surface colour per material: the game's material colour against the source render's diffuse
colour pass at the same surface points.
  py audit_albedo.py <tworld> <gi_inputs.txt> <out.json> <light_dir> [<light_dir> ...]
light_dir: EXR passes of tools/audit_light.py (position, normal, diffuse colour). Every second pixel is matched to
the nearest vertex of a drawn, non-blended surface within 10 cm whose normal agrees (dot > 0.9); the vertex's
material gives the game colour (mean of its texture times its tiling layer, linear; tools/bake_gi_inputs.py).
Per material: pixels, the median of the source colour, the game colour, the ratio. A ratio far from 1 on many
pixels is a material the conversion gets wrong; metals show a low source value by nature (their diffuse colour
is what is left beside the mirror reflection) and are flagged by the cooked material's metallic value."""
import sys, os, glob, json, collections
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from audit_common import TWorld, UPM, ORG
import exr_read

twp, gip, outp = sys.argv[1:4]; ldirs = sys.argv[4:]
tw = TWorld(twp)
alb = np.array([[float(x) for x in l.split()[1:4]] for l in open(gip) if l.startswith("m ")])
tp = open(os.path.splitext(twp)[0] + ".tpbr", "rb").read()
metal = np.array([np.frombuffer(tp, "<f4", 3, 12 + i * 152 + 64)[2] for i in range(len(tw.shader))])
files = [f for d in ldirs for f in sorted(glob.glob(os.path.join(d, "*.exr")))]
# camera positions from the passes themselves: the nearest valid surface points
P = []; N = []; M = []
cams = []
for f in files:
    c = exr_read.read(f)
    pos = np.stack([c["ViewLayer.Position." + x] for x in "XYZ"], -1).reshape(-1, 3)
    ok = np.abs(pos).max(1) < 1e6
    cams.append(((np.median(pos[ok], 0) - ORG) * UPM) if ok.any() else None)
cams = np.array([c for c in cams if c is not None])
T = tw.inst["c"].astype(np.float64); rad = tw.inst["r"].astype(np.float64)
near = np.zeros(len(T), bool)
for c in cams:
    near |= np.linalg.norm(T - c, axis=1) < (2500.0 + np.minimum(rad, 3000.0))
for k in np.nonzero(near)[0]:
    mi = int(tw.inst[k]["mesh"]); m = tw.meshes[mi]
    R, t = tw.matrix(k)
    for s in tw.subs[m["lf"][0]:m["lf"][0] + m["ln"][0]]:
        if tw.materials[s["mat"]]["flags"] & 1:
            continue
        ix = np.unique(tw.index[int(m["fi"]) + int(s["first"]):int(m["fi"]) + int(s["first"]) + int(s["num"])]); v = tw.verts[int(m["fv"]) + ix]
        p = v["xyz"].astype(np.float64) @ R.T + t
        keep = np.zeros(len(p), bool)
        for c in cams:
            keep |= np.linalg.norm(p - c, axis=1) < 2500.0
        if not keep.any():
            continue
        n = v["n"].astype(np.float64)[keep] @ R.T
        P.append(p[keep] / UPM + ORG); N.append((n / np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-9)).astype(np.float32)); M.append(np.full(int(keep.sum()), int(s["mat"]), np.int32))
P = np.concatenate(P); N = np.concatenate(N); M = np.concatenate(M)
print("vertices near the cameras", len(P), "cameras", len(cams), flush=True)
CELL = 0.25


def keys(p):
    q = np.floor(p / CELL).astype(np.int64) + (1 << 20)
    return (q[:, 0] << 42) | (q[:, 1] << 21) | q[:, 2]


kv = keys(P); so = np.argsort(kv, kind="stable"); kv = kv[so]; P = P[so]; N = N[so]; M = M[so]
rows = collections.defaultdict(list)
for f in files:
    c = exr_read.read(f); g = lambda n, ch: np.stack([c["ViewLayer.%s.%s" % (n, x)] for x in ch], -1)[::2, ::2].reshape(-1, 3)
    pos = g("Position", "XYZ").astype(np.float64); nr = g("Normal", "XYZ"); dc = g("Diffuse Color", "RGB")
    ok = (np.abs(pos).max(1) < 1e6) & np.isfinite(dc).all(1); pos, nr, dc = pos[ok], nr[ok], dc[ok]
    kp = keys(pos); a = np.searchsorted(kv, kp); b = np.searchsorted(kv, kp, "right")
    best = np.full(len(pos), -1, np.int64); bd = np.full(len(pos), 0.10)
    for j in range(48):
        ix = a + j; m = ix < b
        if not m.any():
            break
        ixm = ix[m]; d = np.linalg.norm(P[ixm] - pos[m], axis=1); nd = (N[ixm] * nr[m]).sum(1)
        good = (nd > 0.9) & (d < bd[m]); w = np.nonzero(m)[0][good]; best[w] = ixm[good]; bd[w] = d[good]
    h = best >= 0
    for mm, col in zip(M[best[h]], dc[h]):
        rows[int(mm)].append(col)
out = []
for mm, L in rows.items():
    if len(L) < 200:
        continue
    L = np.array(L); med = np.median(L, 0)
    out.append({"material": tw.shader[mm], "pixels": len(L), "source_linear": [round(float(x), 3) for x in med], "game_linear": [round(float(x), 3) for x in alb[mm]],
                "ratio_green": round(float(alb[mm][1] / max(med[1], 1e-6)), 2), "metallic": round(float(metal[mm]), 2)})
out.sort(key=lambda r: -r["pixels"])
json.dump(out, open(outp, "w"), indent=1)
ok = [r for r in out if 0.8 <= r["ratio_green"] <= 1.25]
px = sum(r["pixels"] for r in out)
print(json.dumps({"materials_with_200_pixels": len(out), "within_0.8_to_1.25": len(ok), "share_of_pixels_within": round(sum(r["pixels"] for r in ok) / max(px, 1), 3)}))
for r in out:
    if not (0.8 <= r["ratio_green"] <= 1.25):
        print("  %-52s px %6d  source %s  game %s  ratio %.2f  metallic %.2f" % (r["material"][15:], r["pixels"], r["source_linear"], r["game_linear"], r["ratio_green"], r["metallic"]))
