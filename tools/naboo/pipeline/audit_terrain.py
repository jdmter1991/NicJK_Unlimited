"""Fidelity audit, terrain: the cooked terrain surface against the Blender terrain mesh.
  py audit_terrain.py <audit_blender_dir> <terrain geo key> <tworld> <dump terrain_grid.npz>
Vertices: Blender mesh against the dump grid. Surface: per cooked triangle of detail level 0, the height at the
middle of its long edge (the cell centre) against the height of the Blender cell there, split along Blender's own
diagonal (from its loop triangles)."""
import sys, os, re
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from audit_common import TWorld, UPM, ORG
adir, key, twp, gridp = sys.argv[1:5]
g = np.load(os.path.join(adir, "geo", key + ".npz")); P = g["pos"].astype(np.float64); tri = g["tri"]
grid = np.load(gridp)["grid"].astype(np.float64); N = grid.shape[0]
o = np.lexsort((P[:, 0], P[:, 1])); Ps = P[o].reshape(N, N, 3)
print("Blender vertices vs dump grid, max abs difference (m):", np.abs(Ps - grid).reshape(-1, 3).max(0))
rank = np.empty(len(P), np.int64); rank[o] = np.arange(len(P))
t = rank[tri]; iy = t // N; ix = t % N; cx = ix.min(1); cy = iy.min(1)
missing = 6 - ((ix - cx[:, None]) + 2 * (iy - cy[:, None])).sum(1)
ad = np.zeros((N - 1, N - 1), bool); ad[cy, cx] = np.isin(missing, (1, 2))
print("Blender cells split along (0,0)-(1,1):", int(ad.sum()), "of", (N - 1) ** 2)
h = grid[:, :, 2]; xs = grid[0, :, 0]; ys = grid[:, 0, 1]
bl = np.where(ad, (h[:-1, :-1] + h[1:, 1:]) / 2, (h[:-1, 1:] + h[1:, :-1]) / 2)
tw = TWorld(twp); D = []; n = 0
for k in range(len(tw.inst)):
    mi = int(tw.inst[k]["mesh"]); m = tw.meshes[mi]
    if not re.search(r"gt_\d+_\d+", tw.shader[tw.subs[m["lf"][0]]["mat"]]):
        continue
    R, tr_ = tw.matrix(k); v, tr, _ = tw.lod(mi, 0); p = (v["xyz"].astype(np.float64) @ R.T + tr_) / UPM + ORG
    q = p[tr]; e = q[:, [1, 2, 0]] - q; j = (e[:, :, :2] ** 2).sum(2).argmax(1); r = np.arange(len(q))
    mid = (q[r, j] + q[r, (j + 1) % 3]) / 2
    ci = np.clip(np.searchsorted(xs, mid[:, 0]) - 1, 0, N - 2); cj = np.clip(np.searchsorted(ys, mid[:, 1]) - 1, 0, N - 2)
    D.append(mid[:, 2] - bl[cj, ci]); n += 1
d = np.abs(np.concatenate(D))
print("tiles %d, cooked minus Blender height at cell centres (m): mean %.5f p95 %.5f p99 %.5f max %.4f; over 5 cm %.3f%%, over 25 cm %.3f%%"
      % (n, d.mean(), np.percentile(d, 95), np.percentile(d, 99), d.max(), 100 * (d > 0.05).mean(), 100 * (d > 0.25).mean()))
