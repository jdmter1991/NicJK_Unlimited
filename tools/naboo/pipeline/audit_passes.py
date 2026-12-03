"""Fidelity audit of one object family, per pixel: the game's comparison views against the source render's passes.
  py audit_passes.py <tworld> <light_dir> <ref_dir> <out.json> <mesh,mesh,...> name=<shots_dir> [name=<shots_dir> ...]
light_dir: EXR passes of tools/audit_light.py (position, normal, diffuse colour, direct and indirect
diffuse light); ref_dir: the source's finished renders of tools/render_ref.py for the same cameras, in the same order.
Shot sets (tools/audit_shots.sh, same cameras, 1920 x 1080), by name:
  alb*    r_tworldView 1: surface colour, display-encoded        against the diffuse colour pass
  light*  r_tworldView 2: sqrt( light / 4 )                      against direct + indirect diffuse light
  final*  the finished picture (r_bloom 0)                       against the source's finished render
Only pixels of the given cooked meshes count: a pixel belongs when the source's position pass lies within 3 cm of
one of the mesh's placed vertices with an agreeing normal, and so do its 8 neighbours (edges are left out: the two
cameras agree to about a pixel). Before comparing, each shot is shifted by the whole-pixel offset (up to 8 pixels of the pass resolution) that
fits the colour view best. Sunlit / shaded = the source's direct diffuse light above / below 0.05."""
import sys, os, glob, json
import numpy as np
from PIL import Image
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from audit_common import TWorld, UPM, ORG
import exr_read

twp, ldir, rdir, outp, meshes = sys.argv[1:6]
sets = dict(a.split("=", 1) for a in sys.argv[6:])
meshes = [int(x) for x in meshes.split(",")]
tw = TWorld(twp)
enc = lambda c: np.where(c <= 0.0031308, c * 12.92, 1.055 * np.power(np.maximum(c, 1e-8), 1 / 2.4) - 0.055)
dec = lambda c: np.where(c <= 0.04045, c / 12.92, np.power((c + 0.055) / 1.055, 2.4))
files = sorted(glob.glob(os.path.join(ldir, "*.exr"))); refs = sorted(glob.glob(os.path.join(rdir, "*.png")))
P = []; N = []
for k in np.nonzero(np.isin(tw.inst["mesh"], meshes))[0]:
    m = tw.meshes[int(tw.inst[k]["mesh"])]; R, t = tw.matrix(k)
    v = tw.verts[int(m["fv"]):int(m["fv"]) + int(m["nv"])]
    P.append(v["xyz"].astype(np.float64) @ R.T + t); N.append(v["n"].astype(np.float64) @ R.T)
P = np.concatenate(P) / UPM + ORG; N = np.concatenate(N); N /= np.maximum(np.linalg.norm(N, axis=1, keepdims=True), 1e-9)
CELL = 0.06
key = lambda p: ((np.floor(p[:, 0] / CELL).astype(np.int64) + (1 << 20)) << 42) | ((np.floor(p[:, 1] / CELL).astype(np.int64) + (1 << 20)) << 21) | (np.floor(p[:, 2] / CELL).astype(np.int64) + (1 << 20))


SIZE = [960, 540]


def shot(d, i):
    f = sorted(glob.glob(os.path.join(d, "*.jpg")))[i]
    im = Image.open(f).convert("RGB")
    return np.asarray(im.resize(tuple(SIZE), Image.BOX)).astype(np.float64) / 255.0


def shift(a, dx, dy):
    return np.roll(np.roll(a, dy, 0), dx, 1)


rep = {"cameras": []}
tot = {}
for ci, f in enumerate(files):
    c = exr_read.read(f); g = lambda n, ch: np.stack([c["ViewLayer.%s.%s" % (n, x)] for x in ch], -1).astype(np.float64)
    pos = g("Position", "XYZ"); nr = g("Normal", "XYZ"); dc = g("Diffuse Color", "RGB"); dd = g("Diffuse Direct", "RGB"); di = g("Diffuse Indirect", "RGB")
    H, W = pos.shape[:2]; SIZE[:] = [W, H]
    flat = pos.reshape(-1, 3); ok = np.abs(flat).max(1) < 1e6
    # near vertices: the mesh's vertices in the cameras' surroundings, hashed on a 6 cm lattice; 27 cells per pixel
    cam = np.median(flat[ok], 0)
    sel = np.linalg.norm(P - cam, axis=1) < 60.0
    Ps, Ns = P[sel], N[sel]
    kv = key(Ps); so = np.argsort(kv, kind="stable"); kv = kv[so]; Ps = Ps[so]; Ns = Ns[so]
    best = np.full(len(flat), 1e9)
    for ox in (-1, 0, 1):
        for oy in (-1, 0, 1):
            for oz in (-1, 0, 1):
                kp = key(flat + np.array([ox, oy, oz]) * CELL); a = np.searchsorted(kv, kp); b = np.searchsorted(kv, kp, "right")
                for j in range(12):
                    ix = a + j; m = (ix < b) & ok
                    if not m.any():
                        break
                    d = np.linalg.norm(Ps[ix[m]] - flat[m], axis=1); nd = (Ns[ix[m]] * nr.reshape(-1, 3)[m]).sum(1)
                    d = np.where(nd > 0.8, d, 1e9); w = np.nonzero(m)[0]; best[w] = np.minimum(best[w], d)
    # between vertices the surface is flat: accept pixels up to 12 cm from a vertex, then keep interior pixels only
    mask = (best < 0.12).reshape(H, W)
    inner = mask.copy()
    for dx in (-1, 0, 1):
        for dy in (-1, 0, 1):
            inner &= shift(mask, dx, dy)
    cr = {"camera": os.path.basename(f), "pixels": int(inner.sum())}
    if inner.sum() < 300:
        rep["cameras"].append(cr); continue
    sun = inner & (dd.mean(-1) > 0.05); shade = inner & ~(dd.mean(-1) > 0.05)
    # whole-pixel offset between the two cameras, from the colour view
    off = (0, 0)
    an = next((n for n in sets if n.startswith("alb")), None)
    if an:
        A = shot(sets[an], ci); tgt = enc(np.clip(dc, 0, 1)); bestv = 1e9
        for dx in range(-8, 9):
            for dy in range(-8, 9):
                v = np.abs(shift(A, dx, dy) - tgt)[inner].mean()
                if v < bestv:
                    bestv = v; off = (dx, dy)
    cr["offset_px"] = list(off)
    for n, d in sets.items():
        S = shift(shot(d, ci), *off)
        if n.startswith("alb"):
            src = np.clip(dc, 0, None); gm = dec(S)
            e = {"source_linear_median": np.median(src[inner], 0), "game_linear_median": np.median(gm[inner], 0),
                 "ratio_of_medians": np.median(gm[inner], 0) / np.maximum(np.median(src[inner], 0), 1e-6),
                 "mean_abs_difference_255": float((np.abs(S - enc(np.clip(src, 0, 1)))[inner]).mean() * 255.0)}
        elif n.startswith("light"):
            src = dd + di; gm = S * S * 4.0; e = {}
            for nm, mk in (("sunlit", sun), ("shaded", shade)):
                if mk.sum() > 100:
                    e[nm] = {"pixels": int(mk.sum()), "source_median": np.median(src[mk], 0), "game_median": np.median(gm[mk], 0),
                             "ratio_of_medians": np.median(gm[mk], 0) / np.maximum(np.median(src[mk], 0), 1e-6),
                             "ratio_p10_p90_green": [float(np.percentile(gm[mk][:, 1] / np.maximum(src[mk][:, 1], 1e-4), q)) for q in (10, 90)]}
        else:
            R_ = np.asarray(Image.open(refs[ci]).convert("RGB").resize(tuple(SIZE), Image.BOX)).astype(np.float64) / 255.0; e = {}
            for nm, mk in (("all", inner), ("sunlit", sun), ("shaded", shade)):
                if mk.sum() > 100:
                    e[nm] = {"source_mean_255": R_[mk].mean(0) * 255.0, "game_mean_255": S[mk].mean(0) * 255.0, "mean_abs_difference_255": float(np.abs(S - R_)[mk].mean() * 255.0)}
        cr[n] = e
    rep["cameras"].append(cr)


def clean(o):
    if isinstance(o, dict):
        return {k: clean(v) for k, v in o.items()}
    if isinstance(o, np.ndarray):
        return [round(float(x), 3) for x in o.reshape(-1)]
    if isinstance(o, float):
        return round(o, 3)
    if isinstance(o, list):
        return [clean(x) for x in o]
    return o


rep = clean(rep)
json.dump(rep, open(outp, "w"), indent=1)
for cr in rep["cameras"]:
    print(cr["camera"], "pixels", cr["pixels"], "offset", cr.get("offset_px"))
    for n in sets:
        if n in cr:
            print("  ", n, json.dumps(cr[n]))
