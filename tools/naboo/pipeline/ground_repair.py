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


def _maxfilter(a, r):
    """max over the (2r+1)^2 window (edges repeat), in two 1-d passes"""
    out = a
    for ax in (0, 1):
        p = np.pad(out, [(r, r) if k == ax else (0, 0) for k in (0, 1)], mode="edge")
        n = out.shape[ax]
        m = np.take(p, range(0, n), axis=ax)
        for k in range(1, 2 * r + 1):
            m = np.maximum(m, np.take(p, range(k, k + n), axis=ax))
        out = m
    return out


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

    def highest_floor(self, x, y, zlo, zhi):
        """highest floor height in [zlo, zhi] over each point's 0.5 m cell and its neighbours, -inf where none"""
        out = np.full(len(x), -np.inf)
        for dx in (-0.25, 0.25):
            for dy in (-0.25, 0.25):
                k = self._key(x + dx, y + dy)
                a = np.searchsorted(self.key, k, "left"); b = np.searchsorted(self.key, k, "right")
                for i in np.flatnonzero(b > a):
                    zz = self.z[a[i]:b[i]]
                    zz = zz[(zz >= zlo[i]) & (zz <= zhi[i])]
                    if len(zz):
                        out[i] = max(out[i], float(zz.max()))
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


def support_props(g2, bases, max_gap=2.0, reach=0.8, floors=None, dry_z=None):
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
        # never above the ground around the object: a mound on a flat walkway is a bump. The level of the ring 1-2.5 m
        # outside its feet (its higher quarter: the walkway side of a quay edge) caps the rise; an object that floats
        # over flat ground all round gets nothing (no pedestal)
        cxy = B[:, :2].mean(0); rad = float(np.hypot(*(B[:, :2] - cxy).T).max())
        r0, r1 = rad + reach + 1.0, rad + reach + 2.5
        k_ = int(np.ceil(r1)) + 1
        j_c = int(np.rint(cxy[1] - y0)); i_c = int(np.rint(cxy[0] - x0))
        sj = slice(max(j_c - k_, 0), min(j_c + k_ + 1, z.shape[0])); si = slice(max(i_c - k_, 0), min(i_c + k_ + 1, z.shape[1]))
        dr = np.hypot(g2[sj, si, 0] - cxy[0], g2[sj, si, 1] - cxy[1])
        ring = z[sj, si][(dr >= r0) & (dr <= r1)]
        if not len(ring):
            continue
        cap = float(np.percentile(ring, 75)) + 0.03
        base = min(base, cap)
        if base <= float(gz.min()) + 0.03:
            continue
        n_obj += 1
        ci = np.rint(B[:, 0] - x0).astype(np.int64); cj = np.rint(B[:, 1] - y0).astype(np.int64)
        # flat under the object out to `reach`, then easing down at `fall` (m per m) into the ground around: a gentle
        # rise the object stands on, no pedestal edge
        fall = 0.2; R2 = R + int(np.ceil((max_gap) / fall))
        for dj in range(-R2, R2 + 1):
            for di in range(-R2, R2 + 1):
                jj = np.clip(cj + dj, 0, z.shape[0] - 1); ii = np.clip(ci + di, 0, z.shape[1] - 1)
                d = np.hypot(g2[jj, ii, 0] - B[:, 0], g2[jj, ii, 1] - B[:, 1])
                want = base - np.maximum(d - reach, 0.0) * fall
                # only ground close under the feet: never a mound built up from a canal bed or a ditch far below
                sel = (z[jj, ii] < want) & (z[jj, ii] > base - max_gap)
                if dry_z is not None:
                    # the easing out past the feet only over dry ground: a canal bed beside a planter at its edge
                    # stays a canal bed (it rose into lumps at the bridge feet, m006, m008)
                    sel &= (d <= reach) | (z[jj, ii] > dry_z)
                n_v += int(sel.sum())
                np.maximum.at(z, (jj[sel], ii[sel]), want[sel])
    out = g2.copy(); out[:, :, 2] = z
    return out, {"objects_supported": n_obj, "vertex_raises": n_v}


def far_tris(dump, g0):
    """triangles (metres) of the backdrop meshes (dump/extras/far.json) that lie over the terrain grid: the river's quay
    walls along the city's edge are backdrop meshes without collision, and the ground must still reach them"""
    import os, json
    fj = os.path.join(dump, "extras", "far.json")
    if not os.path.exists(fj):
        return np.zeros((0, 3, 3))
    x0, y0, x1, y1 = g0[0, 0, 0], g0[0, 0, 1], g0[-1, -1, 0], g0[-1, -1, 1]
    out = []
    for o in json.load(open(fj, encoding="utf-8")).get("objects", []):
        try:
            a = np.load(os.path.join(dump, "extras", o["file"]))
        except Exception:
            continue
        M = np.array(o["matrix"], np.float64)
        P = a["pos"].astype(np.float64) @ M[:3, :3].T + M[:3, 3]
        if "tri_loops" in a.files and "loop_vert" in a.files:
            t = a["loop_vert"][a["tri_loops"]].astype(np.int64)
        elif "tri_verts" in a.files:
            t = a["tri_verts"].astype(np.int64)
        else:
            continue
        T = P[t]
        # only their walls: a backdrop's own boardwalk under the city's walkway is no floor the ground stays under
        n_ = np.cross(T[:, 1] - T[:, 0], T[:, 2] - T[:, 0]); ln_ = np.linalg.norm(n_, axis=1)
        T = T[(ln_ > 1e-9) & (np.abs(n_[:, 2]) < 0.5 * np.maximum(ln_, 1e-12))]
        inb = (T[:, :, 0].max(1) > x0) & (T[:, :, 0].min(1) < x1) & (T[:, :, 1].max(1) > y0) & (T[:, :, 1].min(1) < y1)
        if inb.any():
            out.append(T[inb])
    return np.concatenate(out) if out else np.zeros((0, 3, 3))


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
    T = np.concatenate([T, far_tris(os.path.join(export_dir, "dump"), g0)])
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


class ObjectIndex:
    """every object surface near the ground (any facing: a bridge deck whose triangles face down still counts),
    triangles bucketed in 1 m cells for exact point tests, plus points sampled every ~0.25 m for 'lowest object
    over this spot' queries"""

    def __init__(self, g, tris_m, spacing=0.25, below=1.5, above=6.0):
        T = np.asarray(tris_m, np.float64).reshape(-1, 3, 3)
        x0, y0, x1, y1 = g[0, 0, 0], g[0, 0, 1], g[-1, -1, 0], g[-1, -1, 1]
        inb = (T[:, :, 0].max(1) > x0) & (T[:, :, 0].min(1) < x1) & (T[:, :, 1].max(1) > y0) & (T[:, :, 1].min(1) < y1)
        T = T[inb]
        gz = bilinear(g, np.clip(T[:, :, 0].mean(1), x0, x1 - 1e-3), np.clip(T[:, :, 1].mean(1), y0, y1 - 1e-3))
        T = T[(T[:, :, 2].min(1) < gz + above) & (T[:, :, 2].max(1) > gz - below)]
        self.T = T
        n = np.cross(T[:, 1] - T[:, 0], T[:, 2] - T[:, 0]); ln = np.linalg.norm(n, axis=1)
        self.steep = (ln > 1e-9) & (np.abs(n[:, 2]) < 0.5 * np.maximum(ln, 1e-12))
        # sloped, not flat: a crate's or a tarp's side, a ramp (not paving, a tread or a ledge)
        self.sloped = ~self.steep & (np.abs(n[:, 2]) < 0.97 * np.maximum(ln, 1e-12)) & (ln * 0.5 > 0.08)
        # (big faces only: vines' and leaves' small faces hang over walkways and are no crate side)
        # points
        area = ln * 0.5
        k = np.clip(np.ceil(area / (spacing * spacing)).astype(np.int64), 1, 600)
        rng = np.random.default_rng(9); keys = []; zs = []
        for s in range(0, len(T), 200000):
            Ts = T[s:s + 200000]; ks = k[s:s + 200000]
            idx = np.repeat(np.arange(len(Ts)), ks)
            u = rng.random(len(idx)); v = rng.random(len(idx)); f = u + v > 1; u[f] = 1 - u[f]; v[f] = 1 - v[f]
            P = Ts[idx, 0] + (Ts[idx, 1] - Ts[idx, 0]) * u[:, None] + (Ts[idx, 2] - Ts[idx, 0]) * v[:, None]
            keys.append(FloorIndex._key(P[:, 0], P[:, 1])); zs.append(P[:, 2])
            # the corners too, so a thin plinth's lowest edge is found exactly
            C = Ts.reshape(-1, 3); keys.append(FloorIndex._key(C[:, 0], C[:, 1])); zs.append(C[:, 2])
        key = np.concatenate(keys); z = np.concatenate(zs)
        o = np.lexsort((z, key)); self.key = key[o]; self.z = z[o]
        # triangle buckets (1 m)
        mn = np.floor(T[:, :, :2].min(1)).astype(np.int64); mx = np.floor(T[:, :, :2].max(1)).astype(np.int64)
        span = (mx[:, 0] - mn[:, 0] + 1) * (mx[:, 1] - mn[:, 1] + 1)
        bk = {}
        # floors and slopes: every cell of their box (huge ones up to 4000 cells); steep faces (walls, often one long
        # triangle along a whole quay): the cells along their foot line and its neighbours only
        for t in np.flatnonzero(~self.steep & (span <= 4000)):
            for bx in range(mn[t, 0], mx[t, 0] + 1):
                for by in range(mn[t, 1], mx[t, 1] + 1):
                    bk.setdefault((bx, by), []).append(t)
        for t in np.flatnonzero(self.steep):
            Tt = T[t]
            e = [(0, 1), (1, 2), (2, 0)]
            a_, b_ = max(e, key=lambda q: np.hypot(*(Tt[q[1], :2] - Tt[q[0], :2])))
            A, Bp = Tt[a_, :2], Tt[b_, :2]
            n_ = int(np.ceil(np.hypot(*(Bp - A)) / 0.5)) + 1
            cells_ = set()
            for f in np.linspace(0.0, 1.0, n_):
                q = A + (Bp - A) * f
                cx, cy = int(np.floor(q[0])), int(np.floor(q[1]))
                for ox in (-1, 0, 1):
                    for oy in (-1, 0, 1):
                        cells_.add((cx + ox, cy + oy))
            for c_ in cells_:
                bk.setdefault(c_, []).append(t)
        self.bk = {kk: np.array(v, np.int64) for kk, v in bk.items()}

    def lowest_above(self, x, y, zlo, zhi):
        """lowest object point in (zlo, zhi] over the 0.5 m cell of each point and its 8 neighbours' halves: inf if none"""
        out = np.full(len(x), np.inf)
        for dx in (-0.25, 0.25):
            for dy in (-0.25, 0.25):
                k = FloorIndex._key(x + dx, y + dy)
                a = np.searchsorted(self.key, k, "left"); b = np.searchsorted(self.key, k, "right")
                for i in np.flatnonzero(b > a):
                    zz = self.z[a[i]:b[i]]
                    zz = zz[(zz > zlo[i]) & (zz <= zhi[i])]
                    if len(zz):
                        out[i] = min(out[i], float(zz[0]))
        return out

    def highest_in(self, x, y, zlo, zhi):
        """highest object point in (zlo, zhi] over the same cells as lowest_above: -inf if none"""
        out = np.full(len(x), -np.inf)
        for dx in (-0.25, 0.25):
            for dy in (-0.25, 0.25):
                k = FloorIndex._key(x + dx, y + dy)
                a = np.searchsorted(self.key, k, "left"); b = np.searchsorted(self.key, k, "right")
                for i in np.flatnonzero(b > a):
                    zz = self.z[a[i]:b[i]]
                    zz = zz[(zz > zlo[i]) & (zz <= zhi[i])]
                    if len(zz):
                        out[i] = max(out[i], float(zz[-1]))
        return out

    def surface_top(self, P, zlo, zhi, lowest=False, sloped_only=False):
        """highest non-steep object surface (any facing: paving or a deck whose triangles face down counts) exactly over
        each point P (n, 2) between zlo and zhi: -inf where there is none"""
        out = np.full(len(P), -np.inf)
        kx = np.floor(P[:, 0]).astype(np.int64); ky = np.floor(P[:, 1]).astype(np.int64)
        order = np.lexsort((ky, kx)); ks = np.stack([kx[order], ky[order]], 1)
        cut = np.flatnonzero(np.r_[True, (np.diff(ks, axis=0) != 0).any(1)])
        for s, e in zip(cut, np.r_[cut[1:], len(order)]):
            ti = self.bk.get((int(ks[s, 0]), int(ks[s, 1])))
            if ti is None:
                continue
            ti = ti[self.sloped[ti]] if sloped_only else ti[~self.steep[ti]]
            if not len(ti):
                continue
            pi = order[s:e]; Q = self.T[ti]; p = P[pi]
            a = Q[:, 0]; e1 = Q[:, 1] - a; e2 = Q[:, 2] - a
            det = e1[:, 0] * e2[:, 1] - e1[:, 1] * e2[:, 0]
            dx = p[:, None, 0] - a[None, :, 0]; dy = p[:, None, 1] - a[None, :, 1]
            with np.errstate(divide="ignore", invalid="ignore"):
                u = (dx * e2[None, :, 1] - dy * e2[None, :, 0]) / det[None, :]; v = (dy * e1[None, :, 0] - dx * e1[None, :, 1]) / det[None, :]
                h = a[None, :, 2] + u * e1[None, :, 2] + v * e2[None, :, 2]
            ins = (np.abs(det)[None, :] > 1e-9) & (u >= -1e-4) & (v >= -1e-4) & (u + v <= 1 + 1e-4) & (h >= zlo[pi, None]) & (h <= zhi[pi, None])
            if lowest:
                out[pi] = np.where(ins.any(1), np.where(ins, h, np.inf).min(1), -np.inf)
            else:
                out[pi] = np.where(ins, h, -np.inf).max(1)
        return out

    def blocked(self, P, lev, wall_reach=0.12):
        """P (n, 2), lev (n,): is each point under an object surface at about that level (a paving's, a plinth's or a
        deck's surface between lev - 0.3 and lev + 0.8), or within `wall_reach` of a steep face that stands at that
        level (from at most 0.3 m above it up to at least 0.1 m below it: a wall, a balustrade, a quay face; not a
        bench or a planter on lower ground)?"""
        zlo = lev - 0.3; zhi = lev + 0.8
        out = np.zeros(len(P), bool)
        kx = np.floor(P[:, 0]).astype(np.int64); ky = np.floor(P[:, 1]).astype(np.int64)
        order = np.lexsort((ky, kx)); ks = np.stack([kx[order], ky[order]], 1)
        cut = np.flatnonzero(np.r_[True, (np.diff(ks, axis=0) != 0).any(1)])
        for s, e in zip(cut, np.r_[cut[1:], len(order)]):
            ti = self.bk.get((int(ks[s, 0]), int(ks[s, 1])))
            if ti is None:
                continue
            pi = order[s:e]; Q = self.T[ti]; st = self.steep[ti]
            p = P[pi]
            a = Q[:, 0]; e1 = Q[:, 1] - a; e2 = Q[:, 2] - a
            det = e1[:, 0] * e2[:, 1] - e1[:, 1] * e2[:, 0]
            dx = p[:, None, 0] - a[None, :, 0]; dy = p[:, None, 1] - a[None, :, 1]
            with np.errstate(divide="ignore", invalid="ignore"):
                u = (dx * e2[None, :, 1] - dy * e2[None, :, 0]) / det[None, :]; v = (dy * e1[None, :, 0] - dx * e1[None, :, 1]) / det[None, :]
                h = a[None, :, 2] + u * e1[None, :, 2] + v * e2[None, :, 2]
            ins = (np.abs(det)[None, :] > 1e-9) & (u >= 0) & (v >= 0) & (u + v <= 1) & (h >= zlo[pi, None]) & (h <= zhi[pi, None])
            hit = ins.any(1)
            if st.any():
                # steep faces: distance to the face's footprint segment (its longest horizontal edge)
                Qs = Q[st]
                E = np.stack([Qs[:, 1, :2] - Qs[:, 0, :2], Qs[:, 2, :2] - Qs[:, 1, :2], Qs[:, 0, :2] - Qs[:, 2, :2]], 1)
                L = np.linalg.norm(E, axis=2); m = L.argmax(1)
                A = Qs[np.arange(len(Qs)), m, :2]; D = E[np.arange(len(Qs)), m]; L2 = np.maximum((D * D).sum(1), 1e-9)
                t = np.clip(((p[:, None, :] - A[None]) * D[None]).sum(2) / L2[None], 0, 1)
                d = np.linalg.norm(p[:, None, :] - (A[None] + t[..., None] * D[None]), axis=2)
                zmn = Qs[:, :, 2].min(1); zmx = Qs[:, :, 2].max(1)
                band = (zmn[None, :] <= lev[pi, None] + 0.3) & (zmx[None, :] >= lev[pi, None] - 0.1)
                hit |= ((d < wall_reach) & band).any(1)
            out[pi] = hit
        return out


def quay_fill(g2, oidx, wall, step_m, inb, keep_low, r=3, passes=5, max_move=4.0, relax=0, r_wet=8, wet_z=433.0):
    """Ditches at quay edges, canal walls and bridge ends. The source ground slopes down from a walkway into a canal
    and the city's objects stand over the slope: a balustrade's plinth or a bridge's deck end at walkway height over
    open air, or a canal wall rising from the ditch's bottom. The ground carries the walkway's level out to them: under
    a floating object up to 10 cm below its underside, and to the foot of a wall that stands low in the ditch.
    Only ditches closed by such a barrier (never the open canal beyond it), never under bridges over the water
    (keep_low). Returns g2, the raised mask, info."""
    z = g2[:, :, 2].copy()
    # a canal's or the river's ditch (its bottom under the waterline) reaches further: the source's ramp from the
    # walkway down to the river bed is up to 7 m wide before the quay wall
    wet = _maxfilter((z < wet_z).astype(np.uint8), 4) > 0         # the bed and the ramp down to it
    top = np.where(wet, _maxfilter(z, r_wet), _maxfilter(z, r))
    jj, ii = np.nonzero(inb & ~keep_low & (z < top - step_m))
    low_obj = np.full(z.shape, np.inf)
    low_obj[jj, ii] = oidx.lowest_above(g2[jj, ii, 0], g2[jj, ii, 1], z[jj, ii] + step_m, top[jj, ii] + 0.6)
    # an object at the walkway's own level (a plinth's or a deck end's underside just under it), not a bench seat or a
    # planter's rim standing on a lower plaza
    floating = np.isfinite(low_obj) & (low_obj > top - 0.6)
    wall_low = wall & inb & ~keep_low & (z < top - step_m)
    # a wall that closes a ditch rises to the high side's level (a balustrade, a quay or river wall, a retaining wall,
    # a stair's side wall); a planter or a bench standing on a plaza below a terrace does not, and the plaza stays
    wj, wi = np.nonzero(wall_low)
    if len(wj):
        hz = oidx.highest_in(g2[wj, wi, 0], g2[wj, wi, 1], z[wj, wi], top[wj, wi] + 3.0)
        wall_low[wj, wi] = hz >= top[wj, wi] - 0.3
    barrier = floating | wall_low
    hi = (z >= top - step_m) & ~barrier
    # a ditch: low ground on a line between the high ground and a barrier within r cells (high ground behind it, the
    # barrier ahead), so a canal beyond the barrier or open water next to a walkway never counts
    # the whole low strip from the high ground to the barrier is at most r + 1 cells wide: a ditch, not a lower plaza
    # between a terrace and a building
    # (the high ground behind is at the level the ditch would rise to: never a flat plaza's own far side)
    between = np.zeros(z.shape, bool)
    hz_ = np.where(hi, z, -np.inf); need = top - step_m
    for dj, di in ((0, 1), (0, -1), (1, 0), (-1, 0), (1, 1), (1, -1), (-1, 1), (-1, -1)):
        bk = [np.roll(np.roll(hz_, k * dj, 0), k * di, 1) >= need for k in range(1, r + 1)]
        fw = [np.roll(np.roll(barrier, -k * dj, 0), -k * di, 1) for k in range(1, r + 1)]
        for k1 in range(1, r + 1):
            for k2 in range(1, r + 2 - k1):
                between |= bk[k1 - 1] & fw[k2 - 1]
        if r_wet > r:
            bk = [np.roll(np.roll(hz_, k * dj, 0), k * di, 1) >= need for k in range(1, r_wet + 1)]
            fw = [np.roll(np.roll(barrier, -k * dj, 0), -k * di, 1) for k in range(1, r_wet + 1)]
            bw = np.zeros(z.shape, bool)
            for k1 in range(1, r_wet + 1):
                for k2 in range(1, r_wet + 2 - k1):
                    bw |= bk[k1 - 1] & fw[k2 - 1]
            between |= bw & wet
    cand = (between | barrier) & (z < top - step_m) & inb & ~keep_low
    # a flat plaza well below a terrace is a lower level of the city, not a ditch: a ditch is the source's ramp down
    # to a wall or the water (or ground under a walkway-level object)
    # (decided per filled area below: a vertex-by-vertex rule left half-filled banks with pits)
    zw = _windows(z, 1)
    flat = (zw.max(0) - zw.min(0)) < 0.12
    plaza = flat & ~wet & ~floating & (top - z > 1.0)
    cap = np.where(floating, low_obj - 0.1, np.inf)
    L = np.where(hi, z, -np.inf)
    nb = ((0, 1), (0, -1), (1, 0), (-1, 0))
    for _ in range(max(passes, r_wet if r_wet > r else 0)):
        # a cell hands its level on unless it is a wall's foot or an object's underside stopped it below the level;
        # ground under an object hands it on only under that object (never out past its far side into a canal)
        ok = cand & ~wall_low & (L > -np.inf) & (cap >= L)
        give = np.where(hi | (ok & ~floating), L, -np.inf)
        give_f = np.where(ok & floating, L, -np.inf)
        n = np.full(z.shape, -np.inf); nf = np.full(z.shape, -np.inf)
        for dj, di in nb:
            n = np.maximum(n, np.roll(np.roll(give, dj, 0), di, 1))
            nf = np.maximum(nf, np.roll(np.roll(give_f, dj, 0), di, 1))
        n = np.where(floating, np.maximum(n, nf), n)
        L = np.where(cand, np.minimum(np.maximum(L, n), cap), L)
    mm = np.where(wet, max(max_move, 6.0), max_move)            # a river bed lies up to 5 m under its walkway
    up = cand & np.isfinite(L) & (L > z + 0.05) & (L - z <= mm)
    # one smooth surface: a vertex the fill missed with filled ground on both sides along a line joins it (no slots
    # in the strip); then the strip's heights relax from the walkway's edge (the walkway's own slope runs on out to
    # the wall, no flat slabs with steps between them), never over an object's underside
    for _ in range(2):
        gapv = cand & ~up & (z < top - step_m)
        both = np.zeros(z.shape, bool); lv = np.full(z.shape, -np.inf)
        for dj, di in ((0, 1), (1, 0), (1, 1), (1, -1)):
            a_ = np.roll(np.roll(up, dj, 0), di, 1); b_ = np.roll(np.roll(up, -dj, 0), -di, 1)
            la = np.roll(np.roll(L, dj, 0), di, 1); lb = np.roll(np.roll(L, -dj, 0), -di, 1)
            m_ = gapv & a_ & b_
            both |= m_; lv = np.where(m_, np.maximum(lv, (la + lb) / 2.0), lv)
        add = both & (lv - z <= mm) & (lv <= cap)
        L = np.where(add, lv, L); up |= add
    zf = np.where(up, L, z)
    fixed = hi & ~up
    for _ in range(int(relax)):
        acc = np.zeros(z.shape); cnt = np.zeros(z.shape)
        for dj, di in nb:
            sh_ok = np.roll(np.roll(up | fixed, dj, 0), di, 1)
            acc += np.where(sh_ok, np.roll(np.roll(zf, dj, 0), di, 1), 0.0); cnt += sh_ok
        nz_ = np.where(cnt > 0, acc / np.maximum(cnt, 1), zf)
        zf = np.where(up, np.minimum(np.maximum(nz_, z), cap), zf)
    L = np.where(up, zf, L)
    up &= L > z + 0.05
    # each connected filled area: mostly flat ground well below the walkway (a lower plaza or bank) stays as it is
    from collections import deque
    lab = np.zeros(z.shape, np.int64); n_lab = 0; H_, W_ = z.shape
    for j0, i0 in zip(*np.nonzero(up)):
        if lab[j0, i0]:
            continue
        n_lab += 1; q = deque([(j0, i0)]); lab[j0, i0] = n_lab; comp = [(j0, i0)]
        while q:
            a_, b_ = q.popleft()
            for dj, di in nb:
                c_, d_ = a_ + dj, b_ + di
                if 0 <= c_ < H_ and 0 <= d_ < W_ and up[c_, d_] and not lab[c_, d_]:
                    lab[c_, d_] = n_lab; q.append((c_, d_)); comp.append((c_, d_))
        cj = np.array([c[0] for c in comp]); ci = np.array([c[1] for c in comp])
        if plaza[cj, ci].mean() > 0.5:
            up[cj, ci] = False
    up &= ~plaza                                                      # never a flat plaza's own ground
    z2 = np.where(up, L, z)
    out = g2.copy(); out[:, :, 2] = z2
    return out, up, {"ditch_vertices_raised": int(up.sum()), "under_objects": int((up & floating).sum()),
                     "at_wall_feet": int((up & wall_low).sum()), "mean_raise_m": round(float((z2 - z)[up].mean()), 2) if up.any() else 0.0}


def edge_cuts(g2, cells, raised, oidx, samples=24, low_wall=None):
    """Where exactly the ground's new edge runs in step cells next to quay-filled ground: along each cell edge from a
    raised (high) vertex to a low one, the first point where the raised ground stops being under its object (a plinth's
    or a deck's outer edge) or meets a wall. Returns (tx, ty): the cut's fraction along edges (j,i)->(j,i+1) and
    (j,i)->(j+1,i) from their first vertex, NaN where the default cut stands."""
    H, W = g2.shape[:2]
    tx = np.full((H, W), np.nan); ty = np.full((H, W), np.nan)
    z = g2[:, :, 2]
    cj, ci = np.nonzero(cells)
    edges = set()
    for dj, di, ej, ei in ((0, 0, 0, 1), (0, 1, 1, 1), (1, 0, 1, 1), (0, 0, 1, 0)):
        for a_j, a_i, b_j, b_i in zip(cj + dj, ci + di, cj + ej, ci + ei):
            edges.add((int(a_j), int(a_i), int(b_j), int(b_i)))
    E = np.array(sorted(edges), np.int64).reshape(-1, 4)
    if not len(E):
        return tx, ty
    za = z[E[:, 0], E[:, 1]]; zb = z[E[:, 2], E[:, 3]]
    if raised is not None:
        ra = raised[E[:, 0], E[:, 1]]; rb = raised[E[:, 2], E[:, 3]]
    hiA = za > zb
    use = np.ones(len(E), bool) if raised is None else np.where(hiA, ra, rb)
    if low_wall is not None and raised is not None:
        # a step whose low side is a wall's foot (a terrace over a retaining wall, a quay over the water): the high
        # ground runs out to the wall's line
        use |= np.where(hiA, low_wall[E[:, 2], E[:, 3]], low_wall[E[:, 0], E[:, 1]])
    use &= (np.abs(za - zb) > 0.05)
    E = E[use]; hiA = hiA[use]
    if not len(E):
        return tx, ty
    # walk from the high (raised) end
    Hj = np.where(hiA, E[:, 0], E[:, 2]); Hi = np.where(hiA, E[:, 1], E[:, 3])
    Lj = np.where(hiA, E[:, 2], E[:, 0]); Li = np.where(hiA, E[:, 3], E[:, 1])
    Ph = g2[Hj, Hi]; Pl = g2[Lj, Li]
    ts = (np.arange(samples) + 0.5) / samples
    P = (Ph[:, None, :2] + (Pl[:, None, :2] - Ph[:, None, :2]) * ts[None, :, None]).reshape(-1, 2)
    lev = np.repeat(Ph[:, 2], samples)
    B = oidx.blocked(P, lev).reshape(-1, samples)
    th = np.full(len(E), np.nan)
    for n_ in range(len(E)):
        # the high ground runs out to the last object or wall at its level along the edge (paving that ends, then a
        # coping or a balustrade a little further out: out to that one): cut where the last one ends, which for a
        # wall is just inside it (a wall blocks 0.12 m to each side of its face)
        on = np.flatnonzero(B[n_])
        if len(on):
            th[n_] = min(ts[on[-1]] + 0.5 / samples, 0.98)
    th = np.clip(th, 0.02, 0.98)
    ok = np.isfinite(th)
    # store from the edge's first vertex (the lower index)
    for n_ in np.flatnonzero(ok):
        a_j, a_i, b_j, b_i = E[n_]
        t_a = th[n_] if hiA[n_] else 1.0 - th[n_]
        if a_j == b_j:
            tx[a_j, a_i] = t_a
        else:
            ty[a_j, a_i] = t_a
    return tx, ty


def wall_feet(objects_m, g2, bounds, spacing=0.3):
    """points along the foot of every steep face near the ground: (P (n,2), base z, top z, horizontal normal (n,2))"""
    T = np.asarray(objects_m, np.float64).reshape(-1, 3, 3)
    n = np.cross(T[:, 1] - T[:, 0], T[:, 2] - T[:, 0]); ln = np.linalg.norm(n, axis=1)
    steep = (ln > 1e-9) & (np.abs(n[:, 2]) < 0.3 * np.maximum(ln, 1e-12))
    # a face counts where it overlaps the bounds (long quay faces, 100 m and more, have their centre outside), and
    # each foot point is kept on its own: inside the bounds and near the ground under it
    inb = ((T[:, :, 0].max(1) > bounds[0]) & (T[:, :, 0].min(1) < bounds[2]) &
           (T[:, :, 1].max(1) > bounds[1]) & (T[:, :, 1].min(1) < bounds[3]))
    T = T[steep & inb]; n = n[steep & inb]
    nh = n[:, :2] / np.maximum(np.linalg.norm(n[:, :2], axis=1, keepdims=True), 1e-9)
    o = np.argsort(T[:, :, 2], axis=1)
    A = T[np.arange(len(T)), o[:, 0]]; B = T[np.arange(len(T)), o[:, 1]]
    L = np.linalg.norm(B[:, :2] - A[:, :2], axis=1)
    k = np.clip(np.ceil(L / spacing).astype(np.int64), 1, 1200)
    idx = np.repeat(np.arange(len(T)), k)
    t = (np.concatenate([np.arange(m) for m in k]) + 0.5) / np.repeat(k, k)
    P = A[idx] + (B[idx] - A[idx]) * t[:, None]
    ok = (P[:, 0] > bounds[0]) & (P[:, 0] < bounds[2]) & (P[:, 1] > bounds[1]) & (P[:, 1] < bounds[3])
    gz = np.full(len(P), np.nan); gz[ok] = bilinear(g2, P[ok, 0], P[ok, 1])
    zt = T[idx, :, 2].max(1)
    ok &= (T[idx, :, 2].min(1) < gz + 3.0) & (zt > gz - 1.0)
    P, zt, nh_, Lp = P[ok], zt[ok], nh[idx][ok], L[idx][ok]
    zb = P[:, 2].copy()
    if len(P):
        # one wall built of stacked strips (a plinth band, mouldings, courses each under 0.6 m: the 1.3 m retaining
        # wall at m011): the points of one stack (same 25 cm spot, same facing, the strips touching) all get the
        # stack's foot and top, so the wall counts at its full height
        kx = np.floor(P[:, 0] / 0.25).astype(np.int64); ky = np.floor(P[:, 1] / 0.25).astype(np.int64)
        kd = np.rint(np.arctan2(nh_[:, 1], nh_[:, 0]) / (np.pi / 8)).astype(np.int64) % 16
        o = np.lexsort((zb, kd, ky, kx))
        key = np.stack([kx[o], ky[o], kd[o]], 1)
        newk = np.ones(len(o), bool); newk[1:] = (key[1:] != key[:-1]).any(1)
        gid = np.cumsum(newk) - 1
        zbo, zto = zb[o], zt[o]
        off = gid.astype(np.float64) * 1e4
        cm = np.maximum.accumulate(zto + off)
        brk = newk.copy(); brk[1:] |= (zbo[1:] + off[1:]) > cm[:-1] + 0.1
        run = np.cumsum(brk) - 1
        st_ = np.flatnonzero(brk)
        rzb = np.minimum.reduceat(zbo, st_); rzt = np.maximum.reduceat(zto, st_)
        # walls only: a strip at least a metre long (a lamp post's or a bollard's mouldings stay short objects;
        # counted as walls they raised cones of ground around themselves)
        lw = Lp[o] >= 1.0
        zb[o] = np.where(lw, rzb[run], zbo); zt[o] = np.where(lw, rzt[run], zto)
    return P[:, :2], zb, zt, nh_


def wall_gap_fill(g2, feet, oidx, inb, keep_low, max_move=4.5):
    """The ground in front of every wall, balustrade and quay face reaches it: along each face's foot (wall_feet), on
    the side where a flat walkway lies 1.2-2 m out, the grid vertices between the walkway and the face's line that lie
    lower than the walkway come up to its level (never past the face, never where paving or a deck is the walkway,
    never under a bridge). The step to the other side is then cut at the face (edge_cuts)."""
    P, zb, zt, nh = feet
    z = g2[:, :, 2]
    x0, y0 = g2[0, 0, 0], g2[0, 0, 1]
    H, W = z.shape
    xc0, yc0, xc1, yc1 = x0, y0, g2[-1, -1, 0] - 1e-3, g2[-1, -1, 1] - 1e-3
    bil = lambda Q: bilinear(g2, np.clip(Q[:, 0], xc0, xc1), np.clip(Q[:, 1], yc0, yc1))
    hp = bil(P + 1.2 * nh); hm = bil(P - 1.2 * nh)
    side = np.where(hp >= hm, 1.0, -1.0)
    sn = side[:, None] * nh
    far = np.maximum(hp, hm); far2 = bil(P + 2.0 * sn)
    ok = (np.abs(far - far2) < 0.15) & (zt >= far - 0.1) & (zb <= far + 0.3)
    P, far, sn = P[ok], far[ok], sn[ok]
    want = np.full(z.shape, -np.inf)
    for d in (0.2, 0.55, 0.9, 1.25):
        Q = P + d * sn
        i = np.rint(Q[:, 0] - x0).astype(np.int64); j = np.rint(Q[:, 1] - y0).astype(np.int64)
        inr = (i >= 0) & (i < W) & (j >= 0) & (j < H)
        i, j, f_, Pq, s_ = i[inr], j[inr], far[inr], P[inr], sn[inr]
        # the vertex itself must lie on the walkway's side of the face's line
        vs = ((g2[j, i, 0] - Pq[:, 0]) * s_[:, 0] + (g2[j, i, 1] - Pq[:, 1]) * s_[:, 1]) >= 0.05
        # under a bridge's deck the canal stays open; within 0.9 m of a wall it is a slot (under an arcade's roof too)
        kl = keep_low[j, i] if d > 0.9 else np.zeros(len(j), bool)
        low = (f_ - z[j, i] > 0.03) & (f_ - z[j, i] <= max_move) & vs & inb[j, i] & ~kl
        np.maximum.at(want, (j[low], i[low]), f_[low])
    jj, ii = np.nonzero(np.isfinite(want) & (want > z))
    if oidx is not None and len(jj):
        # paving, a plinth or a deck at the walkway's level over the vertex: the ground comes up to 10 cm under it
        lo = oidx.surface_top(g2[jj, ii, :2], want[jj, ii] - 0.12, want[jj, ii] + 0.3, lowest=True)
        cap = np.isfinite(lo)
        want[jj[cap], ii[cap]] = np.minimum(want[jj[cap], ii[cap]], lo[cap] - 0.1)
        keep = want[jj, ii] > z[jj, ii] + 0.03
        jj, ii = jj[keep], ii[keep]
    up = np.zeros(z.shape, bool); up[jj, ii] = True
    out = g2.copy(); out[jj, ii, 2] = want[jj, ii]
    return out, up, {"faces_checked": int(ok.sum()), "vertices_raised": int(up.sum()),
                     "mean_raise_m": round(float((want[jj, ii] - z[jj, ii]).mean()), 3) if len(jj) else 0.0}


def stair_mask(g, g2, objects_m, bounds, oidx, inb):
    """vertices on and a metre around real staircases: short risers at three or more heights within a metre and
    treads (up-facing) at three or more heights 8-45 cm apart close by"""
    P_, zb_, zt_, _n = wall_feet(objects_m, g2, bounds)
    short = (zt_ - zb_ > 0.05) & (zt_ - zb_ < 0.32)
    P_, zb_ = P_[short], zb_[short]
    si = np.rint(P_[:, 0] - g2[0, 0, 0]).astype(np.int64); sj = np.rint(P_[:, 1] - g2[0, 0, 1]).astype(np.int64)
    okk = (si >= 0) & (si < g2.shape[1]) & (sj >= 0) & (sj < g2.shape[0])
    lev = np.rint(zb_[okk] / 0.1).astype(np.int64); si, sj = si[okk], sj[okk]
    levels = {}
    for dj in (-1, 0, 1):
        for di in (-1, 0, 1):
            for a_, b_, l_ in zip((sj + dj).tolist(), (si + di).tolist(), lev.tolist()):
                levels.setdefault((a_, b_), set()).add(l_)
    stair = np.zeros(g.shape[:2], bool)
    for (a_, b_), ls in levels.items():
        if len(ls) >= 3 and 0 <= a_ < stair.shape[0] and 0 <= b_ < stair.shape[1]:
            stair[a_, b_] = True
    stair &= inb
    jj, ii = np.nonzero(stair)
    if not len(jj):
        return stair
    zs_ = g[jj, ii, 2]
    hs = []
    for ox, oy in ((0.0, 0.0), (0.5, 0.0), (-0.5, 0.0), (0.0, 0.5), (0.0, -0.5), (0.8, 0.0), (-0.8, 0.0), (0.0, 0.8), (0.0, -0.8)):
        Pq = np.stack([g2[jj, ii, 0] + ox, g2[jj, ii, 1] + oy], 1)
        lo = zs_ - 1.5
        for _ in range(4):
            h_ = oidx.surface_top(Pq, lo, zs_ + 2.0, lowest=True)
            hs.append(h_); lo = np.where(np.isfinite(h_), h_ + 0.06, np.inf)
    Hs = np.sort(np.round(np.stack(hs, 1) / 0.04) * 0.04, 1)
    real = np.zeros(len(jj), bool)
    for n_ in range(len(jj)):
        u = np.unique(Hs[n_][np.isfinite(Hs[n_])])
        if len(u) >= 3:
            d = np.diff(u); ok_ = (d >= 0.08) & (d <= 0.45)
            run = 0
            for o in ok_:
                run = run + 1 if o else 0
                if run >= 2:
                    real[n_] = True; break
    st = np.zeros(g.shape[:2], bool); st[jj[real], ii[real]] = True
    return st & inb


def _near_fade(mask, r0, r1):
    """1 within r0 grid steps of mask (square distance), falling linearly to 0 at r1"""
    m = mask.astype(np.float64); w = np.zeros(mask.shape)
    for k in range(r1 + 1):
        if k:
            m = _maxfilter(m, 1)
        w = np.maximum(w, m * np.clip((r1 - k) / max(r1 - r0, 1), 0.0, 1.0))
    return w


def fill_troughs(g2, use, wz, stairs, floors, info, walls=None, covered=None, bases_cap=None, r=22, max_depth=0.8, max_slope=0.08,
                 wall_r0=20, wall_r1=30):
    """the source's long shallow troughs in level walkways and plazas (a quay path sagging 0.3-0.6 m over 30 m): a
    grey-scale closing with a (2r+1) m window lifts each dry trough towards the level around it. The lift is smooth
    everywhere: it fades out around anything deeper than max_depth (sunken plazas, ponds), on slopes, around
    staircases, and away from walls, quays and balustrades (parks keep their own lawns). Ground under a
    drawn floor (a kerb, a plinth, paving) stops 2 cm below it, so no object is buried"""
    z = g2[:, :, 2]
    wet = z <= wz
    base = use & ~wet
    w0 = base.astype(np.float64)
    w0 *= 1.0 - _near_fade(stairs, 2, 6)
    if covered is not None:
        w0 *= 1.0 - _near_fade(covered, 3, 9)                      # under and beside bridges and arcades
    if walls is not None:
        w0 *= _near_fade(walls, wall_r0, wall_r1)
    zn = z.copy(); nv = 0
    for zin in (z,):
        zc = -_maxfilter(-_maxfilter(zin, r), r)
        d = np.clip(zc - zn, 0.0, max_depth + 1.0)
        d = np.where(base, d, 0.0)
        gy, gx = np.gradient(np.where(wet, z, z + d))
        w = w0 * np.clip((max_slope * 1.5 - np.hypot(gx, gy)) / (max_slope * 0.5), 0.0, 1.0)
        w *= np.clip((max_depth * 1.5 - _maxfilter(d, 6)) / (max_depth * 0.5), 0.0, 1.0)
        lift = np.where(d > 0.01, d * w, 0.0)
        new = zn + lift
        sel = lift > 0.005
        if floors is not None and sel.any():
            jj, ii = np.nonzero(sel)
            lo = floors.lowest_floor(g2[jj, ii, 0], g2[jj, ii, 1], zn[jj, ii] + 0.03, new[jj, ii] + 0.05, reach=0.0)
            new[jj, ii] = np.minimum(new[jj, ii], np.maximum(zn[jj, ii], lo - 0.02))
        if bases_cap is not None:
            # never over the foot of a kerb, a bench, a planter or a step: the ground stays at its base and rises
            # from there at 8 %
            new = np.minimum(new, np.maximum(zn, bases_cap))
        zn = new; nv += int(sel.sum())
    g2 = g2.copy(); g2[:, :, 2] = zn
    info["trough_vertices"] = nv; info["trough_max_lift"] = round(float((zn - z).max()), 3)
    return g2


def _label(m):
    """4-connected components of a bool grid: (labels, count)"""
    try:
        from scipy import ndimage
        return ndimage.label(m)
    except ImportError:
        pass
    lab = np.zeros(m.shape, np.int64); n = 0
    H, W = m.shape
    for j0, i0 in zip(*np.nonzero(m)):
        if lab[j0, i0]:
            continue
        n += 1; stack = [(j0, i0)]; lab[j0, i0] = n
        while stack:
            j, i = stack.pop()
            for a, b in ((j + 1, i), (j - 1, i), (j, i + 1), (j, i - 1)):
                if 0 <= a < H and 0 <= b < W and m[a, b] and not lab[a, b]:
                    lab[a, b] = n; stack.append((a, b))
    return lab, n


def _repair_fill(g, g2, info, cfg_r, bounds, objects_m, bases, decks, inb, oidx, keep_low, step_m):
    """method "fill" (ground_fill.py): the source grid with gentle rises under standing objects and bridge ends,
    and the exact fill surface along every barrier"""
    import ground_fill as gf
    # the source's narrow spurs, ridges, dents and slots on dry ground (prisms beside stairs and walls, pyramids, 1-2 m
    # wide dips): a grey-scale opening (erode, dilate) takes off every rise narrower than 3 m, a closing (dilate,
    # erode) fills every dip narrower than 3 m. Slopes, terraces and anything wider stay exactly as they are
    wz = float(cfg_r.get("water_level_m", 433.0)) + 1.0
    z = g2[:, :, 2]

    def _mm(a, f):
        out = a.copy()
        for dj in (-1, 0, 1):
            for di in (-1, 0, 1):
                if dj or di:
                    out = f(out, np.roll(np.roll(a, dj, 0), di, 1))
        return out
    zo = _mm(_mm(z, np.minimum), np.maximum)                   # opening
    zc = _mm(_mm(zo, np.maximum), np.minimum)                  # then closing
    edge = np.zeros(z.shape, bool); edge[:2, :] = True; edge[-2:, :] = True; edge[:, :2] = True; edge[:, -2:] = True
    use = inb & ~edge & (np.minimum(z, zc) > wz) & (np.abs(zc - z) > 0.05)
    # Limit the pass to wall gaps and explicit fill boxes when requested.
    only_gaps = bool(cfg_r.get("only_wall_gaps", False))
    if only_gaps:
        use &= False
    n_sp = int(use.sum())
    g2 = g2.copy(); g2[:, :, 2] = np.where(use, zc, z)
    info["spikes_flattened"] = n_sp
    floors = FloorIndex(g2, objects_m) if objects_m is not None and len(objects_m) else None
    stairs = stair_mask(g, g2, objects_m, bounds, oidx, inb) if oidx is not None else np.zeros(z.shape, bool)
    walls = None
    if objects_m is not None and len(objects_m):
        P_, zb_, zt_, _n = wall_feet(objects_m, g2, bounds)
        tl = (zt_ - zb_) >= 0.6
        walls = np.zeros(z.shape, bool)
        wi = np.clip(np.rint(P_[tl, 0] - g2[0, 0, 0]).astype(np.int64), 0, z.shape[1] - 1)
        wj = np.clip(np.rint(P_[tl, 1] - g2[0, 0, 1]).astype(np.int64), 0, z.shape[0] - 1)
        walls[wj, wi] = True
        # the feet of the short things standing on the ground (kerbs, benches, planters, steps)
        sh = ~tl & (zb_ > wz) & (zt_ - zb_ > 0.03)
        cap = np.full(z.shape, np.inf)
        ci = np.clip(np.rint(P_[sh, 0] - g2[0, 0, 0]).astype(np.int64), 0, z.shape[1] - 1)
        cj = np.clip(np.rint(P_[sh, 1] - g2[0, 0, 1]).astype(np.int64), 0, z.shape[0] - 1)
        np.minimum.at(cap, (cj, ci), zb_[sh] - 0.02)
        big_ = 1e6
        capf = np.where(np.isfinite(cap), cap, big_)
        for _ in range(25):
            capf = np.minimum(capf, -_maxfilter(-capf, 1) + 0.08)
        bases_cap = np.where(capf < big_ / 2, capf, np.inf)
    else:
        bases_cap = None
    dips = inb
    if only_gaps:
        # dips only within designated areas (regions with "dips": true, the m060 length)
        dips = np.zeros(z.shape, bool)
        X_, Y_ = g2[:, :, 0], g2[:, :, 1]
        rl = float(cfg_r.get("repair_region_view_m", 14.0)); rc = float(cfg_r.get("repair_region_camera_m", 6.0))
        for r_ in cfg_r.get("repair_regions", []) or []:
            if r_.get("dips"):
                dips |= (np.hypot(X_ - r_["x"], Y_ - r_["y"]) <= max(rc, 14.0)) | (np.hypot(X_ - r_["lx"], Y_ - r_["ly"]) <= max(rl, 14.0))
        dips &= inb
    if dips.any():
      g2 = fill_troughs(g2, dips & ~edge, wz, stairs, floors, info, walls=walls, covered=keep_low, bases_cap=bases_cap,
                      r=int(cfg_r.get("trough_radius_m", 22)), max_depth=float(cfg_r.get("trough_max_depth_m", 0.8)),
                      max_slope=float(cfg_r.get("trough_max_slope", 0.08)))
    if bases and not only_gaps:
        z0 = g2[:, :, 2].copy()
        g2, si = support_props(g2, bases, float(cfg_r.get("prop_max_gap_m", 1.2)), float(cfg_r.get("prop_reach_m", 0.8)), floors, dry_z=wz)
        g2[:, :, 2] = np.where(inb, g2[:, :, 2], z0)
        info["props"] = si
    if decks and not only_gaps:
        # bridge ends on dry ground only: a pier's ledges and cutwaters just over a canal bed are no deck end to walk
        # onto (the bed rose into lumps at the bridge feet, m006, m008)
        decks = [B for B in decks if len(B) and float(bilinear(g2, B[:, 0], B[:, 1]).min()) > wz]
        z0 = g2[:, :, 2].copy()
        g2, di = support_props(g2, decks, float(cfg_r.get("deck_max_rise_m", 1.5)), 0.4, None)
        g2[:, :, 2] = np.where(inb, g2[:, :, 2], z0)
        info["bridge_ends"] = di
    cells = np.zeros((g.shape[0] - 1, g.shape[1] - 1), bool)
    fill = None
    if oidx is not None:
        info["stair_vertices"] = int(stairs.sum())
        feet = wall_feet(objects_m, g2, bounds)
        cells, fill, fi = gf.fill_surface(g2, feet, oidx, inb, keep_low | stairs, step_m,
                                          reach_dry=float(cfg_r.get("fill_reach_m", 3.0)),
                                          reach_wet=float(cfg_r.get("fill_reach_water_m", 12.0)),
                                          reach_float=float(cfg_r.get("fill_reach_balustrade_m", 6.0)),
                                          wet_z=float(cfg_r.get("water_level_m", 433.0)),
                                          boxes=cfg_r.get("fill_boxes"), covered=keep_low,
                                          hollows=bool(cfg_r.get("fill_hollows", False)))
        info["fill"] = fi
    info["fill_mesh"] = fill
    return g2, info, cells, None


def repair_all(g, cfg_r, bounds, objects_m=None, bases=None, decks=None):
    """the whole repair in order: steps to flat levels, slots filled, ground under standing objects, then the step
    cells (with vertical faces) of the result. Returns g2, info, cliff cells."""
    step_m = float(cfg_r.get("step_m", 0.35))
    FILL = cfg_r.get("method", "grid") == "fill"
    if FILL:
        g2, info, work = g.copy(), {"method": "fill"}, np.zeros(g.shape[:2], bool)
    else:
        g2, info, work = repair(g, cfg_r, bounds=bounds)
    inb = np.ones(g.shape[:2], bool)
    if bounds is not None:
        inb = (g[:, :, 0] >= bounds[0]) & (g[:, :, 0] <= bounds[2]) & (g[:, :, 1] >= bounds[1]) & (g[:, :, 1] <= bounds[3])
    # Preserve the source terrain outside marked camera and look-at regions.
    regs = cfg_r.get("repair_regions")
    if regs:
        X_, Y_ = g[:, :, 0], g[:, :, 1]
        rm = np.zeros(g.shape[:2], bool)
        rc = float(cfg_r.get("repair_region_camera_m", 6.0)); rl = float(cfg_r.get("repair_region_view_m", 14.0))
        for r_ in regs:
            rm |= np.hypot(X_ - r_["x"], Y_ - r_["y"]) <= rc
            rm |= np.hypot(X_ - r_["lx"], Y_ - r_["ly"]) <= rl
        for bx in cfg_r.get("fill_boxes", []) or []:
            A_ = np.array(bx["a"], float); B_ = np.array(bx["b"], float); n_ = np.array(bx["inward"], float)
            lo = np.minimum(A_, B_ + n_ * bx["depth"]) - 2.0; hi = np.maximum(A_, B_ + n_ * bx["depth"]) + 2.0
            lo = np.minimum(lo, A_ + n_ * bx["depth"] - 2.0); hi = np.maximum(hi, B_ + 2.0)
            rm |= (X_ >= lo[0]) & (X_ <= hi[0]) & (Y_ >= lo[1]) & (Y_ <= hi[1])
        inb &= rm
    wall = np.zeros(g.shape[:2], bool)
    if objects_m is not None and len(objects_m):
        wall = wall_mask(g2, objects_m) & inb
        info["wall_vertices"] = int(wall.sum())
    floors = FloorIndex(g2, objects_m) if objects_m is not None and len(objects_m) else None
    # ground with a deck or structure over it (a bridge over a canal, an arch, a balcony) is never raised: the bridge
    # spans the canal, the ground does not fill the space under it
    covered = np.zeros(g.shape[:2], bool)
    oidx = ObjectIndex(g2, objects_m) if objects_m is not None and len(objects_m) else None
    if oidx is not None:
        jj, ii = np.nonzero(inb)
        zz = g2[jj, ii, 2]
        X = g2[jj, ii, 0]; Y = g2[jj, ii, 1]
        lc = oidx.lowest_above(X, Y, zz + 1.5, zz + 8.0)
        cov = np.isfinite(lc)
        # a deck spanning low ground (a bridge over a canal), not a rail, a plinth or a kerb on a walkway: head room
        # (1.5 m or more) under one structure at the point and around it (below), each measured from its own ground
        x0_, y0_, x1_, y1_ = g2[0, 0, 0], g2[0, 0, 1], g2[-1, -1, 0] - 1e-3, g2[-1, -1, 1] - 1e-3
        def _cov(ox, oy, sel):
            qx = np.clip(X[sel] + ox, x0_, x1_); qy = np.clip(Y[sel] + oy, y0_, y1_)
            zo = bilinear(g2, qx, qy)
            lo_ = oidx.lowest_above(qx, qy, zo + 1.5, zo + 8.0)
            # one continuous structure (a deck): its underside about as high there as over the point itself
            return np.isfinite(lo_) & (np.abs(lo_ - lc[sel]) < 1.0)
        # a deck spans one way (a footbridge 3 m wide, 10 m long): 2.5 m both ways along one axis and 1 m both
        # ways across it. A plinth or a planter on a balustrade is narrower than 2 m and never counts
        base = np.flatnonzero(cov); span = np.zeros(len(cov), bool)
        for along, across in ((((2.5, 0.0), (-2.5, 0.0)), ((0.0, 1.0), (0.0, -1.0))),
                              (((0.0, 2.5), (0.0, -2.5)), ((1.0, 0.0), (-1.0, 0.0)))):
            ok = base.copy()
            for ox, oy in along + across:
                if not len(ok):
                    break
                ok = ok[_cov(ox, oy, ok)]
            span[ok] = True
        cov = span
        covered[jj, ii] = cov
        covered = _windows(covered, 1).any(0)
        info["covered_vertices"] = int(covered.sum())
    keep_low = covered
    if FILL:
        return _repair_fill(g, g2, info, cfg_r, bounds, objects_m, bases, decks, inb, oidx, keep_low, step_m)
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
    # ditches at quay edges and bridge ends: the walkway's level out to the walls and under the objects over them
    qraised = np.zeros(g.shape[:2], bool)
    swept = np.zeros(g.shape[:2], bool)
    if oidx is not None and bool(cfg_r.get("quay_fill", True)):
        g2, qraised, qi = quay_fill(g2, oidx, wall, step_m, inb, keep_low, int(cfg_r.get("quay_radius", 3)),
                                    int(cfg_r.get("quay_passes", 5)), float(cfg_r.get("max_move_m", 4.0)), 0,
                                    int(cfg_r.get("quay_radius_water", 8)), float(cfg_r.get("water_level_m", 433.0)))
        work |= qraised
        info["quay_fill"] = qi
    if oidx is not None and bool(cfg_r.get("wall_gap_fill", True)):
        # every wall's foot: the walkway in front of it reaches it (small drops and slots the ditch fill leaves)
        feet = wall_feet(objects_m, g2, bounds)
        info["wall_gaps"] = []
        for _ in range(2):
            g2, wr, wi = wall_gap_fill(g2, feet, oidx, inb, keep_low)
            qraised |= wr; work |= wr
            info["wall_gaps"].append(wi)
    if oidx is not None and bool(cfg_r.get("sweep_fill", True)):
        # every barrier's band out to the walkway in one piece (closes the channels the ditch fill leaves)
        g2, sr, swi = sweep_fill(g2, wall_feet(objects_m, g2, bounds), oidx, inb, keep_low, step_m,
                                 float(cfg_r.get("sweep_reach_m", 8.0)), float(cfg_r.get("max_move_m", 4.0)) + 0.5,
                                 float(cfg_r.get("water_level_m", 433.0)))
        qraised |= sr; work |= sr
        swept = sr
        info["sweep_fill"] = swi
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
            if oidx is not None:
                # an object surface right over the vertex (at it and 0.15 m around: a stair tread is 0.3 m deep), not
                # the paving of a lower plaza that ends at a wall half a metre away
                lf = np.full(len(jj), np.inf)
                zlo_ = g[jj, ii, 2] + 0.02; zhi_ = g2[jj, ii, 2] + 0.05
                for ox, oy in ((0.0, 0.0), (0.15, 0.0), (-0.15, 0.0), (0.0, 0.15), (0.0, -0.15)):
                    Pq = np.stack([g2[jj, ii, 0] + ox, g2[jj, ii, 1] + oy], 1)
                    lo_ = oidx.surface_top(Pq, zlo_, zhi_, lowest=True)
                    lf = np.minimum(lf, np.where(np.isfinite(lo_), lo_, np.inf))
            else:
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
    if oidx is not None:
        # no raised ground through a stair's treads, a plinth's or a kerb's top beside it: an object surface within
        # 0.4 m that lies between the source ground and the raised height takes the vertex down to 5 cm under it
        up = (g2[:, :, 2] > g[:, :, 2] + 0.02) & inb
        jj, ii = np.nonzero(up)
        if len(jj):
            lf = np.full(len(jj), np.inf)
            zlo_ = g[jj, ii, 2] + 0.05; zhi_ = g2[jj, ii, 2] - 0.1
            for ox, oy in ((0.0, 0.0), (0.4, 0.0), (-0.4, 0.0), (0.0, 0.4), (0.0, -0.4),
                           (0.28, 0.28), (-0.28, 0.28), (0.28, -0.28), (-0.28, -0.28)):
                Pq = np.stack([g2[jj, ii, 0] + ox, g2[jj, ii, 1] + oy], 1)
                lo_ = oidx.surface_top(Pq, zlo_, zhi_, lowest=True)
                lf = np.minimum(lf, np.where(np.isfinite(lo_), lo_, np.inf))
            cap = np.isfinite(lf) & ~wall[jj, ii]
            g2[jj[cap], ii[cap], 2] = np.maximum(lf[cap] - 0.05, g[jj[cap], ii[cap], 2])
            info["kept_under_nearby_surfaces"] = int(cap.sum())
        # no lone spikes: a raised vertex standing a step over all four neighbours (and no wall's) goes back down to
        # the highest of them
        for _ in range(2):
            z = g2[:, :, 2]
            nmax = np.full(z.shape, -np.inf)
            for dj, di in ((0, 1), (0, -1), (1, 0), (-1, 0)):
                nmax = np.maximum(nmax, np.roll(np.roll(z, dj, 0), di, 1))
            spike = (z > g[:, :, 2] + 0.02) & (z > nmax + step_m) & ~wall & inb
            g2[:, :, 2] = np.where(spike, np.maximum(nmax, g[:, :, 2]), z)
        info["spikes_removed"] = int(spike.sum())
        g2, info["islands_removed"] = remove_islands(g, g2, wall, inb, step_m)
        # no new step without a wall at it: where a raised vertex makes a step to a lower neighbour in open ground (no
        # wall vertex in the cell, the source had a slope there, not under water), it goes back to the source ground
        nrev = 0
        for _ in range(3):
            z = g2[:, :, 2]; zs = g[:, :, 2]
            c = np.stack([z[:-1, :-1], z[:-1, 1:], z[1:, :-1], z[1:, 1:]])
            cs = np.stack([zs[:-1, :-1], zs[:-1, 1:], zs[1:, :-1], zs[1:, 1:]])
            wc = wall[:-1, :-1] | wall[:-1, 1:] | wall[1:, :-1] | wall[1:, 1:]
            newstep = ((c.max(0) - c.min(0)) > step_m) & ((cs.max(0) - cs.min(0)) <= step_m) & ~wc & (cs.min(0) > 433.0)
            rv = np.zeros(z.shape, bool)
            for k_, (dj, di) in enumerate(((0, 0), (0, 1), (1, 0), (1, 1))):
                hi_ = newstep & (c[k_] > c.min(0) + step_m) & (c[k_] > cs[k_] + 0.05)
                rv[dj:dj + hi_.shape[0], di:di + hi_.shape[1]] |= hi_
            rv &= inb & ~wall & ~swept                                 # (a barrier's band ends where it ends)
            if not rv.any():
                break
            g2[:, :, 2] = np.where(rv, zs, z); nrev += int(rv.sum())
        info["wall_less_steps_undone"] = nrev
        g2, info["pits_closed"] = close_pits(g, g2, oidx, inb, step_m, wall=wall)
        # stairs: where short risers stand at three or more heights within a metre, the repair keeps out (the source
        # ground) and the ground stays 5 cm under the lowest tread over it, so the treads show and nothing pokes
        # through or opens beside them
        P_, zb_, zt_, _n = wall_feet(objects_m, g2, bounds)
        short = (zt_ - zb_ > 0.05) & (zt_ - zb_ < 0.32)
        P_, zb_ = P_[short], zb_[short]
        si = np.rint(P_[:, 0] - g2[0, 0, 0]).astype(np.int64); sj = np.rint(P_[:, 1] - g2[0, 0, 1]).astype(np.int64)
        okk = (si >= 0) & (si < g2.shape[1]) & (sj >= 0) & (sj < g2.shape[0])
        lev = np.rint(zb_[okk] / 0.1).astype(np.int64); si, sj = si[okk], sj[okk]
        levels = {}
        for dj in (-1, 0, 1):
            for di in (-1, 0, 1):
                for a_, b_, l_ in zip((sj + dj).tolist(), (si + di).tolist(), lev.tolist()):
                    levels.setdefault((a_, b_), set()).add(l_)
        stair = np.zeros(g.shape[:2], bool)
        for (a_, b_), ls in levels.items():
            if len(ls) >= 3 and 0 <= a_ < stair.shape[0] and 0 <= b_ < stair.shape[1]:
                stair[a_, b_] = True
        stair &= inb
        jj, ii = np.nonzero(stair)
        if len(jj):
            # real stairs only: treads (up-facing) at three or more heights 8-45 cm apart close by, not a wall's
            # mouldings or a kerb
            zs_ = g[jj, ii, 2]
            hs = []
            for ox, oy in ((0.0, 0.0), (0.5, 0.0), (-0.5, 0.0), (0.0, 0.5), (0.0, -0.5),
                           (0.8, 0.0), (-0.8, 0.0), (0.0, 0.8), (0.0, -0.8)):
                Pq = np.stack([g2[jj, ii, 0] + ox, g2[jj, ii, 1] + oy], 1)
                lo = zs_ - 1.5
                for _ in range(4):
                    h_ = oidx.surface_top(Pq, lo, zs_ + 2.0, lowest=True)
                    hs.append(h_); lo = np.where(np.isfinite(h_), h_ + 0.06, np.inf)
            Hs = np.sort(np.round(np.stack(hs, 1) / 0.04) * 0.04, 1)
            real = np.zeros(len(jj), bool)
            for n_ in range(len(jj)):
                u = np.unique(Hs[n_][np.isfinite(Hs[n_])])
                if len(u) >= 3:
                    d = np.diff(u); ok_ = (d >= 0.08) & (d <= 0.45)
                    run = 0
                    for o in ok_:
                        run = run + 1 if o else 0
                        if run >= 2:
                            real[n_] = True; break
            jj, ii = jj[real], ii[real]
            # and the ground a metre around a staircase (its foot, its sides): no fill closes it off
            st = np.zeros(g.shape[:2], bool); st[jj, ii] = True
            st = _maxfilter(st.astype(np.uint8), 1) > 0
            st &= inb & (g2[:, :, 2] > g[:, :, 2] + 0.02)
            st[jj, ii] = True
            jj, ii = np.nonzero(st)
        if len(jj):
            zs_ = g[jj, ii, 2]
            lf = np.full(len(jj), np.inf)
            for ox, oy in ((0.0, 0.0), (0.4, 0.0), (-0.4, 0.0), (0.0, 0.4), (0.0, -0.4)):
                Pq = np.stack([g2[jj, ii, 0] + ox, g2[jj, ii, 1] + oy], 1)
                lo_ = oidx.surface_top(Pq, zs_ - 2.0, zs_ + 0.3, lowest=True)
                lf = np.minimum(lf, np.where(np.isfinite(lo_), lo_, np.inf))
            g2[jj, ii, 2] = np.where(np.isfinite(lf), np.minimum(zs_, lf - 0.05), zs_)
        info["stair_vertices"] = int(len(jj))
    work = _windows(work, 1).any(0) & inb
    cells = cliff_cells(g2, step_m, work)
    info["cliff_cells"] = int(cells.sum())
    if oidx is not None and bool(cfg_r.get("wall_gap_fill", True)):
        wc, wlines = wall_step_cells(g2, wall_feet(objects_m, g2, bounds), inb, float(cfg_r.get("wall_step_min_m", 0.05)))
        new = wc & ~cells
        info["wall_step_cells"] = int(new.sum())
        if wlines is not None:
            keep = new[wlines[0], wlines[1]]
            wlines = tuple(a[keep] for a in wlines)
        cells = cells | wc
    else:
        wlines = None
    field = edge_field(g, g2, cells, int(cfg_r.get("edge_smooth", 2)))
    if oidx is not None:
        # field[..., 1:]: exact cuts along cell edges next to quay-filled ground (the plinth's, the deck's, the wall's line)
        # every step: the high ground runs out to where the object at its level ends (its paving's, plinth's or deck's
        # edge) or to the wall that rises from it, so no recess is left under an overhanging edge
        tx, ty = edge_cuts(g2, cells, None, oidx)
        if wlines is not None:
            info["face_cuts"] = face_cuts(g2, wlines, tx, ty)
        info["exact_cuts"] = int(np.isfinite(tx).sum() + np.isfinite(ty).sum())
        field = np.stack([field, tx, ty], -1)
    return g2, info, cells, field


def cliff_cells(g2, step_m, work):
    z = g2[:, :, 2]
    c = np.stack([z[:-1, :-1], z[:-1, 1:], z[1:, :-1], z[1:, 1:]])
    w = work[:-1, :-1] | work[:-1, 1:] | work[1:, :-1] | work[1:, 1:]
    return ((c.max(0) - c.min(0)) > step_m) & w


# corners in cell order a (j, i), b (j, i+1), d (j+1, i+1), c (j+1, i) - counter-clockwise seen from above (x right, y up)
_CORNERS = ((0, 0), (0, 1), (1, 1), (1, 0))


def sweep_fill(g2, feet, oidx, inb, keep_low, step_m=0.35, reach=8.0, max_move=4.5, wet_z=433.0, chunk=150000):
    """The walkway runs out to every barrier as one band: from each point along a wall's, a balustrade's or a quay's
    foot (wall_feet, every 0.3 m) the ground is followed out at right angles for up to `reach` m to the walkway (the
    first ground at the highest level found that the barrier still stands over); every vertex on the way, and half a
    metre to each side, takes the walkway's level. Only ditches: the barrier stands above the low ground (a
    balustrade's or a plinth's foot over a slope), or the low ground slopes (the source's ramp down to a wall), or it
    reaches down to the water; a flat plaza at a building's foot below a terrace stays. Never under bridges
    (keep_low), at most max_move up (6 m down to a river bed), under an object's surface at that level by 10 cm."""
    P, zb, zt, nh = feet
    z = g2[:, :, 2]
    x0, y0 = g2[0, 0, 0], g2[0, 0, 1]
    H, W = z.shape
    xc0, yc0, xc1, yc1 = x0, y0, g2[-1, -1, 0] - 1e-3, g2[-1, -1, 1] - 1e-3
    ds = np.arange(0.2, reach + 0.01, 0.25)
    want = np.full(z.shape, -np.inf)
    n_pts = 0
    for c0 in range(0, len(P), chunk):
        Pc, zbc, ztc, nc = P[c0:c0 + chunk], zb[c0:c0 + chunk], zt[c0:c0 + chunk], nh[c0:c0 + chunk]
        best = None
        for sgn in (1.0, -1.0):
            Q = Pc[:, None, :] + sgn * ds[None, :, None] * nc[:, None, :]
            h = bilinear(g2, np.clip(Q[..., 0], xc0, xc1).ravel(), np.clip(Q[..., 1], yc0, yc1).ravel()).reshape(len(Pc), len(ds))
            hc = np.where(h <= ztc[:, None] + 0.1, h, -np.inf)           # ground above the barrier's top: not its walkway
            L = hc.max(1)
            reachd = hc >= (L[:, None] - 0.1)
            k = reachd.argmax(1)                                          # first sample at the walkway
            ok = np.isfinite(L) & (k > 0)
            # the walkway goes on (flat for a metre past where it starts)
            k4 = np.minimum(k + 4, len(ds) - 1)
            ok &= h[np.arange(len(Pc)), k4] >= L - 0.15
            idx = np.arange(len(ds))[None, :] < k[:, None]
            lowv = np.where(idx, h, np.nan)
            hmin = np.nanmin(np.where(idx, h, np.inf), 1); hmax = np.nanmax(np.where(idx, h, -np.inf), 1)
            ok &= (L - hmin) > step_m
            floating = (zbc > h[:, 0] + step_m) & (zbc > L - 0.6)            # a balustrade's or plinth's foot at the walkway
            # a ramp that starts at the barrier: the low ground right at its foot is flat for at most 1.5 m
            flatlow = (np.where(idx, h, np.inf) < hmin[:, None] + 0.1).sum(1) * 0.25
            sloped = ((hmax - hmin) > 0.25) & (flatlow <= 1.5)
            wet = hmin < wet_z + 1.0
            ok &= floating | sloped | wet
            ok &= (L - hmin) <= np.where(wet, max(max_move, 6.0), max_move)
            cand = (ok, k, L, sgn)
            if best is None:
                best = cand
            else:
                o1, k1, L1, s1 = best
                take = ok & (~o1 | (k < k1))
                best = (o1 | ok, np.where(take, k, k1), np.where(take, L, L1), np.where(take, sgn, s1))
        ok, k, L, sg = best
        sg = np.broadcast_to(np.asarray(sg, np.float64), ok.shape)
        sel = np.flatnonzero(ok)
        n_pts += len(sel)
        if not len(sel):
            continue
        tn = np.stack([-nc[sel, 1], nc[sel, 0]], 1)
        for kk in range(len(ds)):
            m_ = kk < k[sel]
            if not m_.any():
                continue
            s_ = sel[m_]
            for off in (-0.5, -0.25, 0.0, 0.25, 0.5):
                Qx = Pc[s_, 0] + sg[s_] * ds[kk] * nc[s_, 0] + off * tn[m_, 0]
                Qy = Pc[s_, 1] + sg[s_] * ds[kk] * nc[s_, 1] + off * tn[m_, 1]
                ii = np.rint(Qx - x0).astype(np.int64); jj = np.rint(Qy - y0).astype(np.int64)
                inr = (ii >= 0) & (ii < W) & (jj >= 0) & (jj < H)
                # the vertex itself lies on the walkway's side of the barrier
                vs = ((g2[jj.clip(0, H - 1), ii.clip(0, W - 1), 0] - Pc[s_, 0]) * sg[s_] * nc[s_, 0]
                      + (g2[jj.clip(0, H - 1), ii.clip(0, W - 1), 1] - Pc[s_, 1]) * sg[s_] * nc[s_, 1]) >= 0.05
                inr &= vs
                np.maximum.at(want, (jj[inr], ii[inr]), L[s_][inr])
    upm = np.isfinite(want) & (want > z + 0.05) & inb & ~keep_low
    jj, ii = np.nonzero(upm)
    if oidx is not None and len(jj):
        lo = oidx.surface_top(g2[jj, ii, :2], want[jj, ii] - 0.12, want[jj, ii] + 0.3, lowest=True)
        cap = np.isfinite(lo)
        want[jj[cap], ii[cap]] = np.minimum(want[jj[cap], ii[cap]], lo[cap] - 0.1)
        keep = want[jj, ii] > z[jj, ii] + 0.05
        jj, ii = jj[keep], ii[keep]
    out = g2.copy(); out[jj, ii, 2] = want[jj, ii]
    up = np.zeros(z.shape, bool); up[jj, ii] = True
    return out, up, {"barrier_points": int(n_pts), "vertices_raised": int(len(jj))}


def remove_islands(g, g2, wall, inb, step_m, max_low=0.5):
    """Raised areas standing in open ground: a connected area the repair raised by more than a step whose edge is
    mostly a drop to ground that is neither a wall's foot nor at its level (a block on a plaza, a wedge off a
    terrace) goes back to the source ground. A fill that joins a walkway to a wall has its edge on the walkway and
    the wall."""
    from collections import deque
    z = g2[:, :, 2]; zs = g[:, :, 2]; H, W = z.shape
    up = (z > zs + step_m) & inb
    lab = np.zeros(z.shape, bool); out = g2.copy(); n = 0
    for j0, i0 in zip(*np.nonzero(up)):
        if lab[j0, i0]:
            continue
        q = deque([(j0, i0)]); lab[j0, i0] = True; comp = [(j0, i0)]; rim = set()
        while q:
            a_, b_ = q.popleft()
            for dj, di in ((0, 1), (0, -1), (1, 0), (-1, 0)):
                c_, d_ = a_ + dj, b_ + di
                if not (0 <= c_ < H and 0 <= d_ < W):
                    continue
                if up[c_, d_]:
                    if not lab[c_, d_]:
                        lab[c_, d_] = True; q.append((c_, d_)); comp.append((c_, d_))
                else:
                    rim.add((c_, d_))
        cj = np.array([c[0] for c in comp]); ci = np.array([c[1] for c in comp])
        rj = np.array([r[0] for r in rim]); ri = np.array([r[1] for r in rim])
        if not len(rj):
            continue
        lvl = float(np.median(z[cj, ci]))
        low = (z[rj, ri] < lvl - step_m) & ~wall[rj, ri]
        if low.mean() > max_low:
            out[cj, ci, 2] = zs[cj, ci]; n += len(cj)
    return out, n


def close_pits(g, g2, oidx, inb, step_m, max_size=12, wet_z=433.0, wall=None):
    """Small pits the fills left: a group of up to max_size vertices (4-connected) whose whole rim stands at least a
    step higher and which the repair raised around (some rim vertex moved) comes up to the rim's lowest level, under
    any object surface over it (10 cm), never under water."""
    from collections import deque
    z = g2[:, :, 2]; H, W = z.shape
    mx = _maxfilter(z, 1)
    cand = (mx - z > step_m) & inb & (z > wet_z)
    if wall is not None:
        cand &= ~wall
    moved = np.abs(z - g[:, :, 2]) > 0.02
    seen = np.zeros(z.shape, bool); fill = []
    jj, ii = np.nonzero(cand)
    for j, i in zip(jj.tolist(), ii.tolist()):
        if seen[j, i]:
            continue
        zl = z[j, i]; comp = [(j, i)]; q = deque(comp); seen[j, i] = True; rim = []; big = False
        while q:
            a_, b_ = q.popleft()
            for dj, di in ((0, 1), (0, -1), (1, 0), (-1, 0)):
                c_, d_ = a_ + dj, b_ + di
                if not (0 <= c_ < H and 0 <= d_ < W):
                    big = True; continue
                if z[c_, d_] < zl + step_m and not (wall is not None and wall[c_, d_]):
                    if not seen[c_, d_]:
                        seen[c_, d_] = True; comp.append((c_, d_)); q.append((c_, d_))
                        if len(comp) > max_size:
                            big = True; q.clear(); break
                elif not (wall is not None and wall[c_, d_] and z[c_, d_] < zl + step_m):
                    rim.append((c_, d_))                              # (a low wall vertex: the pit's side, no level)
        if big or not rim:
            continue
        rj = np.array([r[0] for r in rim]); ri = np.array([r[1] for r in rim])
        if not moved[rj, ri].any():
            continue                                                  # the source's own pit (a drain, a basin)
        lvl = float(z[rj, ri].min())
        cj = np.array([c[0] for c in comp]); ci = np.array([c[1] for c in comp])
        if lvl - float(z[cj, ci].max()) < step_m:
            continue
        fill.append((cj, ci, lvl))
    out = g2.copy(); n = 0
    for cj, ci, lvl in fill:
        want = np.full(len(cj), lvl)
        if oidx is not None:
            lo = oidx.surface_top(g2[cj, ci, :2], g2[cj, ci, 2] + 0.02, want + 0.05, lowest=True)
            want = np.where(np.isfinite(lo), np.minimum(want, lo - 0.1), want)
        up = want > out[cj, ci, 2]
        out[cj[up], ci[up], 2] = want[up]; n += int(up.sum())
    return out, n


def wall_step_cells(g2, feet, inb, min_drop=0.05):
    """Cells a wall's foot crosses where the walkway in front of the face is flat and the ground behind the face's line
    is lower: even a drop of a few centimetres there is cut at the face (a flat floor to the wall, a vertical side
    hidden in it) instead of a slope that runs down into the wall over the last metre - the 1 m grid's own slope, which
    is too small for a step cell but still leaves a groove at the wall's foot."""
    P, zb, zt, nh = feet
    z = g2[:, :, 2]
    x0, y0 = g2[0, 0, 0], g2[0, 0, 1]
    H, W = z.shape
    xc0, yc0, xc1, yc1 = x0, y0, g2[-1, -1, 0] - 1e-3, g2[-1, -1, 1] - 1e-3
    bil = lambda Q: bilinear(g2, np.clip(Q[:, 0], xc0, xc1), np.clip(Q[:, 1], yc0, yc1))
    hp = bil(P + 1.2 * nh); hm = bil(P - 1.2 * nh)
    side = np.where(hp >= hm, 1.0, -1.0)
    sn = side[:, None] * nh
    far = np.maximum(hp, hm); far2 = bil(P + 2.0 * sn)
    ok = (np.abs(far - far2) < 0.15) & (zt >= far - 0.1) & (zb <= far + 0.3)
    P, far, sn = P[ok], far[ok], sn[ok]
    i = np.floor(P[:, 0] - x0).astype(np.int64); j = np.floor(P[:, 1] - y0).astype(np.int64)
    inr = (i >= 0) & (i < W - 1) & (j >= 0) & (j < H - 1)
    P, far, sn, i, j = P[inr], far[inr], sn[inr], i[inr], j[inr]
    cells = np.zeros((H - 1, W - 1), bool)
    if not len(P):
        return cells, None
    C = np.stack([z[j, i], z[j, i + 1], z[j + 1, i + 1], z[j + 1, i]], 1)
    cx = np.stack([g2[j, i, 0], g2[j, i + 1, 0], g2[j + 1, i + 1, 0], g2[j + 1, i, 0]], 1)
    cy = np.stack([g2[j, i, 1], g2[j, i + 1, 1], g2[j + 1, i + 1, 1], g2[j + 1, i, 1]], 1)
    front = ((cx - P[:, :1]) * sn[:, :1] + (cy - P[:, 1:]) * sn[:, 1:]) >= 0.0
    mx = C.max(1); mn = C.min(1); mid = (mx + mn) / 2.0
    hi = C > mid[:, None]
    # the high corners are all on the walkway's side and at its level; the low ones behind the face
    sel = ((mx - mn) > min_drop) & np.all(~hi | front, 1) & np.any(hi & front, 1) & (mx >= far - 0.1) \
        & inb[j, i] & inb[j + 1, i + 1]
    cells[j[sel], i[sel]] = True
    return cells, (j[sel], i[sel], P[sel], sn[sel])


def face_cuts(g2, wlines, tx, ty, behind=0.05):
    """In the wall-step cells the cut runs along the face itself (5 cm behind it, inside the wall): every cell edge
    from a corner in front of the face to one behind it is cut where it crosses the face's line. Overrides edge_cuts
    there. Returns how many edges were set."""
    j, i, P, sn = wlines
    n = 0
    for (aj, ai, bj, bi, T) in ((0, 0, 0, 1, tx), (0, 0, 1, 0, ty), (0, 1, 1, 1, ty), (1, 0, 1, 1, tx)):
        A = g2[j + aj, i + ai, :2]; B = g2[j + bj, i + bi, :2]
        da = ((A - P) * sn).sum(1) + behind; db = ((B - P) * sn).sum(1) + behind
        cross = (np.sign(da) != np.sign(db)) & (np.abs(da - db) > 1e-6)
        t = np.clip(da / np.where(cross, da - db, 1.0), 0.02, 0.98)
        T[(j + aj)[cross], (i + ai)[cross]] = t[cross]
        n += int(cross.sum())
    return n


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


def cliff_mesh(g2, cells, field=None, fill=None):
    """see _cliff_mesh; with `fill` (ground_fill.fill_surface) its exact triangles stand for the cells it covers"""
    if fill is None or not len(fill["cell"]):
        return _cliff_mesh(g2, cells, field)
    sel = cells.ravel()[fill["cell"]]
    T = fill["tri"][sel]; K = fill["kind"][sel]
    rest = cells.copy(); rest.ravel()[np.unique(fill["cell"])] = False
    F0, W0 = _cliff_mesh(g2, rest, field) if rest.any() else (np.zeros((0, 3, 3)), np.zeros((0, 3, 3)))
    F0 = np.asarray(F0, np.float64).reshape(-1, 3, 3); W0 = np.asarray(W0, np.float64).reshape(-1, 3, 3)
    F1 = T[K == 0].copy(); W1 = T[K == 1]
    if len(F1):
        nz = np.cross(F1[:, 1] - F1[:, 0], F1[:, 2] - F1[:, 0])[:, 2]
        F1[nz < 0] = F1[nz < 0][:, ::-1]
        F1 = F1[np.linalg.norm(np.cross(F1[:, 1] - F1[:, 0], F1[:, 2] - F1[:, 0]), axis=1) > 1e-9]
    if len(W1):
        W1 = W1[np.linalg.norm(np.cross(W1[:, 1] - W1[:, 0], W1[:, 2] - W1[:, 0]), axis=1) > 1e-9]
    return np.concatenate([F0, F1]), np.concatenate([W0, W1])


def _cliff_mesh(g2, cells, field=None):
    """floor and wall triangles (metres) for the step cells; with `field` (edge_field) the cut runs where the field
    crosses zero along each cell edge, otherwise through the edge midpoints"""
    floors, walls = [], []
    XY = field is not None and np.ndim(field) == 3
    jj, ii = np.nonzero(cells)
    for j, i in zip(jj.tolist(), ii.tolist()):
        P = [g2[j + dj, i + di] for dj, di in _CORNERS]
        zs = np.array([p[2] for p in P])
        mid = (zs.max() + zs.min()) / 2.0
        hi = zs > mid
        F = [field[j + dj, i + di, 0] if XY else field[j + dj, i + di] for dj, di in _CORNERS] if field is not None else None
        if XY:
            # exact cuts per edge (k -> k+1 in _CORNERS order), measured from corner k
            ex = (field[j, i, 1], field[j, i + 1, 2], 1.0 - field[j + 1, i, 1], 1.0 - field[j, i, 2])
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
            if XY and (b == (a + 1) % 4) and np.isfinite(ex[a]):
                t = float(ex[a])
            elif XY and (a == (b + 1) % 4) and np.isfinite(ex[b]):
                t = 1.0 - float(ex[b])
            elif F is not None and np.sign(F[a]) != np.sign(F[b]):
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
