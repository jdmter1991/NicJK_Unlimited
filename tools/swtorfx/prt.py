"""A SWTOR .prt: one particle or emitter specification (text: "!" comments, Version, AreaGUID, [SETTINGS], .Key=value).

Not to be confused with the portal files (.prt) the map compiler writes.
"""

from __future__ import annotations

import hashlib
import re
from typing import Dict, List, Optional, Tuple

from .nodexml import FormatError

MAX_BYTES = 1024 * 1024
_LINE = re.compile(r"^(\s*)\.([A-Za-z_]\w*)=(.*)$", re.S)
_HEAD = re.compile(r"^([A-Za-z_]\w*)=(.*)$", re.S)


class Prt:
    def __init__(self, data: bytes, path: str = ""):
        if len(data) > MAX_BYTES:
            raise FormatError("particle file too large")
        self.path, self.size = path, len(data)
        self.sha256 = hashlib.sha256(data).hexdigest()
        self.lines = data.decode("latin-1").split("\n")
        self.header: Dict[str, str] = {}
        self.settings: List[Tuple[str, str]] = []
        self.unknown: List[str] = []
        section = ""
        for ln in self.lines:
            s = ln.rstrip("\r")
            t = s.strip()
            if not t or t.startswith("!"):
                continue
            if t.startswith("[") and t.endswith("]"):
                section = t[1:-1]
                continue
            m = _LINE.match(s)
            if m and section == "SETTINGS":
                self.settings.append((m.group(2), m.group(3)))
                continue
            m = _HEAD.match(t)
            if m and not section:
                self.header[m.group(1)] = m.group(2)
                continue
            self.unknown.append(s)
        if not self.settings:
            raise FormatError("no [SETTINGS] in the particle file")

    def raw(self, key: str) -> Optional[str]:
        """The value as written ("" when empty), None when the key is absent."""
        for k, v in self.settings:
            if k == key:
                return v
        return None

    def text(self, key: str) -> str:
        return (self.raw(key) or "").strip()

    @property
    def type(self) -> str:
        return self.text("ParticleType")

    def to_bytes(self) -> bytes:
        return "\n".join(self.lines).encode("latin-1")
