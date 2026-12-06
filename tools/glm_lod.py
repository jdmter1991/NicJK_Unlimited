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
def simplify_levels(s, targets):
    """Progressive half-edge collapse of one surface; returns one triangle array per target share."""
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
        lod0 = g["lods"][0]
        newLevels = [[] for _ in gen]
        for s in lod0:
            name = g["names"][s["index"]]
            if name.startswith("*") or len(s["tris"]) < MIN_TRIS_TO_REDUCE:
                for L in newLevels:
                    L.append(dict(s))
                continue
            levels = simplify_levels(s, gen)
            for L, t in zip(newLevels, levels):
                L.append(subset(s, t))
        lods += newLevels
    return lods, keep, gen, r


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
