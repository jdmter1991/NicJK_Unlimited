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
    """the band's cuts as half-planes a*x + b*y + c >= 0: (front) from 5 cm inside the barrier's face outward, the
    wall run's two ends along it (lateral), and the far end (df from the barrier; 1e6: none, the level tapers).
    A normal band: behind the front plane AND between both ends is behind the cut, so past the end of a short
    barrier (a planter, a pier) the band goes on. A box band (prm[8], fill_boxes): only the inside of all four is
    the band."""
    mode, px, py, nx, ny, df, t0, t1 = prm[:8]
    c0 = -(px * nx + py * ny)
    tx, ty = -ny, nx
    return (nx, ny, c0 + 0.05), (tx, ty, -t0), (-tx, -ty, t1), (-nx, -ny, -c0 + df)


def _behind(pt, prm):
    (a1, b1, c1), (a2, b2, c2), (a3, b3, c3), (a4, b4, c4) = _planes(prm)
    x, y = pt[0], pt[1]
    if a4 * x + b4 * y + c4 < 0:
        return True
    f, l0, l1 = a1 * x + b1 * y + c1 >= 0, a2 * x + b2 * y + c2 >= 0, a3 * x + b3 * y + c3 >= 0
    if len(prm) > 8 and prm[8]:
        if f and l0 and l1:
            return False
        # where boxes meet, a cell is in the band where it lies in any of them
        return all(_behind(pt, e) for e in (prm[9] if len(prm) > 9 else ()))
    return (not f) and l0 and l1


def _box_split(poly, boxes):
    """(pieces inside any of the boxes, pieces outside all) of a convex polygon; boxes: their prm"""
    if len(poly) < 3:
        return [], []
    if not boxes:
        return [], [poly]
    P1, P2, P3, P4 = _planes(boxes[0])
    neg = lambda q: (-q[0], -q[1], -q[2])
    cl = lambda pl, q: _clip(pl, *q)
    a4 = cl(poly, P4); a1 = cl(a4, P1); a2 = cl(a1, P2)
    ins = [cl(a2, P3)]
    outs = [cl(poly, neg(P4)), cl(a4, neg(P1)), cl(a1, neg(P2)), cl(a2, neg(P3))]
    rest_in, rest_out = [], []
    for o in outs:
        i2, o2 = _box_split(o, boxes[1:])
        rest_in += i2; rest_out += o2
    return [q for q in ins + rest_in if len(q) >= 3], [q for q in rest_out if len(q) >= 3]


def _surf_at(pt, prm):
    """surface height of a cell at point pt = (x, y, terrain, level) on its boundary; prm the cell's band"""
    if prm is None or _behind(pt, prm):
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
    P1, P2, P3, P4 = _planes(prm)
    box = len(prm) > 8 and prm[8]
    neg = lambda q: (-q[0], -q[1], -q[2])
    cl = lambda poly, q: _clip(poly, *q)
    for tri in ((a, b, d), (b, c, d)):
        whole = list(tri)
        if box:
            # a box band (with any other box this cell touches): only inside them
            ins_, outs_ = _box_split(whole, [prm] + list(prm[9] if len(prm) > 9 else ()))
            for q in outs_:
                out_f += _fan(q)
            pieces = ins_
            _cell_faces(pieces, prm, mode, (P1, P2, P3, P4) + tuple(pl for e in (prm[9] if len(prm) > 9 else ()) for pl in _planes(e)), out_f, out_w)
            continue
        # past the far end: the terrain stays
        out_f += _fan(cl(whole, neg(P4)))
        poly = cl(whole, P4)
        if len(poly) < 3:
            continue
        back = cl(poly, neg(P1))
        front = cl(poly, P1)
        if box:
            # a box band: only in front of the cut and between the ends
            out_f += _fan(back) + _fan(cl(front, neg(P2))) + _fan(cl(cl(front, P2), neg(P3)))
            pieces = [cl(cl(front, P2), P3)]
        else:
            # behind the barrier (between the run's ends): the terrain stays
            out_f += _fan(cl(cl(back, P2), P3))
            # the band: in front of the cut, and behind it past either end of the run (the front split at the run's
            # ends too, so each piece of the cut line lies wholly within the run or past it)
            pieces = [cl(front, neg(P2)), cl(cl(front, P2), P3), cl(cl(front, P2), neg(P3)),
                      cl(back, neg(P2)), cl(cl(back, P2), neg(P3))]
        _cell_faces(pieces, prm, mode, (P1, P2, P3, P4), out_f, out_w)


def _cell_faces(pieces, prm, mode, planes, out_f, out_w):
    """the band surface over each piece (terrain or level split exactly where they cross) and the vertical faces along
    the cut planes where the other side is behind the cut"""
    for ins in pieces:
        if len(ins) < 3:
            continue
        up, dn = _split_l(ins)
        keep, flat = (up, dn) if mode > 0 else (dn, up)
        out_f += _fan(keep)
        out_f += _fan(flat, use_level=True)
        # faces along the cut: from the terrain to the band's surface, where the other side is behind it
        m = len(ins)
        for k in range(m):
            p = ins[k]; q = ins[(k + 1) % m]
            on = [Q for Q in planes if abs(Q[0] * p[0] + Q[1] * p[1] + Q[2]) < 1e-7 and abs(Q[0] * q[0] + Q[1] * q[1] + Q[2]) < 1e-7]
            if not on:
                continue
            Q = on[0]
            mx_, my_ = (p[0] + q[0]) * 0.5, (p[1] + q[1]) * 0.5
            gx_ = sum(r[0] for r in ins) / m; gy_ = sum(r[1] for r in ins) / m
            s_in = 1.0 if Q[0] * gx_ + Q[1] * gy_ + Q[2] >= 0 else -1.0
            # the point just across this edge (away from this piece)
            ax_ = mx_ - s_in * Q[0] * 2e-3; ay_ = my_ - s_in * Q[1] * 2e-3
            if not _behind((ax_, ay_), prm):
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
                  wet_z=433.0, allow_lower=False, chunk=150000, wt=None, max_dry_raise=2.0, short_run=None):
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
            # a raise of up to 6 m by water (a quay's ditch down to the river bed), 2 m on dry ground: a deeper dry
            # "ditch" is a terrace's soft edge hidden in objects (crates over a mound, m018), no gap to fill
            sr = short_run[c0:c0 + m] if short_run is not None else np.ones(m, bool)
            ok &= np.where(mode > 0, (L - np.where(before, h, np.inf).min(1)) <= np.where(wet | ~sr, 6.0, float(max_dry_raise)), True)
            ok &= np.where(mode < 0, (np.where(before, h, -np.inf).max(1) - L) <= 1.5, True)
            take = ok & (dstar < best_d)
            best_d = np.where(take, dstar, best_d)
            sl = slice(c0, c0 + m)
            OK[sl] |= take; SG[sl] = np.where(take, sgn, SG[sl]); LV[sl] = np.where(take, L, LV[sl])
            MD[sl] = np.where(take, mode, MD[sl]); DS[sl] = np.where(take, dstar, DS[sl])
    return OK, SG, LV, MD, DS


def wall_runs(P, nh):
    """each foot point's wall run: the points on the same line (same facing within 0.5 degrees, offset within 8 cm)
    without a gap over 0.6 m. Returns (t along the line, run start, run end) per point"""
    n = len(P)
    if not n:
        return np.zeros(0), np.zeros(0), np.zeros(0)
    ang = np.degrees(np.arctan2(nh[:, 1], nh[:, 0]))
    cc = P[:, 0] * nh[:, 0] + P[:, 1] * nh[:, 1]
    tt = -P[:, 0] * nh[:, 1] + P[:, 1] * nh[:, 0]
    o = np.argsort(ang, kind="stable")
    g1 = np.zeros(n, np.int64); g1[o[1:]] = np.cumsum(np.diff(ang[o]) > 0.5)
    o = np.lexsort((cc, g1))
    nb = np.r_[True, (g1[o][1:] != g1[o][:-1]) | (np.diff(cc[o]) > 0.08)]
    g2 = np.zeros(n, np.int64); g2[o] = np.cumsum(nb) - 1
    o = np.lexsort((tt, g2))
    nb = np.r_[True, (g2[o][1:] != g2[o][:-1]) | (np.diff(tt[o]) > 0.6)]
    st_ = np.flatnonzero(nb); run = np.cumsum(nb) - 1
    rmin = np.minimum.reduceat(tt[o], st_); rmax = np.maximum.reduceat(tt[o], st_)
    r0 = np.zeros(n); r1 = np.zeros(n)
    r0[o] = rmin[run]; r1[o] = rmax[run]
    return tt, r0, r1


def walled_hollows(g, feet, inb, covered, oidx, wet_z=433.0, res=0.5, min_depth=0.3, max_depth=3.0, max_area=600.0,
                   info=None):
    """Find enclosed hollows like m010. Look for dry ground lying more than `min_depth` under the level it would spill over, with the walls
    (faces 0.6 m and taller, at their top) as dams, that is open on at least one side to ground at that level (a
    walkway or a plaza flush with the walls' tops). Not a real sunken court (object floors at its bottom), not under
    a bridge, not a closed planter (no open side). Each becomes box bands from the walls around it: flat at the level,
    cut exactly at each wall and at the hollow's ends. Returns [(P (k,2), inward n (k,2), level, far (k,), t0, t1)]"""
    from ground_repair import bilinear, _label
    P, zb, zt, nh = feet
    X = g[:, :, 0][inb]; Y = g[:, :, 1][inb]
    if not len(X) or not len(P):
        return [], []
    x0, y0 = X.min(), Y.min()
    xs = np.arange(x0, X.max(), res); ys = np.arange(y0, Y.max(), res)
    GX, GY = np.meshgrid(xs, ys)
    T = bilinear(g, GX.ravel(), GY.ravel()).reshape(GX.shape)
    Hh, Ww = T.shape
    pi = np.clip(np.rint((P[:, 0] - x0) / res).astype(np.int64), 0, Ww - 1)
    pj = np.clip(np.rint((P[:, 1] - y0) / res).astype(np.int64), 0, Hh - 1)
    wallz = np.full(T.shape, -np.inf); np.maximum.at(wallz, (pj, pi), zt)
    wallm = np.isfinite(wallz)
    # object floors over the terrain (a stair's treads, paving, a bench's base): dams at their top, and pixels whose
    # lowest object floor lies under the level (treads going down) are never part of a hollow
    objhi = np.full(T.size, -np.inf); objlo = np.full(T.size, np.inf)
    if oidx is not None:
        Qa = np.stack([GX.ravel(), GY.ravel()], 1); Tr = T.ravel()
        for c0 in range(0, len(Qa), 400000):
            sl = slice(c0, c0 + 400000)
            objhi[sl] = oidx.surface_top(Qa[sl], Tr[sl] - 0.3, Tr[sl] + 3.0)
            lo_ = oidx.surface_top(Qa[sl], Tr[sl] + 0.05, Tr[sl] + 3.0, lowest=True)
            objlo[sl] = np.where(np.isfinite(lo_), lo_, np.inf)
    objhi = objhi.reshape(T.shape); objlo = objlo.reshape(T.shape)
    Hs = np.maximum(np.maximum(T, wallz), objhi)
    gi = np.clip(np.rint(GX - g[0, 0, 0]).astype(np.int64), 0, g.shape[1] - 1)
    gj = np.clip(np.rint(GY - g[0, 0, 1]).astype(np.int64), 0, g.shape[0] - 1)
    inr = inb[gj, gi]
    cov = covered[gj, gi] if covered is not None else np.zeros(T.shape, bool)
    wz = wet_z + 1.0
    border = ~inr | (T < wz)
    border[0, :] = border[-1, :] = True; border[:, 0] = border[:, -1] = True
    F = np.where(border, Hs, 1e9)
    for it in range(20000):
        m = F.copy()
        m[1:, :] = np.minimum(m[1:, :], F[:-1, :]); m[:-1, :] = np.minimum(m[:-1, :], F[1:, :])
        m[:, 1:] = np.minimum(m[:, 1:], F[:, :-1]); m[:, :-1] = np.minimum(m[:, :-1], F[:, 1:])
        Fn = np.maximum(Hs, m)
        if np.array_equal(Fn, F):
            break
        F = Fn
    D = F - np.maximum(T, wallz)
    dep = (D > min_depth * 0.5) & ~wallm & inr
    lab, n = _label(dep)
    # each hollow's level from its open ground (no object over it); pixels under an object floor lower than that
    # (a stair's treads going down into it) are no part of it
    if n:
        fl_ = lab.ravel(); Ff = F.ravel(); gnd = ~np.isfinite(objhi.ravel())
        lev_ = np.zeros(n + 1)
        o_ = np.argsort(fl_, kind="stable"); fs_ = fl_[o_]
        cut_ = np.flatnonzero(np.r_[True, fs_[1:] != fs_[:-1]])
        for a0, a1 in zip(cut_, np.r_[cut_[1:], len(o_)]):
            kk = int(fs_[a0])
            if kk == 0:
                continue
            px_ = o_[a0:a1]; g_ = px_[gnd[px_]]
            lev_[kk] = float(np.median(Ff[g_ if len(g_) else px_]))
        drop = (lab > 0) & (objlo < lev_[lab] - 0.15)
        if drop.any():
            lab, n = _label(dep & ~drop)
    out = []
    if n == 0:
        return out, []
    stats = {"hollows": int(n), "filled": 0, "skipped": {}}
    idx = np.flatnonzero(lab.ravel())
    labs = lab.ravel()[idx]
    order = np.argsort(labs, kind="stable"); idx = idx[order]; labs = labs[order]
    cut = np.flatnonzero(np.r_[True, labs[1:] != labs[:-1]])
    comp_level = {}
    for s0, s1 in zip(cut, np.r_[cut[1:], len(idx)]):
        k = int(labs[s0]); pix = idx[s0:s1]
        jj, ii = np.unravel_index(pix, T.shape)
        d_ = D[jj, ii]
        why = None
        area = len(pix) * res * res
        if d_.max() < min_depth:
            why = "shallow"
        elif area > max_area:
            why = "large"
        elif d_.max() > max_depth:
            why = "deep"
        if why is None:
            gp = ~np.isfinite(objhi[jj, ii])
            L = float(np.median(F[jj, ii][gp] if gp.any() else F[jj, ii]))
            # open side: rim pixels (next to the hollow, not a wall) with ground at the level
            rim = np.zeros(T.shape, bool)
            for a_, b_ in ((1, 0), (-1, 0), (0, 1), (0, -1)):
                rim[np.clip(jj + a_, 0, Hh - 1), np.clip(ii + b_, 0, Ww - 1)] = True
            rim &= (lab != k) & ~wallm
            rj, ri = np.nonzero(rim)
            if (np.abs(T[rj, ri] - L) < 0.15).sum() < 3:
                why = "closed"
        if why is None and oidx is not None:
            sub = np.linspace(0, len(pix) - 1, min(len(pix), 400)).astype(np.int64)
            Q = np.stack([GX[jj[sub], ii[sub]], GY[jj[sub], ii[sub]]], 1)
            # under a roof or a deck (head room over the level itself, not over the pit: a bench or a hedge standing
            # on the level does not count)
            ov = oidx.lowest_above(Q[:, 0], Q[:, 1], np.full(len(sub), L + 2.2), np.full(len(sub), L + 8.0))
            if np.isfinite(ov).mean() > 0.5:
                why = "covered"
        if why is None and oidx is not None:
            # a real sunken court or a stair well: object floors down in it
            fl = oidx.surface_top(Q, T[jj[sub], ii[sub]] - 0.3, np.full(len(sub), L - 0.15))
            if np.isfinite(fl).mean() > 0.25:
                why = "floored"
        if why is not None:
            stats["skipped"][why] = stats["skipped"].get(why, 0) + 1
            continue
        comp_level[k] = L
        stats.setdefault("list", []).append([round(float(GX[jj, ii].mean()), 1), round(float(GY[jj, ii].mean()), 1),
                                             round(area, 1), round(L, 2), round(float(d_.max()), 2)])
    # the walls around each accepted hollow: foot points whose front (30-90 cm out) lies in it
    if comp_level:
        for sgn in (1.0, -1.0):
            kq = np.zeros(len(P), np.int64)
            for dq in (0.9, 0.6, 0.3):                     # (the wall's own raster cell is no part of the hollow)
                Q = P + sgn * dq * nh
                qi = np.clip(np.rint((Q[:, 0] - x0) / res).astype(np.int64), 0, Ww - 1)
                qj = np.clip(np.rint((Q[:, 1] - y0) / res).astype(np.int64), 0, Hh - 1)
                kq = np.where(lab[qj, qi] > 0, lab[qj, qi], kq)
            for k, L in comp_level.items():
                sel = np.flatnonzero((kq == k) & (zt >= L - 0.2) & (zb <= L - min_depth))
                if not len(sel):
                    continue
                nn = sgn * nh[sel]
                # how far in: to where the hollow ends along the normal (a wall: 5 cm short of it; open ground: past it)
                dd = np.arange(0.25, 20.0, 0.25)
                R = P[sel][:, None, :] + dd[None, :, None] * nn[:, None, :]
                ri = np.clip(np.rint((R[..., 0] - x0) / res).astype(np.int64), 0, Ww - 1)
                rj = np.clip(np.rint((R[..., 1] - y0) / res).astype(np.int64), 0, Hh - 1)
                inside = lab[rj, ri] == k
                # out again after having been in (the first samples may still lie in the wall's own raster cell)
                was_in = np.maximum.accumulate(inside, axis=1)
                gone = ~inside & was_in
                first_out = np.where(gone.any(1), gone.argmax(1), len(dd) - 1)
                hitwall = wallm[rj[np.arange(len(sel)), first_out], ri[np.arange(len(sel)), first_out]]
                far = dd[first_out] + np.where(hitwall, -0.1, 0.5)
                # group by facing and line (one wall side), the band between its ends here
                ang = np.rint(np.degrees(np.arctan2(nn[:, 1], nn[:, 0]))).astype(np.int64)
                cc = np.rint((P[sel, 0] * nn[:, 0] + P[sel, 1] * nn[:, 1]) / 0.1).astype(np.int64)
                for key in set(zip(ang.tolist(), cc.tolist())):
                    m_ = (ang == key[0]) & (cc == key[1])
                    if m_.sum() < 2:
                        continue
                    Pk = P[sel][m_]; nk = nn[m_]
                    tt = -Pk[:, 0] * nk[:, 1] + Pk[:, 1] * nk[:, 0]
                    tdir = np.array([-nk[0, 1], nk[0, 0]])
                    ends = []
                    for e_, sg_ in ((int(tt.argmin()), -1.0), (int(tt.argmax()), 1.0)):
                        # on along the wall's line while the ground in front is still the hollow or open ground at
                        # its level (out to the plaza at an open side), never through a wall
                        ext = 0.15
                        for st in np.arange(0.25, 3.01, 0.25):
                            ok_ = True
                            for dq in (0.6, 0.9):
                                q = Pk[e_] + sg_ * st * tdir + dq * nk[0]
                                a_ = int(np.clip(np.rint((q[1] - y0) / res), 0, Hh - 1)); b_ = int(np.clip(np.rint((q[0] - x0) / res), 0, Ww - 1))
                                if wallm[a_, b_] or not (lab[a_, b_] == k or abs(T[a_, b_] - L) < 0.2):
                                    ok_ = False; break
                            if not ok_:
                                break
                            ext = st
                        ends.append(ext)
                    # the ends of the run are found on the raster: a little short of a perpendicular wall
                    out.append((Pk, nk, L, far[m_], float(tt.min()) - ends[0], float(tt.max()) + ends[1]))
        stats["filled"] = len(comp_level)
    # the grid cells lying wholly in an accepted hollow (corners and centre): any a wall's band does not reach (between
    # the objects standing in it) is filled on its own
    inner = []
    if comp_level:
        H1, W1 = g.shape[0] - 1, g.shape[1] - 1
        for k, L in comp_level.items():
            jj, ii = np.nonzero(lab == k)
            cx = GX[jj, ii]; cy = GY[jj, ii]
            ci = np.floor(cx - g[0, 0, 0]).astype(np.int64); cj = np.floor(cy - g[0, 0, 1]).astype(np.int64)
            for cj_, ci_ in set(zip(cj.tolist(), ci.tolist())):
                if not (0 <= cj_ < H1 and 0 <= ci_ < W1):
                    continue
                ok_ = True
                for fx, fy in ((0.02, 0.02), (0.98, 0.02), (0.02, 0.98), (0.98, 0.98), (0.5, 0.5), (0.5, 0.02), (0.02, 0.5), (0.98, 0.5), (0.5, 0.98)):
                    qx = g[cj_, ci_, 0] + fx; qy = g[cj_, ci_, 1] + fy
                    a_ = int(np.clip(np.rint((qy - y0) / res), 0, Hh - 1)); b_ = int(np.clip(np.rint((qx - x0) / res), 0, Ww - 1))
                    if lab[a_, b_] != k:
                        ok_ = False; break
                if ok_:
                    inner.append((cj_, ci_, L))
    stats["inner_cells"] = len(inner)
    if info is not None:
        info.update(stats)
    return out, inner


def fill_surface(g, feet, oidx, inb, skip, step_m=0.35, **kw):
    """the band cells and their exact triangles over terrain g. skip: (H, W) vertex mask where no band goes (under
    bridges, around stairs). Returns (cells (H-1, W-1) bool, dict(cell=(m,) flat cell index, tri=(m,3,3) metres,
    kind=(m,) 0 floor 1 face), info)."""
    from ground_repair import bilinear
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
    boxes = kw.pop("boxes", None) or []
    covered = kw.pop("covered", None)
    kw_hollows = kw.pop("hollows", True)
    _t, _r0, _r1 = wall_runs(P, nh)
    OK, SG, LV, MD, DS = barrier_bands(g, feet, oidx, inb, skip, step_m, wt=wt, short_run=(_r1 - _r0) < 3.0, **kw)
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
                            # the same wall: on its line (within 15 cm across it), and a level this point's face
                            # reaches. A crate's or a terrace wall's band 2 m away lifted a courtyard 2.5 m (m018)
                            if abs((P[o, 0] - P[k_, 0]) * nh[k_, 0] + (P[o, 1] - P[k_, 1]) * nh[k_, 1]) > 0.15:
                                continue
                            if not (zb[k_] - 0.5 <= LV[o] <= zt[k_] + 0.3):
                                continue
                            d2 = (P[o, 0] - P[k_, 0]) ** 2 + (P[o, 1] - P[k_, 1]) ** 2
                            if d2 < bd:
                                best, bd = o, d2
                if best >= 0:
                    add.append((k_, best))
            if add:
                # the copied band must end in ground of its level on this point's own side: the ground there comes up
                # to the level within the band's length (a wall whose upper end bounds a terrace gave its terrace
                # level to its lower end over a courtyard: m018)
                ka = np.array([a_ for a_, _ in add]); oa = np.array([b_ for _, b_ in add])
                fl = np.where((nh[oa, 0] * nh[ka, 0] + nh[oa, 1] * nh[ka, 1]) > 0, 1.0, -1.0)
                sv = SG[oa] * fl
                dd = np.arange(0.1, 13.6, 0.25)
                Q = P[ka][:, None, :] + (sv[:, None] * dd[None, :])[..., None] * nh[ka][:, None, :]
                hq = bilinear(g, np.clip(Q[..., 0], g[0, 0, 0], g[-1, -1, 0] - 1e-3).ravel(),
                              np.clip(Q[..., 1], g[0, 0, 1], g[-1, -1, 1] - 1e-3).ravel()).reshape(len(ka), len(dd))
                hq = np.where(dd[None, :] <= (DS[oa] + 1.0)[:, None], hq, -np.inf)
                good = hq.max(1) >= LV[oa] - 0.15
                add = [ad for ad, ok_ in zip(add, good) if ok_]
            for k_, o in add:
                sgn_flip = 1.0 if (nh[o, 0] * nh[k_, 0] + nh[o, 1] * nh[k_, 1]) > 0 else -1.0
                OK[k_] = True; SG[k_] = SG[o] * sgn_flip; LV[k_] = LV[o]; MD[k_] = MD[o]; DS[k_] = DS[o]
                buck.setdefault(tuple(key[k_]), []).append(k_)
    # fill boxes (config ground_repair.fill_boxes): an enclosure the source left without a floor (a walled planter
    # terrace open to a plaza on one side, m010): a band of the given level from its open side `a`-`b` straight in
    # (`inward`) to `depth`, cut exactly at its far wall and at both ends, so nothing shows outside its walls
    groups = []
    for bx in boxes:
        A_ = np.array(bx["a"], np.float64); B_ = np.array(bx["b"], np.float64); n_ = np.array(bx["inward"], np.float64)
        n_ /= np.linalg.norm(n_); L_ = float(np.hypot(*(B_ - A_)))
        k_ = max(int(np.ceil(L_ / 0.3)), 1)
        Pk = A_[None] + (B_ - A_)[None] * ((np.arange(k_) + 0.5) / k_)[:, None]
        ta, tb = -A_[0] * n_[1] + A_[1] * n_[0], -B_[0] * n_[1] + B_[1] * n_[0]
        groups.append((Pk, np.repeat(n_[None], k_, 0), float(bx["level"]), np.full(k_, float(bx["depth"]) - 0.05),
                       min(ta, tb) + 0.05, max(ta, tb) - 0.05))
    hinfo = {}
    hollow_cells = []
    if kw_hollows:
        hg, hollow_cells = walled_hollows(g, feet, inb, covered, oidx, wet_z=float(kw.get("wet_z", 433.0)), info=hinfo)
        groups += hg
    else:
        hollow_cells = []
    BOX = np.zeros(len(P), bool); DF = np.full(len(P), 1e6); BT = []; BXID = np.full(len(P), -1, np.int64)
    for Pk, nk, lev, dfk, t0_, t1_ in groups:
        k_ = len(Pk)
        P = np.concatenate([P, Pk]); zb = np.concatenate([zb, np.full(k_, lev - 3.0)]); zt = np.concatenate([zt, np.full(k_, lev)])
        nh = np.concatenate([nh, nk])
        OK = np.concatenate([OK, np.ones(k_, bool)]); SG = np.concatenate([SG, np.ones(k_)]); LV = np.concatenate([LV, np.full(k_, lev)])
        MD = np.concatenate([MD, np.ones(k_, np.int8)]); DS = np.concatenate([DS, dfk])
        BOX = np.concatenate([BOX, np.ones(k_, bool)]); DF = np.concatenate([DF, dfk])
        BXID = np.concatenate([BXID, np.full(k_, len(BT), np.int64)])
        BT.append((len(P) - k_, len(P), t0_, t1_))
    sel = np.flatnonzero(OK)
    # under an object's surface at about the level (paving, a plinth, a deck): the band 10 cm under it
    if oidx is not None and len(sel):
        Pm = P[sel] + (SG[sel] * DS[sel] * 0.5)[:, None] * nh[sel]
        lo = oidx.surface_top(Pm, LV[sel] - 0.12, LV[sel] + 0.3, lowest=True)
        cap = np.isfinite(lo) & (MD[sel] > 0)
        LV[sel[cap]] = np.minimum(LV[sel[cap]], lo[cap] - 0.02)     # flush under it (the level is often its top)
    # rasterize each band into cells: the barrier point nearest a cell gives it its band
    best = np.full((H - 1, W - 1), np.inf); owner = np.full((H - 1, W - 1), -1, np.int64)
    box_touch = {}
    for s in np.array_split(sel, max(1, len(sel) // 100000 + 1)):
        if not len(s):
            continue
        dmax = DS[s] + np.where(BOX[s], 0.05, 0.5)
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
                # (a band reaching the cell only from behind its own cut ranks after any band reaching it from the
                # front: a pedestal's band took the cells of the wall's band behind it and left the ramp, m011)
                dist = abs(d) + abs(off) + (5.0 if d < 0 else 0.0)
                # the highest walkway level reaching a cell wins it (a balustrade's walkway over a canal wall's
                # shelf); among the same level the nearest barrier
                score = -np.where(MD[sv] > 0, LV[sv], -100.0) * 100.0 + dist
                o_ = np.argsort(-score)                                    # the best written last
                ci, cj, sv, score = ci[o_], cj[o_], sv[o_], score[o_]
                upd = score < best[cj, ci]
                best[cj[upd], ci[upd]] = score[upd]
                owner[cj[upd], ci[upd]] = sv[upd]
                bm = BOX[sv]
                for a_, b_, c_ in zip(cj[bm].tolist(), ci[bm].tolist(), BXID[sv[bm]].tolist()):
                    box_touch.setdefault((a_, b_), set()).add(c_)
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
    boxc = (owner >= 0) & BOX[np.maximum(owner, 0)]
    cells &= (~sk & ib & ~flatc) | boxc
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
    # box bands keep their level to their exact cuts (no taper)
    boxv = np.zeros((H, W), bool)
    for j, i in zip(jj.tolist(), ii.tolist()):
        if BOX[owner[j, i]]:
            boxv[j:j + 2, i:i + 2] = True
    taper &= ~boxv
    Lv = np.where(taper, np.minimum(Lv, zt_), Lv)
    # each barrier point's wall run: the foot points on the same line (same facing, same offset) without a gap over
    # 0.6 m; the band's cut ends 20 cm past the run's ends (a planter's or a pier's cut no longer runs on through
    # open ground and leaves a pit beside it)
    T0 = np.full(len(P), -1e6); T1 = np.full(len(P), 1e6)
    if len(P):
        ang = np.degrees(np.arctan2(nh[:, 1], nh[:, 0]))
        cc = P[:, 0] * nh[:, 0] + P[:, 1] * nh[:, 1]
        tt = -P[:, 0] * nh[:, 1] + P[:, 1] * nh[:, 0]
        o = np.argsort(ang, kind="stable")
        g1 = np.zeros(len(P), np.int64); g1[o[1:]] = np.cumsum(np.diff(ang[o]) > 0.5)
        o = np.lexsort((cc, g1))
        nb = np.r_[True, (g1[o][1:] != g1[o][:-1]) | (np.diff(cc[o]) > 0.08)]
        g2 = np.zeros(len(P), np.int64); g2[o] = np.cumsum(nb) - 1
        o = np.lexsort((tt, g2))
        nb = np.r_[True, (g2[o][1:] != g2[o][:-1]) | (np.diff(tt[o]) > 0.6)]
        st_ = np.flatnonzero(nb); run = np.cumsum(nb) - 1
        rmin = np.minimum.reduceat(tt[o], st_); rmax = np.maximum.reduceat(tt[o], st_)
        # short runs only (a planter, a pier, a post: under 3 m): a long wall's cut stays endless, past its end the
        # ground behind it is a lower terrace or a ditch of its own (a terrace edge's end opened the courtyard below)
        short_ = (rmax - rmin) < 3.0
        # each end on its own: a wall going on along the same line keeps the cut going (a balustrade's rails between
        # posts, m016); a wall turning a corner there ends it (the jog of a retaining wall, m011); a free end stays
        # endless for a long wall (a terrace edge) and opens for a short barrier (a planter, m004)
        nr = len(st_)
        open0 = short_.copy(); open1 = short_.copy()
        first = o[st_]
        rn = nh[first]; rc = cc[first]
        key = {}
        kx = np.floor(P[:, 0]).astype(np.int64); ky = np.floor(P[:, 1]).astype(np.int64)
        for idx_, (a_, b_) in enumerate(zip(kx.tolist(), ky.tolist())):
            key.setdefault((a_, b_), []).append(idx_)
        runid = np.empty(len(P), np.int64); runid[o] = run
        rlen = rmax - rmin
        for r_ in range(nr):
            n_ = rn[r_]; tdir = np.array([-n_[1], n_[0]])
            for e_, (tend, sgn) in enumerate(((rmin[r_], -1.0), (rmax[r_], 1.0))):
                same = corner = False
                pe = rc[r_] * n_ + tend * tdir
                for step in (0.5, 1.0):
                    q = rc[r_] * n_ + (tend + sgn * step) * tdir
                    for a_ in (-1, 0, 1):
                        for b_ in (-1, 0, 1):
                            for k_ in key.get((int(np.floor(q[0])) + a_, int(np.floor(q[1])) + b_), ()):
                                if runid[k_] == r_:
                                    continue
                                dt_ = abs(nh[k_, 0] * n_[0] + nh[k_, 1] * n_[1])
                                d_ = P[k_] - q
                                if dt_ >= 0.85:
                                    if abs(d_[0] * n_[0] + d_[1] * n_[1]) < 0.25 and abs(d_[0] * tdir[0] + d_[1] * tdir[1]) < 0.6:
                                        same = True
                                elif rlen[runid[k_]] >= 3.0 and np.hypot(*(P[k_] - pe)) < 0.8:
                                    corner = True
                if same:
                    op = False
                elif corner:
                    op = True
                else:
                    op = bool(short_[r_])
                if e_ == 0:
                    open0[r_] = op
                else:
                    open1[r_] = op
        T0[o] = np.where(open0[run], rmin[run] - 0.2, -1e6); T1[o] = np.where(open1[run], rmax[run] + 0.2, 1e6)
    for k0_, k1_, t0_, t1_ in BT:
        T0[k0_:k1_] = t0_; T1[k0_:k1_] = t1_
    # one prm per box (its first point) for the cells two boxes share
    box_rep = {}
    for b_, (k0_, k1_, t0_, t1_) in enumerate(BT):
        o = k0_
        box_rep[b_] = (int(MD[o]), float(P[o, 0]), float(P[o, 1]), float(nh[o, 0]), float(nh[o, 1]), float(DF[o]), float(T0[o]), float(T1[o]), True)
    prm = {}
    for j, i in zip(jj.tolist(), ii.tolist()):
        o = owner[j, i]
        nx, ny = SG[o] * nh[o, 0], SG[o] * nh[o, 1]
        t0, t1 = (T0[o], T1[o]) if SG[o] > 0 else (-T1[o], -T0[o])
        prm[(j, i)] = (int(MD[o]), float(P[o, 0]), float(P[o, 1]), float(nx), float(ny), float(DF[o]), float(t0), float(t1), bool(BOX[o]))
        if BOX[o]:
            ex = tuple(box_rep[b_] for b_ in sorted(box_touch.get((j, i), ())) if b_ != BXID[o])
            if ex:
                prm[(j, i)] = prm[(j, i)] + (ex,)
    tris = []; kinds = []; cidx = []
    z = g[:, :, 2]

    def corner(j, i, lev=None):
        return (float(g[j, i, 0]), float(g[j, i, 1]), float(z[j, i]), float(Lv[j, i] if lev is None else lev))

    n_changed = 0
    for (j, i), p in prm.items():
        lev = float(LV[owner[j, i]] - 0.03) if p[8] else None              # a box: its own flat level
        cor = (corner(j, i, lev), corner(j, i + 1, lev), corner(j + 1, i + 1, lev), corner(j + 1, i, lev))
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
            "lower": int((OK & (MD < 0)).sum()), "cells": int(cells.sum()), "tris": int(len(tris)), "hollows": hinfo}
    return cells, fill, info
