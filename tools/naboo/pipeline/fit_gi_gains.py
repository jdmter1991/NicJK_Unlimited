"""Fit the factors on the baked bounce light against the source render.
  py fit_gi_gains.py <tworld> <parts.raw> <baked.tgix (version 1, for the placements' first samples)> <out.json> <light_dir> [...]
parts.raw: sky, first bounce and second bounce of every sample (tools/bake_vertex_gi.cpp, GI_RAW_OUT).
light_dir: EXR passes of tools/audit_light.py (position, normal, direct and indirect diffuse light).
Every second pixel of every pass is matched to the nearest baked vertex within 10 cm whose normal agrees
(dot > 0.9). Then, over all matched pixels:
  sky check     the bake's sky part against the source's direct light, on pixels the sun does not reach
  bounce fit    source indirect ~ g1 * first bounce + g2 * second bounce   (least squares, all three channels together)
The second bounce stands in for every later one, so g2 > 1 is expected; g1 is 1 when the first bounce is right.
Output: the fit, its residuals, and the same per camera folder (so one place cannot hide another).
FIT_MESHES=232,233 in the environment: only the samples of these meshes (one kind of object at a time).
FIT_INPUTS=<gi_inputs.txt> in the environment: the baker's 'nmkeep' lines (what each material's normal map keeps of
the light, applied to everything the baker writes) are applied to the parts here too, so the factors fit what is drawn."""
import sys, os, glob, json, struct
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from audit_common import TWorld, UPM, ORG
import exr_read

twp, rawp, gixp, outp = sys.argv[1:5]; ldirs = sys.argv[5:]
tw = TWorld(twp)
f = np.memmap(rawp, mode="r")
magic, nv, ni, nx = struct.unpack_from("<4I", f, 0)
assert magic == 0x31524754 and nv == len(tw.verts) and ni == len(tw.inst), "parts file does not belong to this world"
o = 16
def arr(n, comps):
    global o
    a = np.frombuffer(f, "<f4" if comps == 3 else np.uint8, n * comps, o).reshape(-1, comps) if comps == 3 else np.frombuffer(f, np.uint8, n, o)
    o += n * (12 if comps == 3 else 1)
    return a
vS, vB, vB2, vOK = arr(nv, 3), arr(nv, 3), arr(nv, 3), arr(nv, 1)
iS, iB, iB2 = arr(ni, 3), arr(ni, 3), arr(ni, 3)
xS, xB, xB2, xOK = arr(nx, 3), arr(nx, 3), arr(nx, 3), arr(nx, 1)
g = np.memmap(gixp, mode="r"); assert bytes(g[:4]) == b"TGX1"
base = np.frombuffer(g, "<i4", ni, 20)
ONLY = set(int(x) for x in os.environ.get("FIT_MESHES", "").split(",") if x)      # FIT_MESHES=232,233: only these meshes' samples
placed = np.bincount(tw.inst["mesh"], minlength=len(tw.meshes))
MATKEEP = np.ones(len(tw.shader))
if os.environ.get("FIT_INPUTS"):
    for ln in open(os.environ["FIT_INPUTS"]):
        if ln.startswith("nmkeep "):
            _a = ln.split(); MATKEEP[int(_a[1])] = float(_a[2])


def mesh_keep(mi):
    """per vertex of the mesh: the share of the material of the first triangle that uses it (as the baker does)"""
    m = tw.meshes[mi]; out = np.ones(int(m["nv"])); done = np.zeros(int(m["nv"]), bool)
    for l in range(min(int(m["nl"]), 3)):
        for s_ in range(int(m["lf"][l]), int(m["lf"][l]) + int(m["ln"][l])):
            sb = tw.subs[s_]; ix = np.asarray(tw.index[int(m["fi"]) + int(sb["first"]): int(m["fi"]) + int(sb["first"]) + int(sb["num"])])
            ix = np.unique(ix[ix < len(out)]); new = ix[~done[ix]]
            out[new] = MATKEEP[int(sb["mat"])]; done[new] = True
    return out

files = [(d, p) for d in ldirs for p in sorted(glob.glob(os.path.join(d, "*.exr")))]
passes = []
for d, p in files:
    c = exr_read.read(p); G = lambda n, ch: np.stack([c["ViewLayer.%s.%s" % (n, x)] for x in ch], -1)[::2, ::2].reshape(-1, 3).astype(np.float64)
    pos = G("Position", "XYZ"); ok = (np.abs(pos).max(1) < 1e6)
    passes.append((d, pos[ok], G("Normal", "XYZ")[ok], G("Diffuse Direct", "RGB")[ok], G("Diffuse Indirect", "RGB")[ok]))
cams = np.array([(np.median(q[1], 0) - ORG) * UPM for q in passes if len(q[1])])
# baked samples near the cameras: position (metres), normal, and where the sample's parts are (kind 0: vertex, 1: placement sample)
P = []; N = []; K = []; I = []; KP = []
T = tw.inst["c"].astype(np.float64); rad = tw.inst["r"].astype(np.float64)
near = np.zeros(len(T), bool)
for c in cams:
    near |= np.linalg.norm(T - c, axis=1) < (2500.0 + np.minimum(rad, 3000.0))
for k in np.nonzero(near)[0]:
    mi = int(tw.inst[k]["mesh"]); m = tw.meshes[mi]
    if ONLY and mi not in ONLY:
        continue
    single = placed[mi] == 1
    if not single and base[k] < 0:
        continue
    R, t = tw.matrix(k)
    fv = int(m["fv"]); n_ = int(m["nv"])
    okv = (vOK[fv:fv + n_] if single else xOK[int(base[k]):int(base[k]) + n_]) > 0
    if not okv.any():
        continue
    v = tw.verts[fv:fv + n_][okv]
    p = v["xyz"].astype(np.float64) @ R.T + t
    keep = np.zeros(len(p), bool)
    for c in cams:
        keep |= np.linalg.norm(p - c, axis=1) < 2500.0
    if not keep.any():
        continue
    nn = v["n"].astype(np.float64)[keep] @ R.T
    P.append(p[keep] / UPM + ORG); N.append((nn / np.maximum(np.linalg.norm(nn, axis=1, keepdims=True), 1e-9)).astype(np.float32))
    ids = (np.nonzero(okv)[0][keep] + (fv if single else int(base[k]))).astype(np.int64)
    K.append(np.full(len(ids), 0 if single else 1, np.int8)); I.append(ids)
    KP.append(mesh_keep(mi)[okv][keep])
P = np.concatenate(P); N = np.concatenate(N); K = np.concatenate(K); I = np.concatenate(I); KP = np.concatenate(KP)
print("baked samples near the cameras", len(P), "cameras", len(cams), flush=True)
CELL = 0.25
def keys(p):
    q = np.floor(p / CELL).astype(np.int64) + (1 << 20)
    return (q[:, 0] << 42) | (q[:, 1] << 21) | q[:, 2]
kv = keys(P); so = np.argsort(kv, kind="stable"); kv = kv[so]; P = P[so]; N = N[so]; K = K[so]; I = I[so]; KP = KP[so]

rows = []          # folder index, sky, b1, b2, source direct, source indirect
for fi, (d, pos, nr, dd, di) in enumerate(passes):
    kp = keys(pos); a = np.searchsorted(kv, kp); b = np.searchsorted(kv, kp, "right")
    best = np.full(len(pos), -1, np.int64); bd = np.full(len(pos), 0.10)
    for j in range(48):
        ix = a + j; m = ix < b
        if not m.any():
            break
        ixm = ix[m]; dist = np.linalg.norm(P[ixm] - pos[m], axis=1); nd = (N[ixm] * nr[m]).sum(1)
        good = (nd > 0.9) & (dist < bd[m]); w = np.nonzero(m)[0][good]; best[w] = ixm[good]; bd[w] = dist[good]
    h = np.nonzero(best >= 0)[0]
    if not len(h):
        continue
    kk = K[best[h]]; ii = I[best[h]]
    S = np.where((kk == 0)[:, None], vS[np.minimum(ii, nv - 1)], xS[np.minimum(ii, max(nx - 1, 0))])
    B1 = np.where((kk == 0)[:, None], vB[np.minimum(ii, nv - 1)], xB[np.minimum(ii, max(nx - 1, 0))])
    B2 = np.where((kk == 0)[:, None], vB2[np.minimum(ii, nv - 1)], xB2[np.minimum(ii, max(nx - 1, 0))])
    kp_ = KP[best[h]][:, None]; S = S * kp_; B1 = B1 * kp_; B2 = B2 * kp_
    rows.append(np.concatenate([np.full((len(h), 1), ldirs.index(d)), S, B1, B2, dd[h], di[h]], 1))
A = np.concatenate(rows)
if os.environ.get("FIT_ROWS"):                       # the matched pixels themselves, for a closer look
    np.save(os.environ["FIT_ROWS"], A.astype(np.float32))
fold = A[:, 0].astype(int); S, B1, B2, DD, DI = A[:, 1:4], A[:, 4:7], A[:, 7:10], A[:, 10:13], A[:, 13:16]
finite = np.isfinite(A).all(1) & (DI.max(1) < 5.0)
def fit(sel):
    X = np.stack([B1[sel].reshape(-1), B2[sel].reshape(-1)], 1); y = DI[sel].reshape(-1)
    co, *_ = np.linalg.lstsq(X, y, rcond=None)
    return co
def report(sel, co):
    shade = sel & (DD[:, 1] < 0.35)                     # no sun: direct light is the sky alone
    pred = B1 * co[0] + B2 * co[1]
    r = {"pixels": int(sel.sum()),
         "source_indirect_mean": DI[sel].mean(0), "bake_first_bounce_mean": B1[sel].mean(0), "bake_second_bounce_mean": B2[sel].mean(0),
         "fitted_over_source_indirect": pred[sel].mean(0) / np.maximum(DI[sel].mean(0), 1e-9),
         "old_rule_1.25_both_over_source": ((B1 + B2)[sel].mean(0) * 1.25) / np.maximum(DI[sel].mean(0), 1e-9),
         "shaded_pixels": int(shade.sum())}
    if shade.sum() > 100:
        r["sky_part_over_source_direct_in_shade"] = S[shade].mean(0) / np.maximum(DD[shade].mean(0), 1e-9)
        r["total_in_shade_fitted_over_source"] = (S + pred)[shade].mean(0) / np.maximum((DD + DI)[shade].mean(0), 1e-9)
    return r
co = fit(finite)
out = {"g1_first_bounce": float(co[0]), "g2_second_bounce": float(co[1]), "all": report(finite, co), "by_folder": {}}
for i, d in enumerate(ldirs):
    sel = finite & (fold == i)
    if sel.sum() > 500:
        out["by_folder"][os.path.basename(d.rstrip("/\\"))] = dict(report(sel, co), own_fit=[float(x) for x in fit(sel)])
def clean(x):
    if isinstance(x, dict):
        return {k: clean(v) for k, v in x.items()}
    if isinstance(x, np.ndarray):
        return [round(float(v), 3) for v in x.reshape(-1)]
    if isinstance(x, float):
        return round(x, 4)
    if isinstance(x, list):
        return [clean(v) for v in x]
    return x
out = clean(out)
json.dump(out, open(outp, "w"), indent=1)
print(json.dumps(out, indent=1))
