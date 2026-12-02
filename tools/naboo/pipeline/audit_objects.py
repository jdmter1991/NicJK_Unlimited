"""Fidelity audit, objects: every mesh object of the Blender scene (tools/audit_blender.py) against its placement and
its geometry in the cooked world (.tworld).
  py audit_objects.py <audit_blender_dir> <tworld> <out.json>
Placement: the cooked placement with the same translation (to 0.02 units) is the object's; its 3 x 3 part and
translation are compared with the Blender world matrix (metres -> units, origin shift).
Geometry, once per (Blender geometry, cooked mesh) pair, detail level 0: positions compared as point sets on a
1/32-unit lattice (welding and reordering do not matter), triangle counts, bounds; texture coordinates as
(position, uv) pairs; normals as (position, normal) pairs to 1/16.
"""
import sys, os, json, collections
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from audit_common import TWorld, UPM, ORG

adir, twp, outp = sys.argv[1:4]
ins = json.load(open(os.path.join(adir, "instances.json")))
tw = TWorld(twp); I = tw.inst
Q = 50.0                                                   # translation lattice: 1/50 unit
tkey = lambda t: tuple(np.rint(np.asarray(t, np.float64) * Q).astype(np.int64).tolist())
cook = collections.defaultdict(list)
for k, t in enumerate(I["m"].reshape(-1, 3, 4)[:, :, 3]):
    cook[tkey(t)].append(k)

geo_cache = {}


def geo(key):
    if key not in geo_cache:
        if len(geo_cache) > 200:
            geo_cache.clear()
        geo_cache[key] = dict(np.load(os.path.join(adir, "geo", key + ".npz")))
    return geo_cache[key]


def lattice(p, q=32.0):
    return np.unique(np.rint(np.asarray(p, np.float64) * q).astype(np.int64), axis=0)


def rows_in(a, b):
    """how many rows of a are in b (both unique integer row sets)"""
    if len(a) == 0 or len(b) == 0:
        return 0
    allr = np.concatenate([a, b]); _, inv, cnt = np.unique(allr, axis=0, return_inverse=True, return_counts=True)
    return int((cnt[inv.reshape(-1)[:len(a)]] > 1).sum())


rep = {"blender_instances": len(ins), "cooked_placements": int(len(I))}
unplaced = []; rot = []; trn = []; pairs = collections.Counter(); pair_obj = {}; multi = 0
for it in ins:
    M = np.array(it["matrix"], np.float64)
    t = (M[:3, 3] - ORG) * UPM
    c = cook.get(tkey(t))
    if not c:                                              # the lattice cell next door
        for d in ((1, 0, 0), (-1, 0, 0), (0, 1, 0), (0, -1, 0), (0, 0, 1), (0, 0, -1)):
            c = cook.get(tuple((np.array(tkey(t)) + d).tolist()))
            if c:
                break
    if not c:
        unplaced.append(it["object"]); continue
    best = None
    for k in c:
        m = I[k]["m"].astype(np.float64).reshape(3, 4)
        d = np.abs(m[:, :3] - M[:3, :3]).max()
        if best is None or d < best[0]:
            best = (d, k, np.abs(m[:, 3] - t).max())
    multi += len(c) > 1
    rot.append(best[0]); trn.append(best[2])
    pk = (it["geo"], int(I[best[1]]["mesh"])); pairs[pk] += 1; pair_obj.setdefault(pk, it["object"])
rot = np.array(rot); trn = np.array(trn)
rep["placed"] = len(rot); rep["not_in_cooked_world"] = len(unplaced)
rep["translation_error_units"] = {"max": float(trn.max()), "mean": float(trn.mean())}
rep["rotation_scale_error"] = {"max": float(rot.max()), "mean": float(rot.mean()), "over_1e-4": int((rot > 1e-4).sum())}
by_prefix = collections.Counter(n.split(".")[0].rstrip("0123456789_") for n in unplaced)
rep["not_in_cooked_world_by_name"] = by_prefix.most_common(60)

# ---- geometry per pair
gm = []; worst = []
for (gk, mi), n in pairs.items():
    g = geo(gk)
    v, tris, _ = tw.lod(mi, 0)
    used = np.unique(tris) if len(tris) else np.zeros(0, np.int64)
    cp = v["xyz"][used].astype(np.float64)
    bp = g["pos"].astype(np.float64) * UPM
    bused = np.unique(g["tri"])
    A = lattice(cp); B = lattice(bp[bused])
    in_b = rows_in(A, B); in_a = rows_in(B, A)
    r = {"geo": gk, "mesh": mi, "object": pair_obj[(gk, mi)], "placements": n, "tris_blender": int(len(g["tri"])), "tris_cooked": int(len(tris)),
         "cooked_points_on_source": round(in_b / max(len(A), 1), 5), "source_points_in_cooked": round(in_a / max(len(B), 1), 5),
         "bounds_diff_units": float(np.abs(np.concatenate([cp.min(0) - bp[bused].min(0), cp.max(0) - bp[bused].max(0)])).max()) if len(cp) else None}
    # (position, uv) pairs: Blender v is bottom-up
    if "uv0" in g and len(tris):
        lv = g["tri"].reshape(-1); ll = g["tri_loop"].reshape(-1)
        bu = g["uv0"][ll].astype(np.float64).copy(); bu[:, 1] = 1.0 - bu[:, 1]
        Bp = np.unique(np.concatenate([np.rint(bp[lv] * 32), np.rint(bu * 4096)], 1).astype(np.int64), axis=0)
        Ap = np.unique(np.concatenate([np.rint(cp * 32), np.rint(v["st"][used].astype(np.float64) * 4096)], 1).astype(np.int64), axis=0)
        r["uv_pairs_on_source"] = round(rows_in(Ap, Bp) / max(len(Ap), 1), 5)
    if "nrm" in g and len(tris):
        lv = g["tri"].reshape(-1); ll = g["tri_loop"].reshape(-1)
        Bn = np.unique(np.concatenate([np.rint(bp[lv] * 32), np.rint(g["nrm"][ll].astype(np.float64) * 16)], 1).astype(np.int64), axis=0)
        An = np.unique(np.concatenate([np.rint(cp * 32), np.rint(v["n"][used].astype(np.float64) * 16)], 1).astype(np.int64), axis=0)
        r["normal_pairs_on_source"] = round(rows_in(An, Bn) / max(len(An), 1), 5)
    gm.append(r)
rep["geometry_pairs"] = len(gm)
f = lambda k, lim: sum(1 for r in gm if r.get(k) is not None and r[k] < lim)
rep["pairs_all_cooked_points_on_source"] = sum(1 for r in gm if r["cooked_points_on_source"] >= 0.99999)
rep["pairs_cooked_points_below_99.9pct"] = f("cooked_points_on_source", 0.999)
rep["pairs_source_points_missing_over_1pct"] = f("source_points_in_cooked", 0.99)
rep["pairs_triangle_count_differs"] = sum(1 for r in gm if r["tris_blender"] != r["tris_cooked"])
rep["triangles_blender_vs_cooked"] = [int(sum(r["tris_blender"] for r in gm)), int(sum(r["tris_cooked"] for r in gm))]
rep["pairs_uv_below_99pct"] = f("uv_pairs_on_source", 0.99)
rep["pairs_normals_below_99pct"] = f("normal_pairs_on_source", 0.99)
rep["bounds_diff_units_max"] = max((r["bounds_diff_units"] or 0.0) for r in gm)
gm.sort(key=lambda r: (r["cooked_points_on_source"], r["source_points_in_cooked"]))
json.dump({"report": rep, "unplaced": unplaced, "geometry": gm}, open(outp, "w"), indent=0)
print(json.dumps(rep, indent=1))
