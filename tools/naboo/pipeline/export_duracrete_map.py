"""A version of the cooked world as an ordinary Quake 3 map for the Duracrete compiler (q3map2): a .map of
misc_model entities, the models as .obj, and shaders - to compare the two ways of building a map.
  py export_duracrete_map.py <game_dir> <mapname> <out_mod_dir> <out_mapname> <cx> <cy> <inner_radius> <outer_radius>
      [--outer-level 2] [--cell 1024]
Placements whose centre lies within inner_radius (units) of (cx, cy) are written at full detail; those out to
outer_radius at the detail level --outer-level (0 - 2); the rest is left out. A BSP has one fixed copy of every
triangle: no instancing and no detail levels, so every placement is written out where it stands.

Output in <out_mod_dir>:
  maps/<out_mapname>.map                       worldspawn (sky box, a floor to stand on, sun), one misc_model per cell
  models/<out_mapname>/c_<i>_<j>[_n].obj + .mtl  triangles of that cell, by material (y up, -z forward, as Duracrete reads .obj)
  shaders/<out_mapname>.shader                 textures/nd/<name>: the same images, lit per vertex by the compiler
The images themselves are not copied: the shaders name the cooked world's own textures (textures/naboo/...), so the
mod folder must be searched together with the one that holds them.
What cannot be carried over is listed in the report this prints: blended ground layers, normal maps and the
material values that go with them, animated foliage and cloth, water, glow, the baked lighting."""
import sys, os, json, math, struct
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from audit_common import TWorld, CFG

game, mapname, out_mod, out_name = sys.argv[1:5]
cx, cy, r_in, r_out = (float(v) for v in sys.argv[5:9])
opt = sys.argv[9:]
outer_level = int(opt[opt.index("--outer-level") + 1]) if "--outer-level" in opt else 2
CELL = float(opt[opt.index("--cell") + 1]) if "--cell" in opt else 1024.0
MAXV = 60000                                # vertices per .obj: keeps the importer's meshes small
tw = TWorld(os.path.join(game, "maps", mapname + ".tworld"))
tpbr = open(os.path.join(game, "maps", mapname + ".tpbr"), "rb").read()
TILE = {}
for i in range(len(tw.shader)):
    o = 12 + i * 152 + 80
    nm = tpbr[o:o + 64].split(b"\0")[0].decode("ascii"); ru, rv = np.frombuffer(tpbr, "<f4", 2, o + 64)
    if nm:
        TILE[i] = (nm, float(ru), float(rv))
os.makedirs(os.path.join(out_mod, "maps"), exist_ok=True)
mdir = os.path.join(out_mod, "models", out_name); os.makedirs(mdir, exist_ok=True)
os.makedirs(os.path.join(out_mod, "shaders"), exist_ok=True)
for f in os.listdir(mdir):
    os.remove(os.path.join(mdir, f))

c = tw.inst["c"].astype(np.float64); d = np.hypot(c[:, 0] - cx, c[:, 1] - cy)
rad = tw.inst["r"].astype(np.float64)
cells = {}                                  # (i, j) -> material -> [positions, st, normals] lists
stats = {"placements_inner": 0, "placements_outer": 0, "triangles_inner": 0, "triangles_outer": 0, "left_out_blended_or_animated": 0}
used = set()
for k in np.argsort(d):
    if d[k] - min(rad[k], 4000.0) > r_out:
        continue
    inner = d[k] <= r_in
    mi = int(tw.inst[k]["mesh"]); m = tw.meshes[mi]
    lvl = 0 if inner else min(outer_level, int(m["nl"]) - 1)
    v, tr, mat = tw.lod(mi, lvl)
    if not len(tr):
        continue
    R, t = tw.matrix(k)
    P = v["xyz"].astype(np.float64) @ R.T + t
    N = v["n"].astype(np.float64) @ R.T
    N /= np.maximum(np.linalg.norm(N, axis=1, keepdims=True), 1e-9)
    ST = v["st"].astype(np.float64)
    ntri = 0
    for mm in np.unique(mat):
        fl = int(tw.materials[mm]["flags"])
        if fl & 1 or ((fl >> 1) & 7) in (1, 4, 5, 6):       # blended, water, foam, glow, camera-facing cards: no place in this comparison
            stats["left_out_blended_or_animated"] += int((mat == mm).sum()); continue
        q = tr[mat == mm]
        cen = P[q].mean(1)
        # a large mesh reaches far beyond its centre: only what lies inside the box around the area is written
        q = q[np.hypot(cen[:, 0] - cx, cen[:, 1] - cy) <= r_out + 1024.0]
        if not len(q):
            continue
        cen = P[q].mean(1)
        ci =np.floor(cen[:, 0] / CELL).astype(np.int64); cj = np.floor(cen[:, 1] / CELL).astype(np.int64)
        for key in set(zip(ci.tolist(), cj.tolist())):
            s = (ci == key[0]) & (cj == key[1]); qq = q[s]
            L = cells.setdefault(key, {}).setdefault(int(mm), [[], [], []])
            L[0].append(P[qq].reshape(-1, 3)); L[1].append(ST[qq].reshape(-1, 2)); L[2].append(N[qq].reshape(-1, 3))
        used.add(int(mm)); ntri += len(q)
    stats["placements_inner" if inner else "placements_outer"] += 1
    stats["triangles_inner" if inner else "triangles_outer"] += ntri

short = {}
def sname(mm):
    """textures/nd/<name>: under 64 characters, one per cooked material"""
    if mm not in short:
        short[mm] = "textures/nd/m%04d_%s" % (mm, os.path.basename(tw.shader[mm])[:40])
    return short[mm]

ents = []; n_obj = 0; zmin = 1e9; zmax = -1e9; nverts = 0
for (i, j), mats in sorted(cells.items()):
    org = np.array([(i + 0.5) * CELL, (j + 0.5) * CELL, 0.0])
    # split the cell into files of at most MAXV vertices
    parts = [[]]; cnt = 0
    for mm, (Pl, Sl, Nl) in sorted(mats.items()):
        P = np.concatenate(Pl); S = np.concatenate(Sl); N = np.concatenate(Nl)
        zmin = min(zmin, float(P[:, 2].min())); zmax = max(zmax, float(P[:, 2].max()))
        for a in range(0, len(P), MAXV):
            if cnt + min(MAXV, len(P) - a) > MAXV and parts[-1]:
                parts.append([]); cnt = 0
            parts[-1].append((mm, P[a:a + MAXV], S[a:a + MAXV], N[a:a + MAXV])); cnt += min(MAXV, len(P) - a)
    for pi, part in enumerate(parts):
        if not part:
            continue
        base = "c_%d_%d_%d" % (i, j, pi)
        with open(os.path.join(mdir, base + ".obj"), "w") as f, open(os.path.join(mdir, base + ".mtl"), "w") as g:
            f.write("mtllib %s.mtl\no %s\n" % (base, base)); vb = 1
            for mm, P, S, N in part:
                g.write("newmtl %s\n" % sname(mm))
                p = P - org
                # Quake x, y, z -> .obj x, z, -y (the compiler turns y up back into z up); v is counted from the bottom
                f.write("g m%d\nusemtl %s\n" % (mm, sname(mm)))
                f.write("".join("v %.3f %.3f %.3f\n" % (a[0], a[2], -a[1]) for a in p))
                f.write("".join("vt %.5f %.5f\n" % (a[0], 1.0 - a[1]) for a in S))
                f.write("".join("vn %.4f %.4f %.4f\n" % (a[0], a[2], -a[1]) for a in N))
                n = len(p) // 3
                idx = np.arange(n * 3).reshape(n, 3) + vb
                f.write("".join("f %d/%d/%d %d/%d/%d %d/%d/%d\n" % (a, a, a, b, b, b, c_, c_, c_) for a, b, c_ in idx))
                vb += len(p); nverts += len(p)
        ents.append('{\n"classname" "misc_model"\n"origin" "%.1f %.1f 0"\n"model" "models/%s/%s.obj"\n}\n' % (org[0], org[1], out_name, base))
        n_obj += 1

# ---- shaders: the cooked world's images, lit per vertex by the compiler; the tiling layer as a second stage
sun = CFG.get("light", {}); sd = sun.get("sun_dir", [0.756, 0.256, 0.603])
elev = math.degrees(math.asin(sd[2])); yaw = math.degrees(math.atan2(sd[1], sd[0]))
with open(os.path.join(out_mod, "shaders", out_name + ".shader"), "w") as f:
    f.write("// written by tools/export_duracrete_map.py: the Duracrete (q3map2) version of %s\n" % mapname)
    f.write("textures/nd/sky\n{\n\tqer_editorimage textures/naboo/gnd_flat\n\tsurfaceparm sky\n\tsurfaceparm noimpact\n\tsurfaceparm nolightmap\n"
            "\tq3map_sunExt 1 0.88 0.82 420 %.0f %.0f 2 16\n\tq3map_skylight 250 4\n\tskyParms textures/naboo/env/sky 512 -\n}\n" % (yaw % 360.0, elev))
    for mm in sorted(used):
        img = tw.shader[mm].rsplit("_", 1)[0]; cut = tw.shader[mm].rsplit("_", 1)[-1] in ("c", "ca")
        f.write("%s\n{\n\tqer_editorimage %s\n" % (sname(mm), img))
        if cut:
            f.write("\tcull none\n\tsurfaceparm alphashadow\n\tsurfaceparm trans\n")
        f.write("\tsurfaceparm nonsolid\n\t{\n\t\tmap %s\n" % img)
        if cut:
            f.write("\t\talphaFunc GE128\n\t\tdepthWrite\n")
        f.write("\t\trgbGen vertex\n\t}\n")
        tl = TILE.get(mm)
        if tl and tl[2] < 253.5 and not cut:
            f.write("\t{\n\t\tmap %s\n\t\tblendFunc GL_DST_COLOR GL_SRC_COLOR\n\t\ttcMod scale %.3f %.3f\n\t}\n" % (tl[0], tl[1], tl[2]))
        f.write("}\n")

# the compiler reads only the shader files this list names (the game itself ignores the list)
with open(os.path.join(out_mod, "shaders", "shaderlist.txt"), "w") as f:
    f.write("%s\nsystem\ncommon\n" % out_name)

# ---- the map: a sky box around what was written, a clip floor under the middle, a spawn point, the models
lo = np.array([cx - r_out - 2048, cy - r_out - 2048, zmin - 1024]); hi = np.array([cx + r_out + 2048, cy + r_out + 2048, zmax + 4096])
lo = np.maximum(np.floor(lo / 64) * 64, -60000); hi = np.minimum(np.ceil(hi / 64) * 64, 60000)


def brush(mn, mx, tex):
    x0, y0, z0 = mn; x1, y1, z1 = mx
    planes = [((x0, y0, z0), (x0, y1, z0), (x0, y0, z1)), ((x1, y0, z0), (x1, y0, z1), (x1, y1, z0)),
              ((x0, y0, z0), (x0, y0, z1), (x1, y0, z0)), ((x0, y1, z0), (x1, y1, z0), (x0, y1, z1)),
              ((x0, y0, z0), (x1, y0, z0), (x0, y1, z0)), ((x0, y0, z1), (x0, y1, z1), (x1, y0, z1))]
    s = "{\n"
    for a, b, c_ in planes:
        s += "( %d %d %d ) ( %d %d %d ) ( %d %d %d ) %s 0 0 0 0.5 0.5 0 0 0\n" % (*a, *b, *c_, tex)
    return s + "}\n"


T = 64
walls = [((lo[0] - T, lo[1] - T, lo[2] - T), (lo[0], hi[1] + T, hi[2] + T)), ((hi[0], lo[1] - T, lo[2] - T), (hi[0] + T, hi[1] + T, hi[2] + T)),
         ((lo[0], lo[1] - T, lo[2] - T), (hi[0], lo[1], hi[2] + T)), ((lo[0], hi[1], lo[2] - T), (hi[0], hi[1] + T, hi[2] + T)),
         ((lo[0], lo[1], lo[2] - T), (hi[0], hi[1], lo[2])), ((lo[0], lo[1], hi[2]), (hi[0], hi[1], hi[2] + T))]
# ground height near the middle: the lowest terrain vertex within 200 units of the centre
gz = 0.0
for k in np.argsort(d)[:400]:
    mi = int(tw.inst[k]["mesh"]); m = tw.meshes[mi]
    if "gt_" in tw.shader[tw.subs[m["lf"][0]]["mat"]]:
        v, tr, _ = tw.lod(mi, 0); P = v["xyz"].astype(np.float64); R, t = tw.matrix(k); P = P @ R.T + t
        near = np.hypot(P[:, 0] - cx, P[:, 1] - cy) < 200
        if near.any():
            gz = float(P[near, 2].max()); break
with open(os.path.join(out_mod, "maps", out_name + ".map"), "w") as f:
    f.write('{\n"classname" "worldspawn"\n"_blocksize" "4096 4096 4096"\n"gridsize" "512 512 512"\n"ambient" "8"\n')
    for mn, mx in walls:
        f.write(brush([int(v) for v in mn], [int(v) for v in mx], "nd/sky"))
    f.write(brush([int(cx - r_in), int(cy - r_in), int(gz - 16)], [int(cx + r_in), int(cy + r_in), int(gz)], "system/clip"))
    f.write("}\n")
    f.write('{\n"classname" "info_player_deathmatch"\n"origin" "%d %d %d"\n"angle" "45"\n}\n' % (cx, cy, gz + 40))
    f.write("".join(ents))
rep = dict(stats, cells=len(cells), obj_files=n_obj, vertices=nverts, materials=len(used), box_lo=lo.tolist(), box_hi=hi.tolist(), floor_z=gz,
           obj_megabytes=round(sum(os.path.getsize(os.path.join(mdir, x)) for x in os.listdir(mdir)) / 1e6))
json.dump(rep, open(os.path.join(out_mod, "maps", out_name + "_export.json"), "w"), indent=1)
print(json.dumps(rep, indent=1))
