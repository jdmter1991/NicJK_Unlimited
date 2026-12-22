"""The compiled form of an .fxspec: every name resolved to a node, run state left out, nothing guessed.

build(FxSpec) -> Graph. to_text(Graph) and from_text(bytes) are the .swfx file: one line per fact, times as whole
100 ns steps, all other values exactly as the source wrote them. The engine's own reader of .fxspec must produce the
same text for the same file.

  swfx 2 <dictionary number>
  src "<path>" <sha256 of the source> <bytes>
  id "<displayName>" "<SpecKey>" "<SpecName>" "<node id>"
  doc "<DisplayDescription>"               the artist's own notes, mostly the list of parameters
  n <kind> "<name>"                        a node; its number is its place, 0 is the master group
  o <node numbers>                         owner
  s <event> <delay> <node numbers>         started by the event of any of these nodes
  x <event> <delay> <node numbers>         stopped by it
  t <timeout> <timer type> <timer rate>
  r <field> <word or node numbers>         a place or a part: CASTER, TARGET, NOTHING, ... or nodes
  d "@<parameter>" "<field>"               the caller may override the field with this parameter
  d "<parameter>" "<value>"                the part starts only when the caller gives the parameter this value
  c                                        the source switches these parameters off (_fxCheckDynData is not true)
  f <field> "<value>"                      any other field that differs from the dictionary
  - <field>                                a field of the dictionary that the source does not have
  u <field> "<name>"                       a name that no node of this effect has
"""

from __future__ import annotations

import re
from typing import Dict, List, NamedTuple, Optional, Tuple

from . import fields
from .fxspec import FxSpec, Item, ticks

VERSION = 2

KINDS = (("_fxMasterGroup", "master"), ("_fxList", "group"), ("_fxEmitterList", "emitter"), ("_fxLightningList", "zap"),
         ("_fxModelList", "model"), ("_fxProjectorList", "projector"), ("_fxLightList", "light"),
         ("_fx3DSoundList", "sound3d"), ("_fxSoundList", "sound"), ("_fxTransformerList", "transformer"),
         ("_fxTransformArcList", "arc"), ("_fxAttacherList", "attacher"), ("_fxFollowerList", "follower"),
         ("_fxModelFaderList", "fader"))
KIND_OF = dict(KINDS)

EVENTS = ("NEVER", "ONFXSTART", "ONFXSTOP", "ONFXTIMEOUT", "ONFXTICK", "ONTARGETACHIEVED", "ONTARGETINGCOMPLETE",
          "ONTRANSFORMARCAPEX", "ONANIMATIONNOTE")

# words that stand for something outside the graph
PLACES = ("", "DEFAULT", "CASTER", "TARGET", "NOTHING", "NOTARGET")
# fields that name a place or another part
REFS = ("_fxAttachTo", "_fxStartLoc", "_fxTargetLoc", "_fxTargetName", "_fxAssetName", "_fxAttachThis", "Follow_Target",
        "_fxLightName")
TYPED = ("_fxName", "_fxOwnerName", "_fxStartFxName", "_fxStopFxName", "_fxWhenToStart", "_fxWhenToStop", "_fxStartDelay",
         "_fxStopDelay", "_fxTimeOut", "_fxTimerType", "_fxFireRate", "_fxStartIF", "_fxCheckDynData")
# what a running effect wrote into the file when it was saved, and editor leftovers
RUN_STATE = frozenset("""_fxState _fxRunState _fxStartTick _fxStopTick _fxTickCounter _fxTimer _fxTimeoutTimer _fxStartDelayTimer
 _fxStopDelayTimer _fxAttachDelayTimer _fxLoadTimer _fxCollidedTrajectory _fxCollidedMaterial _fxCollidedPosition _fxCollidedNormal
 _fxCollidedRoom _fxCollidedTime _fxExpiredPosition _fxCurrentlyAttachedTo _fxDebug _fxPreloading _fxCaster _fxTarget _fxDynData
 _mfCounter _mfReversing _mfTimer _mfTotalFrameTime _mfLastDiffuseColor _DEPRECATED_fxSoundHandle""".split())


class When(NamedTuple):
    event: str
    delay: int                  # 100 ns steps
    nodes: Tuple[int, ...]


class Node:
    __slots__ = ("kind", "name", "owner", "start", "stop", "timeout", "timer", "rate", "refs", "params", "params_off", "fields",
                 "absent", "unresolved")

    def __init__(self, kind: str, name: str):
        self.kind, self.name = kind, name
        self.owner: Tuple[int, ...] = ()
        self.start = self.stop = When("NEVER", 0, ())
        self.timeout, self.timer, self.rate = 0, "NEVERFIRE", 0
        self.refs: List[Tuple[str, str, Tuple[int, ...]]] = []      # field, word ("" when nodes are given), nodes
        self.params: List[Tuple[str, str]] = []
        self.params_off = False
        self.fields: List[Tuple[str, str]] = []
        self.absent: List[str] = []
        self.unresolved: List[Tuple[str, str]] = []

    def value(self, field: str) -> Optional[str]:
        """The field as the source wrote it, None when it has none."""
        for k, v in self.fields:
            if k == field:
                return v
        return None if field in self.absent else fields.DEFAULTS.get(self.kind, {}).get(field)

    def ref(self, field: str) -> Tuple[str, Tuple[int, ...]]:
        for f, word, nodes in self.refs:
            if f == field:
                return word, nodes
        return "", ()


class Problem(NamedTuple):
    code: str
    node: int
    field: str
    value: str


class Graph:
    def __init__(self):
        self.path = self.sha256 = self.display = self.spec_key = self.spec_name = self.node_id = self.doc = ""
        self.size = 0
        self.nodes: List[Node] = []
        self.problems: List[Problem] = []       # not part of the file


def _items(spec: FxSpec) -> List[Tuple[str, Item]]:
    out: List[Tuple[str, Item]] = []
    for list_, kind in KINDS:
        if list_ == "_fxMasterGroup":
            if spec.master:
                out.append((kind, spec.master))
        else:
            out += [(kind, it) for it in spec.lists.get(list_, [])]
    return out


_LOW = {c: c + 32 for c in range(65, 91)}


def _low(s: str) -> str:
    return s.translate(_LOW)                            # ASCII only, as in the engine


def build(spec: FxSpec) -> Graph:
    g = Graph()
    g.path, g.sha256, g.size = spec.path, spec.sha256, spec.size
    g.display, g.spec_key, g.spec_name = spec.display_name or "", spec.spec_key or "", spec.spec_name or ""
    g.node_id, g.doc = spec.node_id or "", spec.node.raw("DisplayDescription") or ""
    items = _items(spec)
    known = {x for x, _ in KINDS}
    for name, its in spec.lists.items():
        if name not in known and its:
            g.problems.append(Problem("unknown-list", -1, name, str(len(its))))
    by: Dict[str, List[int]] = {}
    for i, (_, it) in enumerate(items):
        by.setdefault(it.name, []).append(i)
    loose: Dict[str, List[int]] = {}
    for i, (_, it) in enumerate(items):
        loose.setdefault(_low(it.name), []).append(i)

    for i, (kind, it) in enumerate(items):
        n = Node(kind, it.name)
        bad = lambda code, field, value: g.problems.append(Problem(code, i, field, value))

        def find(field: str, name: str) -> Tuple[int, ...]:
            hits = tuple(by.get(name, ()))
            if not hits and name:                       # about 25 references differ from the name in letter case only
                hits = tuple(loose.get(_low(name), ()))
                if hits:
                    bad("letter-case", field, name)
                else:
                    n.unresolved.append((field, name))
            return hits

        def time(field: str) -> int:
            raw = it.raw(field)
            if not (raw or "").strip():
                return 0
            t = ticks(raw)
            if t is None:
                bad("bad-time", field, raw or "")
                n.fields.append((field, raw or ""))
            return t or 0

        def when(ev_field: str, ref_field: str, delay_field: str) -> When:
            ev = it.raw(ev_field) or "NEVER"
            if ev not in EVENTS:
                bad("unknown-event", ev_field, ev)
                n.fields.append((ev_field, ev))
                ev = "NEVER"
            return When(ev, time(delay_field), find(ref_field, it.raw(ref_field) or ""))

        n.owner = find("_fxOwnerName", it.owner)
        n.start = when("_fxWhenToStart", "_fxStartFxName", "_fxStartDelay")
        n.stop = when("_fxWhenToStop", "_fxStopFxName", "_fxStopDelay")
        n.timeout, n.rate, n.timer = time("_fxTimeOut"), time("_fxFireRate"), it.raw("_fxTimerType") or "NEVERFIRE"
        f = it.node.field("_fxStartIF")
        if f is not None and f.kids:
            keys = [k.text or "" for k in f.kids if k.tag == "k"]
            vals = [k.text or "" for k in f.kids if k.tag == "e"]
            if len(keys) != len(vals) or len(keys) + len(vals) != len(f.kids):
                bad("bad-parameter-table", "_fxStartIF", f"{len(keys)} keys, {len(vals)} values")
            n.params = list(zip(keys, vals))
            n.params_off = bool(n.params) and (it.raw("_fxCheckDynData") or "").strip().lower() != "true"
        dic = fields.DEFAULTS.get(kind, {})
        seen = set()
        for x in it.node.fields():
            name = x.name
            if name in TYPED or name in RUN_STATE:
                continue
            if name in seen:                            # the reader's raw() also takes the first one
                bad("repeated-field", name, x.text or "")
                continue
            seen.add(name)
            raw = it.raw(name) if not x.kids else None
            if raw is None:
                bad("nested-field", name, "")
                continue
            if name in REFS:
                if raw in PLACES:
                    n.refs.append((name, raw or "-", ()))
                else:
                    hits = find(name, raw)
                    n.refs.append((name, "" if hits else "?", hits))
            elif dic.get(name) != raw:
                n.fields.append((name, raw))
        n.absent = [k for k in dic if k not in seen]
        g.nodes.append(n)
    return g


# ---- the .swfx text ----
_ESC = {"\\": "\\\\", '"': '\\"', "\n": "\\n", "\r": "\\r", "\t": "\\t"}
_UNESC = {v: k for k, v in _ESC.items()}


def _q(s: str) -> str:
    return '"' + re.sub(r'[\\"\n\r\t]', lambda m: _ESC[m.group()], s) + '"'


def _ids(t: Tuple[int, ...]) -> str:
    return "".join(f" {x}" for x in t)


def to_text(g: Graph) -> bytes:
    o = [f"swfx {VERSION} {fields.DICTIONARY}", f"src {_q(g.path)} {g.sha256} {g.size}",
         f"id {_q(g.display)} {_q(g.spec_key)} {_q(g.spec_name)} {_q(g.node_id)}"]
    if g.doc:
        o.append(f"doc {_q(g.doc)}")
    for n in g.nodes:
        o.append(f"n {n.kind} {_q(n.name)}")
        if n.owner:
            o.append(f"o{_ids(n.owner)}")
        o.append(f"s {n.start.event} {n.start.delay}{_ids(n.start.nodes)}")
        o.append(f"x {n.stop.event} {n.stop.delay}{_ids(n.stop.nodes)}")
        if n.timeout or n.rate or n.timer != "NEVERFIRE":
            o.append(f"t {n.timeout} {n.timer} {n.rate}")
        o += [f"r {f}{_ids(ids) if ids else ' ' + word}" for f, word, ids in n.refs]
        o += [f"d {_q(k)} {_q(v)}" for k, v in n.params]
        if n.params_off:
            o.append("c")
        o += [f"f {k} {_q(v)}" for k, v in n.fields]
        o += [f"- {k}" for k in n.absent]
        o += [f"u {k} {_q(v)}" for k, v in n.unresolved]
    return ("\n".join(o) + "\n").encode("utf-8")


_TOKEN = re.compile(r'"((?:[^"\\]|\\.)*)"|(\S+)')


def _split(ln: str) -> List[str]:
    return [re.sub(r"\\.", lambda m: _UNESC[m.group()], a) if not b else b for a, b in _TOKEN.findall(ln)]


def from_text(data: bytes) -> Graph:
    g = Graph()
    lines = data.decode("utf-8").split("\n")
    head = _split(lines[0])
    if head[:1] != ["swfx"] or head[1:] != [str(VERSION), str(fields.DICTIONARY)]:
        raise ValueError(f"not a .swfx of this version: {lines[0][:40]!r}")
    n = None
    for ln in lines[1:]:
        if not ln:
            continue
        w = _split(ln)
        op, a = w[0], w[1:]
        if op == "src":
            g.path, g.sha256, g.size = a[0], a[1], int(a[2])
        elif op == "id":
            g.display, g.spec_key, g.spec_name, g.node_id = a
        elif op == "doc":
            g.doc = a[0]
        elif op == "c":
            n.params_off = True
        elif op == "n":
            n = Node(a[0], a[1])
            g.nodes.append(n)
        elif op == "o":
            n.owner = tuple(map(int, a))
        elif op == "s":
            n.start = When(a[0], int(a[1]), tuple(map(int, a[2:])))
        elif op == "x":
            n.stop = When(a[0], int(a[1]), tuple(map(int, a[2:])))
        elif op == "t":
            n.timeout, n.timer, n.rate = int(a[0]), a[1], int(a[2])
        elif op == "r":
            n.refs.append((a[0], "", tuple(map(int, a[1:]))) if a[1].isdigit() else (a[0], a[1], ()))
        elif op == "d":
            n.params.append((a[0], a[1]))
        elif op == "f":
            n.fields.append((a[0], a[1]))
        elif op == "-":
            n.absent.append(a[0])
        elif op == "u":
            n.unresolved.append((a[0], a[1]))
        else:
            raise ValueError(f"unknown line {ln[:60]!r}")
    return g
