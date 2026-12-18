# Remake the reduced detail levels (dump/meshes/<n>_lod1.npz, _lod2.npz) without holes and with the full mesh's shading.
#   py remake_lods.py <config.json> <dump dir> [mesh name ...]
# The source meshes keep a separate copy of a vertex on each side of a UV or shading seam. export_region.py's
# make_lods ran Blender's Decimate on that as it was: both copies were reduced on their own, the seams opened into
# cracks (367 of 601 meshes; the palace backdrop towers showed the sky through drum and dome from the loading-screen
# view) and the collapse bent the normals (dark patches on the domes). Here:
#   1. the copies are welded by position, so the reduction sees one closed surface;
#   2. build_tools/simplify_lod.exe (tools/simplify_lod.cpp) reduces it by quadric error half-edge collapses at the
#      same ratios as before (config lod.ratios / lod.min_tris), holding boundaries, sharp creases and material
#      borders, and refusing collapses that turn faces over: every kept corner is one of the source's own points;
#   3. each corner takes the source's own UV, normal and colour: from the same corner of the source triangle where it
#      did not move, otherwise from the source corner at that point in the same UV island as the source triangle
#      (corners joined through triangles, and at a point where they share UV and material). Only where the point is
#      not in that island: the source corner on the same surface (same material, similar normal) nearest in UV to
#      where the triangle's texture continues. (Taking the continued texture itself smeared it into streaks on the
#      domes: a point off the source triangle's plane can land on the line of its other two corners.)
# Without mesh names every mesh with levels is remade. The old files go to <dump dir>/meshes_lods_before_remake/ once.
import sys, os, json, shutil, subprocess, time, tempfile
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from lod_quality import lod_badness

cfg = json.load(open(sys.argv[1], encoding="utf-8"))
dump = sys.argv[2]
only = set(a for a in sys.argv[3:] if a != "--config")
# --config: the meshes named by the patterns in config lod.remake (the palace backdrop towers since beta 11, the
# flower pots, jars, pottery, planters and flower boxes since 2026-12-17); the other meshes keep their levels
PATTERNS = cfg.get("lod", {}).get("remake", []) if "--config" in sys.argv[3:] else []
if PATTERNS:
    import fnmatch
    _names = json.load(open(os.path.join(dump, "scene.json"), encoding="utf-8"))["meshes"].keys()
    only |= {n for n in _names if any(fnmatch.fnmatchcase(n, p) for p in PATTERNS)}
    if not only:
        print("no mesh matches", PATTERNS); sys.exit(0)
RATIOS = cfg.get("lod", {}).get("ratios", [0.3, 0.08])
MIN_TRIS = cfg.get("lod", {}).get("min_tris", [200, 1200])
WELD = float(os.environ.get("LOD_WELD", cfg.get("lod", {}).get("weld_m", 0.0001)))
FEATURE_W = float(os.environ.get("LOD_FEATURE_W", cfg.get("lod", {}).get("feature_weight", 10.0)))
HARD = int(os.environ.get("LOD_HARD", cfg.get("lod", {}).get("hard_features", 0)))
LOD_GATE = tuple(cfg.get("lod_quality_max", [0.01, 0.02]))       # as cook_v1.py
EXE = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "build_tools", "simplify_lod.exe")
scene_path = os.path.join(dump, "scene.json")
scene = json.load(open(scene_path, encoding="utf-8"))
md = os.path.join(dump, "meshes")
bak = os.path.join(dump, "meshes_lods_before_remake")
os.makedirs(bak, exist_ok=True)
tmp = tempfile.mkdtemp(prefix="lodremake_")


def open_edges(pos, tris):
    k = np.round(pos.astype(np.float64) * 1000).astype(np.int64)
    _, inv = np.unique(k, axis=0, return_inverse=True); t = inv.ravel()[tris]
    e = np.sort(np.concatenate([t[:, [0, 1]], t[:, [1, 2]], t[:, [2, 0]]]), 1)
    _, c = np.unique(e, axis=0, return_counts=True)
    return int((c == 1).sum())


def uv_seams(a, wid, tv, tl, tm):
    """welded vertex pairs (edges) whose faces on the two sides carry different UVs (or materials) at an end, and
    open edges"""
    if "uv0" not in a:
        return np.zeros((0, 2), np.int64)
    uv = np.round(a["uv0"].astype(np.float64) * 4096).astype(np.int64)
    rows = []
    for k in range(3):
        w0 = wid[tv[:, k]]; w1 = wid[tv[:, (k + 1) % 3]]
        l0 = tl[:, k]; l1 = tl[:, (k + 1) % 3]
        sw = w0 > w1
        lo = np.where(sw, w1, w0); hi = np.where(sw, w0, w1)
        llo = np.where(sw, l1, l0); lhi = np.where(sw, l0, l1)
        rows.append(np.stack([lo, hi, uv[llo, 0], uv[llo, 1], uv[lhi, 0], uv[lhi, 1], tm], 1))
    E = np.concatenate(rows)
    E = E[E[:, 0] != E[:, 1]]
    if len(E) == 0:
        return np.zeros((0, 2), np.int64)
    keys, inv = np.unique(E[:, :2], axis=0, return_inverse=True); inv = inv.ravel()
    _, vinv = np.unique(E[:, 2:], axis=0, return_inverse=True); vinv = vinv.ravel()
    lo_v = np.full(len(keys), np.iinfo(np.int64).max); hi_v = np.full(len(keys), -1)
    np.minimum.at(lo_v, inv, vinv); np.maximum.at(hi_v, inv, vinv)
    # open edges (one face) are held the same way: where two separate parts meet along their open edges, letting
    # one part's edge slide off opened a crack between them once the seams were held
    cnt = np.bincount(inv, minlength=len(keys))
    return keys[(lo_v != hi_v) | (cnt == 1)]


def remake(a, hold_seams=True):
    pos = a["pos"].astype(np.float64); tv = a["tri_verts"]; tl = a["tri_loops"]; tm = a["tri_mat"].astype(np.int32)
    lv = a["loop_vert"]; ln = a["loop_normal"]
    nT = len(tv)
    targets = [int(round(r * nT)) for li, r in enumerate(RATIOS) if nT >= MIN_TRIS[li]]
    if not targets:
        return []
    key = np.round(pos / WELD).astype(np.int64)
    _, wid, = np.unique(key, axis=0, return_inverse=True)[0:2]
    wid = wid.ravel()
    nW = int(wid.max()) + 1
    wpos = np.zeros((nW, 3)); wpos[wid] = pos
    tw = wid[tv].astype(np.int32)
    fi = os.path.join(tmp, "in.bin"); fo = os.path.join(tmp, "out.bin")
    with open(fi, "wb") as f:
        np.array([nW, nT, len(targets)] + targets, np.int32).tofile(f)
        wpos.astype(np.float32).tofile(f); tw.tofile(f); tm.tofile(f)
        seam = uv_seams(a, wid, tv, tl, tm) if hold_seams else np.zeros((0, 2), np.int64)
        np.array([len(seam)], np.int32).tofile(f); seam.astype(np.int32).tofile(f)
    r = subprocess.run([EXE, fi, fo, str(FEATURE_W), str(HARD)], capture_output=True, text=True)
    if r.returncode != 0:
        raise RuntimeError(r.stderr)
    if os.environ.get("LOD_DEBUG"):
        print("  ", r.stderr.strip(), "welded verts", nW, "tris", nT)
    raw = np.fromfile(fo, np.int32); off = 0; levels = []
    for _ in targets:
        n = int(raw[off]); off += 1
        T = raw[off:off + 3 * n].reshape(-1, 3); off += 3 * n
        S = raw[off:off + n]; off += n
        levels.append((T, S))
    # source corners by welded vertex, with their triangle's material
    loop_w = wid[lv]
    loop_mat = np.zeros(len(lv), np.int32); loop_mat[tl.ravel()] = np.repeat(tm, 3)
    order = np.argsort(loop_w, kind="stable"); starts = np.searchsorted(loop_w[order], np.arange(nW + 1))
    uvs = [a[k] for k in ("uv0", "uv1") if k in a]
    # UV islands of the source corners
    par = np.arange(len(lv))
    def find(x):
        r = x
        while par[r] != r:
            r = par[r]
        while par[x] != r:
            par[x], x = r, par[x]
        return r
    def union(x, y):
        rx, ry = find(x), find(y)
        if rx != ry:
            par[rx] = ry
    for t in tl:
        union(t[0], t[1]); union(t[0], t[2])
    if uvs:
        kq = np.round(uvs[0].astype(np.float64) * 4096).astype(np.int64)
        keyl = np.stack([loop_w, loop_mat, kq[:, 0], kq[:, 1]], 1)
        _, grp = np.unique(keyl, axis=0, return_inverse=True); grp = grp.ravel()
        first = {}
        for li_, g_ in enumerate(grp):
            if g_ in first:
                union(li_, first[g_])
            else:
                first[g_] = li_
    island = np.array([find(x) for x in range(len(lv))])
    col = a["color"] if "color" in a else None
    col_pt = col is not None and int(a["color_domain"][0]) == 0
    tri_n = np.cross(pos[tv[:, 1]] - pos[tv[:, 0]], pos[tv[:, 2]] - pos[tv[:, 0]])
    tri_n /= np.maximum(np.linalg.norm(tri_n, axis=1, keepdims=True), 1e-12)
    out = []
    for T, S in levels:
        if len(T) == 0:
            break
        used, newv = np.unique(T.ravel(), return_inverse=True)
        n = len(T)
        chosen = np.empty(3 * n, np.int64)          # source loop for each new corner, -1: extrapolated
        uv_ext = [np.zeros((3 * n, 2), np.float32) for _ in uvs]
        for t in range(n):
            s = S[t]; sw = tw[s]; sl = tl[s]
            A = pos[tv[s, 0]]; e1 = pos[tv[s, 1]] - A; e2 = pos[tv[s, 2]] - A
            d00 = e1 @ e1; d01 = e1 @ e2; d11 = e2 @ e2; den = d00 * d11 - d01 * d01
            for k in range(3):
                w = T[t, k]; c = 3 * t + k
                hit = np.where(sw == w)[0]
                if len(hit):
                    chosen[c] = sl[hit[0]]; continue
                # where the source triangle's texture continues to at this point
                p = wpos[w] - A; d20 = p @ e1; d21 = p @ e2
                if abs(den) > 1e-20:
                    b1 = (d11 * d20 - d01 * d21) / den; b2 = (d00 * d21 - d01 * d20) / den
                else:
                    b1 = b2 = 1.0 / 3.0
                bc = np.array([1 - b1 - b2, b1, b2])
                for ui, uv in enumerate(uvs):
                    uv_ext[ui][c] = bc @ uv[sl]
                cand = order[starts[w]:starts[w + 1]]
                same = cand[(island[cand] == island[sl[0]]) & (loop_mat[cand] == tm[s])]
                if len(same):
                    if len(same) > 1 and uvs:
                        same = same[np.argsort(np.linalg.norm(uvs[0][same] - uv_ext[0][c], axis=1))]
                    chosen[c] = same[0]; continue
                ok = cand[(loop_mat[cand] == tm[s]) & (ln[cand] @ tri_n[s] > 0.5)]
                if len(ok) == 0:
                    ok = cand[loop_mat[cand] == tm[s]]
                if len(ok) == 0 or not uvs:
                    chosen[c] = ok[0] if len(ok) else -1; continue
                dist = np.linalg.norm(uvs[0][ok] - uv_ext[0][c], axis=1)
                chosen[c] = ok[int(np.argmin(dist))]
        res = {"pos": wpos[used].astype(np.float32), "tri_verts": newv.reshape(-1, 3).astype(np.int32),
               "tri_loops": np.arange(3 * n, dtype=np.int32).reshape(-1, 3), "tri_mat": tm[S].astype(np.int16),
               "loop_vert": newv.astype(np.int32)}
        has = chosen >= 0; cl = np.where(has, chosen, 0)
        nrm = ln[cl].copy()
        if (~has).any():
            nrm[~has] = np.repeat(tri_n[S], 3, 0)[~has]
        res["loop_normal"] = nrm.astype(np.float32)
        for ui, uv in enumerate(uvs):
            u = uv[cl].copy(); u[~has] = uv_ext[ui][~has]
            res["uv%d" % ui] = u.astype(np.float32)
        if col is not None:
            if col_pt:
                first = np.zeros(nW, np.int64); first[wid[::-1]] = np.arange(len(wid))[::-1]
                res["color"] = col[first[used]]
            else:
                res["color"] = col[cl]
            res["color_domain"] = a["color_domain"]
        out.append(res)
    return out


t0 = time.time(); rep = {"meshes": 0, "lod_files": 0, "open_edges_before": 0, "open_edges_after": 0, "changed_counts": [], "failed": []}
for name, info in sorted(scene["meshes"].items()):
    if only and name not in only:
        continue
    if not info.get("lods"):
        continue
    stem = os.path.splitext(info["file"])[0]
    old = list(info["lods"])
    try:
        src_ = np.load(os.path.join(md, info["file"]))
        held = remake(src_, True)
        plain = remake(src_, False)
    except Exception as e_:
        rep["failed"].append([name, str(e_)[:200]]); continue
    # per level: the one with the seams held where its outline passes the cook's gate (tools/lod_quality.py, the
    # same test and limits cook_v1.py applies); otherwise the one without, if that passes; otherwise the closer one.
    # Holding every seam and open edge leaves fewer collapses to reach the same count: on seam-heavy meshes the
    # outline bent, the cook fell back to the full mesh for 101 + 144 levels (57 + 60 before) and the far views
    # drew 17.3 instead of 13.5 million triangles.
    p0_ = src_["pos"].astype(np.float64); t0_ = src_["tri_verts"]
    new = []
    for li in range(max(len(held), len(plain))):
        cands = [c[li] for c in (held, plain) if li < len(c)]
        bads = [lod_badness(p0_, t0_, c["pos"].astype(np.float64), c["tri_verts"], li + 1) for c in cands]
        ok = [k for k, b in enumerate(bads) if b <= LOD_GATE[li]]
        k = ok[0] if ok else int(np.argmin(bads))
        new.append(cands[k])
        rep.setdefault("chosen", {}).setdefault("level%d" % (li + 1), {"held": 0, "plain": 0, "neither_passes": 0})
        rep["chosen"]["level%d" % (li + 1)]["held" if (k == 0 and li < len(held)) else "plain"] += 1
        if not ok:
            rep["chosen"]["level%d" % (li + 1)]["neither_passes"] += 1
    ob = sum(open_edges(np.load(os.path.join(md, f))["pos"], np.load(os.path.join(md, f))["tri_verts"]) for f in old)
    files = []
    for li, a in enumerate(new):
        fn = "%s_lod%d.npz" % (stem, li + 1)
        p = os.path.join(md, fn)
        if os.path.exists(p) and not os.path.exists(os.path.join(bak, fn)):
            shutil.copy2(p, os.path.join(bak, fn))
        np.savez(p, **a); files.append(fn)
    for f in old:
        if f not in files and os.path.exists(os.path.join(md, f)):
            if not os.path.exists(os.path.join(bak, f)):
                shutil.copy2(os.path.join(md, f), os.path.join(bak, f))
            os.remove(os.path.join(md, f))
    oa = sum(open_edges(a["pos"], a["tri_verts"]) for a in new)
    if len(files) != len(old):
        rep["changed_counts"].append([name, len(old), len(files)])
    info["lods"] = files
    rep["meshes"] += 1; rep["lod_files"] += len(files); rep["open_edges_before"] += ob; rep["open_edges_after"] += oa
    if only or rep["meshes"] % 50 == 0:
        print("%-50s lods %d -> %d  tris %s  open edges %d -> %d  (%.0f s)" % (name[:50], len(old), len(files), [len(a["tri_verts"]) for a in new], ob, oa, time.time() - t0), flush=True)

if not os.path.exists(scene_path + ".before_lod_remake"):
    shutil.copy2(scene_path, scene_path + ".before_lod_remake")
json.dump(scene, open(scene_path, "w", encoding="utf-8"))
rep["seconds"] = round(time.time() - t0, 1)
json.dump(rep, open(os.path.join(dump, "remake_lods_report.json"), "w"), indent=1)
shutil.rmtree(tmp, ignore_errors=True)
print(json.dumps({k: v for k, v in rep.items() if k not in ("changed_counts", "failed")}), "failed:", len(rep["failed"]), "meshes whose number of levels changed:", len(rep["changed_counts"]))
