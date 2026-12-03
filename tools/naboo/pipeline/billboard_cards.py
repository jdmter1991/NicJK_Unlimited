"""The backdrop trees and bushes as the light and shadow bakes need them.
  py billboard_cards.py <game_dir> <mapname> <export_dir> <out.cards>
The source scatters these over the terrain as fixed cards, each turned its own way about the vertical axis, and its
render shades the ground with them. The game turns every card towards the camera (animation type 6): in the world
file all vertices of a plant sit on its vertical axis and the offsets are in the second UV set, so their triangles
have no area and no bake sees them. This writes where every such vertex is in the source scene: plant base plus
the offset turned by the plant's own angle, which is looked up in the scatter export by the base position.
Reads  <game_dir>/maps/<mapname>.tworld, .tuv2   and   <export_dir>/dump/scatter/scatter.json, scatter_<n>.npy
Writes <out.cards>: "TBBC", version 1, count, then per vertex: index in the world's vertex array (uint32) and its
position in the mesh's own frame (3 floats). Readers: tools/bake_vertex_gi.cpp (<inputs>.cards), tools/shadow_raster.cpp."""
import sys, os, json, struct
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from audit_common import TWorld, UPM, ORG
game, mapname, ed, outp = sys.argv[1:5]
tw = TWorld(os.path.join(game, "maps", mapname + ".tworld"))
b = open(os.path.join(game, "maps", mapname + ".tuv2"), "rb").read()
assert b[:4] == b"TUV2"; n_ent = struct.unpack_from("<I", b, 8)[0]; o = 12; uv2 = {}
for _ in range(n_ent):
    mi, nv = struct.unpack_from("<II", b, o); o += 8
    uv2[mi] = np.frombuffer(b, "<f4", nv * 2, o).reshape(-1, 2); o += nv * 8
bill = np.array([((int(m["flags"]) >> 1) & 7) == 6 for m in tw.materials])
# every scattered plant of the export: base (game units) and angle about the vertical axis
S = json.load(open(os.path.join(ed, "dump", "scatter", "scatter.json")))["items"]
T = []; TH = []
for it in S:
    M = np.load(os.path.join(ed, "dump", "scatter", "scatter_%d.npy" % it["index"])).reshape(-1, 3, 4).astype(np.float64)
    T.append((M[:, :2, 3] - ORG[:2]) * UPM); TH.append(np.arctan2(M[:, 1, 0], M[:, 0, 0]))
T = np.concatenate(T); TH = np.concatenate(TH)
Q = 0.05
def key(xy):
    q = np.floor(xy / Q).astype(np.int64) + (1 << 24)
    return (q[:, 0] << 26) | q[:, 1]
kt = key(T); so = np.argsort(kt, kind="stable"); kt = kt[so]
first_inst = {}
for k in range(len(tw.inst)):
    first_inst.setdefault(int(tw.inst[k]["mesh"]), []).append(k)
out_i = []; out_p = []; stats = {"meshes": 0, "vertices": 0, "unmatched": 0, "placed_more_than_once": 0}
for mi, m in enumerate(tw.meshes):
    subs = [tw.subs[s] for s in range(int(m["lf"][0]), int(m["lf"][0]) + int(m["ln"][0])) if bill[int(tw.subs[s]["mat"])]]
    if not subs or mi not in uv2 or mi not in first_inst:
        continue
    if len(first_inst[mi]) != 1:
        stats["placed_more_than_once"] += 1; continue
    R, t = tw.matrix(first_inst[mi][0])
    assert np.allclose(R, np.eye(3), atol=1e-5), "a billboard chunk is expected to be placed without rotation"
    vid = np.unique(np.concatenate([np.asarray(tw.index[int(m["fi"]) + int(s["first"]): int(m["fi"]) + int(s["first"]) + int(s["num"])]) for s in subs]))
    vid = vid[vid < int(m["nv"])]
    loc = tw.verts[int(m["fv"]):int(m["fv"]) + int(m["nv"])]["xyz"][vid].astype(np.float64)
    base = loc[:, :2] + t[:2]; off = uv2[mi][vid].astype(np.float64)
    best = np.full(len(vid), -1, np.int64); bd = np.full(len(vid), 0.2)
    for dx in (-Q, 0.0, Q):
        for dy in (-Q, 0.0, Q):
            kq = key(base + [dx, dy]); p = np.minimum(np.searchsorted(kt, kq), len(kt) - 1)
            for step in range(3):                                   # a few plants may share a cell
                pp = np.minimum(p + step, len(kt) - 1); hit = kt[pp] == kq
                d = np.linalg.norm(T[so[pp]] - base, axis=1)
                good = hit & (d < bd); best[good] = so[pp][good]; bd[good] = d[good]
    ok = best >= 0
    stats["unmatched"] += int((~ok).sum())
    th = TH[best[ok]]; c, s_ = np.cos(th), np.sin(th)
    p3 = loc[ok].copy()
    p3[:, 0] += c * off[ok, 0] - s_ * off[ok, 1]; p3[:, 1] += s_ * off[ok, 0] + c * off[ok, 1]
    out_i.append((vid[ok] + int(m["fv"])).astype(np.uint32)); out_p.append(p3.astype(np.float32))
    stats["meshes"] += 1; stats["vertices"] += int(ok.sum())
# no camera-facing plants in this world (naboo_config.json billboards false): an empty file, so that no older one is used
I = np.concatenate(out_i) if out_i else np.zeros(0, np.uint32); P = np.concatenate(out_p) if out_p else np.zeros((0, 3), np.float32)
rec = np.zeros(len(I), dtype=[("i", "<u4"), ("p", "<f4", 3)]); rec["i"] = I; rec["p"] = P
with open(outp, "wb") as f:
    f.write(struct.pack("<4sII", b"TBBC", 1, len(rec))); f.write(rec.tobytes())
print(json.dumps(stats))
