"""
glm_lod.py - rebuild the lower detail levels (LOD1-3) of a Ghoul2 player model (.glm).

LOD0 is never changed. Lower levels are made from LOD0 by half-edge collapses (quadric error metric): a vertex is
removed by moving it onto a neighbour, so every remaining vertex is an original one with its own position, normal,
UV and bone weights (skinning stays exactly valid). Vertices on texture seams and on surface borders are locked, so
no hole or crack can open between surfaces or along seams. Tag surfaces (names starting with '*', used for bolts)
and tiny surfaces are copied unchanged into every level. A good artist-made level is kept; only missing or broken
levels are generated.

  py glm_lod.py report <model.glm>                     print the current chain and what would be rebuilt
  py glm_lod.py build  <in.glm> <out.glm>              write a model with a proper 4-level chain

Targets (share of LOD0 triangles): LOD1 0.55, LOD2 0.28, LOD3 0.14, close to the stock models (kyle 65/28/15 %).
"""
import struct, sys, heapq, math
import numpy as np

TARGETS = [1.0, 0.55, 0.28, 0.14]
MIN_TRIS_TO_REDUCE = 8          # smaller surfaces are kept whole in every level
VERT_SIZE = 32                  # mdxmVertex_t
TC_SIZE = 8                     # mdxmVertexTexCoord_t
SURF_HDR = 40                   # mdxmSurface_t: 10 ints


# ---------------------------------------------------------------------------------------------------- file format
def parse(data):
    ident, ver = struct.unpack_from("<4si", data, 0)
    if ident != b"2LGM":
        raise ValueError("not a GLM file")
    numBones, numLODs, ofsLODs, numSurfaces, ofsHier, ofsEnd = struct.unpack_from("<6i", data, 140)
    names = []
    for s in range(numSurfaces):
        off = struct.unpack_from("<i", data, 164 + 4 * s)[0]
        p = 164 + off
        names.append(data[p:p + 64].split(b"\0")[0].decode("latin1").lower())
    lods = []
    p = ofsLODs
    for l in range(numLODs):
        lodEnd = struct.unpack_from("<i", data, p)[0]
        surfs = []
        for s in range(numSurfaces):
            so = struct.unpack_from("<i", data, p + 4 + 4 * s)[0]
            sp = p + 4 + so
            (sid, idx, ofsH, nv, ofsV, nt, ofsT, nb, ofsB, oe) = struct.unpack_from("<10i", data, sp)
            tris = np.frombuffer(data, dtype="<i4", count=nt * 3, offset=sp + ofsT).reshape(-1, 3).copy() if nt else np.zeros((0, 3), np.int32)
            verts = data[sp + ofsV: sp + ofsV + nv * VERT_SIZE]
            tcs = data[sp + ofsV + nv * VERT_SIZE: sp + ofsV + nv * (VERT_SIZE + TC_SIZE)]
            brefs = list(struct.unpack_from("<%di" % nb, data, sp + ofsB)) if nb else []
            surfs.append(dict(ident=sid, index=idx, nv=nv, tris=tris, verts=verts, tcs=tcs, brefs=brefs))
        lods.append(surfs)
        p += lodEnd
    return dict(prefix=data[:ofsLODs], numSurfaces=numSurfaces, names=names, lods=lods, ofsHier=ofsHier)


def write(g, lods):
    out = bytearray(g["prefix"])
    struct.pack_into("<i", out, 144, len(lods))           # numLODs
    for surfs in lods:
        lodStart = len(out)
        tableStart = lodStart + 4
        body = bytearray()
        offsets = []
        firstSurf = tableStart + 4 * g["numSurfaces"]
        for s in surfs:
            surfPos = firstSurf + len(body)
            offsets.append(surfPos - tableStart)
            nv = len(s["verts"]) // VERT_SIZE
            nt = len(s["tris"])
            ofsT = SURF_HDR
            ofsV = ofsT + nt * 12
            ofsB = ofsV + nv * (VERT_SIZE + TC_SIZE)
            end = ofsB + 4 * len(s["brefs"])
            hdr = struct.pack("<10i", s["ident"], s["index"], -surfPos, nv, ofsV, nt, ofsT, len(s["brefs"]), ofsB, end)
            body += hdr + np.asarray(s["tris"], dtype="<i4").tobytes() + s["verts"] + s["tcs"] + struct.pack("<%di" % len(s["brefs"]), *s["brefs"])
        out += struct.pack("<i", 4 + 4 * len(surfs) + len(body))   # ofsEnd: to the next LOD
        out += struct.pack("<%di" % len(offsets), *offsets)
        out += body
    struct.pack_into("<i", out, 160, len(out))             # ofsEnd of the file
    return bytes(out)


# ---------------------------------------------------------------------------------------------------- vertex data
def decode(s):
    n = s["nv"]
    v = np.frombuffer(s["verts"], dtype=np.uint8).reshape(n, VERT_SIZE)
    f = v[:, :24].copy().view("<f4").reshape(n, 6)
    normal, pos = f[:, :3], f[:, 3:6]
    packed = v[:, 24:28].copy().view("<u4").reshape(n)
    bw = v[:, 28:32]
    uv = np.frombuffer(s["tcs"], dtype="<f4").reshape(n, 2) if n else np.zeros((0, 2), np.float32)
    nb = max(1, len(s["brefs"]))
    W = np.zeros((n, nb), np.float32)
    for i in range(n):
        cnt = (int(packed[i]) >> 30) + 1
        tot = 0.0
        for w in range(cnt):
            bi = (int(packed[i]) >> (5 * w)) & 31
            if w == cnt - 1:
                wt = 1.0 - tot
            else:
                t = int(bw[i, w]) | ((int(packed[i]) >> (12 + w * 2)) & 0x300)
                wt = t / 1023.0
                tot += wt
            if bi < nb:
                W[i, bi] += wt
    return pos.astype(np.float64), normal, uv.astype(np.float64), W


def subset(s, keepTris):
    """A surface with only these triangles, its vertex list compacted to the vertices they use (records copied)."""
    if len(keepTris) == 0:
        return dict(s, tris=np.zeros((0, 3), np.int32), verts=b"", tcs=b"", nv=0)
    used = np.unique(keepTris)
    remap = -np.ones(s["nv"], np.int64)
    remap[used] = np.arange(len(used))
    v = np.frombuffer(s["verts"], dtype=np.uint8).reshape(s["nv"], VERT_SIZE)[used]
    t = np.frombuffer(s["tcs"], dtype=np.uint8).reshape(s["nv"], TC_SIZE)[used]
    return dict(s, tris=remap[keepTris].astype(np.int32), verts=v.tobytes(), tcs=t.tobytes(), nv=len(used))


# ---------------------------------------------------------------------------------------------------- simplifier
def simplify_levels(s, targets, sharedPositions=frozenset()):
    """Progressive half-edge collapse of one surface on its welded positions; returns one triangle array per share.

    A position may carry several vertices ("wedges": texture or hard-normal seams). Collapsing position A onto its
    neighbour B moves each of A's wedges onto a wedge of B that it shares a triangle with; the collapse is allowed only
    if every wedge of A has such a partner and no two map to the same one, so a seam is followed, never smeared. Border
    positions (an edge used by one triangle) move only along their border; positions that another surface also uses
    (where body parts meet) never move, so no crack opens between surfaces."""
    tris0 = s["tris"]
    m = len(tris0)
    if m < MIN_TRIS_TO_REDUCE:
        return [tris0.copy() for _ in targets]
    pos, normal, uv, W = decode(s)
    n = len(pos)
    key = {}
    weld = np.zeros(n, np.int64)
    for i in range(n):
        weld[i] = key.setdefault(pos[i].tobytes(), len(key))
    nw = len(key)
    wpos = np.zeros((nw, 3))
    wpos[weld] = pos
    wedges = [[] for _ in range(nw)]
    for i in range(n):
        wedges[weld[i]].append(i)
    locked = np.zeros(nw, bool)
    for k, w in key.items():
        if k in sharedPositions:
            locked[w] = True
    tris = [list(map(int, t)) for t in tris0]
    alive = [True] * m
    adj = [set() for _ in range(nw)]
    for ti, t in enumerate(tris):
        for v in t:
            adj[weld[v]].add(ti)
    ecount = {}
    for t in tris:
        for a, b in ((t[0], t[1]), (t[1], t[2]), (t[2], t[0])):
            wa, wb = weld[a], weld[b]
            e = (wa, wb) if wa < wb else (wb, wa)
            ecount[e] = ecount.get(e, 0) + 1
    border = np.zeros(nw, bool)
    borderEdges = set()
    for e, c in ecount.items():
        if c != 2:
            borderEdges.add(e)
            border[e[0]] = border[e[1]] = True
    Q = np.zeros((nw, 4, 4))
    for t in tris:
        p0, p1, p2 = wpos[weld[t[0]]], wpos[weld[t[1]]], wpos[weld[t[2]]]
        nn = np.cross(p1 - p0, p2 - p0)
        area = np.linalg.norm(nn)
        if area <= 1e-12:
            continue
        nn = nn / area
        pl = np.array([nn[0], nn[1], nn[2], -np.dot(nn, p0)])
        K = np.outer(pl, pl) * area
        for v in t:
            Q[weld[v]] += K
        # border edges: a plane through the edge, perpendicular to the face, keeps the outline
        for a, b in ((t[0], t[1]), (t[1], t[2]), (t[2], t[0])):
            wa, wb = weld[a], weld[b]
            if ((wa, wb) if wa < wb else (wb, wa)) in borderEdges:
                ed = wpos[wb] - wpos[wa]
                bn = np.cross(ed, nn)
                bl = np.linalg.norm(bn)
                if bl > 1e-12:
                    bn /= bl
                    bp = np.array([bn[0], bn[1], bn[2], -np.dot(bn, wpos[wa])])
                    KB = np.outer(bp, bp) * (np.dot(ed, ed) * 10.0)
                    Q[wa] += KB
                    Q[wb] += KB
    scale = float(np.ptp(pos, axis=0).max()) if n else 1.0
    uvScale = scale * scale * 0.05

    def wneigh(w):
        r = set()
        for ti in adj[w]:
            for v in tris[ti]:
                r.add(weld[v])
        r.discard(w)
        return r

    def wedge_map(A, B):
        """For each wedge of A in use: the wedge of B it shares a triangle with. None if the collapse would break a seam."""
        mp = {}
        for ti in adj[A]:
            t = tris[ti]
            bs = [v for v in t if weld[v] == B]
            for v in t:
                if weld[v] == A:
                    if bs:
                        if v in mp and mp[v] != bs[0]:
                            return None
                        mp[v] = bs[0]
                    else:
                        mp.setdefault(v, None)
        # a wedge with no triangle in common with B (flat-shaded parts: every corner has its own normal) may take the
        # wedge of B with the same texture position: only the hard normal edge softens, at a distance
        for a in [k for k, b in mp.items() if b is None]:
            cand = None
            for b in wedges[B]:
                if np.dot(uv[a] - uv[b], uv[a] - uv[b]) < 1e-6 and np.dot(normal[a], normal[b]) > 0.3:
                    cand = b
                    break
            if cand is None:
                return None
            mp[a] = cand
        # two wedges of A onto one of B would smear a texture seam (allowed when they differ only in their normal)
        seen = {}
        for a, b in mp.items():
            if b in seen and np.dot(uv[a] - uv[seen[b]], uv[a] - uv[seen[b]]) > 1e-6:
                return None
            seen[b] = a
        return mp

    def flips(A, B):
        for ti in adj[A]:
            t = tris[ti]
            ws = [weld[v] for v in t]
            if B in ws:
                continue
            a, b, c = (wpos[x] for x in ws)
            n0 = np.cross(b - a, c - a)
            a, b, c = (wpos[B] if x == A else wpos[x] for x in ws)
            n1 = np.cross(b - a, c - a)
            l0, l1 = np.linalg.norm(n0), np.linalg.norm(n1)
            if l1 < 1e-12 or np.dot(n0, n1) < 0.25 * l0 * l1:
                return True
        return False

    def best(A):
        if locked[A] or not adj[A]:
            return None
        bc, bB = None, None
        for B in wneigh(A):
            if border[A]:
                e = (A, B) if A < B else (B, A)
                if e not in borderEdges:
                    continue
            mp = wedge_map(A, B)
            if mp is None:
                continue
            hB = np.append(wpos[B], 1.0)
            c = float(hB @ (Q[A] + Q[B]) @ hB)
            el2 = float(np.dot(wpos[B] - wpos[A], wpos[B] - wpos[A]))
            for a, b in mp.items():
                c += float(np.abs(W[a] - W[b]).sum()) * el2 * 2.0
                c += float(np.dot(uv[a] - uv[b], uv[a] - uv[b])) * uvScale
            if bc is None or c < bc:
                bc, bB = c, B
        return (bc, bB) if bB is not None else None

    version = [0] * nw
    heap = []
    for A in range(nw):
        b = best(A)
        if b:
            heap.append((b[0], A, b[1], 0))
    heapq.heapify(heap)
    wAlive = [True] * nw
    count = m
    results = []
    for share in targets:
        goal = max(4, int(round(m * share)))
        while count > goal and heap:
            c, A, B, ver = heapq.heappop(heap)
            if ver != version[A] or not wAlive[A] or not wAlive[B] or B not in wneigh(A):
                continue
            mp = wedge_map(A, B)
            if mp is None or flips(A, B):
                version[A] += 1
                continue
            for ti in list(adj[A]):
                t = tris[ti]
                if any(weld[v] == B for v in t):
                    alive[ti] = False
                    count -= 1
                    for v in t:
                        adj[weld[v]].discard(ti)
                else:
                    tris[ti] = [mp[v] if weld[v] == A else v for v in t]
                    adj[B].add(ti)
            adj[A].clear()
            wAlive[A] = False
            Q[B] += Q[A]
            for x in wneigh(B) | {B}:
                version[x] += 1
                b = best(x)
                if b:
                    heapq.heappush(heap, (b[0], x, b[1], version[x]))
        results.append(np.array([tris[i] for i in range(m) if alive[i]], dtype=np.int32).reshape(-1, 3))
    return results


def simplify_levels_old(s, targets):
    """(first version: every seam vertex locked; kept for comparison)"""
    tris0 = s["tris"]
    m = len(tris0)
    if m < MIN_TRIS_TO_REDUCE:
        return [tris0.copy() for _ in targets]
    pos, normal, uv, W = decode(s)
    n = len(pos)
    # weld by exact position: seams (one position, several vertices) are locked
    key = {}
    weld = np.zeros(n, np.int64)
    for i in range(n):
        k = pos[i].tobytes()
        weld[i] = key.setdefault(k, len(key))
    groupCount = np.bincount(weld)
    locked = groupCount[weld] > 1
    # border edges (welded edge used by one triangle): both ends locked
    ecount = {}
    for t in tris0:
        for a, b in ((t[0], t[1]), (t[1], t[2]), (t[2], t[0])):
            wa, wb = weld[a], weld[b]
            e = (wa, wb) if wa < wb else (wb, wa)
            ecount[e] = ecount.get(e, 0) + 1
    lockedW = set()
    for e, c in ecount.items():
        if c != 2:
            lockedW.add(e[0]); lockedW.add(e[1])
    for i in range(n):
        if weld[i] in lockedW:
            locked[i] = True
    # quadrics
    Q = np.zeros((n, 4, 4))
    tris = [list(t) for t in tris0]
    alive = [True] * m
    adj = [set() for _ in range(n)]
    for ti, t in enumerate(tris):
        p0, p1, p2 = pos[t[0]], pos[t[1]], pos[t[2]]
        nn = np.cross(p1 - p0, p2 - p0)
        area = np.linalg.norm(nn)
        if area > 1e-12:
            nn = nn / area
            pl = np.array([nn[0], nn[1], nn[2], -np.dot(nn, p0)])
            K = np.outer(pl, pl) * area
            for v in t:
                Q[v] += K
        for v in t:
            adj[v].add(ti)
    scale = float(np.ptp(pos, axis=0).max()) if n else 1.0
    uvScale = scale * scale * 0.05

    def neighbours(v):
        r = set()
        for ti in adj[v]:
            r.update(tris[ti])
        r.discard(v)
        return r

    def flips(v, u):
        for ti in adj[v]:
            t = tris[ti]
            if u in t:
                continue
            a, b, c = (pos[x] for x in t)
            n0 = np.cross(b - a, c - a)
            t2 = [u if x == v else x for x in t]
            a, b, c = (pos[x] for x in t2)
            n1 = np.cross(b - a, c - a)
            l0, l1 = np.linalg.norm(n0), np.linalg.norm(n1)
            if l1 < 1e-12 or np.dot(n0, n1) < 0.25 * l0 * l1:
                return True
        return False

    def best(v):
        if locked[v]:
            return None
        bc, bu = None, None
        hv = np.append(pos[v], 1.0)
        for u in neighbours(v):
            hu = np.append(pos[u], 1.0)
            c = float(hu @ (Q[v] + Q[u]) @ hu)
            el2 = float(np.dot(pos[u] - pos[v], pos[u] - pos[v]))
            c += float(np.abs(W[v] - W[u]).sum()) * el2 * 2.0          # do not blend different skinning
            c += float(np.dot(uv[u] - uv[v], uv[u] - uv[v])) * uvScale   # texture stretch
            if bc is None or c < bc:
                bc, bu = c, u
        return (bc, bu) if bu is not None else None

    version = [0] * n
    heap = []
    for v in range(n):
        b = best(v)
        if b:
            heap.append((b[0], v, b[1], 0))
    heapq.heapify(heap)
    vAlive = [True] * n
    count = m
    results = []
    for share in targets:
        goal = max(4, int(round(m * share)))
        while count > goal and heap:
            c, v, u, ver = heapq.heappop(heap)
            if ver != version[v] or not vAlive[v] or not vAlive[u] or u not in neighbours(v):
                continue
            if flips(v, u):
                version[v] += 1     # try this vertex again later only if its neighbourhood changes
                continue
            # collapse v -> u
            for ti in list(adj[v]):
                t = tris[ti]
                if u in t:
                    alive[ti] = False
                    count -= 1
                    for x in t:
                        adj[x].discard(ti)
                else:
                    tris[ti] = [u if x == v else x for x in t]
                    adj[u].add(ti)
            adj[v].clear()
            vAlive[v] = False
            Q[u] += Q[v]
            touched = neighbours(u) | {u}
            for x in touched:
                version[x] += 1
                b = best(x)
                if b:
                    heapq.heappush(heap, (b[0], x, b[1], version[x]))
        results.append(np.array([tris[i] for i in range(m) if alive[i]], dtype=np.int32).reshape(-1, 3))
    return results


# ---------------------------------------------------------------------------------------------------- policy
def counts(g):
    out = []
    for surfs in g["lods"]:
        out.append(sum(len(s["tris"]) for s in surfs if not g["names"][s["index"]].startswith("*")))
    return out


def plan(g):
    """Which levels to keep (artist-made, good) and which to generate. Returns (keep list of LOD indices, shares to generate)."""
    c = counts(g)
    base = max(c[0], 1)
    r = [x / base for x in c]
    keep = [0]
    if len(c) >= 2 and 0.35 <= r[1] <= 0.78:
        keep.append(1)
        if len(c) >= 3 and r[2] <= r[1] * 0.8 and r[2] >= 0.12:
            keep.append(2)
            if len(c) >= 4 and r[3] <= r[2] * 0.85 and r[3] >= 0.05:
                keep.append(3)
    gen = []
    last = r[keep[-1]]
    for lvl in range(len(keep), 4):
        share = min(TARGETS[lvl], last * 0.55) if lvl > 1 else TARGETS[1]
        gen.append(share)
        last = share
    return keep, gen, r


def build(g):
    keep, gen, r = plan(g)
    lods = [g["lods"][k] for k in keep]
    if gen:
        # missing levels are made from the last good level (an artist's reduced level is a better start than LOD0),
        # each share relative to LOD0; a level that does not come out clearly smaller than the one before is dropped
        src = g["lods"][keep[-1]]
        srcShare = r[keep[-1]]
        rel = [x / srcShare for x in gen]
        newLevels = build_levels(g, src, rel)
        c0 = max(1, counts(g)[0])
        prev = sum(len(s["tris"]) for s in lods[-1] if not g["names"][s["index"]].startswith("*"))
        for L in newLevels:
            cnt = sum(len(s["tris"]) for s in L if not g["names"][s["index"]].startswith("*"))
            if cnt < prev * 0.85:
                lods.append(L)
                prev = cnt
    return lods, keep, gen, r


def build_levels(g, lod0, gen):
    if True:
        # positions used by more than one surface: where body parts and caps meet, never moved
        owners = {}
        for si, s in enumerate(lod0):
            if s["nv"] and not g["names"][s["index"]].startswith("*"):
                pos = decode(s)[0]
                for p in pos:
                    owners.setdefault(p.tobytes(), set()).add(si)
        shared = frozenset(k for k, v in owners.items() if len(v) > 1)
        newLevels = [[] for _ in gen]
        for s in lod0:
            name = g["names"][s["index"]]
            if name.startswith("*") or len(s["tris"]) < MIN_TRIS_TO_REDUCE:
                for L in newLevels:
                    L.append(dict(s))
                continue
            levels = simplify_levels(s, gen, shared)
            for L, t in zip(newLevels, levels):
                L.append(subset(s, t))
    return newLevels


def main():
    if len(sys.argv) < 3:
        print(__doc__); return
    data = open(sys.argv[2], "rb").read()
    g = parse(data)
    keep, gen, r = plan(g)
    print("current levels:", len(r), "triangles", counts(g), "shares", " ".join("%.2f" % x for x in r))
    print("keep", keep, "generate shares", " ".join("%.2f" % x for x in gen) if gen else "none")
    if sys.argv[1] == "build":
        lods, keep, gen, r = build(g)
        out = write(g, lods)
        g2 = parse(out)
        print("written levels:", len(g2["lods"]), "triangles", counts(g2))
        # LOD0 must be byte-identical in content
        for a, b in zip(g["lods"][0], g2["lods"][0]):
            assert a["verts"] == b["verts"] and a["tcs"] == b["tcs"] and np.array_equal(a["tris"], b["tris"]) and a["brefs"] == b["brefs"]
        open(sys.argv[3], "wb").write(out)
        print("ok:", sys.argv[3], len(out), "bytes")


if __name__ == "__main__":
    main()
