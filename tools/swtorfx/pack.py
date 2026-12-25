"""Makes the files that NicJK plays native SWTOR effects from, out of the user's own SWTOR installation.

usage: python -m swtorfx.pack <Assets folder> <output: folder or .pk3> <package name> [--source] [--sounds] effect...

An effect is its path, "alias=path" to give it a short name as well, or "path@file" for an effect that is a loose file on the disk (its
dependencies still come from the archives). "icon:<file name>=<icon name>" adds the picture of a Force power as gfx/expforce/<file name>.png,
for example icon:swtor_force_lightning=sithsorcerer; "@<file>" reads such words from a list, and @tools/swtorfx/power_icons.txt has the icons of
all powers of the game. "sound:<event>" adds a sound event that the record of a power names itself (the lines "sound" of the .ability files), and
the effect of the game that plays such a one; @tools/swtorfx/power_sounds.txt has those of all powers. "ground:<alias>=<bone>" lets an effect that ends on the target's ground point end at that bone instead,
for example ground:dark_blast_marr=vfx_aim01. --source adds the effects as the game has them, for tests of the compiled form.
--sounds adds the sounds of the effects; without it the package is silent. (--studio <folder>, the older form of it, still does the same.)

The package holds data of the game: it is for the user's own machine and must not be published.
"""

from __future__ import annotations

import io
import json
import math
import os
import re
import struct
import sys
import zipfile
from typing import Dict, List, NamedTuple, Optional, Tuple

import numpy as np
from PIL import Image

from . import graph, model, nodexml, prt, resolve, sound, tor, values, vpath
from .fxspec import FxSpec

SPEAKER = "audio_ability_general_dummy"         # nothing but one sound, whose name it is given: with it the records play their events
BLENDS = ("ZERO", "ONE", "SRCCOLOR", "INVSRCCOLOR", "SRCALPHA", "INVSRCALPHA", "DESTALPHA", "INVDESTALPHA", "DESTCOLOR", "INVDESTCOLOR")
SRC = {"ZERO": "GL_ZERO", "ONE": "GL_ONE", "SRCALPHA": "GL_SRC_ALPHA", "INVSRCALPHA": "GL_ONE_MINUS_SRC_ALPHA", "DESTALPHA": "GL_DST_ALPHA",
       "INVDESTALPHA": "GL_ONE_MINUS_DST_ALPHA", "DESTCOLOR": "GL_DST_COLOR", "INVDESTCOLOR": "GL_ONE_MINUS_DST_COLOR"}
DST = {"ZERO": "GL_ZERO", "ONE": "GL_ONE", "SRCCOLOR": "GL_SRC_COLOR", "INVSRCCOLOR": "GL_ONE_MINUS_SRC_COLOR", "SRCALPHA": "GL_SRC_ALPHA",
       "INVSRCALPHA": "GL_ONE_MINUS_SRC_ALPHA", "DESTALPHA": "GL_DST_ALPHA", "INVDESTALPHA": "GL_ONE_MINUS_DST_ALPHA"}
LUMA = np.array([0.33, 0.34, 0.33], np.float32)         # the weights of the game's own hue shader
MAX_SIDE = 2048
SOFT_LENGTH = 20 * 310      # JA units for a SoftParticle_MaxDepth of 1. The 20 is inferred (docs/swtorfx.md)


class Material(NamedTuple):
    texture: str
    hue: str                    # the ramp as written, "" when the texture keeps its own colours
    src: str
    dst: str
    glow: bool
    two: bool

    @property
    def key(self) -> str:       # the same as MaterialKey in codemp/swtorfx
        tail = "|" + chr(97 + BLENDS.index(self.src)) + chr(97 + BLENDS.index(self.dst)) + ("g" if self.glow else "-") + ("2" if self.two else "1")
        return text_key(f"{self.texture}|{self.hue}{tail}")

    @property
    def image(self) -> str:
        return text_key(f"{self.texture}|{self.hue}")


def no_blade_trails(g: graph.Graph) -> int:
    """The trails that SWTOR draws behind a lit blade never start: a saber of the game has its own. Everything else of the effect stays,
    and so do the numbers of the nodes. Trails on arms, legs and what flies are no such trails."""
    n = 0
    for e in g.nodes:
        if (e.kind == "emitter" and (e.value("_fxAttachBone") or "").lower().startswith("fx_saber") and e.ref("_fxAttachTo")[0] in ("CASTER", "TARGET")
                and "trail" in re.split(r"[\\/]", (e.value("_fxResourceName") or "").lower())[-1]):
            e.start = graph.When("NEVER", 0, ())
            n += 1
    return n


def text_key(s: str) -> str:
    return "%016x" % int(tor.hashes([s.encode("latin-1", "replace")])[0])


def _true(s: Optional[str], default: bool) -> bool:
    s = (s or "").strip().lower()
    return default if not s else s in ("true", "1")


def _number(s: str) -> float:
    try:
        return float(s.strip() or 0)
    except ValueError:
        return 0.0


def _float(s: str, otherwise: float) -> float:
    """as Float in codemp/swtorfx: what the text begins with"""
    m = re.match(r"[-+]?(\d+\.?\d*|\.\d+)([eE][-+]?\d+)?", s)
    return float(m.group(0)) if m else otherwise


def _blend(s: str, default: str) -> str:
    s = s.strip().upper()
    s = s[len("D3DBLEND_"):] if s.startswith("D3DBLEND_") else s
    return s if s in BLENDS else default


def of_particle(p: prt.Prt) -> Optional[Material]:
    if not p.type.startswith("BILLBOARD") or not p.text("TextureName"):
        return None
    hue = p.text("ParticleHueColors") if _true(p.text("UseParticleHueing"), False) else ""
    src, dst = _blend(p.text("SourceBlend"), "SRCALPHA"), _blend(p.text("DestBlend"), "ONE")
    if (src, dst) == ("ZERO", "ZERO"):          # (only there for its ribbon)
        return None
    return Material(vpath.texture(p.text("TextureName")).path, hue, src, dst,
                    p.text("BloomMode") not in ("", "NONE"), _true(p.text("BackFace"), True))


HAZE = ("smoke", "dust", "fog", "steam", "cloud", "mist", "dirt_blast")


def _haze(p: prt.Prt) -> bool:
    """Smoke, dust and the like by the name of the picture. Our own addition: such a puff gets a short soft edge where its file has none,
    else the floor cuts it off in a straight line (docs/swtorfx.md). Prt::Parse in codemp/swtorfx has the same rule."""
    m = of_particle(p)
    return bool(m and (m.src, m.dst) == ("SRCALPHA", "INVSRCALPHA") and p.text("OrientationAxis") in ("", "XYZ")
                and not _true(p.text("AlignToTrajectory"), False) and any(w in m.texture.rsplit("/", 1)[-1] for w in HAZE))


def _most(v) -> float:
    """The largest first number that a value can give, as Value::Most in codemp/swtorfx."""
    if v is None:
        return 0
    if v[0] == "vec":
        return _most(v[1][0])
    if v[0] == "curve":
        return max(_most(x[1]) for x in v[2])
    return max(v[1]) if v[0] == "rand" else v[1] if v[0] == "num" else 0


def _wide_glow(p: prt.Prt) -> bool:
    """A glow that is wider than a man, without a soft edge of its own: the floor cuts it off as it does smoke. Prt::Parse has the same rule."""
    m = of_particle(p)
    if not m or (m.src, m.dst) != ("SRCALPHA", "ONE") or p.text("OrientationAxis") not in ("", "XYZ") or _true(p.text("AlignToTrajectory"), False):
        return False
    try:
        return _most(values.parse(p.text("Size2D"))) >= 0.4
    except values.ValueSyntax:
        return False


def softness(p: prt.Prt) -> Optional[Tuple[int, int]]:
    """How a billboard fades where it meets a surface: SoftParticle_MaxDepth in 100000ths and its sharpness in 1000ths, or None.
    Without a number it has what the client's own shader begins with."""
    if not _true(p.text("UseSoftParticles"), False):
        return None if erosion(p) else (400, 1000) if _haze(p) else (800, 1000) if _wide_glow(p) else None
    depth, sharp = _float(p.text("SoftParticle_MaxDepth"), 0.03), _float(p.text("SoftParticle_Sharpness"), 2)
    depth, sharp = math.floor(depth * 100000 + 0.5), math.floor(sharp * 1000 + 0.5)
    return (depth, sharp) if 0 < depth < 1e7 and 0 < sharp < 1e6 else None


def soft_name(m: Material, soft: Tuple[int, int]) -> str:       # the same as Prt::softMaterial in codemp/swtorfx
    return f"{m.key}_s{soft[0]}_{soft[1]}"


def erosion(p: prt.Prt) -> Optional[Tuple[str, int, int, int]]:
    """What dissolves a billboard over its life (AlphaTestReference): the second picture, the width of the edge in 1000ths, columns and rows of the first one."""
    if not p.text("TextureName2").strip() or not p.text("AlphaTestReference").strip() or not of_particle(p):
        return None
    if _true(p.text("UseSoftParticles"), False) and softness(p):
        return None
    width = re.sub(r"^\[[^:]*:", "", p.text("AlphaThresholdRange").strip())            # one that changes: as at birth
    r = math.floor(_float(width, 0) * 1000 + 0.5)
    sides = [int(_float(p.text(k), 1)) for k in ("RowSize", "ColumnSize")]
    if p.text("TextureNumber").strip() not in ("", "0") and sides == [1, 1]:
        sides = [2, 2]
    return vpath.texture(p.text("TextureName2")).path, r if 0 < r < 1e6 else 0, *[x if 1 <= x <= 64 else 1 for x in sides]


def erode_name(m: Material, e: Tuple[str, int, int, int]) -> str:       # the same as Prt::erodeMaterial in codemp/swtorfx
    return f"{m.key}_e{text_key(e[0] + '|')}_{e[1]}"


def _lasts(decay: str) -> bool:
    """Whether a ribbon can be there at all: a number above 0, or one that is random or changes. The core has the same rule (Lasts)."""
    return any(c in decay for c in "<[") or _number(decay) > 0


def of_ribbon(p: prt.Prt) -> Optional[Material]:
    """What the particle leaves behind: another texture, always added and without the ramp, whatever the particle does (docs/swtorfx.md)."""
    if not p.type.startswith("BILLBOARD") or not _true(p.text("DoTrail"), False) or not _lasts(p.text("TrailDecay")):
        return None
    texture = p.text("TrailTexture") or p.text("TextureName")
    if not texture:
        return None
    return Material(vpath.texture(texture).path, "", "SRCALPHA", "ONE", p.text("BloomMode") not in ("", "NONE"), True)


def of_zap(n: graph.Node) -> Optional[Material]:
    if not (n.value("_fxTextureName") or "").strip():
        return None
    yes = lambda f: (n.value(f) or "")[:1] in ("t", "T")
    return Material(vpath.texture(n.value("_fxTextureName")).path, (n.value("_fxTextureHueRamp") or "") if yes("_fxUseTextureHueing") else "",
                    "SRCALPHA", "INVSRCALPHA" if yes("_fxUseAlphaBlend") else "ONE", n.value("_fxBloomMode") != "NONE", True)


def of_projector(n: graph.Node) -> List[Material]:
    """One for each of its layers that has a picture; the second one counts only where the shape has two."""
    out = []
    for tail in ("", "_layer1") if n.value("_fxProjectionShape") in ("DUAL_PLANAR", "STATICCUBE_PLANAR") else ("",):
        texture = (n.value("_fxProjectionTexture" + tail) or "").strip()
        if texture:
            hue = n.value("_fxProjectorHueRamp" + tail) if (n.value("_fxProjectorUseHueing" + tail) or "")[:1] in ("t", "T") else ""
            out.append(Material(vpath.texture(texture).path, hue or "", "SRCALPHA", "INVSRCALPHA" if n.value("_fxProjectionType") == "ALPHABLEND" else "ONE",
                                False, True))
    return out


def small(png: bytes) -> bytes:
    """The picture in 32 x 32 colours, and how much that has cost it: the engine looks it up at corners where it multiplies two layers."""
    im = Image.open(io.BytesIO(png)).convert("RGBA")
    a = np.asarray(im).astype(np.float32) / 255
    g = model._grid(a)
    back = np.dstack([np.asarray(Image.fromarray(g[..., k]).resize(im.size, Image.BILINEAR)) for k in range(4)]).astype(np.float32) / 255
    lost = float(np.abs(a[..., :3] * a[..., 3:] - back[..., :3] * back[..., 3:]).mean())
    return b"SWG1" + struct.pack("<f", min(lost, 1.0)) + g.tobytes()


def ramp(raw: str) -> Tuple[np.ndarray, str]:
    """256 colours by brightness, and a remark when the ramp could not be used as written."""
    v, note = values.parse(raw), ""
    if v and v[0] == "curve" and v[2][0][1][0] == "curve":
        v, note = v[2][0][1], "a ramp that changes with age: its first look is used"
    if v and v[0] == "color":
        v = ("curve", None, ((0.0, v, "L"),), "")
    if not v or v[0] != "curve":
        raise ValueError(f"not a ramp: {raw[:60]}")
    at, col = [], []
    for t, c, _ in v[2]:
        if c[0] != "color":
            raise ValueError(f"not a ramp: {raw[:60]}")
        at.append(t)
        col.append([x if isinstance(x, float) else sum(x[1][:2]) / 2 for x in c[1][:3]])
    if len(at) > 4:
        note = note or f"{len(at)} colours, the game's shader has 4"
    x = np.linspace(0, 1, 256)
    return np.stack([np.interp(x, at, [c[k] for c in col]) for k in range(3)], 1).astype(np.float32), note


def bake(dds: bytes, hue: str) -> Tuple[bytes, str]:
    im = Image.open(io.BytesIO(dds)).convert("RGBA")
    if max(im.size) > MAX_SIDE:
        im = im.resize([max(1, s * MAX_SIDE // max(im.size)) for s in im.size], Image.LANCZOS)
    note = ""
    if hue:
        table, note = ramp(hue)
        a = np.asarray(im)
        lum = np.clip(a[..., :3].astype(np.float32) @ LUMA + 0.5, 0, 255).astype(np.uint8)
        im = Image.fromarray(np.dstack([np.clip(table[lum] * 255 + 0.5, 0, 255).astype(np.uint8), a[..., 3]]), "RGBA")
    if im.getextrema()[3] == (255, 255):
        im = im.convert("RGB")
    out = io.BytesIO()
    im.save(out, "PNG", compress_level=6)
    return out.getvalue(), note


def shader(m: Material, decal: bool = False, soft: Optional[Tuple[int, int]] = None, erode: Optional[Tuple[str, int, int, int]] = None) -> str:
    """soft: a second material of its own, with a word that renderers without soft particles skip, as every one that begins with q3map"""
    if erode:
        word = f"\tq3map_nicErode swtorfx/t/{text_key(erode[0] + '|')}.png {erode[1] / 1000:g} {erode[2]} {erode[3]}\n"
        name = erode_name(m, erode)
    else:
        word, name = "", soft_name(m, soft) if soft else m.key
    word = word or (f"\tq3map_nicSoft {soft[0] * SOFT_LENGTH / 1e5:g} {soft[1] / 1000:g}\n" if soft else "\tpolygonOffset\n" if decal else "")
    return (f"swtorfx/{'d' if decal else 'm'}/{name}\n{{\n\tcull\ttwosided\n{word}\t{{\n\t\tmap swtorfx/t/{m.image}.png\n\t\tblendFunc {SRC[m.src]} {DST[m.dst]}\n"
            f"\t\trgbGen vertex\n\t\talphaGen vertex\n{chr(9) * 2 + 'glow' + chr(10) if m.glow else ''}\t}}\n}}\n")


class Pack:
    def __init__(self, read, name: str, source: bool = False, sounds: Optional[sound.Sounds] = None):
        self.read, self.name, self.source, self.sounds = read, name, source, sounds
        self.files: Dict[str, bytes] = {}
        self.effects: Dict[str, dict] = {}
        self.aliases: Dict[str, str] = {}
        self.grounds: Dict[str, str] = {}               # alias: bone
        self.materials: Dict[str, Material] = {}
        self.shaders: Dict[str, str] = {}               # of models and projectors, and the soft ones of particles
        self.decals: set = set()
        self.models: Dict[str, bool] = {}
        self.icons: Dict[str, str] = {}
        self.notes: List[str] = []

    def note(self, s: str):
        if s not in self.notes:
            self.notes.append(s)

    def material(self, m: Optional[Material], where: str):
        if m is None or m.key in self.materials:
            return
        if m.src not in SRC or m.dst not in DST:
            return self.note(f"{where}: blend {m.src}/{m.dst} is not possible in JA")
        name = f"swtorfx/t/{m.image}.png"
        if name not in self.files:
            d = self.read(m.texture)
            if d is None:
                return self.note(f"{where}: missing {m.texture}")
            try:
                self.files[name], remark = bake(d, m.hue)
            except (ValueError, OSError, NotImplementedError) as e:
                return self.note(f"{where}: {m.texture}: {e}")
            if remark:
                self.note(f"{where}: {remark}")
        self.materials[m.key] = m

    def decal(self, m: Material, where: str):
        self.material(m, where)
        picture = self.files.get(f"swtorfx/t/{m.image}.png")
        if picture and m.key not in self.decals:
            self.files[f"swtorfx/g/{m.image}.grid"] = small(picture)
            self.decals.add(m.key)
            self.shaders["d/" + m.key] = shader(m, True)

    def model(self, name: str, where: str):
        if not name.strip():
            return
        try:
            path = vpath.with_ext(name, ".gr2").path
        except vpath.PathError as e:
            return self.note(f"{where}: {e}")
        if path in self.models:
            return
        files, shaders, notes = model.convert(path, self.read, text_key)
        self.models[path] = bool(files)
        self.files.update(files)
        self.shaders.update(shaders)
        for n in notes:
            self.note(n)

    def sound(self, n: graph.Node, where: str):
        event = (n.value("_fxResourceName") or "").split(",")[0].strip()
        if not event or not event.lower().startswith("play_"):
            return self.note(f"{where}: no event to play ({event})") if event else None
        self.event(event)

    def power_sound(self, event: str):
        if not re.fullmatch(r"play_\w{1,74}", event, re.ASCII | re.IGNORECASE):
            return self.note(f"sound:{event}: an event is one word that begins with Play_")
        self.add(SPEAKER)
        self.event(event)

    def event(self, event: str):
        if self.sounds is None:
            return self.note("the sounds are left out (no --sounds)")
        if f"swtorfx/{sound.file_key(event)}.snd" not in self.files:
            got, remark = sound.files(self.sounds, event)
            self.files.update(got)
            if remark:
                self.note(remark)

    def add(self, path: str, alias: str = "", data: Optional[bytes] = None):
        path = vpath.fxspec(path).path
        if alias:
            self.aliases[alias] = path
        if path in self.effects:
            return
        c = resolve.closure(path, data, self.read)
        for p, chain in c.missing.items():
            if p.endswith((".prt", ".fxspec")):
                self.note("missing " + " > ".join(chain))
        for p, why in c.bad.items():
            self.note(f"{p}: {why}")
        for p, f in c.files.items():
            d = data if p == path and data is not None else self.read(p)
            base = "swtorfx/%016x" % tor.key(p)
            if f.kind == "prt":
                self.files[base + ".prt"] = d
                m, soft = of_particle(prt.Prt(d, p)), softness(prt.Prt(d, p))
                self.material(m, p)
                if soft and m and m.key in self.materials:
                    self.shaders["m/" + soft_name(m, soft)] = shader(m, soft=soft)
                gone = erosion(prt.Prt(d, p))
                if gone and m and m.key in self.materials:
                    picture = self.read(gone[0])
                    if picture:
                        self.files[f"swtorfx/t/{text_key(gone[0] + '|')}.png"] = bake(picture, "")[0]
                        self.shaders["m/" + erode_name(m, gone)] = shader(m, erode=gone)
                    else:
                        self.note(f"{p}: missing {gone[0]}")
                self.material(of_ribbon(prt.Prt(d, p)), p)
                if prt.Prt(d, p).type == "GRANNY":
                    self.model(prt.Prt(d, p).text("GrannyFileName"), p)
            elif f.kind == "fxspec" and p not in c.bad:
                g = graph.build(FxSpec(d, p))
                no_blade_trails(g)
                self.files[base + ".swfx"] = graph.to_text(g)
                if self.source:
                    self.files[base + ".fxspec"] = d
                for n in g.nodes:
                    if n.kind == "zap":
                        self.material(of_zap(n), f"{p}/{n.name}")
                    elif n.kind == "projector":
                        for m in of_projector(n):
                            self.decal(m, f"{p}/{n.name}")
                    elif n.kind == "model":
                        self.model(n.value("_fxResourceName") or "", f"{p}/{n.name}")
                    elif n.kind in ("sound3d", "sound"):
                        self.sound(n, f"{p}/{n.name}")
                self.effects[p] = {"key": base[8:], "sha256": f.sha256, "size": f.size, "root": p == path}

    def icon(self, name: str, icon: str):
        """The picture of a Force power. name: its id, or the last part of its "icon" key."""
        if not re.fullmatch(r"[a-z0-9_]{1,47}", name) or not re.fullmatch(r"[\w.-]+", icon, re.ASCII):
            return self.note(f"icon:{name}={icon}: only letters, digits and _, the first name in small letters")
        d = self.read(f"/resources/gfx/icons/{icon.lower()}.dds")
        if d is None:
            return self.note(f"{name}: missing icon {icon}")
        try:
            im = Image.open(io.BytesIO(bake(d, "")[0])).resize((64, 64), Image.LANCZOS)
        except (ValueError, OSError, NotImplementedError) as e:
            return self.note(f"{name}: icon {icon}: {e}")
        out = io.BytesIO()
        im.save(out, "PNG", compress_level=6)
        self.files[f"gfx/expforce/{name}.png"] = out.getvalue()
        self.icons[name] = icon.lower()

    def finish(self, build: str) -> Dict[str, bytes]:
        out = dict(self.files)
        out[f"shaders/swtorfx_{self.name}.shader"] = "\n".join([shader(m) for _, m in sorted(self.materials.items())] + [s for _, s in sorted(self.shaders.items())]).encode()
        out[f"swtorfx/{self.name}.index"] = "".join(f"{e['key']} {p}\n" for p, e in sorted(self.effects.items())).encode()
        if self.aliases:            # an empty table would hide the names of another package
            out["ext_data/swtorfx.cfg"] = "".join(f'{a} "{p}"' + (f" target_ground={self.grounds[a]}" if a in self.grounds else "") + "\n" for a, p in sorted(self.aliases.items())).encode()
        out[f"swtorfx/{self.name}.json"] = json.dumps({"format": 1, "source_build": build, "effects": self.effects, "aliases": self.aliases,
            "materials": {k: m._asdict() for k, m in sorted(self.materials.items())}, "models": self.models, "icons": self.icons, "notes": self.notes,
            "files": sorted(out)}, indent=1).encode()        # (who packs them again can tell whether one was lost on the way)
        return out


def write(out: str, files: Dict[str, bytes]):
    if out.lower().endswith(".pk3"):
        with zipfile.ZipFile(out + ".part", "w", zipfile.ZIP_DEFLATED) as z:
            for n in sorted(files):
                z.writestr(zipfile.ZipInfo(n, (2020, 1, 1, 0, 0, 0)), files[n], zipfile.ZIP_STORED if n.endswith((".png", ".wav")) else zipfile.ZIP_DEFLATED)
        os.replace(out + ".part", out)
        return
    for n, d in files.items():
        p = os.path.join(out, *n.split("/"))
        os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p, "wb") as f:
            f.write(d)


def words(path: str) -> List[str]:
    """A list of effects, icons and sounds, one on each line; "#" begins a comment."""
    with open(path, encoding="utf-8") as f:
        return [w for w in (line.partition("#")[0].strip() for line in f) if w]


def main(argv: List[str]) -> int:
    source = "--source" in argv
    studio = "own" if "--sounds" in argv else ""
    argv = [a for a in argv if a not in ("--source", "--sounds")]
    if "--studio" in argv[:-1]:
        i = argv.index("--studio")
        studio = argv[i + 1]
        del argv[i:i + 2]
    argv = argv[:3] + [w for a in argv[3:] for w in (words(a[1:]) if a.startswith("@") else [a])]
    if len(argv) < 4:
        print(__doc__)
        return 2
    arch = tor.Archives(argv[0])
    known: Dict[str, Optional[bytes]] = {}

    def read(p: str) -> Optional[bytes]:
        if p not in known:
            known[p] = arch.read(p)
        return known[p]

    pack = Pack(read, argv[2], source, sound.of_game(arch, studio) if studio else None)
    fill(pack, argv[3:])
    files = pack.finish(arch.build())
    write(argv[1], files)
    print(f"{argv[1]}: {len(pack.effects)} effects, {len(pack.materials)} materials, {sum(pack.models.values())} models, {len(pack.icons)} icons, {len(files)} files, {sum(map(len, files.values())) / 1e6:.1f} MB")
    for n in pack.notes:
        print("  " + n)
    return 0


def fill(pack: Pack, asked: List[str], step=lambda i: None):
    """Everything that a list of words asks for."""
    for i, a in enumerate(asked):
        step(i)
        if a.startswith("ground:"):
            alias, _, bone = a[7:].partition("=")
            if not re.fullmatch(r"\w{1,31}", bone, re.ASCII):
                raise SystemExit(f"{a}: no bone")
            pack.grounds[alias] = bone
            continue
        if a.startswith("sound:"):
            pack.power_sound(a[6:])
            continue
        if a.startswith("icon:"):
            pack.icon(*a[5:].partition("=")[::2])
            continue
        alias, eq, rest = a.rpartition("=")
        path, at, disk = rest.partition("@")
        try:
            pack.add(path, alias, open(disk, "rb").read() if at else None)
        except (nodexml.FormatError, vpath.PathError, OSError) as e:
            raise SystemExit(f"{path}: {e}")
    for alias in pack.grounds:
        if alias not in pack.aliases:
            raise SystemExit(f"ground:{alias}: no effect with this name")


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
