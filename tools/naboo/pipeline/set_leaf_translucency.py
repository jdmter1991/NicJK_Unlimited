"""Mark the materials whose leaves let light through, in maps/<mapname>.tpbr (run after the cook, which writes that file).
  py set_leaf_translucency.py <game_dir> <mapname>
The source mixes 30 % of a translucent layer into its tree canopies, backdrop trees, ground leaves, twigs and
mesh grass (Mix Shader, factor 0.3, Principled + Translucent with the leaf's own colour): a leaf seen against the
sun still shows 30 % of the sunlight, a leaf lit from the viewer's side 70 %. Bushes, flowers and vines take the
factor from their NTS texture's blue channel instead, which comes out under 0.05 (the source reads that texture as
sRGB), so they stay as they are. The renderer reads flag 16 of a material's record (tr_tworld.cpp, tworld.frag).
Textures: naboo_config.json, "leaf_translucency_textures" (parts of shader names)."""
import sys, os, json, struct
game, mapname = sys.argv[1:3]
HERE = os.path.dirname(os.path.abspath(__file__))
cfg = json.load(open(os.path.join(HERE, "naboo_config.json"), encoding="utf-8"))
PAT = cfg.get("leaf_translucency_textures", ["tree_branches_0", "treepoplarbranch", "bg_tree", "groundleaves", "twigs_01", "groundbranches",
                                              "meshgrass", "groundflowers", "takodanabase_leav", "beachbase_veg"])
w = open(os.path.join(game, "maps", mapname + ".tworld"), "rb").read(112 + 80 * 4096)
nmat = struct.unpack_from("<I", w, 8)[0]
names = [w[112 + i * 80: 112 + i * 80 + 64].split(b"\0")[0].decode("ascii") for i in range(nmat)]
p = os.path.join(game, "maps", mapname + ".tpbr"); b = bytearray(open(p, "rb").read())
assert b[:4] == b"TPBR" and struct.unpack_from("<I", b, 8)[0] == nmat
n = 0
for i, s in enumerate(names):
    o = 12 + i * 152 + 76; fl = struct.unpack_from("<I", b, o)[0]
    want = any(k in s for k in PAT)
    new = (fl | 16) if want else (fl & ~16)
    n += want
    struct.pack_into("<I", b, o, new)
open(p, "wb").write(b)
print(json.dumps({"materials": nmat, "leaf_translucency": n}))
