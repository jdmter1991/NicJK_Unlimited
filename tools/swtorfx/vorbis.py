"""Decodes the sounds of SWTOR's banks: Vorbis I in the packed form of Wwise, to PCM.

Written from the public specification (https://xiph.org/vorbis/doc/Vorbis_I_spec.html). What Wwise leaves out of a stream is described by
ww2ogg (https://github.com/hcs64/ww2ogg, Adam Gashlin, BSD licence); its library of codebooks is in the folder ww2ogg, with the licence.

A file is a RIFF whose "fmt " is 0x42 bytes long, codec 0xFFFF. At fmt + 0x18: samples, kind of packets, 0x10 where the setup is in "data",
0x14 where the sound begins, 0x28 and 0x29 the two block sizes as powers of two. In "data": u16 size and packet, again and again.
Left out: the first two headers, the codebooks themselves (a number of 10 bits stands for one), the types of floors and mappings, the type
of each packet, and the shapes of the windows beside a long block: they follow from the blocks before and after.
"""

from __future__ import annotations

import functools
import os
import struct
from typing import Dict, List, NamedTuple, Optional, Tuple

import numpy as np

from .nodexml import FormatError

LIBRARY = os.path.join(os.path.dirname(os.path.abspath(__file__)), "ww2ogg", "packed_codebooks_aoTuV_603.bin")
FAST = 10                                   # bits that one look into a table settles
PLAIN = (0x4A, 0x4B, 0x69, 0x70)            # kinds whose packets keep their type and window bits
RANGES = (256, 128, 86, 64)
DB = 10.0 ** ((np.arange(256) - 255) * 0.546875 / 20)


class Bits:
    """Least significant bit first. Behind the end there are zeros, and `over` says so."""
    __slots__ = ("v", "at", "end")

    def __init__(self, d: bytes):
        self.v, self.at, self.end = int.from_bytes(d, "little"), 0, len(d) * 8

    def __call__(self, n: int) -> int:
        r = (self.v >> self.at) & ((1 << n) - 1)
        self.at += n
        return r

    @property
    def over(self) -> bool:
        return self.at > self.end


class Book:
    def __init__(self, b: Bits):
        self.dims, entries = b(4), b(14)
        lengths = [0] * entries
        if b(1):                            # ordered: how many have each length
            i, length = 0, b(5) + 1
            while i < entries:
                n = b((entries - i).bit_length())
                if i + n > entries or length > 32:
                    raise FormatError("a codebook is damaged")
                lengths[i:i + n] = [length] * n
                i, length = i + n, length + 1
        else:
            width, sparse = b(3), b(1)
            for i in range(entries):
                if not sparse or b(1):
                    lengths[i] = b(width) + 1
        self.fast: List[Optional[Tuple[int, int]]] = [None] * (1 << FAST)
        self.slow: Dict[Tuple[int, int], int] = {}
        self.longest = max(lengths, default=0)
        self._codes(lengths)
        self.values: Optional[np.ndarray] = None
        if b(1):                            # every combination of a few values
            low, step = self._float(b(32)), self._float(b(32))
            width, follows = b(4) + 1, b(1)
            n = int(round(entries ** (1.0 / self.dims))) if self.dims else 0
            while n ** self.dims > entries:
                n -= 1
            while (n + 1) ** self.dims <= entries:
                n += 1
            v = np.array([b(width) for _ in range(n)], np.float64) * step + low
            at = np.arange(entries)[:, None] // n ** np.arange(self.dims) % n
            t = v[at]
            self.values = np.cumsum(t, 1) if follows else t
        if b.over:
            raise FormatError("a codebook has no end")

    @staticmethod
    def _float(x: int) -> float:
        m = x & 0x1FFFFF
        return (-m if x >> 31 else m) * 2.0 ** ((x >> 21 & 0x3FF) - 788)

    def _codes(self, lengths: List[int]):
        """Each entry in turn takes the lowest code of its length that is still free."""
        free: Dict[int, int] = {}           # length -> the one free code of it, from the top bit on
        begun = False
        for entry, n in enumerate(lengths):
            if not n:
                continue
            if not begun:
                begun, code = True, 0
                for k in range(1, n + 1):
                    free[k] = 1 << (32 - k)
            else:
                k = n
                while k and k not in free:
                    k -= 1
                if not k:
                    raise FormatError("a codebook has too many codes")
                code = free.pop(k)
                for j in range(k + 1, n + 1):
                    free[j] = code + (1 << (32 - j))
            turned = int(format(code >> (32 - n), "0%db" % n)[::-1], 2)
            if n <= FAST:
                for i in range(turned, 1 << FAST, 1 << n):
                    self.fast[i] = (entry, n)
            else:
                self.slow[(n, turned)] = entry

    def read(self, b: Bits) -> int:
        v = b.v >> b.at
        hit = self.fast[v & (1 << FAST) - 1]
        if hit:
            b.at += hit[1]
            return hit[0]
        for n in range(FAST + 1, self.longest + 1):
            e = self.slow.get((n, v & (1 << n) - 1))
            if e is not None:
                b.at += n
                return e
        b.at = b.end + 1                    # no such code: the packet ends here
        return 0


@functools.lru_cache(None)
def _library() -> Tuple[bytes, Tuple[int, ...]]:
    with open(LIBRARY, "rb") as f:
        d = f.read()
    at = struct.unpack_from("<I", d, len(d) - 4)[0]
    return d, struct.unpack_from(f"<{(len(d) - at) // 4}I", d, at)


@functools.lru_cache(None)
def book(i: int) -> Book:
    d, at = _library()
    if i + 1 >= len(at):
        raise FormatError(f"codebook {i} is not in the library")
    return Book(Bits(d[at[i]:at[i + 1]]))


class Floor:
    def __init__(self, b: Bits, books: List[Book]):
        self.parts = [b(4) for _ in range(b(5))]
        self.classes = []
        for _ in range(max(self.parts, default=-1) + 1):
            dims, sub = b(3) + 1, b(2)
            master = books[b(8)] if sub else None
            subs = [b(8) - 1 for _ in range(1 << sub)]
            self.classes.append((dims, sub, master, [books[i] if i >= 0 else None for i in subs]))
        self.times, width = b(2) + 1, b(4)
        self.x = [0, 1 << width] + [b(width) for p in self.parts for _ in range(self.classes[p][0])]
        self.order = sorted(range(len(self.x)), key=self.x.__getitem__)
        self.beside = []
        for i in range(2, len(self.x)):
            low = max((j for j in range(i) if self.x[j] < self.x[i]), key=self.x.__getitem__)
            high = min((j for j in range(i) if self.x[j] > self.x[i]), key=self.x.__getitem__)
            self.beside.append((low, high))

    def read(self, b: Bits) -> Optional[List[int]]:
        """The heights at the points, below 0 where a point is not used. None: this channel is silent."""
        if not b(1):
            return None
        r = RANGES[self.times - 1]
        w = (r - 1).bit_length()
        y = [b(w), b(w)]
        for p in self.parts:
            dims, sub, master, subs = self.classes[p]
            c = master.read(b) if master else 0
            for _ in range(dims):
                k = subs[c & (1 << sub) - 1]
                c >>= sub
                y.append(k.read(b) if k else 0)
        if b.over:
            return None
        used = [True, True] + [False] * (len(y) - 2)
        for i, (lo, hi) in enumerate(self.beside, 2):
            x0, y0, dy, dx = self.x[lo], y[lo], y[hi] - y[lo], self.x[hi] - self.x[lo]
            off = abs(dy) * (self.x[i] - x0) // dx
            guess = y0 - off if dy < 0 else y0 + off
            v, up, down = y[i], r - guess, guess
            if not v:
                y[i] = guess
                continue
            used[i] = used[lo] = used[hi] = True
            if v >= 2 * min(up, down):
                y[i] = guess + v - down if up > down else guess - v + up - 1
            else:
                y[i] = guess - (v + 1) // 2 if v & 1 else guess + v // 2
        return [v if u else -1 for v, u in zip(y, used)]

    def curve(self, y: List[int], n: int) -> np.ndarray:
        pts = [(self.x[i], y[i] * self.times) for i in self.order if y[i] >= 0]
        out = np.empty(n, np.int64)
        (x0, y0), end = pts[0], 0
        for x1, y1 in pts[1:]:
            if x0 >= n:
                break
            t = np.arange(min(x1, n) - x0)
            d = y1 - y0
            out[x0:x0 + len(t)] = y0 + (abs(d) * t // (x1 - x0)) * (1 if d >= 0 else -1)
            x0, y0, end = x1, y1, min(x1, n)
        out[end:] = y0
        return DB[np.clip(out, 0, 255)]


class Residue:
    def __init__(self, b: Bits, books: List[Book]):
        self.kind, self.begin, self.end, self.size = b(2), b(24), b(24), b(24) + 1
        n, self.by = b(6) + 1, books[b(8)]
        steps = []
        for _ in range(n):
            low = b(3)
            steps.append(low | (b(5) << 3 if b(1) else 0))
        self.books = [[books[b(8)] if s >> k & 1 else None for k in range(8)] for s in steps]
        self.stages = max((s.bit_length() for s in steps), default=0)
        w = self.by.dims
        self.split = [[e // n ** (w - 1 - i) % n for i in range(w)] for e in range(len_of(self.by))]

    def read(self, b: Bits, silent: List[bool], half: int) -> List[np.ndarray]:
        ch = len(silent)
        if self.kind == 2:
            if all(silent):
                return [np.zeros(half) for _ in silent]
            v = self._read(b, [False], half * ch)[0].reshape(half, ch)
            return [v[:, i] for i in range(ch)]
        return self._read(b, silent, half)

    def _read(self, b: Bits, silent: List[bool], length: int) -> List[np.ndarray]:
        out = [np.zeros(length) for _ in silent]
        begin, end, size = min(self.begin, length), min(self.end, length), self.size
        count, w = (end - begin) // size, self.by.dims
        live = [i for i, s in enumerate(silent) if not s]
        kinds: Dict[int, List[int]] = {i: [] for i in live}
        for stage in range(self.stages):
            for first in range(0, count, w):
                if stage == 0:
                    for c in live:
                        kinds[c] += self.split[self.by.read(b)]
                    if b.over:
                        return out
                for p in range(first, min(first + w, count)):
                    at = begin + p * size
                    for c in live:
                        k = self.books[kinds[c][p]][stage]
                        if k is None:
                            continue
                        n = size // k.dims
                        rows = [k.read(b) for _ in range(n)]
                        if b.over:
                            return out
                        got = k.values[rows]
                        out[c][at:at + n * k.dims] += (got.T if self.kind == 0 else got).ravel()
        return out


def len_of(k: Book) -> int:
    return 1 + max([h[0] for h in k.fast if h] + list(k.slow.values()), default=0)


class Mapping(NamedTuple):
    couples: List[Tuple[int, int]]
    mux: List[int]
    parts: List[Tuple[int, int]]            # floor and residue


class Setup:
    def __init__(self, d: bytes, ch: int):
        b = Bits(d)
        books = [book(b(10)) for _ in range(b(8) + 1)]
        self.floors = [Floor(b, books) for _ in range(b(6) + 1)]
        self.residues = [Residue(b, books) for _ in range(b(6) + 1)]
        self.mappings, w = [], (ch - 1).bit_length()
        for _ in range(b(6) + 1):
            n = b(4) + 1 if b(1) else 1
            couples = [(b(w), b(w)) for _ in range(b(8) + 1)] if b(1) else []
            b(2)
            mux = [b(4) for _ in range(ch)] if n > 1 else [0] * ch
            self.mappings.append(Mapping(couples, mux, [(b(8), b(8), b(8))[1:] for _ in range(n)]))
        self.modes = [(b(1), b(8)) for _ in range(b(6) + 1)]
        if b.over:
            raise FormatError("the setup of a sound has no end")


@functools.lru_cache(8)
def _cosines(n: int) -> np.ndarray:
    i, k = np.arange(n)[:, None], np.arange(n // 2)
    return np.cos(np.pi / (2 * n) * (2 * i + 1 + n // 2) * (2 * k + 1)).astype(np.float32)


def _slope(n: int) -> np.ndarray:
    return np.sin(np.pi / 2 * np.sin((np.arange(n) + .5) / n * np.pi / 2) ** 2).astype(np.float32)


def _spectrum(s: Setup, m: Mapping, b: Bits, ch: int, half: int) -> np.ndarray:
    heights = [s.floors[m.parts[m.mux[c]][0]].read(b) for c in range(ch)]
    silent = [h is None for h in heights]
    for a, c in m.couples:
        if not (silent[a] and silent[c]):
            silent[a] = silent[c] = False
    out = np.zeros((ch, half))
    for i, (_, r) in enumerate(m.parts):
        mine = [c for c in range(ch) if m.mux[c] == i]
        if mine:
            for c, v in zip(mine, s.residues[r].read(b, [silent[c] for c in mine], half)):
                out[c] = v
    for a, c in reversed(m.couples):
        x, y = out[a].copy(), out[c].copy()
        out[a] = np.where(y > 0, x, np.where(x > 0, x + y, x - y))
        out[c] = np.where(y > 0, np.where(x > 0, x - y, x + y), x)
    for c, h in enumerate(heights):
        out[c] = 0 if h is None else out[c] * s.floors[m.parts[m.mux[c]][0]].curve(h, half)
    return out


def decode(d: bytes) -> Tuple[np.ndarray, int]:
    """-> samples x channels as float32 around -1 to 1, and the rate."""
    if d[:4] != b"RIFF" or d[8:12] != b"WAVE":
        raise FormatError("not a sound of Wwise")
    o, chunks = 12, {}
    while o + 8 <= len(d):
        n = struct.unpack_from("<I", d, o + 4)[0]
        chunks[d[o:o + 4]] = (o + 8, n)
        o += 8 + n + (n & 1)
    if b"fmt " not in chunks or b"data" not in chunks:
        raise FormatError("a sound without format or data")
    (f, size), (at, length) = chunks[b"fmt "], chunks[b"data"]
    codec, ch, rate = struct.unpack_from("<HHI", d, f)
    if codec != 0xFFFF or size < 0x42 or not 1 <= ch <= 8:
        raise FormatError(f"codec {codec:#x} is not known")
    samples, kind = struct.unpack_from("<II", d, f + 0x18)
    setup_at, first = struct.unpack_from("<II", d, f + 0x28)
    small, large = 1 << d[f + 0x40], 1 << d[f + 0x41]
    if not 64 <= small <= large <= 8192:
        raise FormatError("a sound with impossible blocks")
    end = min(at + length, len(d))

    def packet(o: int) -> bytes:
        return d[o + 2:min(o + 2 + struct.unpack_from("<H", d, o)[0], end)]
    s = Setup(packet(at + setup_at), ch)
    w, spectra, longs, o = (len(s.modes) - 1).bit_length(), [], [], at + first
    while o + 2 <= end:
        p = packet(o)
        o += 2 + struct.unpack_from("<H", d, o)[0]
        if not p:
            continue
        b = Bits(p)
        if kind in PLAIN:
            b(1)
        long, m = s.modes[min(b(w), len(s.modes) - 1)]
        if kind in PLAIN and long:
            b(2)
        spectra.append(_spectrum(s, s.mappings[m], b, ch, (large if long else small) // 2))
        longs.append(long)
    if not spectra:
        return np.zeros((0, ch), np.float32), rate
    sizes = [large if x else small for x in longs]
    waves: List[Optional[np.ndarray]] = [None] * len(spectra)
    for n in {small, large}:
        mine = [i for i, z in enumerate(sizes) if z == n]
        for k in range(0, len(mine), 64):
            part = mine[k:k + 64]
            got = np.einsum("nk,bck->bcn", _cosines(n), np.stack([spectra[i] for i in part]).astype(np.float32), optimize=True)
            for i, g in zip(part, got):
                waves[i] = g
    middle, places = 0, [0]
    for a, z in zip(sizes, sizes[1:]):
        middle += (a + z) // 4
        places.append(middle)
    base = large
    out = np.zeros((ch, places[-1] + base + large), np.float32)
    for i, (v, n, c) in enumerate(zip(waves, sizes, places)):
        win = np.ones(n, np.float32)
        for side, other in ((0, sizes[i - 1] if i else n), (1, sizes[i + 1] if i + 1 < len(sizes) else n)):
            r = min(n, other) // 2
            q = n // 4 - r // 2
            edge = np.concatenate([np.zeros(q, np.float32), _slope(r), np.ones(n // 2 - q - r, np.float32)])
            if side:
                win[n // 2:] = edge[::-1]
            else:
                win[:n // 2] = edge
        out[:, base + c - n // 2:base + c + n // 2] += v * win
    return np.clip(out[:, base:base + min(samples, places[-1])].T, -1, 1), rate
