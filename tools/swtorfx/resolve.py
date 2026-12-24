"""Everything an effect needs, followed through the source files with bounded depth and count.

read(path) -> bytes or None gives a file by its canonical virtual path. Edges keep the field they came from, so a
missing file can be reported with its whole chain.
"""

from __future__ import annotations

import hashlib
from collections import deque
from typing import Callable, Dict, List, NamedTuple, Optional

from . import nodexml, prt, vpath
from .fxspec import FxSpec

MAX_FILES = 4096
MAX_CHAIN = 24

# names the game's engine provides itself; there is no such file in the archives
ENGINE = {"/engine/projector.ext", "/engine/zap.zzp", "/engine/light.lit"}

_DDS = vpath.texture
_COLOURS = ("Blue", "Green", "Orange", "Purple", "Red", "White", "Yellow")
PRT_LINKS = {"EmitSpec": vpath.particle, "EmitAtDeathSpec": vpath.particle, "EmitFXSpec": vpath.fxspec,
             "FxSpecName": vpath.fxspec, "GrannyFileName": lambda n: vpath.with_ext(n, ".gr2"),
             "TextureName": _DDS, "TextureName2": _DDS, "TrailTexture": _DDS,
             **{f"{t}_{c}": _DDS for t in ("Texture", "TrailTexture") for c in _COLOURS}}


# further file names of the effect graph, by part list; all of them are textures, often without an extension
SPEC_TEXTURES = {"_fxLightningList": ("_fxTextureName",),
                 "_fxProjectorList": ("_fxProjectionTexture", "_fxProjectionTexture_layer1"),
                 "_fxLightList": ("_fxFalloff", "_fxIllumMap", "_fxRampMap")}
SOUND_LISTS = ("_fx3DSoundList", "_fxSoundList")


class Edge(NamedTuple):
    source: str
    field: str
    original: str
    target: str
    rule: str


class File(NamedTuple):
    path: str
    kind: str
    size: int
    sha256: str


class Closure:
    def __init__(self, root: str):
        self.root = root
        self.files: Dict[str, File] = {}
        self.edges: List[Edge] = []
        self.missing: Dict[str, List[str]] = {}
        self.bad: Dict[str, str] = {}
        self.unfollowed: List[Edge] = []            # references of a kind this version does not follow
        self.cycles: List[List[str]] = []
        self.truncated = False

    @property
    def complete(self) -> bool:
        return not (self.missing or self.bad or self.truncated or self.unfollowed)


def links_of(parsed):
    """(field, original, Ref or None) of a parsed FxSpec or Prt."""
    if isinstance(parsed, FxSpec):
        for it in parsed.parts():
            for f in SPEC_TEXTURES.get(it.kind, ()):
                if (it.raw(f) or "").strip():
                    yield f"{it.where()}/{f}", it.raw(f), _DDS(it.raw(f))
            r = it.resource
            if not r:
                continue
            if it.kind in SOUND_LISTS and "." not in r:
                yield f"{it.where()}/_fxResourceName", r, vpath.Ref(r, r.lower(), "sound-event")
                continue
            low = r.lower()
            if low.endswith(".prt"):
                yield f"{it.where()}/_fxResourceName", r, vpath.particle(r)
            elif low.endswith(".fxspec"):
                yield f"{it.where()}/_fxResourceName", r, vpath.fxspec(r)
            elif "." in low.replace("\\", "/").rpartition("/")[2] and ("/" in low or "\\" in low):
                c = vpath.canonical(r)
                yield f"{it.where()}/_fxResourceName", r, vpath.Ref(r, c, "engine" if c in ENGINE else "absolute")
            else:
                yield f"{it.where()}/_fxResourceName", r, None
    elif isinstance(parsed, prt.Prt):
        for key, make in PRT_LINKS.items():
            if parsed.text(key):
                yield key, parsed.text(key), make(parsed.text(key))


def _links(path: str, data: bytes):
    if path.endswith(".fxspec"):
        return links_of(FxSpec(data, path))
    if path.endswith(".prt"):
        return links_of(prt.Prt(data, path))
    return iter(())


def closure(root: str, data: Optional[bytes], read: Callable[[str], Optional[bytes]]) -> Closure:
    """The files root needs. data: root's own bytes when it is not in the archives (a loose file)."""
    c = Closure(root)
    chain: Dict[str, List[str]] = {root: [root]}
    todo = deque([root])
    while todo:
        path = todo.popleft()
        d = data if path == root and data is not None else read(path)
        if d is None:
            c.missing[path] = chain[path]
            continue
        c.files[path] = File(path, path.rpartition(".")[2], len(d), hashlib.sha256(d).hexdigest())
        try:
            links = list(_links(path, d))
        except (nodexml.FormatError, vpath.PathError) as e:
            c.bad[path] = str(e)
            continue
        for field, original, ref in links:
            if ref is None:
                c.unfollowed.append(Edge(path, field, original, "", "unknown-kind"))
                continue
            c.edges.append(Edge(path, field, original, ref.path, ref.rule))
            if ref.rule in ("engine", "sound-event"):       # no file of its own
                continue
            if ref.path in chain[path]:
                c.cycles.append(chain[path] + [ref.path])
            if ref.path in chain:
                continue
            if len(chain) >= MAX_FILES or len(chain[path]) >= MAX_CHAIN:
                c.truncated = True
                continue
            chain[ref.path] = chain[path] + [ref.path]
            todo.append(ref.path)
    return c
