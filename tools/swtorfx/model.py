"""Turns a SWTOR model and its materials into the file that NicJK draws (codemp/swtorfx/swfx_model.cpp).

A material becomes a few layers of texture that are drawn over each other. What they mean was read from the client's own shaders:
  AnimatedUV    c = base(uv0) * tint0 + (tex1(uv1) - 0.5) * tint1 * 0.5;   c = lerp(c, tex2(uv2) * tint2, tex2.a * tint2.a)
                c *= lerp(hue0, hue1, gradient(dot(N, V)^2))
  AnimatedVFX   three layers with a tint, brightness and a movement each; the second, the third and the colour of the edge
                lerp(hue0, hue1, ((1 - |dot(N, V)| + x) / (z - x))^y) are put on top by one of seven blend modes, colour and alpha apart
                each uv is moved by noise(uvD).ag * 2 - 1 times the layer's strength, where uvD has a tile and a movement of its own
AnimatedUV ends with bloomMaterialParams (x, y): x times the colour goes into the picture, y times into what is blurred for the glow. Where
nearly all is glow (x < 0.25, y >= 1; the shield of Valkorion's deflection has 0 and 10) x + y times the colour is drawn as a glowing stage.
Layers that do not move are put together here, exactly. JA cannot multiply, mask or subtract one moving texture by another, so there the
other layer acts at the vertices, from a small picture of it. The noise is a second material, <name>_w, for renderers that know
q3map_nicWarp. Unusual projections are left out; the remarks say so.
Everything else is drawn as its plain texture.
"""
from __future__ import annotations

import io
import re
import struct
from typing import Callable, Dict, List, NamedTuple, Optional, Tuple

import numpy as np
from PIL import Image

from . import gr2, tor, vpath
from .nodexml import FormatError

GRID, RAMP, MAX_SIDE, MAX_TRIANGLES = 32, 33, 1024, 8000
HIDE, SHOW, TINT, ALPHA = 1, 2, 4, 8               # what one layer does to another: colour * (1 - a), * a, * colour, alpha * a
FLAT = [1.0] * 8
LIGHT, OVER, OVER_LIGHT, SOLID, TEST = "GL_ONE GL_ONE", "GL_SRC_ALPHA GL_ONE_MINUS_SRC_ALPHA", "GL_SRC_ALPHA GL_ONE", "solid", "test"


class Mat(NamedTuple):
    derived: str
    alpha: str
    two: bool
    inputs: Dict[str, str]

    def floats(self, name: str, default: List[float]) -> List[float]:
        try:
            v = [float(x) for x in self.inputs.get(name.lower(), "").split(",")]
        except ValueError:
            return default
        return (v + default[len(v):])[:len(default)]


def material(d: bytes) -> Mat:
    t = d.decode("utf-8-sig", "replace")
    one = lambda e: (re.search(f"<{e}>([^<]*)</", t) or ["", ""])[1].strip()
    return Mat(one("Derived"), one("AlphaMode"), one("IsTwoSided").lower() == "true",
               {s.strip().lower(): v.strip() for s, v in re.findall(r"<semantic>([^<]*)</semantic>\s*<type>[^<]*</type>\s*<value>([^<]*)</value>", t)})


class Layer(NamedTuple):
    image: Optional[np.ndarray]                 # h x w x 4 from 0 to 1; None = it only changes others
    blend: str
    uv: int = 0
    masks: Tuple[Tuple[int, int], ...] = ()     # (layer, what it does)
    move: Tuple[float, ...] = (1, 1, 0, 0, 0.5, 0.5, 0, 0, 0, 0)        # tile, offset, pivot, angle, turn, scroll
    hue: List[float] = FLAT                     # rgba at the one end of the ramp and at the other
    grid: Optional[np.ndarray] = None
    warp: Optional[Tuple[np.ndarray, float, Tuple[float, ...]]] = None      # noise (x, y, 0, 1), strength, movement of the noise
    glow: bool = False                          # it is there for the renderer's glow


class Look(NamedTuple):
    lit: bool
    two: bool
    light: bool
    ramp: List[float]                           # by |dot(N, V)|
    layers: List[Layer]
    note: str


def _grid(a: np.ndarray) -> np.ndarray:
    im = Image.fromarray((np.clip(a, 0, 1) * 255 + 0.5).astype(np.uint8), "RGBA")
    return np.dstack([np.asarray(c.resize((GRID, GRID), Image.BOX if min(im.size) >= GRID else Image.BILINEAR)) for c in im.split()])


def _with(rgb: np.ndarray, a: np.ndarray) -> np.ndarray:
    return np.dstack([np.clip(rgb, 0, 1), np.clip(a, 0, 1)]).astype(np.float32)


def _sample(im: np.ndarray, move: Tuple[float, ...], u: np.ndarray, v: np.ndarray) -> np.ndarray:
    """The picture at these coordinates after the layer's turn, tiles and offset; between the pixels, and repeated."""
    c, n, (tu, tv, ou, ov, pu, pv) = np.cos(move[6]), np.sin(move[6]), move[:6]
    h, w = im.shape[:2]
    x = (((u - pu) * c - (v - pv) * n) * tu + pu + ou) * w - 0.5
    y = (((u - pu) * n + (v - pv) * c) * tv + pv + ov) * h - 0.5
    x0, y0 = np.floor(x).astype(int), np.floor(y).astype(int)
    fx, fy = (x - x0)[..., None], (y - y0)[..., None]
    at = lambda i, k: im[k % h, i % w]
    return ((at(x0, y0) * (1 - fx) + at(x0 + 1, y0) * fx) * (1 - fy) + (at(x0, y0 + 1) * (1 - fx) + at(x0 + 1, y0 + 1) * fx) * fy).astype(np.float32)


# The client's table: how much of what is there, how much of the new one, how much of their product, and whether alpha mixes them.
MODES = ((1, 0, 0, 0), (1, 0, 0, 1), (1, 1, 0, 0), (1, -1, 0, 0), (0, 0, 1, 0), (0, 0, 2, 0), (0, 1, 0, 0))


def _mode(x: float) -> int:
    return int(x) if 0 <= x < len(MODES) else 1


def _put(under: np.ndarray, over: np.ndarray, rgb: int, alpha: int) -> np.ndarray:
    d, s, p, mix = MODES[rgb]
    a = over[..., 3:4]
    c = under[..., :3] * ((1 - a) if mix else d) + over[..., :3] * (a if mix else s) + under[..., :3] * over[..., :3] * p
    d, s, p, _ = MODES[alpha]                                           # here the client leaves the mixing out
    return np.dstack([np.clip(c, 0, 1), np.clip(under[..., 3:4] * d + a * s + under[..., 3:4] * a * p, 0, 1)])


def _spin(move: Tuple[float, ...]) -> bool:
    return any(move[7:])


def look_uv(m: Mat, texture, base: np.ndarray, kind: str) -> Optional[Look]:
    light = kind == LIGHT
    rgb, a = base[..., :3], base[..., 3]
    hue = m.floats("animFresnelHue0", [1.0] * 4) + m.floats("animFresnelHue1", [1.0] * 4)
    top = max(1.0, *hue[:3], *hue[4:7])                                 # a vertex colour ends at 1: the rest goes into the textures
    hue = [x if k % 4 == 3 else x / top for k, x in enumerate(hue)]
    move = [(1.0, 1.0, 0.0, 0.0, *m.floats(f"animTexRotationPivot{i}", [0.5, 0.5]), 0.0, *m.floats(f"animTexRotationSpeed{i}", [0.0]), *m.floats(f"animTexUVScrollSpeed{i}", [0.0, 0.0])) for i in range(3)]
    slope = [0.0] * RAMP
    grad = texture(m.inputs.get("fresnelgradient", ""))
    if grad is not None:
        row = grad[grad.shape[0] // 2, :, 0]
        slope = np.interp(np.linspace(0, 1, RAMP) ** 2, (np.arange(len(row)) + 0.5) / len(row), row).tolist()
    tint0, tint1, tint2 = m.floats("animTexTint0", [1.0] * 4), m.floats("animTexTint1", [1.0])[0], m.floats("animTexTint2", [1.0] * 4)
    one, two = texture(m.inputs.get("animatedtexture1", "")), texture(m.inputs.get("animatedtexture2", ""))
    alpha = np.where(a * tint0[3] < 2 / 255, 0, a * tint0[3]) if kind != SOLID else np.ones_like(a)
    layers: List[Layer] = []
    notes = []
    mean = np.zeros(3)
    plain, bloom = m.floats("bloomMaterialParams", [1.0, 0.0])
    glow, gain = light and plain < 0.25 and bloom >= 1, 1.0
    if glow:
        gain = plain + bloom
        if two is not None and two[..., :3].max() * max(tint2[:3]) < 0.02 and np.ptp(two[..., 3]) < 0.2:
            gain *= max(0.0, 1 - float(two[..., 3].mean()) * tint2[3])  # black that covers all of it alike: what is left of it, before the glow makes it bright
            two = None
        notes.append(f"it is nearly all glow: {gain:.2f} times its colour")
    if one is not None:
        part = (one[..., :3] - 0.5) * tint1 * 0.5
        mean = part.reshape(-1, 3).mean(0)
        part = np.clip(part - mean, 0, None) * top * gain
        if part.max() > 0.02:
            layers.append(Layer(_with(part, np.ones(part.shape[:2])), LIGHT if light else OVER_LIGHT, 1, () if light else ((0, ALPHA),), move[1], hue, glow=glow))
            notes.append("layer 1 can only add")
    shown = np.clip(rgb * np.array(tint0[:3]) + mean, 0, None) * top * gain
    full = _with(np.where(alpha[..., None] > 0, shown, 0) if light else shown, alpha)
    layers.insert(0, Layer(full, kind, 0, (), move[0], hue, None if light else _grid(full), glow=glow))
    if two is not None and two[..., 3].max() * tint2[3] > 0.02:
        over = _with(two[..., :3] * np.array(tint2[:3]) * top, two[..., 3] * tint2[3])
        seen = float((over[..., :3].max(-1) * over[..., 3]).max()) > 0.02
        layers.append(Layer(over if seen else None, OVER_LIGHT if light else OVER, 2, () if light else ((0, ALPHA),), move[2], hue, _grid(over)))
        if light:                                                       # it hides what is below; without light it is simply drawn over it
            layers[:-1] = [x._replace(masks=((len(layers) - 1, HIDE),)) for x in layers[:-1]]
            notes.append("the mask of layer 2 is applied at the vertices")
            if over[..., 3].min() > 0.97:
                layers = layers[-1:] if seen else []
        elif not seen:
            layers[-1] = layers[-1]._replace(image=over)                # black that covers
    return Look(False, m.two, light, slope, layers, "; ".join(notes)) if layers else None


def _noise(m: Mat, texture, notes: List[str]) -> Optional[Tuple[np.ndarray, Tuple[float, ...]]]:
    """What moves the coordinates of the layers, and how it moves itself."""
    if m.inputs.get("distortionenable", "").lower() != "true":
        return None
    if m.floats("FresnelParams", [0.0, 2.0, 1.0, 0.0])[3]:
        notes.append("the edge without its distortion")
    if not any(m.floats(f"Layer{i}TintDistortionStrength", [1.0, 1.0, 1.0, 0.0])[3] for i in (1, 2, 3)):
        return None
    im = texture(m.inputs.get("rotationmap1", "")) if m.floats("TextureProjectionModes", [1.0] * 4)[3] == 1 else None
    if im is None:
        notes.append("without its distortion")
        return None
    pan, rot, tile = m.floats("DistortionPan", [0.0] * 4), m.floats("DistortionRot", [0.5, 0.5, 0.0, 0.0]), m.floats("Layer3Tile", [1.0] * 4)[2:]
    return (_with(np.dstack([im[..., 3], im[..., 1], np.zeros(im.shape[:2])]), np.ones(im.shape[:2])),
            (tile[0], tile[1], pan[0], -pan[1], rot[0], rot[1], float(np.radians(rot[2])), rot[3] * 2 * np.pi, pan[2], -pan[3]))


def look_vfx(m: Mat, texture, base: np.ndarray, kind: str, whole: bool) -> Optional[Look]:
    """whole: the model stays inside its picture, so that pictures can be put together whatever their tiles are."""
    light, notes = kind == LIGHT, []
    on = lambda k: m.inputs.get(k.lower(), "").lower() == "true"
    modes, edge = [_mode(x) for x in m.floats("LayerBlendModes", [1.0] * 4)], [_mode(x) for x in m.floats("FresnelBlendModes", [1.0] * 4)]
    pics, moves, how, bends = [], [], [], []
    for i, name in enumerate(("diffusemap", "animatedtexture1", "animatedtexture2"), 1):
        if i > 1 and not on(f"Layer{i}Enable"):
            continue
        im = base if i == 1 else texture(m.inputs.get(name, ""))
        if im is None:
            im = np.ones((4, 4, 4), np.float32)
        tint, (shift, sat, bright, solid) = np.array(m.floats(f"Layer{i}TintDistortionStrength", [1.0, 1.0, 1.0, 0.0])[:3]), m.floats(f"Layer{i}HSLA", [0.0, 1.0, 1.0, 1.0])
        rgb = np.broadcast_to(tint, im.shape[:2] + (3,)) if on(f"Layer{i}TintOnly") else im[..., :3] * tint
        a = np.ones(im.shape[:2]) if on(f"Layer{i}IgnoreAlpha") else im[..., 3]
        if sat != 1:
            grey = (rgb @ np.array([0.299, 0.587, 0.114]))[..., None]
            rgb = grey + (rgb - grey) * sat
        if shift % 1:
            c, n = np.cos(shift * 2 * np.pi), np.sin(shift * 2 * np.pi)
            k = np.array([c + (1 - c) / 3, (1 - c) / 3 - n / 3 ** 0.5, (1 - c) / 3 + n / 3 ** 0.5])
            rgb = np.stack([rgb @ k, rgb[..., [1, 2, 0]] @ k, rgb[..., [2, 0, 1]] @ k], -1)
        pics.append(np.dstack([np.clip(rgb * bright, 0, None), np.clip((1 - a if on(f"Layer{i}AlphaInvert") else a) * solid, 0, 1)]).astype(np.float32))
        pan, rot, tile = m.floats(f"Layer{i}Pan", [0.0] * 4), m.floats(f"Layer{i}Rot", [0.5, 0.5, 0.0, 0.0]), m.floats("Layer1Tile" if i < 3 else "Layer3Tile", [1.0] * 4)
        tile = tile[2:] if i == 2 else tile[:2]
        moves.append((tile[0], tile[1], pan[0], -pan[1], rot[0], rot[1], float(np.radians(rot[2])), rot[3] * 2 * np.pi, pan[2], -pan[3]))
        how.append(None if i == 1 else modes[(i - 2) * 2:(i - 2) * 2 + 2])
        bends.append(m.floats(f"Layer{i}TintDistortionStrength", [1.0, 1.0, 1.0, 0.0])[3])
        if m.floats("TextureProjectionModes", [1.0] * 4)[i - 1] != 1:
            notes.append(f"layer {i} is not laid on in its own way")
    noise = _noise(m, texture, notes)

    if len(pics) > 1:                                                   # everything that stands still relative to the first is put together
        fits = lambda v: whole or (v[0] % 1 == v[1] % 1 == 0 and v[6] % (np.pi / 2) < 1e-6)
        if all(not _spin(v) and fits(v) for v in moves):
            size = min(MAX_SIDE, max(max(p.shape[:2]) for p in pics))
            u, v = np.meshgrid((np.arange(size) + 0.5) / size, (np.arange(size) + 0.5) / size)
            all_ = _sample(pics[0], moves[0], u, v)
            for p, mv, h in zip(pics[1:], moves[1:], how[1:]):
                all_ = _put(all_, _sample(p, mv, u, v), *h)
            if noise and (len(set(bends)) > 1 or any(v[:2] != (1, 1) or v[6] for v in moves)):
                noise = None                                            # one picture cannot be bent in several ways
                notes.append("without its distortion")
            pics, moves, how = [all_.astype(np.float32)], [Layer(None, "").move], [None]

    n = len(pics)
    passes = []                                                         # (picture, what the layers above do to it, strength)
    double = [1.0] * n
    grids = [False] * n
    for i in range(n):
        shown, masks = pics[i], []
        rgb_mode = None if i == 0 else how[i][0]
        if i and rgb_mode in (0, 3, 4, 5):
            if rgb_mode == 3:
                notes.append(f"layer {i + 1} would darken")
            shown = None                                                # it only changes what is below
        for j in range(i + 1, n):
            c, a = how[j]
            f = {1: HIDE, 4: TINT, 5: TINT}.get(c, 0) | (ALPHA if a in (4, 5) and not light else 0)
            if c == 5:
                double[i] *= 2
            if c == 6:
                shown = None
            if f:
                masks.append((j, f))
                grids[j] = True
        if i and shown is not None and not light:
            masks.append((0, ALPHA))                                    # it keeps to the shape of the first
            grids[0] = True
        passes.append((shown, masks))
    # the colour of the edge
    slope, first, second, rest = [0.0] * RAMP, FLAT[:4], FLAT[:4], None
    if on("FresnelEnable"):
        x, power, z, _ = m.floats("FresnelParams", [0.0, 2.0, 1.0, 0.0])
        d = np.linspace(0, 1, RAMP)
        slope = (np.clip((1 - d + x) / ((z - x) or 1), 0, 1) ** max(power, 0.01)).tolist()
        h = m.floats("animFresnelHue0", [0.0, 0.0, 0.0, 1.0]), m.floats("animFresnelHue1", [1.0] * 4)
        c, a = edge[:2]
        ends = []
        for q in h:
            rgb = q[:3] if c == 4 else [2 * k for k in q[:3]] if c == 5 else [1 - q[3]] * 3 if c == 1 else [0.0] * 3 if c == 6 else [1.0] * 3
            ends.append(rgb + [min(1, q[3] * (2 if a == 5 else 1)) if a in (4, 5, 6) else 1.0])
        first, second = ends
        if c == 3:
            notes.append("the edge would darken")
        if c in (1, 2, 6):
            rest = [[k * (q[3] if c == 1 else 1) for k in q[:3]] + [e[3]] for q, e in zip(h, ends)]
    top = max(1.0, *first[:3], *second[:3])
    hue = [k / top for k in first[:3]] + [first[3]] + [k / top for k in second[:3]] + [second[3]]
    layers = []
    for i, (shown, masks) in enumerate(passes):
        im = None
        if shown is not None:
            c = shown[..., :3] * top * double[i]
            blend = kind if i == 0 else LIGHT if light and how[i][0] != 1 else OVER_LIGHT if light or how[i][0] == 2 else OVER
            if i == 0 and light:
                c = np.where(shown[..., 3:] < 2 / 255, 0, c)
            im = _with(c, np.ones(shown.shape[:2]) if kind == SOLID and i == 0 or blend == LIGHT else shown[..., 3])
        bend = (noise[0], bends[i], noise[1]) if noise and im is not None and bends[i] and moves[i][0] and moves[i][1] else None
        layers.append(Layer(im, blend if im is not None else kind, 0, tuple(masks), moves[i], hue, _grid(pics[i]) if grids[i] else None, bend))
    if rest and max(rest[0][:3] + rest[1][:3]) > 0.004:
        k = max(1.0, *rest[0][:3], *rest[1][:3])
        if not light and layers[0].grid is None:
            layers[0] = layers[0]._replace(grid=_grid(pics[0]))
        layers.append(Layer(np.ones((4, 4, 4), np.float32), LIGHT if light else OVER_LIGHT, 0, () if light else ((0, ALPHA),), moves[0],
                            [x / k for x in rest[0][:3]] + [rest[0][3]] + [x / k for x in rest[1][:3]] + [rest[1][3]]))
    if any(l.masks for l in layers) and n > 1:
        notes.append("layers that move apart act on each other at the vertices")
    if all(l.image is None for l in layers):
        return None
    return Look(False, m.two, light, slope, layers, "; ".join(dict.fromkeys(notes)))


def look(m: Mat, texture: Callable[[str], Optional[np.ndarray]], whole: bool = False) -> Optional[Look]:
    """How a surface with this material is drawn; None when nothing of it can be seen."""
    base = texture(m.inputs.get("diffusemap", ""))
    if base is None:
        return None
    a = base[..., 3]
    # Not one of the 126 additive AnimatedVFX materials changes its alpha alone, but blended ones often do: light is added as it is.
    kind = LIGHT if m.alpha == "Add" else OVER if m.alpha in ("Full", "MultipassFull") else TEST if m.alpha == "Test" else SOLID
    if m.derived.startswith("AnimatedVFX"):
        return look_vfx(m, texture, base, kind, whole)
    if a.max() < 2 / 255:
        return None                                                     # fx_transparent: something for other parts to hold on to
    if m.derived.startswith("AnimatedUV"):
        return look_uv(m, texture, base, kind)
    keep = np.ones_like(a) if kind == SOLID else np.where(a < 2 / 255, 0, a)
    shown = np.where(keep[..., None] > 0, base[..., :3], 0) if kind == LIGHT else base[..., :3]
    return Look(kind != LIGHT and m.derived != "EmissiveOnly", m.two, kind == LIGHT, [0.0] * RAMP, [Layer(_with(shown, keep), kind)],
                "" if m.derived in ("EmissiveOnly", "DiffuseFlat", "Uber") else f"{m.derived}: only its texture")


def shader(name: str, image: str, blend: str, word: str = "", glow: bool = False) -> str:
    how = {SOLID: f"blendFunc {OVER}\n\t\tdepthWrite", TEST: f"alphaFunc GE128\n\t\tblendFunc {OVER}\n\t\tdepthWrite"}.get(blend, f"blendFunc {blend}")
    return f"swtorfx/m/{name}\n{{\n\tcull\ttwosided\n{word}\t{{\n\t\tmap swtorfx/t/{image}.png\n\t\t{how}\n\t\trgbGen vertex\n\t\talphaGen vertex\n{chr(9) * 2 + 'glow' + chr(10) if glow else ''}\t}}\n}}\n"


def png(im: np.ndarray, solid: bool) -> bytes:
    p = Image.fromarray((im * 255 + 0.5).astype(np.uint8), "RGBA")
    if max(p.size) > MAX_SIDE:
        p = p.resize([max(1, s * MAX_SIDE // max(p.size)) for s in p.size], Image.LANCZOS)
    if solid or p.getextrema()[3] == (255, 255):
        p = p.convert("RGB")
    out = io.BytesIO()
    p.save(out, "PNG", compress_level=6)
    return out.getvalue()


def convert(path: str, read: Callable[[str], Optional[bytes]], key: Callable[[str], str]) -> Tuple[Dict[str, bytes], Dict[str, str], List[str]]:
    """The files of a model, the shaders it needs, and remarks. No files when the model cannot be drawn."""
    d, notes = read(path), []
    if d is None:
        return {}, {}, [f"missing {path}"]
    try:
        meshes = gr2.read(d)
    except (FormatError, struct.error) as e:
        return {}, {}, [f"{path}: {e}"]
    known: Dict[str, Optional[np.ndarray]] = {}

    def texture(name: str) -> Optional[np.ndarray]:
        if not name.strip():
            return None
        p = vpath.texture(name).path
        if p not in known:
            b = read(p)
            try:
                known[p] = None if b is None else np.asarray(Image.open(io.BytesIO(b)).convert("RGBA"), np.float32) / 255
            except (OSError, NotImplementedError, ValueError) as e:
                notes.append(f"{path}: {p}: {e}")
                known[p] = None
            if b is None:
                notes.append(f"{path}: missing {p}")
        return known[p]

    files: Dict[str, bytes] = {}
    shaders: Dict[str, str] = {}
    looks: Dict[Tuple[str, bool], Optional[Look]] = {}
    surfaces, total, second = [], 0, False                              # second: a layer has a second material, which readers of version 1 do not know
    for m in meshes:
        if not m.uvs or not len(m.normal):
            continue                                                    # without a picture: the shape used for collisions
        for p in m.pieces:
            if not len(p.triangles):
                continue
            whole = bool(np.all((m.uvs[0] >= -1e-3) & (m.uvs[0] <= 1.001)))
            if (p.material, whole) not in looks:
                f = f"/art/shaders/materials/{p.material.lower()}.mat"
                b = read(f)
                looks[p.material, whole] = look(material(b), texture, whole) if b else None
                if b is None:
                    notes.append(f"{path}: missing {f}")
                elif looks[p.material, whole] and looks[p.material, whole].note:
                    notes.append(f"{path}: {p.material}: {looks[p.material, whole].note}")
            l = looks[p.material, whole]
            if l is None:
                continue
            total += len(p.triangles) * len([x for x in l.layers if x.image is not None])
            used, tris = np.unique(p.triangles, return_inverse=True)
            tris = tris.reshape(-1, 3).astype("<u2")
            sets = m.uvs
            out = [struct.pack(f"<I{RAMP}f4I", l.lit | l.two << 1 | l.light << 2, *l.ramp, len(used), len(tris), len(sets), len(l.layers)),
                   m.pos[used].astype("<f4").tobytes(), m.normal[used].astype("<f4").tobytes()]
            out += [np.nan_to_num(u[used], nan=0, posinf=0, neginf=0).astype("<f4").tobytes() for u in sets]
            out.append(tris.tobytes())
            for x in l.layers:
                name = ""
                if x.image is not None:
                    pic = png(x.image, x.blend in (SOLID, LIGHT))
                    image = key(f"model|{tor.hashes([pic])[0]}")
                    files[f"swtorfx/t/{image}.png"] = pic
                    word = ""
                    if x.warp:
                        pic = png(x.warp[0], True)
                        noise = key(f"noise|{tor.hashes([pic])[0]}")
                        files[f"swtorfx/t/{noise}.png"] = pic
                        word = f"\tq3map_nicWarp swtorfx/t/{noise}.png " + " ".join(f"{v + 0:g}" for v in (x.warp[1], *x.move, *x.warp[2])) + "\n"
                    name = key(f"model|{image}|{x.blend}{word}" + ("|glow" if x.glow else ""))
                    shaders[name] = shader(name, image, x.blend, "", x.glow)
                    if x.blend == SOLID:                                # for a particle that adds itself
                        shaders[name + "_a"] = shader(name + "_a", image, OVER_LIGHT)
                    if word:
                        shaders[name + "_w"] = shader(name + "_w", image, x.blend, word, x.glow)
                more = (x.grid is not None) | (x.warp is not None) << 1 | (x.blend == SOLID and x.image is not None) << 2
                second |= more > 1
                out.append(struct.pack("<16sI18fI", name.encode(), min(x.uv, len(sets) - 1), *x.move, *x.hue, len(x.masks)) + b"".join(struct.pack("<II", *k) for k in x.masks)
                           + struct.pack("<I", more))
                if x.grid is not None:
                    out.append(x.grid.astype(np.uint8).tobytes())
            surfaces.append(b"".join(out))
    if total > MAX_TRIANGLES:
        return {}, {}, notes + [f"{path}: {total} triangles are too many"]
    files["swtorfx/%016x.swmdl" % tor.key(path)] = (b"SWM2" if second else b"SWM1") + struct.pack("<I", len(surfaces)) + b"".join(surfaces)     # an empty one is known to show nothing
    return files, shaders, notes
