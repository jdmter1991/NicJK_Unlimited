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
lines = ["sun %s %s" % (" ".join("%.6f" % v for v in P["sun_dir"]), " ".join("%.6f" % v for v in P["sun_irradiance_over_pi"])),
         "sky " + " ".join("%.6f" % v for row in P["sky_radiance_sh"] for v in row)]
# Bounce light the bake's two bounces miss (further bounces, light reflected off surfaces as highlights): the baked
# bounce came to 0.66 - 0.73 of the source render's diffuse indirect pass at 70,000 matched points
# (tools/audit_gi.py). 1.25 brings shaded walls and ground to within a few percent of the source's totals.
lines.append("bouncegain %.3f" % float(P.get("bounce_gain", 1.25)))
# declared interiors (the same boxes and margin as tools/bake_sky_occlusion.py): everything placed inside keeps the
# interior lighting, also a door or window frame that sees enough sky to pass as outdoors. The source scene itself
# is black in there: its interior lamps are switched off in the daylight setup.
_cfg = json.load(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "naboo_config.json"), encoding="utf-8"))
_sk = _cfg.get("sky_occlusion", {}); _mg = float(_sk.get("interior_margin", 120.0))
for _bx in _sk.get("interior_boxes_units", [_cfg.get("palace_interior_box_units", [-2600.0, 7800.0, 250.0, 3300.0, 13850.0, 1400.0])]):
    lines.append("interior %.1f %.1f %.1f %.1f %.1f %.1f" % (_bx[0] - _mg, _bx[1] - _mg, _bx[2] - _mg, _bx[3] + _mg, _bx[4] + _mg, _bx[5] + _mg))
if "sky_map" in P:
    lines.append("skymap %d %d " % tuple(P["sky_map_size"]) + " ".join("%.5f" % v for row in P["sky_map"] for px in row for v in px))
tiled = 0
cache = {}; alpha_mean = {}; missing = 0; alb_all = []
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
            alpha_mean[p] = float((np.asarray(full.getchannel("A").resize((min(full.width, 512), min(full.height, 512)), Image.NEAREST)) >= 128).mean())
            cache[p] = im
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
    casts = 0 if (fl & 1) else 1
    anim = (fl >> 1) & 7
    if anim in (1, 4, 5):          # water, foam, glow
        casts = 0
    lines.append("m %.5f %.5f %.5f %.4f %d" % (rgb[0], rgb[1], rgb[2], cov, casts))
    if casts:
        alb_all.append(rgb)
open(outp, "w").write("\n".join(lines) + "\n")
alb_all = np.array(alb_all)
print(json.dumps({"materials": len(tw.shader), "textures_missing": missing, "casting": len(alb_all), "with_tiling_layer": tiled,
                  "mean_albedo_linear": [round(float(v), 3) for v in alb_all.mean(0)]}))
