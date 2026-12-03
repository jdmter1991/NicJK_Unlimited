"""Layered stone: the source's "concrete" surface formula as parameters, so the renderer can evaluate it per pixel.
  py layered_materials.py <export_dir> <out.json> [--check N]
Reads <export_dir>/color_graphs.json (tools/color_graphs.py) and dump/materials.json.

The source shader SS_Naboo_Concrete_01 (367 materials: balustrades, trims, stairs, plain walls) computes

  g      = grunge.G( world position, projected along X or Y, whichever the surface faces ) * ( 1 - Nz^2 )
  stone  = rock( tile uv ) * tint * 2                    darkened towards  stone * grungeTint * 2  by g
  a      = mix( maskA, stone + edge, mix( maskB, cavity, stone ) )
  d      = clamp( clamp( ( 1 - clamp( dirt.A( tile uv ) * k ) ) * Nz * m + c ) * amount )
  colour = mix( d, a, dirt.RGB( tile uv ) * dirtTint )

with N the surface normal in world space. A texture baked over the UV square cannot hold this: g follows world
position and both g and d follow the normal (tops of rails and ledges carry the dirt layer and no grunge). The bake
(tools/bake_materials.py) used one wall-facing normal and the grunge texture's mean for every surface.

Every material's formula tree is matched against that template node by node (constants and textures are the
parameters); a material that does not match exactly is left to the bake and listed. --check N evaluates the template
with the found parameters against the material's own tree on N random inputs (independent tree walker, synthetic
textures) and reports the largest difference.
"""
import sys, os, json, collections
import numpy as np

_ = "_"                                 # matches anything
REST = "..."                            # matches the rest of a list
NZ = ["sep", "Z", ["geo", "Normal"]]
NX = ["sep", "X", ["geo", "Normal"]]


def c(name):
    return ["const", "?" + name]


def grunge_tex(first):
    return ["tex", "?grunge", "Green", ["combine", first, ["math", "MULTIPLY", False, ["sep", "Z", ["geo", "Position"]], c("gsz")], ["const", 0.0]], "REPEAT", "Linear"]


GR = ["mix", "MIX", ["math", "MULTIPLY", True, ["math", "SUBTRACT", False, ["math", "ABSOLUTE", False, NX], c("thr")], c("sharp")],
      grunge_tex(["math", "MULTIPLY", False, ["sep", "X", ["geo", "Position"]], c("gs")]),
      grunge_tex(["math", "MULTIPLY", False, ["math", "MULTIPLY", False, ["sep", "Y", ["geo", "Position"]], ["const", -1.0]], c("gs")]), False, REST]
GFAC = ["math", "MULTIPLY", False, GR, ["math", "SUBTRACT", False, ["const", 1.0], ["math", "MULTIPLY", False, NZ, NZ]]]
C2 = ["vmath", "SCALE", ["mix", "MULTIPLY", ["const", 1.0], ["tex", "?rock", "Color", "?rockco", "REPEAT", "Linear"], c("tint"), False, REST], c("tmul")]
G = ["mix", "MIX", GFAC, C2, ["vmath", "SCALE", ["mix", "MULTIPLY", ["const", 1.0], C2, c("gtint"), False, REST], c("gmul")], False, REST]
A = ["mix", "MIX", "?maskA", ["vmath", "ADD", G, c("edge")], ["mix", "MIX", "?maskB", c("cavity"), G, False, REST], False, REST]
DM = ["math", "MULTIPLY", True, ["math", "MULTIPLY_ADD", True, ["math", "MULTIPLY", False, ["math", "SUBTRACT", False, ["const", 1.0],
      ["math", "MULTIPLY", True, ["tex", "?dirt", "Alpha", "?dirtco", "REPEAT", "Linear"], c("dk")]], NZ], c("dm"), c("dc")], c("damount")]
DIRT = ["mix", "MULTIPLY", ["const", 1.0], ["tex", "?dirt", "Color", "?dirtco", "REPEAT", "Linear"], c("dtint"), False, REST]
WITH_DIRT = ["mix", "MIX", DM, A, DIRT, False, REST]
# smoothness (the source's roughness is 1 - this)
XS = ["math", "MULTIPLY", False, ["tex", "?rock", "Alpha", "?rockco", "REPEAT", "Linear"], "?smask"]
XS_D = ["mix", "MIX", DM, XS, ["tex", "?dirt", "Alpha", "?dirtco", "REPEAT", "Linear"], False, REST]


def rough_tpl(x):
    return ["math", "SUBTRACT", False, ["const", 1.0], ["mix", "MIX", GFAC, x, ["math", "MULTIPLY", False, ["math", "MULTIPLY", False, x, c("rmul")], c("rk")], False, REST]]


def same(a, b):
    if isinstance(a, list) and isinstance(b, list):
        return len(a) == len(b) and all(same(x, y) for x, y in zip(a, b))
    if isinstance(a, (int, float)) and isinstance(b, (int, float)) and not isinstance(a, bool) and not isinstance(b, bool):
        return abs(a - b) < 1e-6
    return a == b


def match(p, e, cap):
    """template p against tree e; captures go to cap (a repeated capture must be the same subtree)"""
    if isinstance(p, str) and p == _:
        return True
    if isinstance(p, str) and p.startswith("?"):
        if p in cap:
            return same(cap[p], e)
        cap[p] = e
        return True
    if isinstance(p, list):
        if not isinstance(e, list):
            return False
        if p and p[-1] == REST:
            return len(e) >= len(p) - 1 and all(match(x, y, cap) for x, y in zip(p[:-1], e))
        return len(p) == len(e) and all(match(x, y, cap) for x, y in zip(p, e))
    return same(p, e)


def coord(co):
    """texture coordinate -> (uv set, scale x, scale y, offset x, offset y) in the source's UV convention, or None"""
    if co[0] == "uv":
        return (co[1], 1.0, 1.0, 0.0, 0.0)
    if co[0] == "mapping" and co[4] == "POINT" and co[5][0] == "uv" and isinstance(co[2], list) and all(abs(r) < 1e-9 for r in co[3]):
        return (co[5][1], float(co[1][0]), float(co[1][1]), float(co[2][0]), float(co[2][1]))
    return None


def v3(x):
    x = np.asarray(x, np.float64).reshape(-1)
    return [float(x[0])] * 3 if x.size == 1 else [float(v) for v in x[:3]]


def mask(e, sock_ok):
    """a mask input: a constant, or one channel of a texture on a plain UV set -> (image or None, channel, uv set, constant)"""
    if e[0] == "const":
        return (None, None, None, float(np.asarray(e[1], np.float64).reshape(-1)[0]))
    if e[0] == "tex" and e[2] in sock_ok and e[3][0] == "uv" and e[4] == "REPEAT":
        return (e[1], e[2], e[3][1], None)
    return "unsupported"


def params(g):
    """material graph record -> (parameter dict, None) or (None, reason)"""
    col = g.get("color")
    if col is None:
        return None, "no colour formula"
    cap = {}
    dirt = True
    if not match(WITH_DIRT, col, cap):
        cap = {}; dirt = False
        if not match(A, col, cap):
            return None, "colour formula differs from the template"
    k = lambda n: cap["?" + n]
    rc = coord(k("rockco"))
    if rc is None:
        return None, "rock coordinates"
    dcd = coord(k("dirtco")) if dirt else None
    if dirt and dcd is None:
        return None, "dirt coordinates"
    ma = mask(k("maskA"), ("Alpha",)); mb = mask(k("maskB"), ("Blue",))
    if ma == "unsupported" or mb == "unsupported":
        return None, "mask inputs"
    if ma[0] and mb[0] and (ma[0] != mb[0] or ma[2] != mb[2]):
        return None, "two different mask textures"
    for n, want in (("gsz", -float(k("gs"))), ("tmul", 2.0), ("gmul", 2.0)):
        if abs(float(k(n)) - want) > 1e-6:
            return None, "constant %s is %s" % (n, k(n))
    P = {"rock": k("rock"), "rock_uv": rc[0], "rock_st": list(rc[1:]), "tint": v3(k("tint")), "grunge": k("grunge"), "grunge_scale": float(k("gs")),
         "grunge_tint": v3(k("gtint")), "thr": float(k("thr")), "sharp": float(k("sharp")), "edge": v3(k("edge")), "cavity": v3(k("cavity")),
         "mask": ma[0] or mb[0], "mask_uv": ma[2] or mb[2], "mask_a": ma[3], "mask_b": mb[3],
         "dirt": k("dirt") if dirt else None}
    if dirt:
        P.update({"dirt_uv": dcd[0], "dirt_st": list(dcd[1:]), "dirt_k": float(k("dk")), "dirt_m": float(k("dm")), "dirt_c": float(k("dc")),
                  "dirt_amount": float(k("damount")), "dirt_tint": v3(k("dtint"))})
    # smoothness: same captures, so the template must agree with the colour's textures and coordinates
    P["smooth"] = None
    r = g.get("roughness")
    if r is not None:
        c2 = dict(cap)
        if match(rough_tpl(XS_D if dirt else XS), r, c2):
            sm = mask(c2["?smask"], ("Blue", "Alpha", "Red", "Green"))
            if sm != "unsupported" and (sm[0] is None or (sm[0] == P["mask"] and sm[2] == P["mask_uv"]) or P["mask"] is None):
                P["smooth"] = {"mask": sm[0], "mask_uv": sm[2], "channel": sm[1], "const": sm[3], "k": float(c2["?rmul"]) * float(c2["?rk"])}
    return P, None


# ---- the template as numbers (what the fragment shader computes), and an independent walker of the source tree ----
def template_colour(P, tex, N, pos, uv):
    """P: parameters, tex(image, socket, u, v) -> value(s), N (n,3), pos (n,3) metres, uv {set: (n,2)} -> colour (n,3), smoothness or None"""
    cl = lambda x: np.clip(x, 0.0, 1.0)
    s = P["grunge_scale"]
    ga = tex(P["grunge"], "Green", pos[:, 0] * s, pos[:, 2] * -s); gb = tex(P["grunge"], "Green", pos[:, 1] * -s, pos[:, 2] * -s)
    f = cl((np.abs(N[:, 0]) - P["thr"]) * P["sharp"])
    g = cl((ga + (gb - ga) * f) * (1.0 - N[:, 2] * N[:, 2]))[:, None]
    ru = uv[P["rock_uv"]] * P["rock_st"][:2] + P["rock_st"][2:]
    stone = tex(P["rock"], "Color", ru[:, 0], ru[:, 1]) * np.array(P["tint"]) * 2.0
    G = stone + (stone * np.array(P["grunge_tint"]) * 2.0 - stone) * g
    mu = uv[P["mask_uv"]] if P["mask"] else None
    ma = cl(tex(P["mask"], "Alpha", mu[:, 0], mu[:, 1]) if P["mask_a"] is None else np.full(len(N), P["mask_a"]))[:, None]
    mb = cl(tex(P["mask"], "Blue", mu[:, 0], mu[:, 1]) if P["mask_b"] is None else np.full(len(N), P["mask_b"]))[:, None]
    inner = np.array(P["cavity"]) + (G - np.array(P["cavity"])) * mb
    a = (G + np.array(P["edge"])) + (inner - (G + np.array(P["edge"]))) * ma
    d = None
    if P["dirt"]:
        du = uv[P["dirt_uv"]] * P["dirt_st"][:2] + P["dirt_st"][2:]
        da = tex(P["dirt"], "Alpha", du[:, 0], du[:, 1])
        d = cl(cl((1.0 - cl(da * P["dirt_k"])) * N[:, 2] * P["dirt_m"] + P["dirt_c"]) * P["dirt_amount"])[:, None]
        a = a + (tex(P["dirt"], "Color", du[:, 0], du[:, 1]) * np.array(P["dirt_tint"]) - a) * d
    sm = None
    if P["smooth"]:
        S = P["smooth"]
        m = np.full(len(N), S["const"]) if S["mask"] is None else tex(S["mask"], S["channel"], mu[:, 0], mu[:, 1])
        x = tex(P["rock"], "Alpha", ru[:, 0], ru[:, 1]) * m
        if P["dirt"]:
            x = x + (da - x) * d[:, 0]
        sm = x + (x * S["k"] - x) * g[:, 0]
    return a, sm


def walk(e, tex, N, pos, uv):
    """the source tree itself, node by node (Blender's node semantics)"""
    k = e[0]
    W = lambda x: walk(x, tex, N, pos, uv)
    c3 = lambda x: x if (np.ndim(x) == 2) else np.repeat(np.asarray(x, np.float64).reshape(-1, 1), 3, 1) if np.ndim(x) == 1 and len(x) == len(N) else np.broadcast_to(np.asarray(x, np.float64), (len(N), 3))
    if k == "const":
        v = np.asarray(e[1], np.float64).reshape(-1)
        return np.full(len(N), v[0]) if v.size == 1 else np.broadcast_to(v[:3], (len(N), 3)).copy()
    if k == "geo":
        return N if e[1] == "Normal" else pos
    if k == "uv":
        return np.concatenate([uv[e[1]], np.zeros((len(N), 1))], 1)
    if k == "mapping":
        return W(e[5]) * np.array(e[1]) + np.array(e[2])
    if k == "combine":
        return np.stack([W(x) for x in e[1:4]], 1)
    if k == "sep":
        return W(e[2])[:, "XYZ".index(e[1]) if e[1] in "XYZ" else {"Red": 0, "Green": 1, "Blue": 2}[e[1]]]
    if k == "tex":
        co = W(e[3])
        return tex(e[1], e[2], co[:, 0], co[:, 1])
    if k == "math":
        a = [W(x) for x in e[3:]]
        r = {"ADD": lambda: a[0] + a[1], "SUBTRACT": lambda: a[0] - a[1], "MULTIPLY": lambda: a[0] * a[1], "MULTIPLY_ADD": lambda: a[0] * a[1] + a[2],
             "ABSOLUTE": lambda: np.abs(a[0])}[e[1]]()
        return np.clip(r, 0.0, 1.0) if e[2] else r
    if k == "vmath":
        a = [W(x) for x in e[2:]]
        if e[1] == "SCALE":
            return c3(a[0]) * a[1][:, None]
        if e[1] == "ADD":
            return c3(a[0]) + c3(a[1])
    if k == "mix":
        f = np.clip(W(e[2]), 0.0, 1.0); a = W(e[3]); b = W(e[4])
        vec = np.ndim(a) == 2 or np.ndim(b) == 2
        if vec:
            a = c3(a); b = c3(b); f = f[:, None]
        r = a + (b - a) * f if e[1] == "MIX" else a * (1 - f) + a * b * f if e[1] == "MULTIPLY" else None
        return np.clip(r, 0.0, 1.0) if e[5] else r
    raise ValueError("node " + str(e[:2]))


def synthetic_tex(image, sock, u, v):
    h = (sum(ord(ch) for ch in image) % 97) * 0.37
    f = lambda q: 0.5 + 0.5 * np.sin(u * (3.1 + q) + v * (2.3 - q * 0.5) + h + q)
    if sock == "Color":
        return np.stack([f(0.0), f(1.0), f(2.0)], 1)
    return f({"Alpha": 3.0, "Red": 0.0, "Green": 1.0, "Blue": 2.0}[sock])


if __name__ == "__main__":
    ed, outp = sys.argv[1:3]
    ncheck = int(sys.argv[sys.argv.index("--check") + 1]) if "--check" in sys.argv else 0
    G = json.load(open(os.path.join(ed, "color_graphs.json")))
    M = json.load(open(os.path.join(ed, "dump", "materials.json"), encoding="utf-8"))
    out = {}; why = collections.Counter(); worst = 0.0; worst_s = 0.0
    rng = np.random.default_rng(1)
    for name, m in M.items():
        if m.get("builder") != "concrete" or name not in G["materials"]:
            continue
        P, reason = params(G["materials"][name])
        if P is None:
            why[reason] += 1; continue
        if ncheck:
            N = rng.normal(size=(ncheck, 3)); N /= np.linalg.norm(N, axis=1, keepdims=True)
            N[: ncheck // 4] = [0, 0, 1]; N[ncheck // 4: ncheck // 2, 2] = 0; N[ncheck // 4: ncheck // 2] /= np.linalg.norm(N[ncheck // 4: ncheck // 2], axis=1, keepdims=True)
            pos = rng.uniform(-50, 50, (ncheck, 3)); uv = {"UV0": rng.uniform(-2, 3, (ncheck, 2)), "UV1": rng.uniform(-2, 3, (ncheck, 2))}
            a, sm = template_colour(P, synthetic_tex, N, pos, uv)
            ref = walk(G["materials"][name]["color"], synthetic_tex, N, pos, uv)
            worst = max(worst, float(np.abs(a - ref).max()))
            if sm is not None:
                worst_s = max(worst_s, float(np.abs((1.0 - sm) - walk(G["materials"][name]["roughness"], synthetic_tex, N, pos, uv)).max()))
        out[name] = P
    json.dump(out, open(outp, "w"), indent=1)
    sets = {json.dumps(P, sort_keys=True) for P in out.values()}
    rep = {"concrete_materials": sum(1 for m in M.values() if m.get("builder") == "concrete"), "matched": len(out), "not_matched": dict(why),
           "distinct_parameter_sets": len(sets), "with_dirt_layer": sum(1 for P in out.values() if P["dirt"]), "with_smoothness": sum(1 for P in out.values() if P["smooth"]),
           "uv_sets": dict(collections.Counter((P["rock_uv"], P.get("dirt_uv"), P["mask_uv"]) .__repr__() for P in out.values())),
           "textures": {k_: sorted({str(P[k_]) for P in out.values()}) for k_ in ("rock", "dirt", "grunge")}, "mask_textures": len({P["mask"] for P in out.values()}),
           "grunge_scales": sorted({P["grunge_scale"] for P in out.values()})}
    if ncheck:
        rep["template_vs_source_tree_max_difference"] = {"colour": worst, "roughness": worst_s, "samples_per_material": ncheck}
    print(json.dumps(rep, indent=1))
