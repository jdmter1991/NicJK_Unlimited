"""How far a simplified detail level strays from the full mesh, as it shows on screen: silhouettes.
lod_badness(p0, t0, pk, tk, level) -> share of silhouette pixels that differ, worst of three views.
Both meshes are drawn as point samples of their surfaces into a grid seen along x, y and z. The grid is about as
fine as the mesh is on screen when the renderer switches to that level (level 1: 128 cells across, level 2: 64).
A cell counts as different when one mesh covers it and the other covers neither it nor a neighbour (one cell of
slack absorbs the sampling). Blender's Decimate tears meshes made of many thin loose shells (droid wrecks, chairs,
railings): limbs turn into shards and holes, which this catches and a triangle count does not."""
import numpy as np


def _samples(p, t, n, rng):
    a = p[t[:, 0]]; b = p[t[:, 1]]; c = p[t[:, 2]]
    area = np.linalg.norm(np.cross(b - a, c - a), axis=1)
    tot = float(area.sum())
    if tot <= 0.0:
        return p[np.unique(t)]
    k = rng.choice(len(t), n, p=area / tot)
    u = rng.random(n); v = rng.random(n); f = u + v > 1.0
    u[f] = 1.0 - u[f]; v[f] = 1.0 - v[f]
    return np.concatenate([a[k] + (b[k] - a[k]) * u[:, None] + (c[k] - a[k]) * v[:, None], p[np.unique(t)]])


def _mask(q, ax, lo, span, G):
    ij = np.clip(((np.delete(q, ax, 1) - np.delete(lo, ax)) / span * (G - 2)).astype(np.int64) + 1, 0, G - 1)
    m = np.zeros((G, G), bool); m[ij[:, 0], ij[:, 1]] = True
    return m


def _dil(m):
    d = m.copy()
    d[1:] |= m[:-1]; d[:-1] |= m[1:]; d[:, 1:] |= m[:, :-1]; d[:, :-1] |= m[:, 1:]
    d[1:, 1:] |= m[:-1, :-1]; d[:-1, :-1] |= m[1:, 1:]; d[1:, :-1] |= m[:-1, 1:]; d[:-1, 1:] |= m[1:, :-1]
    return d


def lod_badness(p0, t0, pk, tk, level, seed=1):
    if len(t0) == 0 or len(tk) == 0:
        return 1.0
    G = 128 if level == 1 else 64
    rng = np.random.default_rng(seed)
    p0 = np.asarray(p0, np.float64); pk = np.asarray(pk, np.float64)
    u0 = p0[np.unique(t0)]; lo = u0.min(0); span = max(float((u0.max(0) - lo).max()), 1e-6)
    n = G * G * 6
    s0 = _samples(p0, t0, n, rng); sk = _samples(pk, tk, n, rng)
    worst = 0.0
    for ax in range(3):
        A = _mask(s0, ax, lo, span, G); B = _mask(sk, ax, lo, span, G)
        bad = (A & ~_dil(B)).sum() + (B & ~_dil(A)).sum()
        worst = max(worst, bad / max(int(A.sum()), 1))
    return float(worst)
