"""Ground repair: the source terrain is one height grid (1 m) draped over a sharp-edged city. Wherever the city has a
step (quay edges, canal walls, terraces, kerbs, building plinths) the grid can only make a 1-2 m wide ramp or a
rounded "pillow" edge: bots and players slide into those ramps, benches and trees at the top of a quay float over the
rounded edge, the ground does not reach walls and stairs. (User decision of 2026-12-17: repair these, with collision;
an exception to the exact-geometry rule.)

repair(g, cfg_r)  ->  g2, info
    g: (side, side, 3) metres indexed [y][x]. Inside the repair bounds every vertex on a step line (an edge to a
    neighbour that rises or falls more than `step_m`) takes the height of the flat ground nearest to its own height
    within `radius` cells (the mean of the off-step vertices within `level_tolerance_m` of that height). Wide steep
    areas (natural slopes and cliffs: more than `natural_share` of a (2*radius+1)^2 window is on steps) are left as
    they are. Gentle slopes are never touched.
cliff_cells(g2, step_m, mask)  ->  boolean (side-1, side-1): cells that still hold a step after the repair
cliff_mesh(g2, cells)  ->  floor triangles (n, 3, 3) and wall triangles (m, 3, 3) in metres, plus the wall's
    horizontal direction for UVs. Each step cell is cut along the line through its edge midpoints between its high and
    low corners (marching squares): the high part stays flat at its corners' heights, the low part at theirs, and a
    vertical face joins them along the cut. Front faces: floors up, walls towards the low side.
"""
import numpy as np


def _windows(a, r):
    """stack of a shifted by every offset in a (2r+1)^2 window (edges repeat)"""
    p = np.pad(a, r, mode="edge")
    h, w = a.shape
    return np.stack([p[r + dy:r + dy + h, r + dx:r + dx + w] for dy in range(-r, r + 1) for dx in range(-r, r + 1)])


def step_mask(z, step_m):
    m = np.zeros(z.shape, bool)
    dx = np.abs(np.diff(z, axis=1)) > step_m
    dy = np.abs(np.diff(z, axis=0)) > step_m
    m[:, :-1] |= dx; m[:, 1:] |= dx; m[:-1] |= dy; m[1:] |= dy
    return m


def repair(g, cfg_r, bounds=None):
    g2 = g.copy()
    z = g[:, :, 2]
    step_m = float(cfg_r.get("step_m", 0.35)); r = int(cfg_r.get("radius", 3))
    tol = float(cfg_r.get("level_tolerance_m", 0.25)); nat = float(cfg_r.get("natural_share", 0.4))
    rn = int(cfg_r.get("natural_radius", 6))
    iters = int(cfg_r.get("iterations", 3))
    maxmove = float(cfg_r.get("max_move_m", 4.0))       # a taller slope is a real slope, not a step
    inb = np.ones(z.shape, bool)
    if bounds is not None:
        inb = (g[:, :, 0] >= bounds[0]) & (g[:, :, 0] <= bounds[2]) & (g[:, :, 1] >= bounds[1]) & (g[:, :, 1] <= bounds[3])
    band0 = step_mask(z, step_m)
    # a step line is a few vertices wide; natural slopes and cliffs cover most of a wider window
    share = _windows(band0.astype(np.float32), rn).mean(0)
    natural = share > nat
    work = band0 & inb & ~natural
    zc = z.copy()
    changed_total = np.zeros(z.shape, bool)
    for _ in range(iters):
        band = step_mask(zc, step_m) & work
        if not band.any():
            break
        jj, ii = np.nonzero(band)
        # levels come only from flat ground: vertices with no step within one cell
        near_step = _windows(step_mask(zc, step_m), 1).any(0)
        Zw = _windows(zc, r)[:, jj, ii]                  # (k, n) heights around each step vertex
        Bw = _windows(near_step, r)[:, jj, ii]           # which of them are on or next to a step
        zv = zc[jj, ii]
        off = ~Bw
        d = np.where(off, np.abs(Zw - zv[None, :]), np.inf)
        best = d.min(0)
        have = np.isfinite(best)
        nearest = np.take_along_axis(Zw, d.argmin(0)[None, :], 0)[0]
        near_lvl = off & (np.abs(Zw - nearest[None, :]) <= tol)
        lvl = np.where(near_lvl, Zw, 0.0).sum(0) / np.maximum(near_lvl.sum(0), 1)
        upd = have & (np.abs(lvl - zv) > 1e-4) & (np.abs(lvl - z[jj, ii]) <= maxmove)
        zc[jj[upd], ii[upd]] = lvl[upd]
        changed_total[jj[upd], ii[upd]] = True
    g2[:, :, 2] = zc
    info = {"step_vertices": int(band0.sum()), "in_bounds": int((band0 & inb).sum()), "natural_left": int((band0 & inb & natural).sum()),
            "vertices_moved": int(changed_total.sum()), "max_move_m": round(float(np.abs(zc - z)[changed_total].max()), 2) if changed_total.any() else 0.0,
            "mean_move_m": round(float(np.abs(zc - z)[changed_total].mean()), 3) if changed_total.any() else 0.0}
    return g2, info, work


def _vertex_index(g, x, y):
    x0, y0 = g[0, 0, 0], g[0, 0, 1]; dx = g[0, 1, 0] - x0; dy = g[1, 0, 1] - y0
    i = np.rint((x - x0) / dx).astype(np.int64); j = np.rint((y - y0) / dy).astype(np.int64)
    ok = (i >= 0) & (i < g.shape[1]) & (j >= 0) & (j < g.shape[0])
    return j, i, ok


def bilinear(g, x, y):
    x0, y0 = g[0, 0, 0], g[0, 0, 1]; dx = g[0, 1, 0] - x0; dy = g[1, 0, 1] - y0
    fx = np.clip((x - x0) / dx, 0, g.shape[1] - 1.001); fy = np.clip((y - y0) / dy, 0, g.shape[0] - 1.001)
    i = fx.astype(np.int64); j = fy.astype(np.int64); u = fx - i; v = fy - j
    z = g[:, :, 2]
    return z[j, i] * (1 - u) * (1 - v) + z[j, i + 1] * u * (1 - v) + z[j + 1, i] * (1 - u) * v + z[j + 1, i + 1] * u * v


def wall_mask(g, tris_m, spacing=0.4, below=0.6, above=2.5):
    """vertices of the grid that a steep object surface (a wall, a quay face, a stair riser, a plinth) passes through
    near the ground: points sampled over every steep object triangle (metres) at about `spacing`, kept where they
    lie between `below` under and `above` over the ground there, marked on the nearest grid vertex"""
    T = np.asarray(tris_m, np.float64).reshape(-1, 3, 3)
    n = np.cross(T[:, 1] - T[:, 0], T[:, 2] - T[:, 0]); ln = np.linalg.norm(n, axis=1)
    steep = (ln > 1e-9) & (np.abs(n[:, 2]) < 0.5 * np.maximum(ln, 1e-12))
    x0, y0, x1, y1 = g[0, 0, 0], g[0, 0, 1], g[-1, -1, 0], g[-1, -1, 1]
    inb = (T[:, :, 0].max(1) > x0) & (T[:, :, 0].min(1) < x1) & (T[:, :, 1].max(1) > y0) & (T[:, :, 1].min(1) < y1)
    T = T[steep & inb]; area = ln[steep & inb] * 0.5
    # near the ground at all: lowest corner below ground + above, highest above ground - below
    gz = bilinear(g, T[:, :, 0].mean(1), T[:, :, 1].mean(1))
    near = (T[:, :, 2].min(1) < gz + above + 3.0) & (T[:, :, 2].max(1) > gz - below - 3.0)
    T = T[near]; area = area[near]
    m = np.zeros(g.shape[:2], bool)
    # a wall on a quay edge stands on the high side: measure 'near the ground' against the highest ground around
    gtop = g.copy(); gtop[:, :, 2] = _windows(g[:, :, 2], 2).max(0)
    k = np.clip(np.ceil(area / (spacing * spacing)).astype(np.int64), 1, 400)
    rng = np.random.default_rng(5)
    for s in range(0, len(T), 200000):
        Ts = T[s:s + 200000]; ks = k[s:s + 200000]
        idx = np.repeat(np.arange(len(Ts)), ks)
        u = rng.random(len(idx)); v = rng.random(len(idx)); f = u + v > 1; u[f] = 1 - u[f]; v[f] = 1 - v[f]
        P = Ts[idx, 0] + (Ts[idx, 1] - Ts[idx, 0]) * u[:, None] + (Ts[idx, 2] - Ts[idx, 0]) * v[:, None]
        z = bilinear(g, P[:, 0], P[:, 1]); zt = bilinear(gtop, P[:, 0], P[:, 1])
        keep = (P[:, 2] > z - below) & (P[:, 2] < zt + above)
        j, i, ok = _vertex_index(g, P[keep, 0], P[keep, 1])
        m[j[ok], i[ok]] = True
    return m


def fill_trenches(g2, wall, step_m, r=2, work=None):
    """Raise the ground of slots narrower than about 2r+1 cells: low ground with higher ground or a wall on both
    sides (a morphological closing of 'high or wall' adds it). A player who drops into such a slot cannot climb out;
    the source has them between quay walkways and canal walls and in front of stairs and plinths. The slot takes the
    lowest of the high levels around it (so it meets the lower of the two sides; the step to the other side becomes
    a vertical face or lies inside the wall)."""
    z = g2[:, :, 2].copy()
    top = _windows(z, r).max(0)
    low = z < top - step_m
    hi = ~low | wall
    closed = ~_windows(~_windows(hi, r).any(0), r).any(0)          # dilate, then erode
    fill = closed & low & ~wall
    if work is not None:
        fill &= _windows(work, r + 1).any(0)                         # only along repaired step lines
    # level: the lowest high, off-wall vertex within the window that is above the slot
    Zw = _windows(z, r); Hw = _windows(hi & ~wall, r)
    cand = np.where(Hw & (Zw > z[None] + step_m), Zw, np.inf).min(0)
    ok = fill & np.isfinite(cand)
    z[ok] = cand[ok]
    out = g2.copy(); out[:, :, 2] = z
    return out, {"slot_vertices_raised": int(ok.sum()), "mean_raise_m": round(float((z - g2[:, :, 2])[ok].mean()), 2) if ok.any() else 0.0}, ok


class FloorIndex:
    """upward-facing object surfaces near the ground, sampled every ~0.4 m and binned in 0.5 m cells: is there a
    floor (paving, a quay deck, a stair tread, a plinth top) under a point?"""

    def __init__(self, g, tris_m, spacing=0.4):
        T = np.asarray(tris_m, np.float64).reshape(-1, 3, 3)
        n = np.cross(T[:, 1] - T[:, 0], T[:, 2] - T[:, 0]); ln = np.linalg.norm(n, axis=1)
        up = (ln > 1e-9) & (n[:, 2] > 0.7 * np.maximum(ln, 1e-12))
        T = T[up]; area = ln[up] * 0.5
        gz = bilinear(g, T[:, :, 0].mean(1), T[:, :, 1].mean(1))
        near = (T[:, :, 2].max(1) > gz - 1.0) & (T[:, :, 2].min(1) < gz + 12.0)     # up to bridge decks over canals
        T = T[near]; area = area[near]
        k = np.clip(np.ceil(area / (spacing * spacing)).astype(np.int64), 1, 2000)
        rng = np.random.default_rng(7); keys = []; zs = []
        for s in range(0, len(T), 200000):
            Ts = T[s:s + 200000]; ks = k[s:s + 200000]
            idx = np.repeat(np.arange(len(Ts)), ks)
            u = rng.random(len(idx)); v = rng.random(len(idx)); f = u + v > 1; u[f] = 1 - u[f]; v[f] = 1 - v[f]
            P = Ts[idx, 0] + (Ts[idx, 1] - Ts[idx, 0]) * u[:, None] + (Ts[idx, 2] - Ts[idx, 0]) * v[:, None]
            keys.append(self._key(P[:, 0], P[:, 1])); zs.append(P[:, 2])
        key = np.concatenate(keys) if keys else np.zeros(0, np.int64); z = np.concatenate(zs) if zs else np.zeros(0)
        o = np.lexsort((z, key)); self.key = key[o]; self.z = z[o]

    @staticmethod
    def _key(x, y):
        return np.floor(x / 0.5).astype(np.int64) * 4000003 + np.floor(y / 0.5).astype(np.int64)

    def lowest_floor(self, x, y, zlo, zhi, reach=1.5):
        """lowest floor height in [zlo, zhi] within about `reach` of each point, inf where there is none"""
        out = np.full(len(x), np.inf)
        steps = np.arange(-reach, reach + 0.01, 0.5)
        for dx in steps:
            for dy in steps:
                k = self._key(x + dx, y + dy)
                a = np.searchsorted(self.key, k, "left"); b = np.searchsorted(self.key, k, "right")
                for i in np.flatnonzero(b > a):
                    zz = self.z[a[i]:b[i]]
                    zz = zz[(zz >= zlo[i]) & (zz <= zhi[i])]
                    if len(zz):
                        out[i] = min(out[i], float(zz.min()))
        return out

    def has_floor(self, x, y, zlo, zhi):
        out = np.zeros(len(x), bool)
        for dx in (-0.5, 0.0, 0.5):
            for dy in (-0.5, 0.0, 0.5):
                k = self._key(x + dx, y + dy)
                a = np.searchsorted(self.key, k, "left"); b = np.searchsorted(self.key, k, "right")
                for i in np.flatnonzero((b > a) & ~out):
                    zz = self.z[a[i]:b[i]]
                    out[i] = bool(((zz >= zlo[i]) & (zz <= zhi[i])).any())
        return out


def support_props(g2, bases, max_gap=2.0, reach=0.8, floors=None):
    """bases: list of (n, 3) arrays (metres), the lowest points of each standing object (a tree's root flare, a bench's
    feet, a lamp's foot). Where they float above the ground by up to `max_gap` the grid vertices within `reach` of
    them come up to the base (never down): no gap under trees, benches and lamps at quay edges."""
    z = g2[:, :, 2].copy(); n_obj = 0; n_v = 0
    x0, y0 = g2[0, 0, 0], g2[0, 0, 1]
    R = int(np.ceil(reach)) + 1
    for B in bases:
        if not len(B):
            continue
        gz = bilinear(g2, B[:, 0], B[:, 1])
        gap = B[:, 2] - gz
        if not ((gap > 0.0) & (gap < max_gap)).any():
            continue
        base = float(B[:, 2].min()) - 0.02                            # the ground just under the feet, never into them
        if base - float(gz.min()) >= max_gap:
            continue                                                  # stands on something else (a terrace, a roof)
        if floors is not None:
            fl = floors.has_floor(B[:, 0], B[:, 1], B[:, 2] - 0.3, B[:, 2] + 0.05)
            if fl.mean() >= 0.5:
                continue                                              # rests on paving, a deck or a plinth: not floating
        n_obj += 1
        ci = np.rint(B[:, 0] - x0).astype(np.int64); cj = np.rint(B[:, 1] - y0).astype(np.int64)
        # flat under the object out to `reach`, then easing down at `fall` (m per m) into the ground around: a gentle
        # rise the object stands on, no pedestal edge
        fall = 0.35; R2 = R + int(np.ceil((max_gap) / fall))
        for dj in range(-R2, R2 + 1):
            for di in range(-R2, R2 + 1):
                jj = np.clip(cj + dj, 0, z.shape[0] - 1); ii = np.clip(ci + di, 0, z.shape[1] - 1)
                d = np.hypot(g2[jj, ii, 0] - B[:, 0], g2[jj, ii, 1] - B[:, 1])
                want = base - np.maximum(d - reach, 0.0) * fall
                sel = z[jj, ii] < want
                n_v += int(sel.sum())
                np.maximum.at(z, (jj[sel], ii[sel]), want[sel])
    out = g2.copy(); out[:, :, 2] = z
    return out, {"objects_supported": n_obj, "vertex_raises": n_v}


def object_tris(export_dir, g0, ORG, UPM):
    """the export's object collision triangles in metres (the old terrain triangles, whose corners sit on the source
    grid, left out). The export writes collision/collision_tris.npy; the collision step later moves it to
    collision_tris_v1.npy and writes its own result in its place."""
    import os
    cdir = os.path.join(export_dir, "collision")
    cur, v1 = os.path.join(cdir, "collision_tris.npy"), os.path.join(cdir, "collision_tris_v1.npy")
    stats, last = os.path.join(cdir, "collision_stats.json"), os.path.join(cdir, "terrain_rebuild.json")
    fresh_export = os.path.exists(cur) and (not os.path.exists(v1) or (os.path.exists(stats) and (not os.path.exists(last) or os.path.getmtime(stats) > os.path.getmtime(last))))
    src = cur if fresh_export else v1
    if not os.path.exists(src):
        return np.zeros((0, 3, 3))
    T = np.load(src).astype(np.float64).reshape(-1, 3, 3) / UPM + ORG
    P = T.reshape(-1, 3)
    xs = g0[0, :, 0]; ys = g0[:, 0, 1]; dx = xs[1] - xs[0]; dy = ys[1] - ys[0]
    ix = np.rint((P[:, 0] - xs[0]) / dx).astype(np.int64); iy = np.rint((P[:, 1] - ys[0]) / dy).astype(np.int64)
    ok = (ix >= 0) & (ix < len(xs)) & (iy >= 0) & (iy < len(ys))
    on = np.zeros(len(P), bool)
    on[ok] = (np.abs(P[ok, 0] - xs[ix[ok]]) < 0.02) & (np.abs(P[ok, 1] - ys[iy[ok]]) < 0.02) & (np.abs(P[ok, 2] - g0[iy[ok], ix[ok], 2]) < 0.03)
    return T[~on.reshape(-1, 3).all(1)]


# objects that hang on walls or sit high (window boxes, wall lamps, vines, banners, signs, awnings) never lift the ground
PROP_SKIP = ("wall", "window", "banner", "vine", "hanging", "roof", "sign", "flowerbox", "balcony", "awning", "flag",
             "chandelier", "ceiling", "door", "building", "palace", "bridge", "canal", "stairs", "terminal", "trim",
             "backdrop", "aat", "speeder", "shuttle", "ship", "fx")


def prop_bases(dump, bounds=None, max_height=25.0, max_width=14.0):
    """lowest points (metres, world) of each standing object instance in the dump's scene: vertices within 0.12 m of
    the instance's lowest point, at most 48 of them"""
    import os, json, fnmatch
    s = json.load(open(os.path.join(dump, "scene.json"), encoding="utf-8"))
    cache = {}; out = []
    for it in s["instances"]:
        mn = it["mesh"].lower()
        if any(k in mn for k in PROP_SKIP):
            continue
        info = s["meshes"].get(it["mesh"])
        if not info:
            continue
        M = np.array(it["matrix"], np.float64)
        if bounds is not None and not (bounds[0] - 5 < M[0, 3] < bounds[2] + 5 and bounds[1] - 5 < M[1, 3] < bounds[3] + 5):
            continue
        if it["mesh"] not in cache:
            try:
                cache[it["mesh"]] = np.load(os.path.join(dump, "meshes", info["file"]))["pos"].astype(np.float64)
            except Exception:
                cache[it["mesh"]] = None
        p = cache[it["mesh"]]
        if p is None or not len(p):
            continue
        W = p @ M[:3, :3].T + M[:3, 3]
        ext = W.max(0) - W.min(0)
        if ext[2] > max_height or max(ext[0], ext[1]) > max_width:
            continue
        b = W[W[:, 2] < W[:, 2].min() + 0.12]
        if len(b) > 48:
            b = b[np.linspace(0, len(b) - 1, 48).astype(np.int64)]
        out.append(b)
    return out


def deck_ends(dump, g, bounds=None, max_rise=1.5):
    """Points of bridge decks that start above the ground: the walkable (upward) vertices of every bridge instance
    that lie between 5 cm and `max_rise` over the ground under them. Each is one 'base' for support_props, so the
    ground rises to meet the deck end (the bridge rests on the ground and is walked onto) instead of stopping at the
    bridge's end wall."""
    import os, json
    s = json.load(open(os.path.join(dump, "scene.json"), encoding="utf-8"))
    out = []; cache = {}
    for it in s["instances"]:
        if "bridge" not in it["mesh"].lower():
            continue
        M = np.array(it["matrix"], np.float64)
        if bounds is not None and not (bounds[0] - 30 < M[0, 3] < bounds[2] + 30 and bounds[1] - 30 < M[1, 3] < bounds[3] + 30):
            continue
        info = s["meshes"].get(it["mesh"])
        if not info:
            continue
        if it["mesh"] not in cache:
            a = np.load(os.path.join(dump, "meshes", info["file"]))
            cache[it["mesh"]] = (a["pos"].astype(np.float64), a["tri_verts"].astype(np.int64))
        p, t = cache[it["mesh"]]
        W = p @ M[:3, :3].T + M[:3, 3]
        T = W[t]
        n = np.cross(T[:, 1] - T[:, 0], T[:, 2] - T[:, 0]); ln = np.linalg.norm(n, axis=1)
        up = (ln > 1e-9) & (n[:, 2] > 0.7 * np.maximum(ln, 1e-12))
        V = np.unique(T[up].reshape(-1, 3).round(3), axis=0)
        if not len(V):
            continue
        gz = bilinear(g, V[:, 0], V[:, 1])
        V = V[(V[:, 2] > gz + 0.05) & (V[:, 2] < gz + max_rise)]
        out.extend(V[k:k + 1] for k in range(len(V)))
    return out


def repair_all(g, cfg_r, bounds, objects_m=None, bases=None, decks=None):
    """the whole repair in order: steps to flat levels, slots filled, ground under standing objects, then the step
    cells (with vertical faces) of the result. Returns g2, info, cliff cells."""
    step_m = float(cfg_r.get("step_m", 0.35))
    g2, info, work = repair(g, cfg_r, bounds=bounds)
    inb = np.ones(g.shape[:2], bool)
    if bounds is not None:
        inb = (g[:, :, 0] >= bounds[0]) & (g[:, :, 0] <= bounds[2]) & (g[:, :, 1] >= bounds[1]) & (g[:, :, 1] <= bounds[3])
    wall = np.zeros(g.shape[:2], bool)
    if objects_m is not None and len(objects_m):
        wall = wall_mask(g2, objects_m) & inb
        info["wall_vertices"] = int(wall.sum())
    floors = FloorIndex(g2, objects_m) if objects_m is not None and len(objects_m) else None
    # ground with a deck or structure over it (a bridge over a canal, an arch, a balcony) is never raised: the bridge
    # spans the canal, the ground does not fill the space under it
    covered = np.zeros(g.shape[:2], bool)
    if floors is not None:
        jj, ii = np.nonzero(inb)
        zz = g2[jj, ii, 2]
        X = g2[jj, ii, 0]; Y = g2[jj, ii, 1]
        cov = floors.has_floor(X, Y, zz + 0.6, zz + 12.0)
        # a deck, not a rail or a ledge: covered 1.2 m to each side as well
        for ox, oy in ((1.2, 0.0), (-1.2, 0.0), (0.0, 1.2), (0.0, -1.2)):
            idx = np.flatnonzero(cov)
            cov[idx] = floors.has_floor(X[idx] + ox, Y[idx] + oy, zz[idx] + 0.6, zz[idx] + 12.0)
        covered[jj, ii] = cov
        covered = _windows(covered, 2).any(0)
        info["covered_vertices"] = int(covered.sum())
    keep_low = covered
    for _ in range(int(cfg_r.get("trench_passes", 2))):
        zb = g2[:, :, 2].copy()
        g2, fi, filled = fill_trenches(g2, wall, step_m, int(cfg_r.get("trench_radius", 2)), work=None)
        undo = filled & keep_low
        g2[:, :, 2] = np.where(undo, zb, g2[:, :, 2])
        filled &= inb & ~keep_low
        if floors is not None and filled.any():
            # a slot an object floor already covers at about that height (a quay deck, a boardwalk) stays: the ground
            # would only fight with the deck
            jj, ii = np.nonzero(filled)
            nz = g2[jj, ii, 2]
            cov = floors.has_floor(g2[jj, ii, 0], g2[jj, ii, 1], nz - 0.4, nz + 0.4)
            g2[jj[cov], ii[cov], 2] = zb[jj[cov], ii[cov]]
            filled[jj[cov], ii[cov]] = False
            fi["covered_by_floors_kept"] = int(cov.sum()); fi["slot_vertices_raised"] = int(filled.sum())
        if floors is not None and filled.any():
            # never above the lowest object floor next to the slot (a stair's bottom tread, the soil of a tree pit, a
            # plinth): the ground meets it 5 cm under its surface instead of burying it
            jj, ii = np.nonzero(filled)
            lf = floors.lowest_floor(g2[jj, ii, 0], g2[jj, ii, 1], zb[jj, ii] + step_m, g2[jj, ii, 2] + 0.4)
            cap = np.isfinite(lf) & (lf - 0.05 < g2[jj, ii, 2])
            g2[jj[cap], ii[cap], 2] = np.maximum(lf[cap] - 0.05, zb[jj[cap], ii[cap]])
            fi["capped_at_object_floors"] = int(cap.sum())
        g2[:, :, 2] = np.where(inb, g2[:, :, 2], zb)
        work |= filled
        info.setdefault("trenches", []).append(fi)
    # the step face under the walls: a low vertex a wall passes over, next to ground more than a step higher, comes
    # up to that ground, so the vertical face lands behind or under the wall instead of leaving a slot in front of it
    z = g2[:, :, 2]
    hi_n = np.full(z.shape, -np.inf)
    for dj, di in ((0, 1), (0, -1), (1, 0), (-1, 0)):
        sh = np.roll(np.roll(z, dj, 0), di, 1)
        nw = np.roll(np.roll(wall, dj, 0), di, 1)
        hi_n = np.maximum(hi_n, np.where(~nw, sh, -np.inf))
    under = wall & inb & ~keep_low & (hi_n > z + step_m) & (hi_n - z < float(cfg_r.get("max_move_m", 4.0)))
    z = np.where(under, hi_n, z); g2[:, :, 2] = z
    work |= under
    info["raised_under_walls"] = int(under.sum())
    if bases:
        z0 = g2[:, :, 2].copy()
        g2, si = support_props(g2, bases, float(cfg_r.get("prop_max_gap_m", 1.2)), float(cfg_r.get("prop_reach_m", 0.8)), floors)
        raised = (g2[:, :, 2] > z0 + 1e-4) & inb
        g2[:, :, 2] = np.where(inb, g2[:, :, 2], z0)
        work |= raised
        info["props"] = si
    if decks:
        z0 = g2[:, :, 2].copy()
        g2, di = support_props(g2, decks, float(cfg_r.get("deck_max_rise_m", 1.5)), 0.4, None)
        raised = (g2[:, :, 2] > z0 + 1e-4) & inb
        g2[:, :, 2] = np.where(inb, g2[:, :, 2], z0)
        work |= raised
        info["bridge_ends"] = di
    # last: the ground never rises over an object's floor (a stair tread, a plinth, a deck, a kerb): where the repair
    # lifted a vertex and such a floor lies in the lifted height, the vertex goes back to 5 cm under the lowest one
    # (never below the source ground), so stairs and plinths always stand on the ground, not in it
    if floors is not None:
        up = (g2[:, :, 2] > g[:, :, 2] + 0.02) & inb
        jj, ii = np.nonzero(up)
        if len(jj):
            lf = floors.lowest_floor(g2[jj, ii, 0], g2[jj, ii, 1], g[jj, ii, 2] + 0.02, g2[jj, ii, 2] + 0.05, reach=0.5)
            cap = np.isfinite(lf)
            g2[jj[cap], ii[cap], 2] = np.maximum(lf[cap] - 0.05, g[jj[cap], ii[cap], 2])
            info["kept_under_object_floors"] = int(cap.sum())
        # ... and never drops away from under an object's floor it carried in the source (the ground rising to a
        # bridge's deck end, the ground at a stair's bottom step): there the source ground stays, so the bridge and
        # the stairs rest on the ground and walking onto them stays continuous
        down = (g2[:, :, 2] < g[:, :, 2] - 0.02) & inb
        jj, ii = np.nonzero(down)
        if len(jj):
            carried = floors.has_floor(g2[jj, ii, 0], g2[jj, ii, 1], g[jj, ii, 2] - 0.35, g[jj, ii, 2] + 0.35)
            g2[jj[carried], ii[carried], 2] = g[jj[carried], ii[carried], 2]
            info["kept_under_decks_and_steps"] = int(carried.sum())
    work = _windows(work, 1).any(0) & inb
    cells = cliff_cells(g2, step_m, work)
    info["cliff_cells"] = int(cells.sum())
    field = edge_field(g, g2, cells, int(cfg_r.get("edge_smooth", 2)))
    return g2, info, cells, field


def cliff_cells(g2, step_m, work):
    z = g2[:, :, 2]
    c = np.stack([z[:-1, :-1], z[:-1, 1:], z[1:, :-1], z[1:, 1:]])
    w = work[:-1, :-1] | work[:-1, 1:] | work[1:, :-1] | work[1:, 1:]
    return ((c.max(0) - c.min(0)) > step_m) & w


# corners in cell order a (j, i), b (j, i+1), d (j+1, i+1), c (j+1, i) - counter-clockwise seen from above (x right, y up)
_CORNERS = ((0, 0), (0, 1), (1, 1), (1, 0))


def edge_field(g_src, g2, cells, smooth=2):
    """Where each step really is. Per vertex: positive on the high side, negative on the low side, zero on the step
    line. From the source heights (their ramp says where the source's edge was), measured against the level halfway
    between the repaired heights around the vertex, then smoothed along the step so a straight wall gives a straight
    face and a curved quay a curved one (instead of the 1 m grid's zigzag)."""
    z2 = g2[:, :, 2]; zs = g_src[:, :, 2]
    w = _windows(z2, 1)
    mid = (w.max(0) + w.min(0)) / 2.0
    span = np.maximum(w.max(0) - w.min(0), 1e-6)
    side = np.sign(z2 - mid); side[side == 0] = 1.0
    f = (zs - mid) / span
    f = np.where(np.sign(f) == side, f, 0.25 * side)                  # the repair moved it across: keep its side
    f = np.clip(np.abs(f), 0.08, 0.5) * side                          # never on the line itself (no slivers)
    near = _windows(np.pad(cells, ((0, 1), (0, 1))), 1).any(0)
    for _ in range(smooth):
        acc = f.copy(); cnt = np.ones_like(f)
        for dj, di in ((0, 1), (0, -1), (1, 0), (-1, 0)):
            sh = np.roll(np.roll(f, dj, 0), di, 1); same = np.sign(sh) == np.sign(f)
            acc += np.where(same, sh, 0.0); cnt += same
        f = np.where(near, acc / cnt, f)
    return f


def cliff_mesh(g2, cells, field=None):
    """floor and wall triangles (metres) for the step cells; with `field` (edge_field) the cut runs where the field
    crosses zero along each cell edge, otherwise through the edge midpoints"""
    floors, walls = [], []
    jj, ii = np.nonzero(cells)
    for j, i in zip(jj.tolist(), ii.tolist()):
        P = [g2[j + dj, i + di] for dj, di in _CORNERS]
        zs = np.array([p[2] for p in P])
        mid = (zs.max() + zs.min()) / 2.0
        hi = zs > mid
        F = [field[j + dj, i + di] for dj, di in _CORNERS] if field is not None else None
        # walk the boundary: corners and, on edges whose ends differ, the edge midpoint (one copy per side)
        ring = []                                       # (point_xy, z_hi_side, z_lo_side, kind)
        for k in range(4):
            a, b = k, (k + 1) % 4
            ring.append(("c", k))
            if hi[a] != hi[b]:
                ring.append(("m", a, b))
        def pt(item, side_hi):
            if item[0] == "c":
                p = P[item[1]]
                return np.array([p[0], p[1], p[2]])
            a, b = item[1], item[2]
            t = 0.5
            if F is not None and np.sign(F[a]) != np.sign(F[b]):
                t = float(np.clip(F[a] / (F[a] - F[b]), 0.12, 0.88))
            xy = P[a][:2] + (P[b][:2] - P[a][:2]) * t
            za = P[a][2]; zb = P[b][2]
            zh = za if hi[a] else zb; zl = zb if hi[a] else za
            return np.array([xy[0], xy[1], zh if side_hi else zl])
        # polygons: consecutive runs of the ring on each side; a midpoint belongs to both sides
        n = len(ring)
        for side in (True, False):
            # start right after a midpoint so runs are contiguous
            starts = [k for k in range(n) if ring[k][0] == "m"]
            if not starts:
                continue
            for s in starts:
                nxt = (s + 1) % n
                if ring[nxt][0] != "c" or hi[ring[nxt][1]] != side:
                    continue
                poly = [pt(ring[s], side)]
                k = nxt
                while ring[k][0] == "c":
                    poly.append(pt(ring[k], side)); k = (k + 1) % n
                poly.append(pt(ring[k], side))
                for t in range(1, len(poly) - 1):
                    floors.append([poly[0], poly[t], poly[t + 1]])
        # walls along each cut: the pair of midpoints that bound one high run
        mids = [k for k in range(n) if ring[k][0] == "m"]
        for s in mids:
            nxt = (s + 1) % n
            if ring[nxt][0] != "c" or not hi[ring[nxt][1]]:
                continue
            k = nxt
            while ring[k][0] == "c":
                k = (k + 1) % n
            e0, e1 = ring[s], ring[k]
            p0h, p1h = pt(e0, True), pt(e1, True); p0l, p1l = pt(e0, False), pt(e1, False)
            # the high run goes counter-clockwise from p0 to p1, so the high side is on the left of p1 -> p0
            # and the low side on the right of p0 -> p1: these windings face the low side
            walls.append([p0h, p1h, p0l]); walls.append([p1h, p1l, p0l])
    F = np.array(floors, np.float64).reshape(-1, 3, 3); W = np.array(walls, np.float64).reshape(-1, 3, 3)
    # floors face up
    if len(F):
        nz = np.cross(F[:, 1] - F[:, 0], F[:, 2] - F[:, 0])[:, 2]
        F[nz < 0] = F[nz < 0][:, ::-1]
        a2 = np.linalg.norm(np.cross(F[:, 1] - F[:, 0], F[:, 2] - F[:, 0]), axis=1)
        F = F[a2 > 1e-9]
    if len(W):
        a2 = np.linalg.norm(np.cross(W[:, 1] - W[:, 0], W[:, 2] - W[:, 0]), axis=1)
        W = W[a2 > 1e-9]
    return F, W
