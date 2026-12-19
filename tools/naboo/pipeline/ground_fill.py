"""Exact fill surface for the Naboo ground (method "fill", 2026-12-18, user: "the terrain must be continued right
until the walls so it is perfectly connected ... smooth").

The source terrain is a 1 m height grid draped over a sharp-edged city: at every quay, canal wall, balustrade and
retaining wall it ramps down into a ditch or bulges up into the wall. Moving grid vertices cannot follow a wall's
line, so instead the grid stays as it is and the cells along each barrier get exact geometry:

* barrier: the foot of a steep object face near the ground (ground_repair.wall_feet, a point every 0.3 m with its
  horizontal normal). Looking out from it along the normal, the first flat ground is the level the band takes: the
  walkway behind a ditch, the plaza in front of a bulge. A balustrade or plinth standing above the ground (its foot
  higher than the ground under it) takes the first flat ground at about its foot's level (the walkway it edges).
* band: the cells from the barrier out to where that level is reached. Their surface is max(terrain, level) for a
  ditch (min for a bulge), split exactly where the terrain crosses the level (a smooth contour, no grid steps),
  and cut on the barrier's line 5 cm inside the face; behind the cut the terrain stays.
* faces: a vertical face closes every height change: along the cut (inside the wall) and on cell edges where a
  band ends next to untouched ground.

fill_surface() returns the cells and their triangles; ground_repair.cliff_mesh() emits them in place of the grid
cells for the cook (drawn ground) and build_collision_terrain (collision), so both are the same mesh."""
import numpy as np

EPS = 1e-6


def _lerp(p, q, t):
    return tuple(p[k] + t * (q[k] - p[k]) for k in range(len(p)))


def _clip(poly, a, b, c):
    """keep the part of polygon (points (x, y, z, level)) where a*x + b*y + c >= 0"""
    out = []
    n = len(poly)
    for k in range(n):
        p = poly[k]; q = poly[(k + 1) % n]
        dp = a * p[0] + b * p[1] + c; dq = a * q[0] + b * q[1] + c
        if dp >= 0:
            out.append(p)
        if (dp >= 0) != (dq >= 0):
            out.append(_lerp(p, q, dp / (dp - dq)))
    return out


def _split_l(poly):
    """(part with terrain >= level, part with terrain <= level) of a planar polygon; the level is linear too"""
    up, dn = [], []
    n = len(poly)
    for k in range(n):
        p = poly[k]; q = poly[(k + 1) % n]
        dp = p[2] - p[3]; dq = q[2] - q[3]
        if dp >= 0:
            up.append(p)
        if dp <= 0:
            dn.append(p)
        if (dp > 0 and dq < 0) or (dp < 0 and dq > 0):
            x = _lerp(p, q, dp / (dp - dq))
            up.append(x); dn.append(x)
    return up, dn


def _fan(poly, use_level=False):
    k3 = 3 if use_level else 2
    P = [(p[0], p[1], p[k3]) for p in poly]
    return [(P[0], P[k], P[k + 1]) for k in range(1, len(P) - 1)] if len(P) >= 3 else []


def _planes(prm):
    """the band's region as half-planes a*x + b*y + c >= 0: from 5 cm inside the barrier's face out to its far end"""
    mode, px, py, nx, ny, df = prm
    c0 = -(px * nx + py * ny)
    return ((nx, ny, c0 + 0.05), (-nx, -ny, -c0 + df))


def _surf_at(pt, prm):
    """surface height of a cell at point pt = (x, y, terrain, level) on its boundary; prm the cell's band"""
    if prm is None:
        return pt[2]
    for a, b, c in _planes(prm):
        if a * pt[0] + b * pt[1] + c < 0:
            return pt[2]
    return max(pt[2], pt[3]) if prm[0] > 0 else min(pt[2], pt[3])


def _edge_profile(A, B, prm):
    """breakpoints t in [0, 1] where a cell's surface along edge A->B (terrain and level linear) bends or jumps"""
    ts = [0.0, 1.0]
    if prm is not None:
        for a, b, c in _planes(prm):
            da = a * A[0] + b * A[1] + c; db = a * B[0] + b * B[1] + c
            if (da >= 0) != (db >= 0) and abs(da - db) > EPS:
                tc = da / (da - db)
                ts += [max(tc - 1e-5, 0.0), min(tc + 1e-5, 1.0)]
        fa = A[2] - A[3]; fb = B[2] - B[3]
        if fa * fb < 0:
            ts.append(fa / (fa - fb))
    return ts


def _skirt(A, B, p1, p2, out_w):
    """vertical faces between the two cells' surfaces along their shared edge A->B (p1: the cell on the left of
    A->B seen from above, p2: on the right); each face looks toward the lower side"""
    ts = sorted(set(_edge_profile(A, B, p1) + _edge_profile(A, B, p2)))
    pts = []
    for t in ts:
        q = _lerp(A, B, t)
        pts.append((t, q[0], q[1], _surf_at(q, p1), _surf_at(q, p2)))
    full = []
    for k in range(len(pts)):
        full.append(pts[k])
        if k + 1 < len(pts):
            d0 = pts[k][3] - pts[k][4]; d1 = pts[k + 1][3] - pts[k + 1][4]
            if d0 * d1 < 0:
                t = pts[k][0] + d0 / (d0 - d1) * (pts[k + 1][0] - pts[k][0])
                q = _lerp(A, B, t)
                full.append((t, q[0], q[1], _surf_at(q, p1), _surf_at(q, p2)))
    for k in range(len(full) - 1):
        _, x0, y0, a0, b0 = full[k]; _, x1, y1, a1, b1 = full[k + 1]
        if abs(a0 - b0) < 0.01 and abs(a1 - b1) < 0.01:
            continue
        if a0 + a1 >= b0 + b1:
            hi0, hi1, lo0, lo1 = a0, a1, b0, b1
            tri1 = ((x0, y0, lo0), (x1, y1, lo1), (x1, y1, hi1)); tri2 = ((x0, y0, lo0), (x1, y1, hi1), (x0, y0, hi0))
        else:
            hi0, hi1, lo0, lo1 = b0, b1, a0, a1
            tri1 = ((x0, y0, lo0), (x1, y1, hi1), (x1, y1, lo1)); tri2 = ((x0, y0, lo0), (x0, y0, hi0), (x1, y1, hi1))
        out_w.append(tri1); out_w.append(tri2)


def _cell_mesh(cor, prm, out_f, out_w):
    """cor: corners a (j,i), b (j,i+1), c (j+1,i+1), d (j+1,i) as (x, y, terrain, level); split b-d like the drawn
    terrain"""
    a, b, c, d = cor
    mode = prm[0]
    (A1, B1, C1), (A2, B2, C2) = _planes(prm)
    for tri in ((a, b, d), (b, c, d)):
        poly = list(tri)
        # outside the band: behind the barrier, and beyond its far end
        out_f += _fan(_clip(poly, -A1, -B1, -C1))
        near = _clip(poly, A1, B1, C1)
        out_f += _fan(_clip(near, -A2, -B2, -C2))
        ins = _clip(near, A2, B2, C2)
        if len(ins) < 3:
            continue
        up, dn = _split_l(ins)
        keep, flat = (up, dn) if mode > 0 else (dn, up)
        out_f += _fan(keep)
        out_f += _fan(flat, use_level=True)
        # faces along both cuts: from the terrain to the band's surface
        m = len(ins)
        for k in range(m):
            p = ins[k]; q = ins[(k + 1) % m]
            if not any(abs(A_ * p[0] + B_ * p[1] + C_) < 1e-7 and abs(A_ * q[0] + B_ * q[1] + C_) < 1e-7
                       for A_, B_, C_ in ((A1, B1, C1), (A2, B2, C2))):
                continue
            seg = [p, q]
            fp = p[2] - p[3]; fq = q[2] - q[3]
            if fp * fq < 0:
                seg = [p, _lerp(p, q, fp / (fp - fq)), q]
            for s0, s1 in zip(seg[:-1], seg[1:]):
                z0 = max(s0[2], s0[3]) if mode > 0 else min(s0[2], s0[3])
                z1 = max(s1[2], s1[3]) if mode > 0 else min(s1[2], s1[3])
                if abs(z0 - s0[2]) < 0.01 and abs(z1 - s1[2]) < 0.01:
                    continue
                lo0, hi0 = min(s0[2], z0), max(s0[2], z0); lo1, hi1 = min(s1[2], z1), max(s1[2], z1)
                P0l, P1l, P0h, P1h = (s0[0], s0[1], lo0), (s1[0], s1[1], lo1), (s0[0], s0[1], hi0), (s1[0], s1[1], hi1)
                out_w.append((P0l, P1l, P1h)); out_w.append((P0l, P1h, P0h))


def walk_top(g, oidx, inb, res=0.5, above=0.35, below=0.3):
    """the walkway's own top surface on a fine raster over the repair bounds: where paving, a deck or a kerb lies
    close over the terrain (within `above` m; a bench seat or a planter's rim stands higher), its top; else nothing.
    Returns (x0, y0, res, top (ny, nx) with -inf where only the terrain is)"""
    from ground_repair import bilinear
    X = g[:, :, 0][inb]; Y = g[:, :, 1][inb]
    if not len(X):
        return None
    x0, y0, x1, y1 = X.min(), Y.min(), X.max(), Y.max()
    xs = np.arange(x0, x1, res); ys = np.arange(y0, y1, res)
    top = np.full((len(ys), len(xs)), -np.inf)
    GX, GY = np.meshgrid(xs, ys)
    P = np.stack([GX.ravel(), GY.ravel()], 1)
    T = bilinear(g, P[:, 0], P[:, 1])
    out = np.full(len(P), -np.inf)
    for c0 in range(0, len(P), 400000):
        sl = slice(c0, c0 + 400000)
        out[sl] = oidx.surface_top(P[sl], T[sl] - below, T[sl] + above)
    top[:] = out.reshape(top.shape)
    return (x0, y0, res, top)


def barrier_bands(g, feet, oidx, inb, skip, step_m=0.35, reach_dry=3.0, reach_wet=12.0, reach_float=6.0,
                  wet_z=433.0, allow_lower=False, chunk=150000, wt=None):
    """per barrier foot point: (ok, side sign, level L, mode +1 raise / -1 lower, band length d*). From the terrain
    `g` (the grid the fill sits on)."""
    from ground_repair import bilinear
    P, zb, zt, nh = feet
    x0, y0 = g[0, 0, 0], g[0, 0, 1]
    xc1, yc1 = g[-1, -1, 0] - 1e-3, g[-1, -1, 1] - 1e-3
    ds = np.arange(0.1, max(reach_wet, reach_float, reach_dry) + 1.55, 0.25)
    n = len(P)
    OK = np.zeros(n, bool); SG = np.zeros(n); LV = np.zeros(n); MD = np.zeros(n, np.int8); DS = np.zeros(n)
    for c0 in range(0, n, chunk):
        Pc, zbc, ztc, nc = P[c0:c0 + chunk], zb[c0:c0 + chunk], zt[c0:c0 + chunk], nh[c0:c0 + chunk]
        m = len(Pc)
        best_d = np.full(m, np.inf)
        for sgn in (1.0, -1.0):
            Q = Pc[:, None, :] + sgn * ds[None, :, None] * nc[:, None, :]
            h = bilinear(g, np.clip(Q[..., 0], x0, xc1).ravel(), np.clip(Q[..., 1], y0, yc1).ravel()).reshape(m, len(ds))
            if wt is not None:
                # the walkway is the paving's top where paving lies on the terrain (a terrace's slabs over a ramp)
                wx0, wy0, wr, wtop = wt
                wi = np.clip(np.rint((Q[..., 0] - wx0) / wr).astype(np.int64), 0, wtop.shape[1] - 1)
                wj = np.clip(np.rint((Q[..., 1] - wy0) / wr).astype(np.int64), 0, wtop.shape[0] - 1)
                h = np.maximum(h, wtop[wj, wi])
            # flat at sample k: the next half metre and metre stay within a few cm
            h2 = np.concatenate([h[:, 2:], np.repeat(h[:, -1:], 2, 1)], 1)
            h4 = np.concatenate([h[:, 4:], np.repeat(h[:, -1:], 4, 1)], 1)
            flat = (np.abs(h2 - h) < 0.06) & (np.abs(h4 - h) < 0.1)
            h0 = h[:, 0]
            wet = h.min(1) < wet_z + 1.0
            floating = (zbc > h0 + 0.3) & (ztc - zbc <= 2.0)
            # standing barrier: the first flat ground; floating: the first flat ground near its foot's level
            okk = flat & ~floating[:, None]
            okk |= flat & floating[:, None] & (np.abs(h - zbc[:, None]) < 0.6)
            reach = np.where(floating, reach_float, np.where(wet, reach_wet, reach_dry))
            okk &= ds[None, :] <= reach[:, None]
            # by water and at balustrades the highest such ground (the walkway over a river bed or a bank's shelf);
            # at other walls the first (never a terrace behind a plaza)
            okk &= h <= ztc[:, None] + 0.3                                 # a quay's top is flush with its walkway
            hiw = np.where(okk, h, -np.inf)
            khi = hiw.argmax(1)
            # ...but never above the first dry walkway: ground that is already flat and dry (over the water by a metre)
            # is the walkway itself; a kerb, a plinth or a higher plaza further on must not lift it (that made bumps)
            dry = okk & (h > wet_z + 1.0)
            kdry = np.where(dry.any(1), dry.argmax(1), -1)
            hdry = h[np.arange(m), np.clip(kdry, 0, len(ds) - 1)]
            hhi = h[np.arange(m), khi]
            khi = np.where((kdry >= 0) & (hdry < hhi - 0.05), kdry, khi)
            k = np.where(okk.any(1), np.where(wet | floating, khi, okk.argmax(1)), -1)
            # a retaining wall or a quay wall whose top is flush with a walkway behind it (the terrain stays low for
            # a few metres behind the face): the first flat ground at about the wall's top
            retain = ~floating & (ztc - h0 > 1.0)
            ktop_ok = flat & (np.abs(h - ztc[:, None]) < 0.4) & (ds[None, :] <= np.maximum(reach, reach_float)[:, None])   # a tall wall's ramp behind it runs further
            ktop = np.where(ktop_ok.any(1), ktop_ok.argmax(1), -1)
            # only a ditch behind the wall: its flat bottom at the foot is at most 1.5 m long (a ramp up to the walkway
            # follows), never a lower area of its own that happens to end at a higher walkway
            bot_len = np.cumprod(h < (h0[:, None] + 0.15), axis=1).sum(1) * 0.25
            use_top = retain & (ktop > 0) & (bot_len <= 1.5)
            k = np.where(use_top, ktop, k)
            has = k > 0
            kk = np.clip(k, 0, len(ds) - 1)
            L = h[np.arange(m), kk]
            # behind a retaining wall the ground meets the wall's top (a balustrade stands on it, never buried)
            L = np.where(use_top, np.minimum(L, ztc + 0.02), L)
            # the band ends where the ground first comes up to that level
            first = (h >= (L[:, None] - 0.08)) & (np.arange(len(ds))[None, :] <= kk[:, None])
            kk = np.where(first.any(1), first.argmax(1), kk)
            k = np.where(k > 0, kk, k)
            dstar = ds[kk]
            before = np.arange(len(ds))[None, :] < kk[:, None]
            dev = np.where(before, np.abs(h - L[:, None]), 0.0).max(1)
            raise_ = np.where(before, h < L[:, None] - 0.05, False).any(1)
            lower_ = np.where(before, h > L[:, None] + 0.05, False).any(1)
            mode = np.where(raise_, 1, np.where(lower_ & allow_lower, -1, 0))
            ok = has & (dev > 0.05) & (mode != 0)
            ok &= ztc >= L - 0.3                                          # the barrier reaches the level
            # never a band out into the river: its flat water surface is no walkway (the quay's land side is)
            ok &= L > wet_z
            ok &= np.where(mode > 0, (L - np.where(before, h, np.inf).min(1)) <= np.where(wet, 6.0, 6.0), True)
            ok &= np.where(mode < 0, (np.where(before, h, -np.inf).max(1) - L) <= 1.5, True)
            take = ok & (dstar < best_d)
            best_d = np.where(take, dstar, best_d)
            sl = slice(c0, c0 + m)
            OK[sl] |= take; SG[sl] = np.where(take, sgn, SG[sl]); LV[sl] = np.where(take, L, LV[sl])
            MD[sl] = np.where(take, mode, MD[sl]); DS[sl] = np.where(take, dstar, DS[sl])
    return OK, SG, LV, MD, DS


def fill_surface(g, feet, oidx, inb, skip, step_m=0.35, **kw):
    """the band cells and their exact triangles over terrain g. skip: (H, W) vertex mask where no band goes (under
    bridges, around stairs). Returns (cells (H-1, W-1) bool, dict(cell=(m,) flat cell index, tri=(m,3,3) metres,
    kind=(m,) 0 floor 1 face), info)."""
    P, zb, zt, nh = feet
    # walls, quays and balustrades only: faces at least 0.6 m high (a bench's leg, a planter's rim or a kerb makes no
    # band; their short bands left slots and steps on plazas)
    tall = (zt - zb) >= 0.6
    P, zb, zt, nh = P[tall], zb[tall], zt[tall], nh[tall]
    feet = (P, zb, zt, nh)
    wt = walk_top(g, oidx, inb) if oidx is not None else None
    if wt is not None and skip is not None:
        # a staircase's treads are no walkway to fill up to (the ground beside the steps stays as it is)
        wx0, wy0, wr, wtop = wt
        yy, xx = np.meshgrid(wy0 + np.arange(wtop.shape[0]) * wr, wx0 + np.arange(wtop.shape[1]) * wr, indexing="ij")
        vi = np.clip(np.rint(xx - g[0, 0, 0]).astype(np.int64), 0, g.shape[1] - 1)
        vj = np.clip(np.rint(yy - g[0, 0, 1]).astype(np.int64), 0, g.shape[0] - 1)
        wtop = np.where(skip[vj, vi], -np.inf, wtop)
        wt = (wx0, wy0, wr, wtop)
    OK, SG, LV, MD, DS = barrier_bands(g, feet, oidx, inb, skip, step_m, wt=wt, **kw)
    H, W = g.shape[:2]
    x0, y0 = g[0, 0, 0], g[0, 0, 1]
    # along the whole length of a wall: a foot point without a band of its own (a pier, a wall piece of another
    # height, a gap between balusters) takes the band of the nearest point within 2 m that faces the same way
    if OK.any() and (~OK).any():
        cell = 2.0
        key = np.floor(P / cell).astype(np.int64)
        buck = {}
        for k_, kk_ in zip(np.flatnonzero(OK).tolist(), map(tuple, key[OK])):
            buck.setdefault(kk_, []).append(k_)
        for _ in range(2):
            nok = np.flatnonzero(~OK)
            add = []
            for k_ in nok.tolist():
                cx, cy = key[k_]
                best, bd = -1, 4.0
                for dx in (-1, 0, 1):
                    for dy in (-1, 0, 1):
                        for o in buck.get((cx + dx, cy + dy), ()):
                            if abs(nh[o, 0] * nh[k_, 0] + nh[o, 1] * nh[k_, 1]) < 0.85:
                                continue
                            d2 = (P[o, 0] - P[k_, 0]) ** 2 + (P[o, 1] - P[k_, 1]) ** 2
                            if d2 < bd:
                                best, bd = o, d2
                if best >= 0:
                    add.append((k_, best))
            for k_, o in add:
                sgn_flip = 1.0 if (nh[o, 0] * nh[k_, 0] + nh[o, 1] * nh[k_, 1]) > 0 else -1.0
                OK[k_] = True; SG[k_] = SG[o] * sgn_flip; LV[k_] = LV[o]; MD[k_] = MD[o]; DS[k_] = DS[o]
                buck.setdefault(tuple(key[k_]), []).append(k_)
    sel = np.flatnonzero(OK)
    # under an object's surface at about the level (paving, a plinth, a deck): the band 10 cm under it
    if oidx is not None and len(sel):
        Pm = P[sel] + (SG[sel] * DS[sel] * 0.5)[:, None] * nh[sel]
        lo = oidx.surface_top(Pm, LV[sel] - 0.12, LV[sel] + 0.3, lowest=True)
        cap = np.isfinite(lo) & (MD[sel] > 0)
        LV[sel[cap]] = np.minimum(LV[sel[cap]], lo[cap] - 0.02)     # flush under it (the level is often its top)
    # rasterize each band into cells: the barrier point nearest a cell gives it its band
    best = np.full((H - 1, W - 1), np.inf); owner = np.full((H - 1, W - 1), -1, np.int64)
    for s in np.array_split(sel, max(1, len(sel) // 100000 + 1)):
        if not len(s):
            continue
        dmax = DS[s] + 0.5
        steps = np.arange(-0.2, float(dmax.max()) + 0.01, 0.2)
        tn = np.stack([-nh[s, 1], nh[s, 0]], 1)
        for d in steps:
            m = d <= dmax
            if not m.any():
                continue
            ss = s[m]
            for off in (-0.15, 0.0, 0.15):
                X = P[ss, 0] + SG[ss] * d * nh[ss, 0] + off * tn[m, 0]
                Y = P[ss, 1] + SG[ss] * d * nh[ss, 1] + off * tn[m, 1]
                ci = np.floor(X - x0).astype(np.int64); cj = np.floor(Y - y0).astype(np.int64)
                inr = (ci >= 0) & (ci < W - 1) & (cj >= 0) & (cj < H - 1)
                ci, cj, sv = ci[inr], cj[inr], ss[inr]
                dist = abs(d) + abs(off)
                # the highest walkway level reaching a cell wins it (a balustrade's walkway over a canal wall's
                # shelf); among the same level the nearest barrier
                score = -np.where(MD[sv] > 0, LV[sv], -100.0) * 100.0 + dist
                o_ = np.argsort(-score)                                    # the best written last
                ci, cj, sv, score = ci[o_], cj[o_], sv[o_], score[o_]
                upd = score < best[cj, ci]
                best[cj[upd], ci[upd]] = score[upd]
                owner[cj[upd], ci[upd]] = sv[upd]
    # corners: where two walls meet, a cell between the ends of their bands (it touches banded cells on two sides or
    # more) takes the band of the highest of them, so the corner fills too; a band's open end (one side) stays
    zc = g[:, :, 2]
    cz = (zc[:-1, :-1] + zc[:-1, 1:] + zc[1:, :-1] + zc[1:, 1:]) / 4.0
    added = np.zeros(owner.shape, bool)                            # cells a band reached only by the corner or hole fill
    for _ in range(3):
        cov = owner >= 0
        lv_c = np.where(cov, LV[np.maximum(owner, 0)], -np.inf)
        n_side = np.zeros(cov.shape, np.int64); best_l = np.full(cov.shape, -np.inf); best_o = np.full(cov.shape, -1, np.int64)
        for dj, di in ((0, 1), (0, -1), (1, 0), (-1, 0)):
            sh_c = np.zeros_like(cov); sh_l = np.full(cov.shape, -np.inf); sh_o = np.full(cov.shape, -1, np.int64)
            sj0, sj1 = max(dj, 0), cov.shape[0] + min(dj, 0); si0, si1 = max(di, 0), cov.shape[1] + min(di, 0)
            sh_c[sj0:sj1, si0:si1] = cov[sj0 - dj:sj1 - dj, si0 - di:si1 - di]
            sh_l[sj0:sj1, si0:si1] = lv_c[sj0 - dj:sj1 - dj, si0 - di:si1 - di]
            sh_o[sj0:sj1, si0:si1] = owner[sj0 - dj:sj1 - dj, si0 - di:si1 - di]
            n_side += sh_c
            take = sh_c & (sh_l > best_l)
            best_l = np.where(take, sh_l, best_l); best_o = np.where(take, sh_o, best_o)
        add = ~cov & (n_side >= 2) & (cz < best_l - 0.05)
        if not add.any():
            break
        owner = np.where(add, best_o, owner); added |= add
    cells = owner >= 0
    # 3 cm under the walkway's level: a walkway that dips a few cm keeps its own ground (no flat patches with jagged
    # outlines), the fill still meets it within a hair
    Lc = np.where(cells, LV[np.maximum(owner, 0)] - 0.03, 0.0)
    # no band in cells with a skipped corner (bridges, stairs) or outside the repair bounds
    sk = skip[:-1, :-1] | skip[:-1, 1:] | skip[1:, :-1] | skip[1:, 1:]
    ib = inb[:-1, :-1] & inb[:-1, 1:] & inb[1:, :-1] & inb[1:, 1:]
    # broad flat dry ground (the vertices within 6 cm over a 5 m window, over the water by a metre) is a plaza or a
    # walkway of its own: no band raises it (bands from benches, plinths or ledges made slabs and bumps on plazas)
    wz_ = float(kw.get("wet_z", 433.0)) + 1.0
    zmx = zc.copy(); zmn = zc.copy()
    for dj in range(-2, 3):
        for di in range(-2, 3):
            if dj or di:
                r_ = np.roll(np.roll(zc, dj, 0), di, 1)
                zmx = np.maximum(zmx, r_); zmn = np.minimum(zmn, r_)
    fv = ((zmx - zmn) <= 0.06) & (zc > wz_)
    flatc = fv[:-1, :-1] & fv[:-1, 1:] & fv[1:, :-1] & fv[1:, 1:]
    flatc &= np.where(owner >= 0, LV[np.maximum(owner, 0)] - 0.03 > cz + 0.05, False)
    cells &= ~sk & ib & ~flatc
    owner[~cells] = -1
    # holes inside a band (a cell the stair margin or a missed raster step left out, with banded cells on three or
    # four sides) take the highest neighbour's band: an open hole made a pit with pyramids around it
    for _ in range(4):
        cov = owner >= 0
        n_side = np.zeros(cov.shape, np.int64); best_l = np.full(cov.shape, -np.inf); best_o = np.full(cov.shape, -1, np.int64)
        lv_c = np.where(cov, LV[np.maximum(owner, 0)], -np.inf)
        for dj, di in ((0, 1), (0, -1), (1, 0), (-1, 0)):
            sh_c = np.zeros_like(cov); sh_l = np.full(cov.shape, -np.inf); sh_o = np.full(cov.shape, -1, np.int64)
            sj0, sj1 = max(dj, 0), cov.shape[0] + min(dj, 0); si0, si1 = max(di, 0), cov.shape[1] + min(di, 0)
            sh_c[sj0:sj1, si0:si1] = cov[sj0 - dj:sj1 - dj, si0 - di:si1 - di]
            sh_l[sj0:sj1, si0:si1] = lv_c[sj0 - dj:sj1 - dj, si0 - di:si1 - di]
            sh_o[sj0:sj1, si0:si1] = owner[sj0 - dj:sj1 - dj, si0 - di:si1 - di]
            n_side += sh_c
            take = sh_c & (sh_l > best_l)
            best_l = np.where(take, sh_l, best_l); best_o = np.where(take, sh_o, best_o)
        n8 = np.zeros(cov.shape, np.int64)
        for dj in (-1, 0, 1):
            for di in (-1, 0, 1):
                if dj or di:
                    sh8 = np.zeros_like(cov)
                    sj0, sj1 = max(dj, 0), cov.shape[0] + min(dj, 0); si0, si1 = max(di, 0), cov.shape[1] + min(di, 0)
                    sh8[sj0:sj1, si0:si1] = cov[sj0 - dj:sj1 - dj, si0 - di:si1 - di]
                    n8 += sh8
        add = ~cov & ib & (best_o >= 0) & ((n_side >= 3) | (n8 >= 5)) & ~(fv[:-1, :-1] & fv[:-1, 1:] & fv[1:, :-1] & fv[1:, 1:])
        if not add.any():
            break
        owner = np.where(add, best_o, owner); added |= add
    cells = owner >= 0
    Lc = np.where(cells, LV[np.maximum(owner, 0)] - 0.03, 0.0)
    # cells whose surface does not change at all need no exact mesh
    jj, ii = np.nonzero(cells)
    # the level as a smooth surface: each vertex takes the mean level of the band cells around it, so a walkway that
    # slopes along its length is followed without steps from cell to cell
    Lsum = np.zeros((H, W)); Ln = np.zeros((H, W))
    cw = cells.astype(np.float64)
    for dj in (0, 1):
        for di in (0, 1):
            Lsum[dj:dj + H - 1, di:di + W - 1] += Lc * cw
            Ln[dj:dj + H - 1, di:di + W - 1] += cw
    Lv = np.where(Ln > 0, Lsum / np.maximum(Ln, 1), 0.0)
    # iron out small jumps between neighbouring barrier points (never across two walkway levels)
    band_v = Ln > 0
    for _ in range(3):
        acc = Lv.copy(); cnt = np.ones((H, W))
        for dj, di in ((0, 1), (0, -1), (1, 0), (-1, 0)):
            sh = np.roll(np.roll(Lv, dj, 0), di, 1); sb = np.roll(np.roll(band_v, dj, 0), di, 1)
            ok_ = band_v & sb & (np.abs(sh - Lv) < 0.15)
            acc += np.where(ok_, sh, 0.0); cnt += ok_
        Lv = np.where(band_v, acc / cnt, Lv)
    # where a band ends in open ground (its far end, the end of its wall) the level comes down to the terrain over
    # one cell: a vertex on the band's own side of its barrier that touches a cell without a band, or lies past the
    # band's end, takes the terrain's height. Toward the barrier the level stays (no slope down into the wall)
    zt_ = g[:, :, 2]
    touch_open = np.zeros((H, W), bool)
    unc = ~cells
    for dj in (0, 1):
        for di in (0, 1):
            touch_open[dj:dj + H - 1, di:di + W - 1] |= unc
    taper = np.zeros((H, W), bool)
    for j, i in zip(jj.tolist(), ii.tolist()):
        o = owner[j, i]
        nx, ny = SG[o] * nh[o, 0], SG[o] * nh[o, 1]
        for dj in (0, 1):
            for di in (0, 1):
                vj, vi = j + dj, i + di
                dv = (g[vj, vi, 0] - P[o, 0]) * nx + (g[vj, vi, 1] - P[o, 1]) * ny
                if (touch_open[vj, vi] and dv > 0.3) or dv > DS[o] + 0.3:
                    taper[vj, vi] = True
    Lv = np.where(taper, np.minimum(Lv, zt_), Lv)
    prm = {}
    for j, i in zip(jj.tolist(), ii.tolist()):
        o = owner[j, i]
        nx, ny = SG[o] * nh[o, 0], SG[o] * nh[o, 1]
        prm[(j, i)] = (int(MD[o]), float(P[o, 0]), float(P[o, 1]), float(nx), float(ny), 1e6)   # no far cut: tapered
    tris = []; kinds = []; cidx = []
    z = g[:, :, 2]

    def corner(j, i):
        return (float(g[j, i, 0]), float(g[j, i, 1]), float(z[j, i]), float(Lv[j, i]))

    n_changed = 0
    for (j, i), p in prm.items():
        cor = (corner(j, i), corner(j, i + 1), corner(j + 1, i + 1), corner(j + 1, i))
        F, Wf = [], []
        _cell_mesh(cor, p, F, Wf)
        # skirts on this cell's edges toward cells with another band (or none); each shared edge once: toward
        # the right and the top neighbours always, toward left and bottom only when that neighbour has no band
        a, b, c, d = cor
        edges = (((b, c), (j, i + 1)), ((c, d), (j + 1, i)), ((d, a), (j, i - 1)), ((a, b), (j - 1, i)))
        for (A, B), nb in edges:
            pn = prm.get(nb)
            if pn is not None and nb < (j, i):
                continue                                              # done from the other cell
            if pn == p:
                continue
            # walking A->B counter-clockwise around this cell, the cell lies on the left
            _skirt(A, B, p, pn, Wf)
        cidx += [j * (W - 1) + i] * (len(F) + len(Wf))
        tris += F + Wf; kinds += [0] * len(F) + [1] * len(Wf)
        n_changed += 1
    fill = {"cell": np.asarray(cidx, np.int64), "tri": np.asarray(tris, np.float64).reshape(-1, 3, 3),
            "kind": np.asarray(kinds, np.int8),
            "dbg": {"owner": owner.astype(np.int32), "added": added, "P": P, "nh": nh, "zb": zb, "zt": zt, "LV": LV, "DS": DS, "SG": SG}}
    info = {"barrier_points": int(len(P)), "bands": int(OK.sum()), "raise": int((OK & (MD > 0)).sum()),
            "lower": int((OK & (MD < 0)).sum()), "cells": int(cells.sum()), "tris": int(len(tris))}
    return cells, fill, info
