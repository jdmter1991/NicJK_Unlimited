"""Fidelity audit: explain the geometry pairs of audit_objects.py that differ.
  py audit_geo_explain.py <audit_blender_dir> <tworld> <objects.json> <materials.json> <out.json>
Per pair: triangles per Blender material with the cook's class of that material (dropped classes explain missing
triangles); which Blender UV layer the cooked st follows, and with what scale and offset (least squares over
vertices matched by position); the same for normals (angle between cooked and source normal at matched corners)."""
import sys, os, json, collections
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from audit_common import TWorld, UPM
adir, twp, objp, matp, outp = sys.argv[1:6]
tw = TWorld(twp); d = json.load(open(objp)); mats = json.load(open(matp))
out = []
def pk(p):
    q = np.rint(np.asarray(p, np.float64) * 32).astype(np.int64) + (1 << 20)
    return (q[:, 0] << 42) | (q[:, 1] << 21) | q[:, 2]
for r in d["geometry"]:
    if (r["bounds_diff_units"] or 0) >= 50:
        continue
    g = dict(np.load(os.path.join(adir, "geo", r["geo"] + ".npz")))
    names = json.loads(str(g["materials"])); v, tris, tmat = tw.lod(r["mesh"], 0)
    e = {"object": r["object"], "geo": r["geo"], "mesh": r["mesh"], "tris_blender": r["tris_blender"], "tris_cooked": r["tris_cooked"]}
    tm = g["tri_mat"].astype(np.int64); per = []
    for mi in np.unique(tm):
        nm = names[mi] if mi < len(names) else None; info = mats.get(nm) or {}
        per.append([nm, int((tm == mi).sum()), info.get("cls"), info.get("builder")])
    e["blender_materials"] = per
    e["tris_in_drawn_classes"] = int(sum(p[1] for p in per if p[2] not in ("invisible", None)))
    e["cooked_shaders"] = [[tw.shader[m], int((tmat == m).sum())] for m in np.unique(tmat)]
    if len(tris):
        bp = g["pos"].astype(np.float64) * UPM
        lv = g["tri"].reshape(-1); ll = g["tri_loop"].reshape(-1)
        bk = pk(bp[lv]); ck = pk(v["xyz"].astype(np.float64))
        used = np.unique(tris)
        # corner tables by position key
        o = np.argsort(bk, kind="stable"); bks = bk[o]
        best = None
        for ui in range(8):
            if "uv%d" % ui not in g:
                break
            bu = g["uv%d" % ui][ll].astype(np.float64).copy(); bu[:, 1] = 1.0 - bu[:, 1]
            # for each cooked vertex: the nearest source corner uv at the same position
            hit = 0; res = []; pairs_c = []; pairs_b = []
            for vi in used[:: max(1, len(used) // 1500)]:
                a = np.searchsorted(bks, ck[vi]); b = np.searchsorted(bks, ck[vi], "right")
                if a == b:
                    continue
                cand = bu[o[a:b]]; st = v["st"][vi].astype(np.float64)
                dd = np.abs(cand - st).max(1); j = int(dd.argmin())
                res.append(dd[j]); pairs_c.append(st); pairs_b.append(cand[j])
            if not res:
                continue
            res = np.array(res); frac = float((res < 2e-3).mean())
            fit = None
            if frac < 0.9 and len(pairs_c) > 8:          # a scale and offset per axis?
                C = np.array(pairs_c); B = np.array(pairs_b); fit = []
                for ax in range(2):
                    A = np.stack([B[:, ax], np.ones(len(B))], 1); s, *_ = np.linalg.lstsq(A, C[:, ax], rcond=None)
                    fit.append([round(float(s[0]), 4), round(float(s[1]), 4), round(float(np.abs(A @ s - C[:, ax]).mean()), 4)])
            if best is None or frac > best[1]:
                best = (ui, frac, fit)
        if best:
            e["uv_layer"] = best[0]; e["uv_match"] = round(best[1], 4); e["uv_fit"] = best[2]
            e["uv_layers"] = sum(1 for k in g if k.startswith("uv") and k[2:].isdigit())
        if "nrm" in g:
            bn = g["nrm"][ll].astype(np.float64); ang = []
            for vi in used[:: max(1, len(used) // 1500)]:
                a = np.searchsorted(bks, ck[vi]); b = np.searchsorted(bks, ck[vi], "right")
                if a == b:
                    continue
                cn = v["n"][vi].astype(np.float64); dots = bn[o[a:b]] @ cn / max(np.linalg.norm(cn), 1e-9)
                ang.append(float(np.degrees(np.arccos(np.clip(dots.max(), -1, 1)))))
            if ang:
                ang = np.array(ang); e["normal_deg"] = {"mean": round(float(ang.mean()), 2), "p95": round(float(np.percentile(ang, 95)), 2), "max": round(float(ang.max()), 2), "over_5deg": round(float((ang > 5).mean()), 4)}
    out.append(e)
json.dump(out, open(outp, "w"), indent=0)
S = lambda f: sum(1 for e in out if f(e))
print(json.dumps({"pairs": len(out),
  "tris_equal": S(lambda e: e["tris_blender"] == e["tris_cooked"]),
  "tris_equal_after_dropping_invisible_materials": S(lambda e: e["tris_blender"] != e["tris_cooked"] and e["tris_in_drawn_classes"] == e["tris_cooked"]),
  "tris_unexplained": [[e["object"], e["tris_blender"], e["tris_in_drawn_classes"], e["tris_cooked"]] for e in out if e["tris_cooked"] not in (e["tris_blender"], e["tris_in_drawn_classes"])],
  "uv_match_ge_0.99": S(lambda e: e.get("uv_match", 0) >= 0.99), "uv_layer_used": collections.Counter(e.get("uv_layer") for e in out if e.get("uv_match", 0) >= 0.99),
  "uv_below_0.99": [[e["object"], e.get("uv_layer"), e.get("uv_match"), e.get("uv_fit"), e.get("uv_layers")] for e in out if "uv_match" in e and e["uv_match"] < 0.99][:60],
  "normal_mean_over_2deg": [[e["object"], e["normal_deg"]] for e in out if e.get("normal_deg", {}).get("mean", 0) > 2][:40]}, indent=0))
