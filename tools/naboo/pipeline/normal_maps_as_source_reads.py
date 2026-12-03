"""Normal maps that the source file reads with the sRGB colour setting, stored the way the source reads them.
  py normal_maps_as_source_reads.py <game_dir> <export_dir>
In the source .blend five normal maps that the game uses have their image set to "sRGB" instead of "Non-Color"
(found by tools/audit_texture_sources.py, export/audit/texcheck): Blender takes their red and green through the sRGB
curve before it builds the normal, so a flat texel (0.5, 0.5) becomes (0.21, 0.21) and every normal leans about
55 degrees. Bush leaves, tree trunks and stems and the canal boardwalk are shaded like that in the source render,
which costs them about 30 % of their light. The game reads normal maps as plain numbers, so this writes those maps
with red and green already taken through the curve; blue and alpha stay as they are.
Always starts from the exported source image (dump/textures_all or textures_pbr), so it can be run again. Then convert_textures_dds.py.
List: naboo_config.json "normal_maps_read_as_srgb" (image names without extension); an empty list restores the copies."""
import sys, os, json
import numpy as np
from PIL import Image
game, ed = sys.argv[1:3]
HERE = os.path.dirname(os.path.abspath(__file__))
cfg = json.load(open(os.path.join(HERE, "naboo_config.json"), encoding="utf-8"))
ALL = ["T_NAT_NAB_Bushes_Branches_01_NTS", "T_NAT_NAB_Trees_01_NOS", "T_NAT_NAB_VinesStemScan_01_NOS", "T_NAT_NAB_TreePoplarTrunkTiling_01_NOS", "T_BackdropCanalBoardWalk_01_NA"]
ON = set(n.lower() for n in cfg.get("normal_maps_read_as_srgb", ALL))
out = {}
for name in ALL:
    sp = next((q for q in (os.path.join(ed, "dump", d_, name + ".png") for d_ in ("textures_all", "textures_pbr", "textures", "extras")) if os.path.exists(q)), ""); gp = os.path.join(game, "textures", "naboo", name.lower() + ".png")
    if not os.path.exists(sp) or not os.path.exists(gp):
        out[name] = "missing"; continue
    a = np.asarray(Image.open(sp).convert("RGBA")).copy()
    if name.lower() in ON:
        c = a[..., :2].astype(np.float64) / 255.0
        lin = np.where(c <= 0.04045, c / 12.92, ((c + 0.055) / 1.055) ** 2.4)
        a[..., :2] = np.round(lin * 255.0).astype(np.uint8)
    cur = np.asarray(Image.open(gp).convert("RGBA"))
    if cur.shape != a.shape or not np.array_equal(cur, a):
        Image.fromarray(a).save(gp); out[name] = "written (%s)" % ("as the source reads it" if name.lower() in ON else "plain copy")
    else:
        out[name] = "up to date"
# A cut-out whose shape the source takes from another image than its colour texture: the canal boardwalk's fence is cut
# where the alpha of its _NA texture is over 0.5, while the game cuts by the colour texture's alpha (its smoothness,
# 12 % solid instead of 31 %). The game's colour texture gets that alpha. (The only such material in use.)
for base, other in cfg.get("cutout_alpha_from", {"T_BackdropCanalBoardWalk_01_CS": "T_BackdropCanalBoardWalk_01_NA"}).items():
    find = lambda n: next((q for q in (os.path.join(ed, "dump", d_, n + ".png") for d_ in ("textures_all", "textures_pbr", "textures", "extras")) if os.path.exists(q)), "")
    bp, op, gp = find(base), find(other), os.path.join(game, "textures", "naboo", base.lower() + ".png")
    if not (bp and op and os.path.exists(gp)):
        out[base] = "missing"; continue
    a = np.asarray(Image.open(bp).convert("RGBA")).copy(); al = Image.open(op).convert("RGBA").getchannel("A")
    if al.size != (a.shape[1], a.shape[0]):
        al = al.resize((a.shape[1], a.shape[0]), Image.BILINEAR)
    a[..., 3] = np.asarray(al)
    cur = np.asarray(Image.open(gp).convert("RGBA"))
    if cur.shape != a.shape or not np.array_equal(cur, a):
        Image.fromarray(a).save(gp); out[base] = "alpha taken from " + other
    else:
        out[base] = "up to date"
print(json.dumps(out))
