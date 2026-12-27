"""The sounds of an effect: from the name of a Wwise event to WAV files that Jedi Academy plays.

An event plays a tree of objects: sounds, containers that take their sounds in turn or at random, layers that play together. JA plays plain
files, so the tree is mixed here: up to four variants of a sound that plays once, one seamless loop for a sound that goes on. An event may end
its own sounds after a while, with a fade: that is mixed as well, and such a sound is one that plays once, unless it is very long. A random order
is therefore the same at every repeat, and distance curves, buses and game parameters are left out.

Banks are read here (version 62), the sounds in them, which are in Wwise's own form of Vorbis, by vorbis.py.

  .snd, one for each event:   loop 0|1      goes on until it is stopped
                              limit <s>     ends after this time
                              file <path> <s>   a variant and its length; none: the game itself has no such event
"""

from __future__ import annotations

import collections
import os
import random
import struct
import sys
from typing import Callable, Dict, Iterable, List, NamedTuple, Optional, Tuple

import numpy as np

from . import tor, vorbis

RATE = 22050
LONGEST, LOOP, WRAP = 12.0, 10.0, 0.25          # seconds: a sound that plays once, a mixed loop, the fade over its seam
VARIANTS = 4
SOUND, ACTION, EVENT, RANDOM, SWITCH, MIXER, LAYER = 2, 3, 4, 5, 6, 7, 9
VOLUME, PITCH, REPEATS, DELAY, FADE = 0, 2, 6, 0x0D, 0x0E


def fnv(name: str) -> int:
    h = 2166136261
    for b in name.lower().encode("latin-1", "ignore"):
        h = (h * 16777619 & 0xFFFFFFFF) ^ b
    return h


def file_key(event: str) -> str:
    return "%016x" % tor.key("/sound/" + event.strip().lower())


def sections(d: bytes) -> Dict[bytes, Tuple[int, int]]:
    out, o = {}, 0
    while o + 8 <= len(d):
        n = struct.unpack_from("<I", d, o + 4)[0]
        out[d[o:o + 4]] = (o + 8, n)
        o += 8 + n
    return out


def objects(d: bytes) -> Iterable[Tuple[int, int, bytes]]:
    at = sections(d).get(b"HIRC")
    if not at or at[1] < 4:
        return
    o, end = at[0] + 4, min(at[0] + at[1], len(d))
    for _ in range(struct.unpack_from("<I", d, at[0])[0]):
        if o + 9 > end:
            return
        kind, size, oid = struct.unpack_from("<BII", d, o)
        yield oid, kind, d[o + 9:o + 5 + size]
        o += 5 + size


def bundle(b: bytes, o: int, ranged: bool) -> Tuple[Dict[int, bytes], int]:
    """Properties: how many, their ids, their values (a pair for a random range)."""
    n, w = b[o], 8 if ranged else 4
    ids = b[o + 1:o + 1 + n]
    o += 1 + n
    return {k: b[o + i * w:o + i * w + w] for i, k in enumerate(ids)}, o + n * w


class Node(NamedTuple):
    kind: int
    parent: int
    gain: float
    cents: float
    spread: Tuple[float, float]         # half the random range of both
    repeats: Optional[int]              # 0: for ever
    source: int
    body: bytes
    rest: int


def node(kind: int, b: bytes) -> Node:
    o = source = 0
    if kind == SOUND:
        source = struct.unpack_from("<I", b, 8)[0]
        o = (24 if struct.unpack_from("<I", b, 4)[0] == 0 else 16) + 1
    o += 2 + (1 + 7 * b[o + 1] if b[o + 1] else 0)
    parent = struct.unpack_from("<I", b, o + 4)[0]
    p, o = bundle(b, o + 10, False)
    r, o = bundle(b, o, True)
    f = lambda k: struct.unpack("<f", p[k])[0] if k in p else 0.0
    lo_hi = lambda k: struct.unpack("<2f", r[k]) if k in r else (0.0, 0.0)
    v, c = lo_hi(VOLUME), lo_hi(PITCH)
    return Node(kind, parent, f(VOLUME) + sum(v) / 2, f(PITCH) + sum(c) / 2, ((v[1] - v[0]) / 2, (c[1] - c[0]) / 2),
                struct.unpack("<I", p[REPEATS])[0] if REPEATS in p else None, source, b, o)


class Turn(NamedTuple):
    """How a container takes its children."""
    order: List[int]
    loops: int                          # 0: for ever
    seconds: float
    fade: int                           # 1, 2: cross-fade, 3: pause, 4: none, 5: one starts every `seconds`
    sequence: bool
    goes_on: bool


def turn(n: Node, kids: List[int]) -> Optional[Turn]:
    b = n.body
    for o in range(n.rest + 24, len(b) - 3 - 4 * len(kids)):
        if struct.unpack_from("<I", b, o)[0] == len(kids) and sorted(struct.unpack_from(f"<{len(kids)}I", b, o + 4)) == sorted(kids):
            loops, ms, _, _, _, fade, _, mode, _, _, _, on, _ = struct.unpack_from("<HfffHBBBBBBBB", b, o - 24)
            p = o + 4 + 4 * len(kids)
            count = struct.unpack_from("<H", b, p)[0] if p + 2 <= len(b) else 0
            step = (len(b) - p - 2) // count if count else 0
            order = [struct.unpack_from("<I", b, p + 2 + i * step)[0] for i in range(count)] if step >= 4 else []
            return Turn(order if order and set(order) <= set(kids) else sorted(kids), loops, ms / 1000, fade, mode == 1, bool(on))
    return None


def resample(a: np.ndarray, ratio: float) -> np.ndarray:
    """ratio: input samples for one output sample."""
    if ratio > 1.001 and len(a) > 1:
        t = np.arange(-32, 33)
        h = np.sinc(t * 0.95 / ratio) * np.blackman(65)
        a = np.convolve(a, h / h.sum(), "same")
    return np.interp(np.arange(max(1, int(len(a) / ratio))) * ratio, np.arange(len(a)), a).astype(np.float32)


def join(parts: List[np.ndarray], over: List[int]) -> np.ndarray:
    """Parts one after another; over[i] samples of part i + 1 lie over the end of the one before (below 0: a pause)."""
    at, starts = 0, [0]
    for a, o in zip(parts, over):
        at += len(a) - min(o, len(a))
        starts.append(at)
    out = np.zeros(max(s + len(a) for s, a in zip(starts, parts)), np.float32)
    for i, (s, a) in enumerate(zip(starts, parts)):
        a = a.copy()
        for n, side in ((over[i - 1] if i else 0, 0), (over[i] if i < len(parts) - 1 else 0, 1)):
            n = min(n, len(a))
            if n > 0:
                r = np.sin(np.linspace(0, np.pi / 2, n, dtype=np.float32))
                if side:
                    a[-n:] *= r[::-1]
                else:
                    a[:n] *= r
        out[s:s + len(a)] += a
    return out


class Sounds:
    def __init__(self, banks: Iterable[Tuple[int, bytes]], read: Callable[[int], bytes], decode: Callable[[bytes], Tuple[np.ndarray, int]]):
        self.read, self.decode = read, decode
        self.nodes: Dict[int, Node] = {}
        self.actions: Dict[int, bytes] = {}
        self.events: Dict[int, List[int]] = {}
        self.where: Dict[int, Tuple[int, int, int]] = {}
        self.kids: Dict[int, List[int]] = collections.defaultdict(list)
        self.pcm: Dict[int, Tuple[np.ndarray, int]] = {}
        self.notes: List[str] = []
        for key, d in banks:
            s = sections(d)
            if b"DIDX" in s and b"DATA" in s:
                for i in range(s[b"DIDX"][1] // 12):
                    wid, off, size = struct.unpack_from("<III", d, s[b"DIDX"][0] + 12 * i)
                    self.where.setdefault(wid, (key, s[b"DATA"][0] + off, size))
            for oid, kind, b in objects(d):
                if kind == EVENT:
                    self.events[oid] = list(struct.unpack_from(f"<{struct.unpack_from('<I', b)[0]}I", b, 4))
                elif kind == ACTION:
                    self.actions[oid] = b
                elif kind in (SOUND, RANDOM, SWITCH, MIXER, LAYER) and oid not in self.nodes:
                    try:
                        n = self.nodes[oid] = node(kind, b)
                    except (struct.error, IndexError):
                        continue
                    self.kids[n.parent].append(oid)

    def samples(self, wid: int) -> Tuple[np.ndarray, int]:
        if wid not in self.pcm:
            if wid not in self.where:
                raise KeyError(f"sound {wid} is not in the banks (streamed)")
            key, off, size = self.where[wid]
            a, rate = self.decode(self.read(key)[off:off + size])
            self.pcm[wid] = (np.asarray(a, np.float32).reshape(len(a), -1).mean(1), rate)
        return self.pcm[wid]

    def play(self, oid: int, seconds: float, r: random.Random, pick: int, gain: float = 0, cents: float = 0) -> Tuple[np.ndarray, bool]:
        """(at most this many seconds of an object, whether it would go on for ever)"""
        n = self.nodes[oid]
        gain += n.gain + r.uniform(-1, 1) * n.spread[0]
        cents += n.cents + r.uniform(-1, 1) * n.spread[1]
        kids = self.kids.get(oid, [])
        most = int(seconds * RATE)
        if n.kind == SOUND:
            a, rate = self.samples(n.source)
            a = resample(a[:int(seconds * rate * 2) + 1], rate * 2 ** (cents / 1200) / RATE) * np.float32(10 ** (gain / 20))
            if n.repeats == 0 or (n.repeats or 0) > 1:
                a = np.tile(a, min(n.repeats or most, most // len(a) + 1))
            return a[:most], n.repeats == 0
        if not kids:
            return np.zeros(1, np.float32), False
        if n.kind == LAYER:
            got = [self.play(k, seconds, r, pick, gain, cents) for k in sorted(kids)]
            out = np.zeros(max(len(a) for a, _ in got), np.float32)
            for a, _ in got:
                out[:len(a)] += a
            return out, any(on for _, on in got)
        t = turn(n, kids) if n.kind == RANDOM else None
        if t is None:
            self.notes.append(f"object {oid}: a kind {n.kind} container, its first sound is used")
            return self.play(sorted(kids)[0], seconds, r, pick, gain, cents)
        if not t.goes_on:
            return self.play(t.order[pick % len(t.order)], seconds, r, pick, gain, cents)
        parts, over, length, rounds = [], [], 0, 0
        while length < most and (t.loops == 0 or rounds < t.loops):
            order = t.order[:] if t.sequence else r.sample(t.order, len(t.order))
            for k in order:
                a, on = self.play(k, seconds, r, pick, gain, cents)
                if parts:
                    last = len(parts[-1])
                    over.append({1: min(int(t.seconds * RATE), last // 2, len(a) // 2), 2: min(int(t.seconds * RATE), last // 2, len(a) // 2),
                                 3: -int(t.seconds * RATE), 5: last - int(t.seconds * RATE)}.get(t.fade, 0))
                    length -= over[-1]
                parts.append(a)
                length += len(a)
                if on or length >= most:
                    return join(parts, over)[:most], on or t.loops == 0
            rounds += 1
        return join(parts, over)[:most], t.loops == 0

    def lone_loop(self, oid: int) -> bool:
        while self.nodes[oid].kind != SOUND:
            kids = self.kids.get(oid, [])
            if len(kids) != 1:
                return False
            oid = kids[0]
        return self.nodes[oid].repeats == 0

    def event(self, name: str) -> Optional[Tuple[List[np.ndarray], bool, float]]:
        """(variants, goes on, ends after s or 0), None when no bank has the event or it plays nothing."""
        plays, stops, limit = [], [], 0.0
        for a in self.events.get(fnv(name), []):
            b = self.actions.get(a, b"")
            if len(b) < 8:
                continue
            what, target = struct.unpack_from("<HI", b)
            p, o = bundle(b, 6, False)
            spread = bundle(b, o, True)[0]
            delay, fade = ((struct.unpack("<I", p[k])[0] if k in p else 0) / 1000 + (sum(struct.unpack("<2i", spread[k])) / 2000 if k in spread else 0)
                           for k in (DELAY, FADE))
            if what >> 8 == 4 and target in self.nodes:
                gain, cents, line = 0.0, 0.0, [target]
                up = self.nodes[target].parent
                for _ in range(32):
                    if up not in self.nodes:
                        break
                    line.append(up)
                    gain, cents, up = gain + self.nodes[up].gain, cents + self.nodes[up].cents, self.nodes[up].parent
                plays.append((target, delay, fade, gain, cents, line))
            elif what >> 8 == 1 and delay > 0:
                stops.append((delay, fade, target))             # at once: it ends an earlier one, or something else
        if not plays:
            return None
        out: List[np.ndarray] = []
        alone = len(plays) == 1 and self.lone_loop(plays[0][0])
        ends = [min(((d, f) for d, f, t in stops if t in p[5]), default=None) for p in plays]
        limit = max((sum(e) for e in ends if e), default=0.0)
        whole = limit <= LONGEST                                # its end can be a part of the file
        for v in range(VARIANTS):
            r, mix, goes_on = random.Random(fnv(name) + v), np.zeros(1, np.float32), False
            for (target, delay, fade, gain, cents, _), end in zip(plays, ends):
                a, on = self.play(target, LONGEST, r, v, gain, cents)
                if end and whole:
                    stay, out_ = max(int((end[0] - delay) * RATE), 0), max(int(end[1] * RATE), 1)
                    a, on = a[:stay + out_].copy(), False
                    a[stay:] *= 1 - np.arange(len(a) - min(stay, len(a)), dtype=np.float32) / out_
                n = min(int(fade * RATE), len(a))
                if n and not on:
                    a[:n] *= np.linspace(0, 1, n, dtype=np.float32)
                at = 0 if on else int(delay * RATE)
                if at + len(a) > len(mix):
                    mix = np.pad(mix, (0, at + len(a) - len(mix)))
                mix[at:at + len(a)] += a
                goes_on |= on
            if goes_on:
                w, n = int(WRAP * RATE), int(LOOP * RATE)
                if alone:
                    a, rate = self.samples(self._leaf(plays[0][0]))
                    one = int(len(a) / (rate * 2 ** (self._cents(plays[0]) / 1200) / RATE))
                    if one <= len(mix) // 2:
                        return [mix[:one * max(1, int(RATE // max(one, 1)))]], True, limit
                if len(mix) >= n + w:
                    x = np.linspace(0, np.pi / 2, w, dtype=np.float32)
                    mix[:w] = mix[:w] * np.sin(x) + mix[n:n + w] * np.cos(x)
                    mix = mix[:n]
                return [mix], True, limit
            if not any(len(a) == len(mix) and np.array_equal(a, mix) for a in out):
                out.append(mix)
        return out, False, 0.0

    def _leaf(self, oid: int) -> int:
        while self.nodes[oid].kind != SOUND:
            oid = self.kids[oid][0]
        return self.nodes[oid].source

    def _cents(self, play) -> float:
        oid, cents = play[0], play[4]
        while True:
            cents += self.nodes[oid].cents
            if self.nodes[oid].kind == SOUND:
                return cents
            oid = self.kids[oid][0]


def wav(a: np.ndarray) -> bytes:
    s = np.clip(a * (1 / max(1.0, float(np.abs(a).max(initial=0)))) * 32767, -32767, 32767).astype("<i2").tobytes()
    return struct.pack("<4sI4s4sIHHIIHH4sI", b"RIFF", 36 + len(s), b"WAVE", b"fmt ", 16, 1, 1, RATE, RATE * 2, 2, 16, b"data", len(s)) + s


# Measured at the third-person listener with JA effects at 0.5. Lift only
# quiet foreground cues. Keep relative levels across random takes and leave
# the loud attacks, environmental beds and secondary ticks alone.
_EVENT_DB = {
    "play_ability_jediconsular_benevolence_prebuff": 8,
    "play_ability_jediconsular_benevolence_buff": 8,
    "play_ability_jediconsular_benevolence_castloop": 8,
    "play_ability_jediconsular_salvation_cast": 10,
    "play_ability_jediconsular_forcebreach_wave": 5,
    "play_ability_jediconsular_revive_cast": 5,
    "play_ability_sithinquisitor_creepingterror_cast": 12,
    "play_ability_sithinquisitor_creepingterror_targetloop": 12,
    "play_ability_sithwarrior_feint_activate": 6,
}


def files(sounds: Sounds, event: str) -> Tuple[Dict[str, bytes], str]:
    """The files of one event and a remark."""
    base, note = file_key(event), ""
    try:
        got = sounds.event(event)
    except (KeyError, ValueError, struct.error) as e:
        got, note = None, f"{event}: {e}"
    if got is None:
        return {f"swtorfx/{base}.snd": b"loop 0\n"}, note or f"{event}: no sound in the game's banks"
    out, text = {}, f"loop {int(got[1])}\n" + (f"limit {got[2]:g}\n" if got[2] else "")
    # A missing branch can leave just the initial zero sample in the mix.
    # Preserve real takes (including quiet ones) and their existing file names.
    for i, a in enumerate(got[0]):
        if len(a) <= 1 and not np.any(a):
            continue
        name = f"swtorfx/s/{base}{i}.wav"
        db = _EVENT_DB.get(event.strip().lower(), 0)
        out[name] = wav(a * (10 ** (db / 20)) if db else a)
        text += f"file {name} {len(a) / RATE:.2f}\n"
    out[f"swtorfx/{base}.snd"] = text.encode()
    return out, note


def of_game(arch: tor.Archives, studio: str = "") -> Sounds:
    """The banks of an installation. (studio: not needed any more)"""
    take = {i for i, n in enumerate(arch.names) if "_bnk_" in n and "_streamed" not in n}
    rows = [int(r) for r in np.nonzero(np.isin(arch.archive, list(take)))[0]]
    rows.sort(key=lambda r: (int(arch.archive[r]), int(arch.rows[r]["offset"])))
    by_key = {int(arch.keys[r]): r for r in rows}

    def banks():
        for r in rows:
            s = arch.slot(r)
            with_head = tor.read_slot(arch.file(s.archive), s, lambda h: h[:4] == b"BKHD")
            if with_head:
                yield s.key, with_head
    return Sounds(banks(), lambda k: arch.read_row(by_key[k]), vorbis.decode)
