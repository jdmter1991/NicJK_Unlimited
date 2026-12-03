"""Fidelity audit: is anything the source shows missing from the game, or the other way round?
  py audit_missing.py <blender_pass_dir> <cams.json> <game_dir> <mapname> <gi_inputs.txt> <out.json>
blender_pass_dir: EXR passes of the source from the cameras (Position, Normal, IndexOB) and object_index.json
(the scratch variant of tools/audit_light.py with LIGHT_MODE=...,obindex; the cameras come from the game's own
view positions, tools/cams_from_viewpos.py). The render includes what only shows in a render (terrain scatter, FX).
For every second pixel of every view a ray is traced from the camera through the game's world file
(build_tools/bake_vertex_gi.exe, GI_RAYS with GI_ALL_CAST: glass, water and decals included, leaf cards solid,
backdrop trees as the fixed cards of the source) and the distance to the first surface is compared with the
source's. Pixels the source's render fills with one object only (whole-number object index) are used.
  same            both meet a surface at the same distance (within 0.25 m or 4 %)
  source only     the source has something nearer, or the game has nothing there: listed by source object
  game only       the game has something nearer, or the source shows sky: listed by game material
Leaf cards are solid for the game's rays, so "game only" on cut-out materials is expected and listed apart."""
import sys, os, json, glob, struct, subprocess, collections, math
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from audit_common import TWorld, UPM, ORG
import exr_read
bd, camp, game, mapname, inputs, outp = sys.argv[1:7]
HERE = os.path.dirname(os.path.abspath(__file__))
C = json.load(open(camp)); cams = C["cams"]; hf = math.radians(float(C.get("hfov", 96.4)))
names = {int(k): v for k, v in json.load(open(os.path.join(bd, "object_index.json"))).items()}
tw = TWorld(os.path.join(game, "maps", mapname + ".tworld"))
E = sorted(glob.glob(os.path.join(bd, "*.exr"))); assert len(E) == len(cams)
STEP = 2; rays = []; meta = []
for vi, e in enumerate(E):
    c = exr_read.read(e); G = lambda n, ch: np.stack([c["ViewLayer.%s.%s" % (n, x)] for x in ch], -1).astype(np.float64)
    P = G("Position", "XYZ")[::STEP, ::STEP]; N = G("Normal", "XYZ")[::STEP, ::STEP]; ob = c["ViewLayer.Object Index.X"].astype(np.float64)[::STEP, ::STEP]
    H, W = c["ViewLayer.Object Index.X"].shape; cam = cams[vi]; yaw = math.radians(cam["yaw"])
    eye = np.array(cam["pos"], np.float64)                                   # game units
    jj, ii = np.mgrid[0:H:STEP, 0:W:STEP]
    x = (ii + 0.5) / W * 2 - 1; y = 1 - (jj + 0.5) / H * 2; t = math.tan(hf / 2)
    f = np.array([math.cos(yaw), math.sin(yaw), 0.0]); r = np.array([math.sin(yaw), -math.cos(yaw), 0.0]); u = np.array([0, 0, 1.0])
    d = f[None, None] + (x * t)[..., None] * r + (y * t * H / W)[..., None] * u; d /= np.linalg.norm(d, axis=2, keepdims=True)
    hit = np.abs(P).max(2) < 1e6
    Pu = (P - ORG) * UPM; dB = np.where(hit, np.linalg.norm(Pu - eye, axis=2), -1.0)
    if hit.sum() > 500:                                                       # the camera model against the source's own positions
        dd = (Pu - eye)[hit]; dd /= np.linalg.norm(dd, axis=1, keepdims=True)
        ang = np.degrees(np.arccos(np.clip((dd * d[hit]).sum(1), -1, 1)))
        if np.median(ang) > 0.6: print("view", cam["name"], "camera model off by %.2f degrees (median)" % np.median(ang))
    single = (np.abs(ob - np.round(ob)) < 0.02)
    rays.append(np.concatenate([np.broadcast_to(eye, d.shape), d], 2).reshape(-1, 6).astype("<f4"))
    meta.append((dB.reshape(-1), np.round(ob).astype(np.int64).reshape(-1), single.reshape(-1), np.linalg.norm(N, axis=2).reshape(-1), vi))
R = np.concatenate(rays); tmp = os.path.relpath(os.path.join(os.path.dirname(os.path.abspath(outp)), "_rays_missing")).replace(os.sep, "/")      # no spaces: the baker reads two words
open(tmp + ".bin", "wb").write(struct.pack("<I", len(R)) + R.tobytes())
env = dict(os.environ, GI_RAYS="%s %s" % (tmp + ".bin", tmp + ".out"), GI_RAYS_INFO="1", GI_ALL_CAST="1", GI_CUTOUT_OPAQUE="1")
rc = subprocess.run([os.path.join(HERE, "..", "build_tools", "bake_vertex_gi.exe"), os.path.join(game, "maps", mapname + ".tworld"), inputs, tmp + ".tgi", "64",
                     os.path.join(game, "maps", mapname + ".tsky")], env=env, capture_output=True, text=True)
assert rc.returncode == 0, rc.stdout[-400:]
O = np.fromfile(tmp + ".out", "<f4").reshape(-1, 3)
flags = tw.materials["flags"].astype(np.int64); cut = np.array([s.endswith("_c") for s in tw.shader])
tot = collections.Counter(); src_only = {}; game_only = {}; o = 0; per_view = []
for dB, ob, single, nl, vi in meta:
    n = len(dB); dG = O[o:o + n, 0].astype(np.float64); mesh = O[o:o + n, 1].astype(np.int64); mat = O[o:o + n, 2].astype(np.int64); o += n
    hb = dB >= 0; hg = dG >= 0
    tol = np.maximum(0.25 * UPM, 0.04 * np.maximum(dB, dG))
    use = single & (~hb | (nl > 0.9))
    same = use & hb & hg & (np.abs(dB - dG) <= tol)
    so = use & hb & (~hg | (dG - dB > tol))                 # the source has something nearer
    go = use & hg & (~hb | (dB - dG > tol))                 # the game has something nearer
    go_cut = go & cut[np.clip(mat, 0, len(cut) - 1)]
    tot["pixels used"] += int(use.sum()); tot["same"] += int(same.sum()); tot["source only"] += int(so.sum()); tot["game only"] += int((go & ~go_cut).sum()); tot["game only, leaf cards (expected)"] += int(go_cut.sum())
    tot["both sky"] += int((use & ~hb & ~hg).sum())
    per_view.append({"view": cams[vi]["name"], "source_only_share": round(float(so.sum() / max(use.sum(), 1)), 4), "game_only_share": round(float((go & ~go_cut).sum() / max(use.sum(), 1)), 4)})
    for k in np.unique(ob[so]):
        m = so & (ob == k); nm = names.get(int(k), "?").split(".")[0]
        e = src_only.setdefault(nm, {"pixels": 0, "views": set(), "dist": [], "game_has_nothing": 0})
        e["pixels"] += int(m.sum()); e["views"].add(cams[vi]["name"]); e["dist"] += (dB[m][:50] / UPM).tolist(); e["game_has_nothing"] += int((m & ~hg).sum())
    g2 = go & ~go_cut
    for k in np.unique(mat[g2]):
        m = g2 & (mat == k); nm = tw.shader[int(k)].split("/")[-1]
        e = game_only.setdefault(nm, {"pixels": 0, "views": set(), "dist": [], "source_shows_sky": 0})
        e["pixels"] += int(m.sum()); e["views"].add(cams[vi]["name"]); e["dist"] += (dG[m][:50] / UPM).tolist(); e["source_shows_sky"] += int((m & ~hb).sum())
def fin(d):
    out = []
    for k, e in sorted(d.items(), key=lambda kv: -kv[1]["pixels"]):
        e = dict(e); e["name"] = k; e["views"] = sorted(e["views"]); e["n_views"] = len(e["views"]); e["views"] = e["views"][:6]
        e["median_distance_m"] = round(float(np.median(e.pop("dist"))), 1) if e["dist"] else None
        out.append(e)
    return out
rep = {"totals": dict(tot), "shares": {k: round(v / max(tot["pixels used"], 1), 4) for k, v in tot.items() if k != "pixels used"}, "source_only": fin(src_only), "game_only": fin(game_only), "views": per_view}
json.dump(rep, open(outp, "w"), indent=1)
print(json.dumps({"totals": rep["totals"], "shares": rep["shares"]}, indent=1))
print("SOURCE ONLY (object, pixels, views, median distance m, of those with nothing at all in the game):")
for e in rep["source_only"][:45]: print("  %-52s %7d %4d %7s %7d" % (e["name"][:52], e["pixels"], e["n_views"], e["median_distance_m"], e["game_has_nothing"]))
print("GAME ONLY (material, pixels, views, median distance m, of those where the source shows sky):")
for e in rep["game_only"][:25]: print("  %-52s %7d %4d %7s %7d" % (e["name"][:52], e["pixels"], e["n_views"], e["median_distance_m"], e["source_shows_sky"]))
