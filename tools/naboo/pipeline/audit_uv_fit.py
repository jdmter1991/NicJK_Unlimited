"""Fidelity audit: for the pairs whose cooked st is not a plain copy of a Blender UV layer, per cooked sub-mesh
(material): is st = (uv - offset) * scale of one UV layer (the material's mapping node), and with what residual?
  py audit_uv_fit.py <audit_blender_dir> <tworld> <geo_explain.json> <out.json>"""
import sys, os, json, collections
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from audit_common import TWorld, UPM
adir, twp, exp, outp = sys.argv[1:5]
tw = TWorld(twp); E = [e for e in json.load(open(exp)) if "uv_match" in e and e["uv_match"] < 0.99]
def pk(p):
    q = np.rint(np.asarray(p, np.float64) * 32).astype(np.int64) + (1 << 20)
    return (q[:, 0] << 42) | (q[:, 1] << 21) | q[:, 2]
rows = []
for e in E:
    g = dict(np.load(os.path.join(adir, "geo", e["geo"] + ".npz")))
    v, tris, tmat = tw.lod(e["mesh"], 0)
    bp = g["pos"].astype(np.float64) * UPM; lv = g["tri"].reshape(-1); ll = g["tri_loop"].reshape(-1)
    bk = pk(bp[lv]); o = np.argsort(bk, kind="stable"); bks = bk[o]; ck = pk(v["xyz"].astype(np.float64))
    for m in np.unique(tmat):
        used = np.unique(tris[tmat == m]); used = used[:: max(1, len(used) // 800)]
        best = None
        for ui in range(8):
            if "uv%d" % ui not in g:
                break
            bu = g["uv%d" % ui][ll].astype(np.float64).copy(); bu[:, 1] = 1.0 - bu[:, 1]
            # iterate: fit scale/offset, re-pick the source corner nearest under the fit (seams have several corners)
            s = np.array([[1.0, 0.0], [1.0, 0.0]]); res = None
            for it in range(4):
                C = []; B = []
                for vi in used:
                    a = np.searchsorted(bks, ck[vi]); b = np.searchsorted(bks, ck[vi], "right")
                    if a == b:
                        continue
                    cand = bu[o[a:b]]; st = v["st"][vi].astype(np.float64)
                    pred = cand * s[:, 0] + s[:, 1]; j = int(np.abs(pred - st).max(1).argmin())
                    C.append(st); B.append(cand[j])
                if len(C) < 6:
                    break
                C = np.array(C); B = np.array(B); r = []
                for ax in range(2):
                    A = np.stack([B[:, ax], np.ones(len(B))], 1)
                    # robust: fit on the better half after the first pass
                    w = np.ones(len(B), bool) if it == 0 else (np.abs(A @ s[ax] - C[:, ax]) <= np.median(np.abs(A @ s[ax] - C[:, ax])) + 1e-6)
                    sol, *_ = np.linalg.lstsq(A[w], C[w, ax], rcond=None); s[ax] = sol
                    r.append(np.abs(A @ sol - C[:, ax]))
                res = np.maximum(r[0], r[1])
            if res is None:
                continue
            ok = float((res < 3e-3).mean())
            if best is None or ok > best[1]:
                best = (ui, ok, s.round(4).tolist(), len(res))
        if best:
            rows.append({"object": e["object"], "shader": tw.shader[m], "uv_layer": best[0], "fits": round(best[1], 4), "scale_offset_u_v": best[2], "verts": best[3]})
json.dump(rows, open(outp, "w"), indent=0)
good = [r for r in rows if r["fits"] >= 0.97]; bad = [r for r in rows if r["fits"] < 0.97]
print("submeshes", len(rows), "linear mapping of a UV layer", len(good), "not", len(bad))
print("layers", collections.Counter(r["uv_layer"] for r in good))
by = collections.defaultdict(list)
for r in bad: by[r["shader"]].append(r)
for k, L in sorted(by.items(), key=lambda kv: -len(kv[1]))[:40]:
    print(len(L), k, "fits %.2f..%.2f" % (min(r["fits"] for r in L), max(r["fits"] for r in L)), L[0]["object"], L[0]["scale_offset_u_v"], L[0]["verts"])
