"""Fidelity audit: the baked sky and bounce light (tools/bake_vertex_gi.cpp, debug output) against the source
scene's own light passes (tools/audit_light.py) at the same surface points.
  py audit_gi.py <tworld> <gi_debug.bin> <light_dir>
Every 3rd pixel of every camera: its world position (Cycles position pass) is matched to the nearest baked vertex
within 1 m whose normal agrees (dot > 0.8). Compared: Cycles diffuse indirect with the baked bounce; on pixels the
sun does not reach, Cycles diffuse direct (sky only) with the baked sky light. Units: irradiance / pi, linear."""
import sys, os, glob, json
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from audit_common import TWorld, UPM, ORG
import exr_read
twp, dbg, ldir = sys.argv[1:4]
tw = TWorld(twp); nv = len(tw.verts); ni = len(tw.inst)
f = np.memmap(dbg, mode="r")
o = 0
vS = np.frombuffer(f, "<f4", nv * 3, o).reshape(-1, 3); o += nv * 12
vB = np.frombuffer(f, "<f4", nv * 3, o).reshape(-1, 3); o += nv * 12
vB2 = np.frombuffer(f, "<f4", nv * 3, o).reshape(-1, 3); o += nv * 12
baked = np.frombuffer(f, np.uint8, nv, o).astype(bool)
cnt = np.bincount(tw.inst["mesh"], minlength=len(tw.meshes))
P = []; N = []; I = []
for k in range(ni):
    mi = int(tw.inst[k]["mesh"])
    if cnt[mi] != 1:
        continue
    m = tw.meshes[mi]; sl = slice(int(m["fv"]), int(m["fv"]) + int(m["nv"]))
    b = baked[sl]
    if not b.any():
        continue
    R, t = tw.matrix(k); v = tw.verts[sl][b]
    P.append((v["xyz"].astype(np.float64) @ R.T + t) / UPM + ORG); n = v["n"].astype(np.float64) @ R.T
    N.append(n / np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-9)); I.append(np.arange(sl.start, sl.stop)[b])
P = np.concatenate(P); N = np.concatenate(N).astype(np.float32); I = np.concatenate(I)
print("baked vertices", len(P))
CELL = 1.0
def keys(p):
    q = np.floor(p / CELL).astype(np.int64) + (1 << 20)
    return (q[:, 0] << 42) | (q[:, 1] << 21) | q[:, 2]
kv = keys(P); so = np.argsort(kv, kind="stable"); kv = kv[so]; P = P[so]; N = N[so]; I = I[so]
rows = []
for fn in sorted(glob.glob(os.path.join(ldir, "*.exr"))):
    c = exr_read.read(fn); g = lambda n, ch: np.stack([c["ViewLayer.%s.%s" % (n, x)] for x in ch], -1)[::3, ::3].reshape(-1, 3)
    pos = g("Position", "XYZ").astype(np.float64); nr = g("Normal", "XYZ"); dd = g("Diffuse Direct", "RGB"); di = g("Diffuse Indirect", "RGB"); dc = g("Diffuse Color", "RGB")
    ok = (dc.max(1) > 0.02) & np.isfinite(dd).all(1) & np.isfinite(di).all(1) & (np.abs(pos).max(1) < 1e6)
    pos, nr, dd, di = pos[ok], nr[ok], dd[ok], di[ok]
    kp = keys(pos); a = np.searchsorted(kv, kp); b = np.searchsorted(kv, kp, "right")
    best = np.full(len(pos), -1, np.int64); bd = np.full(len(pos), 1e9)
    for j in range(24):
        ix = a + j; m = ix < b
        if not m.any():
            break
        ixm = ix[m]; d = np.linalg.norm(P[ixm] - pos[m], axis=1); nd = (N[ixm] * nr[m]).sum(1)
        good = (nd > 0.8) & (d < bd[m])
        w = np.nonzero(m)[0][good]; best[w] = ixm[good]; bd[w] = d[good]
    h = best >= 0
    vi = I[best[h]]
    rows.append(np.concatenate([dd[h], di[h], vS[vi], vB[vi] + vB2[vi], vB2[vi], nr[h][:, 2:3]], 1))
R_ = np.concatenate(rows); print("matched pixels", len(R_))
dd, di, S, B, B2, nz = R_[:, 0:3], R_[:, 3:6], R_[:, 6:9], R_[:, 9:12], R_[:, 12:15], R_[:, 15]
lum = dd @ [0.2126, 0.7152, 0.0722]
thr = np.percentile(lum, 90) * 0.5
out = {}
for nm, m in (("all", np.ones(len(nz), bool)), ("floors", nz > 0.85), ("walls", np.abs(nz) < 0.3), ("undersides", nz < -0.5)):
    if m.sum() < 500:
        continue
    r = {"pixels": int(m.sum()), "bounce_cycles_rgb": di[m].mean(0).round(4).tolist(), "bounce_baked_rgb": B[m].mean(0).round(4).tolist(),
         "second_bounce_share_baked": round(float(B2[m].mean() / max(B[m].mean(), 1e-9)), 3),
         "bounce_ratio_baked_to_cycles": (B[m].mean(0) / di[m].mean(0)).round(3).tolist(),
         "bounce_correlation_G": round(float(np.corrcoef(di[m][:, 1], B[m][:, 1])[0, 1]), 3)}
    sh = m & (lum < thr * 0.5) & (S[:, 1] + B[:, 1] > 0)
    # shade by Cycles: direct there is sky only
    sh2 = m & (dd[:, 0] / np.maximum(dd[:, 2], 1e-6) < 0.75)        # sky-coloured direct light: no sun in it
    if sh2.sum() > 500:
        r["shade_pixels"] = int(sh2.sum()); r["sky_cycles_rgb"] = dd[sh2].mean(0).round(4).tolist(); r["sky_baked_rgb"] = S[sh2].mean(0).round(4).tolist()
        r["sky_ratio_baked_to_cycles"] = (S[sh2].mean(0) / dd[sh2].mean(0)).round(3).tolist()
        r["sky_correlation_G"] = round(float(np.corrcoef(dd[sh2][:, 1], S[sh2][:, 1])[0, 1]), 3)
        tc = (dd + di)[sh2].mean(0); tb = (S + B)[sh2].mean(0)
        r["shade_total_cycles_rgb"] = tc.round(4).tolist(); r["shade_total_baked_rgb"] = tb.round(4).tolist()
        r["shade_total_chroma_cycles_RG_BG"] = [round(float(tc[0] / tc[1]), 3), round(float(tc[2] / tc[1]), 3)]
        r["shade_total_chroma_baked_RG_BG"] = [round(float(tb[0] / tb[1]), 3), round(float(tb[2] / tb[1]), 3)]
    out[nm] = r
print(json.dumps(out, indent=1))
