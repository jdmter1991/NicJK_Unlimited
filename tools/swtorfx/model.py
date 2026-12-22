"""Turns a SWTOR model and its materials into the file that NicJK draws (codemp/swtorfx/swfx_model.cpp).

A material becomes up to three layers of texture. For AnimatedUV this follows the client's own shader:
    c = base(uv0) * tint0 + (tex1(uv1) - 0.5) * tint1 * 0.5;   c = lerp(c, tex2(uv2) * tint2, tex2.a * tint2.a)
    c *= lerp(hue0, hue1, gradient(dot(N, V)^2))
JA cannot subtract or mask one moving texture by another, so the average of layer 1 goes into the base, only what is brighter is added, and
the mask of layer 2 is applied at the vertices. AnimatedVFX shows its first layer only. Everything else is drawn as its plain texture.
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

GRID, RAMP, MAX_SIDE, MAX_TRIANGLES = 32, 17, 1024, 8000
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
    image: Optional[np.ndarray]                 # h x w x 4 from 0 to 1; None = it only dims others
    blend: str
    uv: int = 0
    mask: int = -1
    keep: bool = False
    move: Tuple[float, ...] = (1, 1, 0, 0, 0.5, 0.5, 0, 0, 0, 0)        # tile, offset, pivot, angle, turn, scroll
    grid: Optional[np.ndarray] = None


class Look(NamedTuple):
    lit: bool
    two: bool
    light: bool
    hue: List[float]
    ramp: List[float]
    layers: List[Layer]
    note: str


def _grid(a: np.ndarray) -> np.ndarray:
    im = Image.fromarray((np.clip(a, 0, 1) * 255 + 0.5).astype(np.uint8), "L")
    return np.asarray(im.resize((GRID, GRID), Image.BOX if min(im.size) >= GRID else Image.BILINEAR))


def _with(rgb: np.ndarray, a: np.ndarray) -> np.ndarray:
    return np.dstack([np.clip(rgb, 0, 1), np.clip(a, 0, 1)])


def look(m: Mat, texture: Callable[[str], Optional[np.ndarray]]) -> Optional[Look]:
    """How a surface with this material is drawn; None when nothing of it can be seen."""
    base = texture(m.inputs.get("diffusemap", ""))
    if base is None:
        return None
    rgb, a = base[..., :3], base[..., 3]
    light, over = m.alpha == "Add", m.alpha in ("Full", "MultipassFull")
    kind = LIGHT if light else OVER if over else TEST if m.alpha == "Test" else SOLID
    flat, same = [1.0] * 8, [0.0] * RAMP
    if a.max() < 2 / 255:
        return None                                                     # fx_transparent: something for other parts to hold on to
    moving = m.derived.startswith("AnimatedUV")
    if not moving and not m.derived.startswith("AnimatedVFX"):
        keep = np.ones_like(a) if kind == SOLID else np.where(a < 2 / 255, 0, a)
        shown = np.where(keep[..., None] > 0, rgb, 0) if light else rgb
        return Look(kind != LIGHT and m.derived != "EmissiveOnly", m.two, light, flat, same, [Layer(_with(shown, keep), kind)],
                    "" if m.derived in ("EmissiveOnly", "DiffuseFlat", "Uber") else f"{m.derived}: only its texture")
    hue = m.floats("animFresnelHue0", [1.0] * 4) + m.floats("animFresnelHue1", [1.0] * 4)
    top = max(1.0, *hue[:3], *hue[4:7])                                 # a vertex colour ends at 1: the rest goes into the textures
    hue = [x if k % 4 == 3 else x / top for k, x in enumerate(hue)]
    if not moving:
        lo, power, hi, _ = m.floats("FresnelParams", [0, 1, 1, 0])
        x = np.sqrt(np.linspace(0, 1, RAMP))
        slope = (np.clip((x - lo) / ((hi - lo) or 1), 0, 1) ** max(power, 0.01)).tolist()
        on = m.inputs.get("fresnelenable", "").lower() == "true"
        tint, hsla = m.floats("Layer1TintDistortionStrength", [1, 1, 1, 0]), m.floats("Layer1HSLA", [0, 1, 1, 1])
        pan, rot, tile = m.floats("Layer1Pan", [0] * 4), m.floats("Layer1Rot", [0.5, 0.5, 0, 0]), m.floats("Layer1Tile", [1] * 4)
        k = hsla[2] * (top if on else 1)
        move = (tile[0], tile[1], pan[0], pan[1], rot[0], rot[1], np.radians(rot[2]), rot[3] * 2 * np.pi, pan[2], -pan[3])
        return Look(False, m.two, light, hue if on else flat, slope, [Layer(_with(rgb * np.array(tint[:3]) * k, a * hsla[3]), kind, 0, move=move)],
                    "AnimatedVFX: only its first layer")

    speed = lambda i: tuple(m.floats(f"animTexRotationPivot{i}", [0.5, 0.5]) + [0.0] + m.floats(f"animTexRotationSpeed{i}", [0.0]) + m.floats(f"animTexUVScrollSpeed{i}", [0.0, 0.0]))
    move = [(1.0, 1.0, 0.0, 0.0) + speed(i) for i in range(3)]
    grad = texture(m.inputs.get("fresnelgradient", ""))
    if grad is not None:
        row = grad[grad.shape[0] // 2, :, 0]
        same = np.interp(np.linspace(0, 1, RAMP), (np.arange(len(row)) + 0.5) / len(row), row).tolist()
    tint0, tint1, tint2 = m.floats("animTexTint0", [1.0] * 4), m.floats("animTexTint1", [1.0])[0], m.floats("animTexTint2", [1.0] * 4)
    one, two = texture(m.inputs.get("animatedtexture1", "")), texture(m.inputs.get("animatedtexture2", ""))
    alpha = np.where(a * tint0[3] < 2 / 255, 0, a * tint0[3]) if kind != SOLID else np.ones_like(a)
    color = rgb * np.array(tint0[:3])
    layers: List[Layer] = []
    notes = []
    mean = 0.0
    if one is not None:
        part = (one[..., :3] - 0.5) * tint1 * 0.5
        mean = part.reshape(-1, 3).mean(0)
        part = np.clip(part - mean, 0, None)
        if part.max() * top > 0.02:
            layers.append(Layer(_with(part * top, np.ones(part.shape[:2])), LIGHT if light else OVER_LIGHT, 1, 0 if not light else -1, True, move[1]))
            notes.append("layer 1 can only add")
    shown = np.clip(color + mean, 0, None) * top
    layers.insert(0, Layer(_with(np.where(alpha[..., None] > 0, shown, 0) if light else shown, alpha), kind, 0, move=move[0], grid=None if light else _grid(alpha)))
    if two is not None and two[..., 3].max() * tint2[3] > 0.02:
        a2 = np.clip(two[..., 3] * tint2[3], 0, 1)
        c2 = two[..., :3] * np.array(tint2[:3]) * top
        seen = float((c2.max(-1) * a2).max()) > 0.02
        layers.append(Layer(_with(c2, a2) if seen else None, OVER_LIGHT if light else OVER, 2, -1 if light else 0, True, move[2], _grid(a2)))
        if light:                                                       # it hides what is below; without light it is simply drawn over it
            layers[:-1] = [x._replace(mask=len(layers) - 1, keep=False) for x in layers[:-1]]
            notes.append("the mask of layer 2 is applied at the vertices")
            if a2.min() > 0.97:
                layers = layers[-1:] if seen else []
    return Look(False, m.two, light, hue, same, layers, "; ".join(notes)) if layers else None


def shader(name: str, image: str, blend: str) -> str:
    how = {SOLID: f"blendFunc {OVER}\n\t\tdepthWrite", TEST: f"alphaFunc GE128\n\t\tblendFunc {OVER}\n\t\tdepthWrite"}.get(blend, f"blendFunc {blend}")
    return f"swtorfx/m/{name}\n{{\n\tcull\ttwosided\n\t{{\n\t\tmap swtorfx/t/{image}.png\n\t\t{how}\n\t\trgbGen vertex\n\t\talphaGen vertex\n\t}}\n}}\n"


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
    looks: Dict[str, Optional[Look]] = {}
    surfaces, total = [], 0
    for m in meshes:
        if not m.uvs or not len(m.normal):
            continue                                                    # without a picture: the shape used for collisions
        for p in m.pieces:
            if not len(p.triangles):
                continue
            if p.material not in looks:
                f = f"/art/shaders/materials/{p.material.lower()}.mat"
                b = read(f)
                looks[p.material] = look(material(b), texture) if b else None
                if b is None:
                    notes.append(f"{path}: missing {f}")
                elif looks[p.material] and looks[p.material].note:
                    notes.append(f"{path}: {p.material}: {looks[p.material].note}")
            l = looks[p.material]
            if l is None:
                continue
            total += len(p.triangles) * len([x for x in l.layers if x.image is not None])
            used, tris = np.unique(p.triangles, return_inverse=True)
            tris = tris.reshape(-1, 3).astype("<u2")
            sets = m.uvs
            out = [struct.pack("<I8f17f4I", l.lit | l.two << 1 | l.light << 2, *l.hue, *l.ramp, len(used), len(tris), len(sets), len(l.layers)),
                   m.pos[used].astype("<f4").tobytes(), m.normal[used].astype("<f4").tobytes()]
            out += [np.nan_to_num(u[used], nan=0, posinf=0, neginf=0).astype("<f4").tobytes() for u in sets]
            out.append(tris.tobytes())
            for x in l.layers:
                name = ""
                if x.image is not None:
                    pic = png(x.image, x.blend in (SOLID, LIGHT))
                    image = key(f"model|{tor.hashes([pic])[0]}")
                    name = key(f"model|{image}|{x.blend}")
                    files[f"swtorfx/t/{image}.png"] = pic
                    shaders[name] = shader(name, image, x.blend)
                out.append(struct.pack("<16sIII10fI", name.encode(), min(x.uv, len(sets) - 1), x.mask + 1, x.keep, *x.move, x.grid is not None))
                if x.grid is not None:
                    out.append(x.grid.astype(np.uint8).tobytes())
            surfaces.append(b"".join(out))
    if total > MAX_TRIANGLES:
        return {}, {}, notes + [f"{path}: {total} triangles are too many"]
    files["swtorfx/%016x.swmdl" % tor.key(path)] = b"SWM1" + struct.pack("<I", len(surfaces)) + b"".join(surfaces)     # an empty one is known to show nothing
    return files, shaders, notes
