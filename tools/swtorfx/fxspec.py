"""An .fxspec: SWTOR's effect graph (class _FxSpec).

A spec has one master group, a list of groups (_fxList) and one list per kind of part: emitters, zaps, sounds, models,
lights and so on. Each group or part names four different relationships, kept apart here:
  owner    _fxOwnerName      the group it belongs to
  attach   _fxAttachTo       what it is fastened to (CASTER, TARGET ... or another part), with _fxAttachBone
  start    _fxStartFxName    whose event starts it, with _fxWhenToStart
  stop     _fxStopFxName     whose event stops it, with _fxWhenToStop

Serialized run state (_fxRunState, ticks, collision results) is source data. It is never the state of an instance.
"""

from __future__ import annotations

import hashlib
import re
from typing import Dict, Iterator, List, Optional, Tuple

from . import nodexml

CLASS = "_FxSpec"
GROUP_LIST = "_fxList"

_TIME = re.compile(r"^\s*(-?)([0-9]{1,8}):([0-9]{1,4}):([0-9]{1,4})(?:\.([0-9]*))?\s*$")
_NUM = r"[-+]?(?:\d+\.?\d*|\.\d+)(?:[eE][-+]?\d+)?"
# Seen in the source: (1,2,3), 1,2,3 without brackets, 1 2 3 with spaces, and one bracket missing or doubled.
_VEC = re.compile(rf"^[\s(]*({_NUM})\s*[,\s]\s*({_NUM})\s*[,\s]\s*({_NUM})[\s)]*$")

TICKS = 10_000_000       # a time is a whole number of 100 ns steps


def ticks(raw: Optional[str]) -> Optional[int]:
    """h:mm:ss.fffffff -> 100 ns steps. Minutes and seconds may pass 59 (0:120:00.000, 0:00:120.000). None when it is not a time."""
    m = _TIME.match(raw or "")
    if not m:
        return None
    s = int(m.group(2)) * 3600 + int(m.group(3)) * 60 + int(m.group(4))
    v = s * TICKS + int((m.group(5) or "")[:7].ljust(7, "0"))
    return -v if m.group(1) else v


def seconds(raw: Optional[str]) -> Optional[float]:
    t = ticks(raw)
    return None if t is None else t / TICKS


def boolean(raw: Optional[str]) -> Optional[bool]:
    return {"true": True, "false": False}.get((raw or "").strip().lower())


def vector(raw: Optional[str]) -> Optional[Tuple[float, float, float]]:
    m = _VEC.match((raw or "").strip())
    return (float(m.group(1)), float(m.group(2)), float(m.group(3))) if m else None


def number(raw: Optional[str]) -> Optional[float]:
    try:
        return float(raw) if raw not in (None, "") else None
    except ValueError:
        return None


class Diagnostic:
    __slots__ = ("code", "level", "where", "value", "text")

    def __init__(self, code: str, level: str, where: str, value: str, text: str):
        self.code, self.level, self.where, self.value, self.text = code, level, where, value, text

    def as_dict(self) -> dict:
        return dict(code=self.code, level=self.level, where=self.where, value=self.value, text=self.text)

    def __repr__(self):
        return f"{self.level}: {self.code} at {self.where}: {self.value!r} ({self.text})"


class Item:
    """A group or a part: typed views over its raw fields."""

    def __init__(self, node: nodexml.Node, kind: str, index: int):
        self.node, self.kind, self.index = node, kind, index

    def raw(self, field: str) -> Optional[str]:
        return self.node.raw(field)

    def _s(self, field: str) -> str:
        return self.node.raw(field) or ""

    name = property(lambda s: s._s("_fxName"))
    owner = property(lambda s: s._s("_fxOwnerName"))
    attach_to = property(lambda s: s._s("_fxAttachTo"))
    attach_bone = property(lambda s: s._s("_fxAttachBone"))
    start_ref = property(lambda s: s._s("_fxStartFxName"))
    stop_ref = property(lambda s: s._s("_fxStopFxName"))
    when_start = property(lambda s: s._s("_fxWhenToStart"))
    when_stop = property(lambda s: s._s("_fxWhenToStop"))
    how_stop = property(lambda s: s._s("_fxHowToStop"))
    resource = property(lambda s: s._s("_fxResourceName"))
    start_delay = property(lambda s: seconds(s.raw("_fxStartDelay")))
    stop_delay = property(lambda s: seconds(s.raw("_fxStopDelay")))
    critical = property(lambda s: boolean(s.raw("_fxCritical")))
    attach_relative = property(lambda s: boolean(s.raw("_fxAttachRelative")))
    speed = property(lambda s: number(s.raw("_fxSpeed")))
    scale = property(lambda s: vector(s.raw("_fxScale")))
    offset = property(lambda s: vector(s.raw("_fxOffset")))
    rotation = property(lambda s: vector(s.raw("_fxRotation")))
    timer_type = property(lambda s: s._s("_fxTimerType"))
    fire_rate = property(lambda s: seconds(s.raw("_fxFireRate")))
    time_out = property(lambda s: seconds(s.raw("_fxTimeOut")))
    control_script = property(lambda s: s._s("_fxControlScript"))

    def where(self) -> str:
        return f"{self.kind}[{self.index}]" if self.index >= 0 else self.kind


class FxSpec:
    def __init__(self, data: bytes, path: str = ""):
        self.path = path
        self.size = len(data)
        self.sha256 = hashlib.sha256(data).hexdigest()
        self.root, self.encoding = nodexml.read(data)
        r = self.root
        if r.tag != "nodeWClasses":
            raise nodexml.FormatError(f"root element is {r.tag!r}, not 'nodeWClasses'")
        by = {k.tag: k for k in r.kids}
        self.classes = [c.text for c in (by["classes"].kids if "classes" in by else [])]
        if CLASS not in self.classes:
            raise nodexml.FormatError(f"classes {self.classes} do not include {CLASS}")
        nodes = [n for n in (by["marshalData"].kids if "marshalData" in by else []) if n.tag == "node"]
        if len(nodes) != 1:
            raise nodexml.FormatError(f"{len(nodes)} nodes in marshalData, expected 1")
        self.node = nodes[0]
        self.node_id = dict(self.node.attrs).get("id")
        self.display_name = self.node.raw("displayName")
        self.spec_key = self.node.raw("SpecKey")
        self.spec_name = self.node.raw("SpecName")
        m = self.node.field("_fxMasterGroup")
        self.master = Item(m, "_fxMasterGroup", -1) if m is not None else None
        self.lists: Dict[str, List[Item]] = {}
        for f in self.node.fields():
            if f.name.endswith("List"):
                self.lists.setdefault(f.name, []).extend(Item(e, f.name, i) for i, e in enumerate(f.entries()))

    @property
    def groups(self) -> List[Item]:
        return self.lists.get(GROUP_LIST, [])

    @property
    def emitters(self) -> List[Item]:
        return self.lists.get("_fxEmitterList", [])

    def parts(self) -> Iterator[Item]:
        for name, items in self.lists.items():
            if name != GROUP_LIST:
                yield from items

    def named(self) -> Dict[str, List[Item]]:
        out: Dict[str, List[Item]] = {}
        for it in ([self.master] if self.master else []) + self.groups + list(self.parts()):
            out.setdefault(it.name, []).append(it)
        return out

    def to_bytes(self) -> bytes:
        return nodexml.write(self.root, self.encoding)

    # ---- what a reader of this spec should know ----
    def diagnostics(self) -> List[Diagnostic]:
        out: List[Diagnostic] = []
        add = lambda *a: out.append(Diagnostic(*a))
        names = self.named()
        if self.spec_key in ("", "0", None):
            add("no-identity-key", "info", "SpecKey", self.spec_key or "", "the key does not identify this effect")
        stem = self.path.replace("\\", "/").rpartition("/")[2].rpartition(".")[0].lower()
        if stem and self.display_name and self.display_name.lower() != stem:
            add("display-name-differs", "info", "displayName", self.display_name,
                "the display name is not the file's name; use the path and the hash as identity")
        for n, items in names.items():
            if len(items) > 1:
                add("duplicate-name", "warning", ", ".join(i.where() for i in items), n,
                    "a reference by this name is ambiguous")
        for it in ([self.master] if self.master else []) + self.groups + list(self.parts()):
            w = it.where()
            for twice in it.node.repeated():
                add("repeated-field", "warning", f"{w}/{twice}", twice, "the field occurs more than once")
            for field, ref in (("_fxOwnerName", it.owner), ("_fxStartFxName", it.start_ref),
                               ("_fxStopFxName", it.stop_ref)):
                if ref and ref not in names:
                    lvl = "info" if it is self.master else "warning"
                    add("external-or-stale-ref", lvl, f"{w}/{field}", ref, "no group or part of this spec has this name")
            if it.control_script:
                add("control-script-not-run", "info", f"{w}/_fxControlScript", it.control_script,
                    "source script names are kept as data and never executed")
            if it.timer_type == "NEVERFIRE" and (it.fire_rate or 0) > 0:
                add("fire-rate-unused", "info", f"{w}/_fxFireRate", it.raw("_fxFireRate") or "",
                    "the timer never fires: this is not a repeat time, lifetime or cooldown")
        for it in self.parts():
            if it.attach_to and it.attach_to in names and names[it.attach_to][0].kind == GROUP_LIST:
                add("attached-to-group", "warning", f"{it.where()}/_fxAttachTo", it.attach_to, "groups have no place")
        return out
