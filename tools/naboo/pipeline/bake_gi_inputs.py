"""Inputs of the bounce-light bake (tools/bake_vertex_gi.cpp): what each material of the cooked world reflects, and
the source scene's sky and sun.
  py bake_gi_inputs.py <game_dir> <mapname> <sky_probe.json> <out.txt>
Per material of maps/<mapname>.tworld: the mean colour of its texture in linear light (times the material tint),
the share of the texture that is opaque (cut-out leaves let most rays through) and whether it blocks light at all
(blended materials - glass, glow, decals, water - do not).
Sky and sun: tools/audit_sky_probe.py -> sky_probe.json (light on a white ball under the source's world and sun,
Cycles units: irradiance / pi, scene-linear).
Materials with a separate tiling colour layer (the renderer multiplies base x tile x 2) get the mean of that product.
Text file: 'sun dx dy dz r g b', 'sky' + 27 numbers (radiance, 9 SH coefficients x RGB, coefficient-major),
'bouncegain g', 'interior x0 y0 z0 x1 y1 z1' (units), 'skymap W H' + W*H*3 numbers (radiance by direction, rows from straight down to straight up, columns by azimuth
from -180 degrees), then one line per material: 'm r g b coverage casts'."""
import sys, os, json
import numpy as np
from PIL import Image
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from audit_common import TWorld
Image.MAX_IMAGE_PIXELS = None
game, mapname, probe, outp = sys.argv[1:5]
tw = TWorld(os.path.join(game, "maps", mapname + ".tworld")); P = json.load(open(probe))
CFG = json.load(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "naboo_config.json"), encoding="utf-8"))
# where a leaf texture counts as solid: the source cuts each at its own alpha, and the game's textures are scaled so
# that this cut-off lands on the 0.5 the game tests at (tools/convert_textures_dds.py, foliage_alpha_gain)
_GAIN = float(CFG.get("foliage_alpha_gain", 1.6)); _GAIN_O = {k.lower(): float(v) for k, v in CFG.get("foliage_alpha_gain_overrides", {}).items()}


def alpha_cut(path):
    return 127.5 / _GAIN_O.get(os.path.splitext(os.path.basename(path))[0].lower(), _GAIN)


# The source scene's height fog (naboo_config.json, source_fog): the sun reaches the ground through it, so its light
# is weaker by exp( -depth ) there (4.5 % at the map's zero height); the baker dims the sky's rays the same way and
# adds the fog's own glow to the indirect light (tools/bake_vertex_gi.cpp, 'fog')
FOG = CFG.get("source_fog"); fog_line = None; sun_keep = 1.0
if FOG:
    from audit_common import UPM, ORG
    import math
    A = float(FOG["density_at_0"]); K = float(FOG["falloff_per_m"]); bx = FOG["box_m"]
    sz = float(P["sun_dir"][2]) / math.sqrt(sum(float(v) ** 2 for v in P["sun_dir"]))
    sun_keep = math.exp(-A * math.exp(-K * ORG[2]) * (1.0 - math.exp(-K * (bx[5] - ORG[2]))) / (K * sz))
    col = [float(c) * float(FOG.get("glow_scale", 1.0)) for c in FOG["color"]]
    fog_line = "fog %.9g %.9g %.4f %.4f %.4f %s" % (A * math.exp(-K * ORG[2]) / UPM, K / UPM, col[0], col[1], col[2],
                                                    " ".join("%.1f" % ((bx[i] - ORG[i % 3]) * UPM) for i in range(6)))
# the tiling colour layer of each material, as the renderer gets it: maps/<mapname>.tpbr (12-byte header, per material
# 80 bytes of normal-map data, then 64 bytes texture name and two repeat counts; repeats of 254 / 255 are the ground
# codes, whose layer only varies the brightness around 1)
TILE = {}
_tp = os.path.join(game, "maps", mapname + ".tpbr")
if os.path.exists(_tp):
    _b = open(_tp, "rb").read()
    for _i in range(len(tw.shader)):
        _o = 12 + _i * 152 + 80
        _nm = _b[_o:_o + 64].split(b"\0")[0].decode("ascii"); _ru, _rv = np.frombuffer(_b, "<f4", 2, _o + 64)
        if _nm and _rv < 253.5:
            TILE[_i] = _nm
tile_mean = {}


def tile_colour(name):
    if name not in tile_mean:
        q = os.path.join(game, name + ".png")
        tile_mean[name] = (np.asarray(Image.open(q).convert("RGB").resize((32, 32), Image.BOX)).astype(np.float64) / 255.0).mean((0, 1)) if os.path.exists(q) else None
    return tile_mean[name]


td = game
lines = ["sun %s %s" % (" ".join("%.6f" % v for v in P["sun_dir"]), " ".join("%.6f" % (v * sun_keep) for v in P["sun_irradiance_over_pi"])),
         "sky " + " ".join("%.6f" % v for row in P["sky_radiance_sh"] for v in row)]
# Factors on the bake's two bounces, fitted against the source render's diffuse indirect pass at 50,000 matched
# points in four places (tools/fit_gi_gains.py, export/audit/gi_fit_m.json): the first bounce is right as it is
# (fit 1.00 - 1.02); the second stands in for every later one and needs 1.3 - 2.8 depending on the place, 2.0 matches
# the mean of the source's indirect light over all four (ratio 0.98 / 1.00 / 0.93 in red / green / blue).
# Fitted again with the source's fog, every plant as a blocker and the normal maps' share in the bake
# (export/audit/gi_fit_k.json, FIT_INPUTS set): the first bounce fits 1.08 - 1.13 in all four places, and with 1.10
# the second needs 1.80 for the mean (ratio 0.93 / 1.00 / 1.01).
lines.append("bouncegain %.3f" % float(P.get("bounce_gain", 1.10)))
lines.append("bouncegain2 %.3f" % float(P.get("bounce_gain2", 1.80)))
if fog_line:
    lines.append(fog_line)
# what the glossy layer keeps from the diffuse layer (measured in Blender, export/audit/diffcol_grid/fit.json), for
# roughness 0.7: light leaves a lit surface weaker at a glancing angle, which matters for what it throws on its neighbours
_dl = os.path.join(os.path.dirname(os.path.abspath(sys.argv[3])), "diffcol_grid", "fit.json")
if os.path.exists(_dl):
    import numpy as _np
    _D = json.load(open(_dl)); _R = _np.array(_D["roughness"]); _A = _np.array(_D["angles_deg"]); _T = _np.array(_D["E"])
    _col = _np.array([_np.interp(0.7, _R, _T[i]) for i in range(len(_A))]); _s = _np.sqrt(1 - _np.cos(_np.radians(_A)))
    lines.append("diffloss " + " ".join("%.4f" % min(max(float(_np.interp(x, _s, _col)), 0.0), 0.9) for x in _np.linspace(0, 0.96, 9)))
# declared interiors (the same boxes and margin as tools/bake_sky_occlusion.py): everything placed inside keeps the
# interior lighting, also a door or window frame that sees enough sky to pass as outdoors. The source scene itself
# is black in there: its interior lamps are switched off in the daylight setup.
_cfg = json.load(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "naboo_config.json"), encoding="utf-8"))
_sk = _cfg.get("sky_occlusion", {}); _mg = float(_sk.get("interior_margin", 120.0))
for _bx in _sk.get("interior_boxes_units", [_cfg.get("palace_interior_box_units", [-2600.0, 7800.0, 250.0, 3300.0, 13850.0, 1400.0])]):
    lines.append("interior %.1f %.1f %.1f %.1f %.1f %.1f" % (_bx[0] - _mg, _bx[1] - _mg, _bx[2] - _mg, _bx[3] + _mg, _bx[4] + _mg, _bx[5] + _mg))
if "sky_map" in P:
    lines.append("skymap %d %d " % tuple(P["sky_map_size"]) + " ".join("%.5f" % v for row in P["sky_map"] for px in row for v in px))
# What each material's normal map keeps of the light its surface gets from all round, shaded the way the source
# render shades it (Cycles): every texel takes the cosine on its own tilted normal, light comes only from the
# surface's own hemisphere, and the diffuse light is damped on texels tilted towards it (bump shadowing term:
# g = Ng.L / ( N.L * Ng.N ), factor -g^3 + g^2 + g below 1). By tilt this keeps 0.958 at 10 degrees, 0.895 at 20,
# 0.831 at 30; a material's value is the mean over its normal map's texels. The source render with and without its
# normal maps (export/audit/light_mix_*nonormal) differs by the same amounts: 0.90 - 0.93 at the canal balustrade
# (0.94 here), 0.98 - 1.00 on street paving. The baker applies it to the light it writes ('nmkeep' lines).
def _nm_table():
    rng = np.random.default_rng(3); u = rng.random(60000); v = rng.random(60000); r = np.sqrt(u); ph = 2 * np.pi * v
    L = np.stack([r * np.cos(ph), r * np.sin(ph), np.sqrt(1 - u)], 1)
    th = np.radians(np.arange(0.0, 90.0, 2.5)); out = []
    for t in th:
        n = np.array([np.sin(t), 0.0, np.cos(t)]); nl = L @ n; gl = L[:, 2]
        g = np.clip(gl / np.maximum(nl * n[2], 1e-9), 0, 1)
        out.append(float((np.maximum(nl, 0) * np.where(nl * n[2] <= gl, 1.0, -g ** 3 + g ** 2 + g) / np.maximum(gl, 1e-9)).mean()))
    return th, np.array(out)


NM_KEEP = {}
if CFG.get("normal_map_keep", True) and os.path.exists(_tp):
    _th, _tab = _nm_table(); _seen = {}
    for _i in range(len(tw.shader)):
        _nm = _b[12 + _i * 152:12 + _i * 152 + 64].split(b"\0")[0].decode("ascii")
        if not _nm or os.path.basename(_nm).startswith("gw_"):          # gw_*: the ground's blend weights, not a normal map
            continue
        if _nm not in _seen:
            _q = os.path.join(game, _nm + ".png"); _seen[_nm] = None
            if os.path.exists(_q):
                _im = Image.open(_q).convert("RGB")
                if max(_im.size) > 1024:
                    _im = _im.resize((min(_im.width, 1024), min(_im.height, 1024)), Image.NEAREST)      # texels as they are, no averaging
                _xy = np.asarray(_im, np.float64)[..., :2] / 255.0 * 2.0 - 1.0
                _z = np.sqrt(np.maximum(1.0 - (_xy ** 2).sum(2), 0.0))
                _seen[_nm] = float(np.interp(np.arccos(np.clip(_z, 0, 1)), _th, _tab).mean())
        if _seen[_nm] is not None and _seen[_nm] < 0.9995:
            NM_KEEP[_i] = max(_seen[_nm], 0.5)
tiled = 0
cache = {}; alpha_mean = {}; missing = 0; alb_all = []
MAPN = 96                      # side of the texture maps the baker gets (<out>.maps): solid share and colour by place
amap = {}; maps = []
for i, sh in enumerate(tw.shader):
    fl = int(tw.materials[i]["flags"]); tint = tw.materials[i]["tint"].astype(np.float64)
    base = sh.rsplit("_", 1)[0]; suffix = sh.rsplit("_", 1)[-1]
    p = os.path.join(td, base + ".png")
    if not os.path.exists(p):
        p = os.path.join(td, sh + ".png")
    if p not in cache:
        if os.path.exists(p):
            full = Image.open(p).convert("RGBA")
            im = np.asarray(full.resize((64, 64), Image.BOX)).astype(np.float64) / 255.0
            # opaque share at full resolution: a reduced copy averages thin leaves away
            alpha_mean[p] = float((np.asarray(full.getchannel("A").resize((min(full.width, 512), min(full.height, 512)), Image.NEAREST)) >= alpha_cut(p)).mean())
            cache[p] = im
            # the share of each map texel that is leaf (alpha above the source's cut-off): the chance to stop a ray there
            amap[p] = np.asarray(Image.fromarray(((np.asarray(full.getchannel("A")) >= alpha_cut(p)) * 255).astype(np.uint8)).resize((MAPN, MAPN), Image.BOX))
            cache[p + "|map"] = np.asarray(full.resize((MAPN, MAPN), Image.BOX)).astype(np.float64) / 255.0
        else:
            cache[p] = None
    im = cache[p]
    if im is None:
        missing += 1; rgb = np.array([0.35, 0.35, 0.35]); cov = 1.0
    else:
        cut = suffix in ("c", "ca")
        a = im[..., 3]; w = (a >= 0.5) if cut else np.ones_like(a, bool)
        cov = alpha_mean[p] if cut else 1.0
        c = im[..., :3][w] if w.any() else im[..., :3].reshape(-1, 3)
        tl = TILE.get(i)
        tc = tile_colour(tl) if tl else None
        if tc is not None:
            c = c * tc * 2.0; tiled += 1
        c = np.clip(c * tint, 0, 1)
        lin = np.where(c <= 0.04045, c / 12.92, ((c + 0.055) / 1.055) ** 2.4)
        rgb = lin.mean(0)
        # the same by place
        mc = cache[p + "|map"]; q = mc[..., :3] * (tc * 2.0 if tc is not None else 1.0)
        q = np.clip(q * tint, 0, 1); q = np.where(q <= 0.04045, q / 12.92, ((q + 0.055) / 1.055) ** 2.4)
        if cut:
            q = np.where((mc[..., 3:4] >= 0.25), q, rgb)       # nothing drawn there: the colour does not matter
            maps.append((i, 0, np.ascontiguousarray(amap[p], np.uint8).tobytes()))
        maps.append((i, 1, np.ascontiguousarray(q, "<f4").tobytes()))
    casts = 0 if (fl & 1) else 1
    anim = (fl >> 1) & 7
    if anim in (1, 4, 5):          # water, foam, glow
        casts = 0
    lines.append("m %.5f %.5f %.5f %.4f %d" % (rgb[0], rgb[1], rgb[2], cov, casts))
    if casts:
        alb_all.append(rgb)
lines += ["nmkeep %d %.4f" % kv for kv in sorted(NM_KEEP.items())]
open(outp, "w").write("\n".join(lines) + "\n")
import struct
# the source sky for reflections (maps/<mapname>.tenv, read by the renderer): its colour by height above the horizon,
# round the compass: at the horizon (0 - 15 degrees), part of the way up (30 - 50) and near straight up (70 - 90)
if "sky_map" in P:
    _W, _H = P["sky_map_size"]; _M = np.array(P["sky_map"], np.float64).reshape(_H, _W, 3)
    _el = (np.arange(_H) + 0.5) / _H * 180.0 - 90.0
    _band = lambda lo, hi: _M[(_el >= lo) & (_el < hi)].mean((0, 1))
    _env = np.concatenate([_band(0, 15), _band(30, 50), _band(70, 91), [float(np.sin(np.radians(40.0)))]])
    with open(os.path.join(game, "maps", mapname + ".tenv"), "wb") as f:
        f.write(struct.pack("<4sI10f", b"TENV", 1, *_env))
with open(outp + ".maps", "wb") as f:
    f.write(struct.pack("<4sII", b"GIMP", 1, len(maps)))
    for i, kind, data in maps:
        f.write(struct.pack("<4i", i, kind, MAPN, MAPN)); f.write(data)
alb_all = np.array(alb_all)
print(json.dumps({"materials": len(tw.shader), "normal_map_keep": {"materials": len(NM_KEEP), "mean": round(float(np.mean(list(NM_KEEP.values()) or [1.0])), 4), "min": round(float(min(list(NM_KEEP.values()) or [1.0])), 4)}, "textures_missing": missing, "casting": len(alb_all), "with_tiling_layer": tiled,
                  "mean_albedo_linear": [round(float(v), 3) for v in alb_all.mean(0)]}))
