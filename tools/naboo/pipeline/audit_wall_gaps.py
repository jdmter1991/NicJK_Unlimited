"""Audit: does the repaired ground reach every wall and balustrade on the city's walkways?

For every steep object face near the ground (collision objects and backdrop walls) points are sampled along its foot
every 0.3 m. On the face's high side the finished ground mesh (the repaired grid with its step cuts, as drawn and as
collision) is measured 0.15 m in front of the face and 1.2 m away. Where the walkway is flat (1.2 m and 2.0 m agree)
and the face reaches up to its level, the ground in front of the face must be as high as the walkway: anything lower
is a gap (a slot or a drop along the wall that a player or a bot falls into). Walkways made of objects (paving, decks)
are not terrain and are skipped.

  py audit_wall_gaps.py <terrain_grid.npz> <naboo_config.json> <repair.npz: z, cells, field> <objects.pkl|-> [out.npz]

As a module: audit(g2, cells, field, objects_m, bounds, floors=None) -> dict with the gap points.
"""
import sys, os, json
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import ground_repair as gr


def mesh_height(g2, cells, field, P):
    """height of the finished ground mesh at points P (n, 2) metres"""
    x0, y0 = g2[0, 0, 0], g2[0, 0, 1]
    H, W = g2.shape[:2]
    fi = np.floor(P[:, 0] - x0).astype(np.int64); fj = np.floor(P[:, 1] - y0).astype(np.int64)
    ok = (fi >= 0) & (fi < W - 1) & (fj >= 0) & (fj < H - 1)
    out = np.full(len(P), np.nan)
    fi = np.clip(fi, 0, W - 2); fj = np.clip(fj, 0, H - 2)
    tx = P[:, 0] - g2[fj, fi, 0]; ty = P[:, 1] - g2[fj, fi, 1]
    za = g2[fj, fi, 2]; zb = g2[fj, fi + 1, 2]; zc = g2[fj + 1, fi + 1, 2]; zd = g2[fj + 1, fi, 2]
    # quads split b-d: triangle (a, b, d) where tx + ty <= 1, else (b, c, d)
    lo = tx + ty <= 1.0
    h = np.where(lo, za + (zb - za) * tx + (zd - za) * ty, zc + (zd - zc) * (1 - tx) + (zb - zc) * (1 - ty))
    out[ok] = h[ok]
    cl = ok & cells[fj, fi]
    if cl.any():
        mask = np.zeros_like(cells)
        mask[fj[cl], fi[cl]] = True
        F, _ = gr.cliff_mesh(g2, mask, field)
        if len(F):
            c = F.mean(1)
            key = np.floor(c[:, 1] - y0).astype(np.int64) * W + np.floor(c[:, 0] - x0).astype(np.int64)
            order = np.argsort(key); ks = key[order]
            for n in np.flatnonzero(cl):
                k = fj[n] * W + fi[n]
                a_ = np.searchsorted(ks, k, "left"); b_ = np.searchsorted(ks, k, "right")
                T = F[order[a_:b_]]
                if not len(T):
                    continue
                A = T[:, 0]; e1 = T[:, 1] - A; e2 = T[:, 2] - A
                det = e1[:, 0] * e2[:, 1] - e1[:, 1] * e2[:, 0]
                dx = P[n, 0] - A[:, 0]; dy = P[n, 1] - A[:, 1]
                with np.errstate(divide="ignore", invalid="ignore"):
                    u = (dx * e2[:, 1] - dy * e2[:, 0]) / det; v = (dy * e1[:, 0] - dx * e1[:, 1]) / det
                ins = (np.abs(det) > 1e-12) & (u >= -1e-4) & (v >= -1e-4) & (u + v <= 1 + 1e-4)
                if ins.any():
                    t = np.flatnonzero(ins)[0]
                    out[n] = A[t, 2] + u[t] * e1[t, 2] + v[t] * e2[t, 2]
    return out


wall_feet = gr.wall_feet


def audit(g2, cells, field, objects_m, bounds, floors=None, gap_m=0.12):
    P, zb, zt, nh = wall_feet(objects_m, g2, bounds)
    res = {"feet": int(len(P))}
    hs = {}
    for d in (0.15, 0.6, 1.2, 2.0):
        for s in (1, -1):
            hs[(d, s)] = mesh_height(g2, cells, field, P + s * d * nh)
    # the high side: where the ground 1.2 m out is higher
    side = np.where(np.nan_to_num(hs[(1.2, 1)], nan=-1e9) >= np.nan_to_num(hs[(1.2, -1)], nan=-1e9), 1, -1)
    pick = lambda d: np.where(side == 1, hs[(d, 1)], hs[(d, -1)])
    near, mid, far, far2 = pick(0.15), pick(0.6), pick(1.2), pick(2.0)
    # a flat walkway out to 0.6 m from the face (a gentle natural slope is no gap) that then drops at the face
    flat = (np.abs(far - far2) < 0.15) & (np.abs(far - mid) < 0.06)
    reaches = (zt >= far - 0.1) & (zb <= far + 0.3)               # the face stands at or rises to the walkway
    cand = flat & reaches & np.isfinite(near) & np.isfinite(far)
    gap = far - near
    # the drop lies at the face (not a gentle slope all the way)
    bad = cand & (gap > gap_m) & (mid - near > 0.08)
    if floors is not None and bad.any():
        # an object's floor in front of the face (paving, a kerb, a deck, a step) is what is walked on there
        q = np.flatnonzero(bad)
        Q = P[q] + side[q, None] * 0.15 * nh[q]
        hf = floors.surface_top(Q, near[q] + 0.05, far[q] + 0.3)
        top = np.where(np.isfinite(hf), np.maximum(hf, near[q]), near[q])
        gap[q] = far[q] - top
        bad[q[gap[q] <= gap_m]] = False
    res.update({"checked": int(cand.sum()), "gaps": int(bad.sum()), "gap_m_mean": round(float(gap[bad].mean()), 3) if bad.any() else 0.0,
                "gap_m_max": round(float(gap[bad].max()), 3) if bad.any() else 0.0})
    res["points"] = np.concatenate([P[bad], gap[bad, None], far[bad, None], side[bad, None] * nh[bad], zb[bad, None], zt[bad, None]], 1)
    # clusters of 4 m
    if bad.any():
        key = np.floor(P[bad] / 4.0).astype(np.int64)
        u, inv, cnt = np.unique(key, axis=0, return_inverse=True, return_counts=True)
        res["clusters"] = int(len(u))
        top = np.argsort(-cnt)[:25]
        res["worst"] = [{"x": float(u[t, 0] * 4 + 2), "y": float(u[t, 1] * 4 + 2), "n": int(cnt[t]),
                         "max_gap": round(float(gap[bad][inv.ravel() == t].max()), 2)} for t in top]
    return res


if __name__ == "__main__":
    import pickle
    grid_p, cfg_p, rep_p, obj_p = sys.argv[1:5]
    cfg = json.load(open(cfg_p, encoding="utf-8"))
    g = np.load(grid_p)["grid"].astype(np.float64)
    r = np.load(rep_p)
    g2 = g.copy(); g2[:, :, 2] = r["z"]
    B = cfg["regions"][cfg.get("ground_repair", {}).get("region", "city")]["collision_bounds_m"]
    OBJ = pickle.load(open(obj_p, "rb"))[0]
    fl = gr.ObjectIndex(g2, OBJ)
    res = audit(g2, r["cells"], r["field"], OBJ, B, fl)
    pts = res.pop("points")
    print(json.dumps(res, indent=1))
    if len(sys.argv) > 5:
        np.save(sys.argv[5], pts)
