"""Virtual paths of the SWTOR archives: one canonical form, and rules that say how a reference was resolved."""

from __future__ import annotations

import re
from typing import NamedTuple, Tuple

PARTICLES = "/art/fx/particles/"
FXSPECS = "/art/fx/fxspec/"
MAX_PATH = 512


class PathError(ValueError):
    pass


class Ref(NamedTuple):
    original: str                    # the spelling in the source file
    path: str                        # canonical virtual path
    rule: str                        # "absolute", "bare-particle", "fxspec-relative", ...


def canonical(name: str) -> str:
    """Lower case, forward slashes, one leading slash, without the archives' "/resources" prefix.

    Raises PathError for anything that could leave the virtual file system.
    """
    if len(name) > MAX_PATH:
        raise PathError("path too long")
    p = name.strip().replace("\\", "/").lower()
    if not p:
        raise PathError("empty path")
    if "\0" in p or re.match(r"^[a-z]:", p) or p.startswith("//"):
        raise PathError(f"not a virtual path: {name!r}")
    parts = [x for x in p.split("/") if x != ""]
    if any(x in (".", "..") for x in parts):
        raise PathError(f"relative path parts are not allowed: {name!r}")
    if parts and parts[0] == "resources":
        parts = parts[1:]
    if not parts:
        raise PathError("empty path")
    return "/" + "/".join(parts)


def particle(name: str) -> Ref:
    """A .prt reference. A bare file name lives in the particles folder. The map compiler's portal .prt files are a
    different format in a different namespace; they never pass through here."""
    n = name.strip().replace("\\", "/")
    if "/" not in n.strip("/"):
        n = n.strip("/")
        if not n.lower().endswith(".prt"):
            n += ".prt"
        return Ref(name, canonical(PARTICLES + n), "bare-particle")
    return Ref(name, canonical(n if n.lower().endswith(".prt") else n + ".prt"), "absolute")


def fxspec(name: str) -> Ref:
    n = name.strip().replace("\\", "/")
    full = n if n.lower().endswith(".fxspec") else n + ".fxspec"
    p = canonical(full)
    if p.startswith(FXSPECS):
        return Ref(name, p, "absolute")
    return Ref(name, canonical(FXSPECS + full.lstrip("/")), "fxspec-relative")


def with_ext(name: str, ext: str) -> Ref:
    n = name.strip()
    return Ref(name, canonical(n if n.lower().endswith(ext) else n + ext), "absolute")


def texture(name: str) -> Ref:
    """A texture. The source also writes the artist's file (x.psd, x.tga, x.tex) or no extension; the archives hold x.dds."""
    n = name.strip()
    low = n.lower()
    for e in (".psd", ".tga", ".tex"):
        if low.endswith(e):
            return Ref(name, canonical(n[:-len(e)] + ".dds"), "absolute")
    return with_ext(name, ".dds")


def split(path: str) -> Tuple[str, str]:
    a, _, b = path.rpartition("/")
    return a, b
