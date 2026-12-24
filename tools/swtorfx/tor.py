"""SWTOR's .tor archives (MYP version 6), read-only.

Header: "MYP\\0", u32 version, u32 byte-order mark, u64 offset of the first file table, u32 table capacity, u32 files.
A table: u32 capacity, u64 next table (0: last), then 34-byte entries: u64 offset, u32 header size, u32 packed size,
u32 size, u32 secondary hash, u32 primary hash, u32 crc, u16 packed (1: a zstd frame). Unused entries have offset 0.
A file is known only by the 64-bit hash of its path ("/resources/art/..."): Bob Jenkins' lookup3 hashlittle2.
"""

from __future__ import annotations

import os
import struct
import threading
from typing import Dict, Iterable, List, NamedTuple, Optional

import numpy as np

try:
    from compression import zstd as _zstd            # Python 3.14 and later
    _unpack = _zstd.decompress

    def _start(d: bytes, n: int) -> bytes:
        return _zstd.ZstdDecompressor().decompress(d, max_length=n)
except ImportError:                                   # pragma: no cover
    import zstandard
    _unpack = lambda d: zstandard.ZstdDecompressor().decompressobj().decompress(d)

    def _start(d: bytes, n: int) -> bytes:
        return zstandard.ZstdDecompressor().stream_reader(d).read(n)

from .vpath import canonical

MAX_FILE = 1 << 30
ROW = np.dtype([("offset", "<u8"), ("header", "<u4"), ("packed", "<u4"), ("size", "<u4"), ("lo", "<u4"),
                ("hi", "<u4"), ("crc", "<u4"), ("method", "<u2")])


def _rot(x, k):
    return (x << np.uint32(k)) | (x >> np.uint32(32 - k))


def keys(paths: Iterable[str]) -> np.ndarray:
    """The archive keys (u64) of canonical virtual paths, many at once."""
    return hashes([("/resources" + p).encode("latin-1", "replace") for p in paths])


def hashes(names: List[bytes]) -> np.ndarray:
    out = np.zeros(len(names), np.uint64)
    by: Dict[int, List[int]] = {}
    for i, n in enumerate(names):
        by.setdefault(len(n), []).append(i)
    with np.errstate(over="ignore"):
        for ln, idx in by.items():
            words = -(-ln // 12) * 3
            m = np.frombuffer(b"".join(names[i].ljust(words * 4, b"\0") for i in idx), "<u4").reshape(len(idx), words)
            a = np.full(len(idx), (0xDEADBEEF + ln) & 0xFFFFFFFF, np.uint32)
            b, c = a.copy(), a.copy()
            for w in range(0, words - 3, 3):
                a = a + m[:, w]; b = b + m[:, w + 1]; c = c + m[:, w + 2]
                a = a - c; a = a ^ _rot(c, 4); c = c + b
                b = b - a; b = b ^ _rot(a, 6); a = a + c
                c = c - b; c = c ^ _rot(b, 8); b = b + a
                a = a - c; a = a ^ _rot(c, 16); c = c + b
                b = b - a; b = b ^ _rot(a, 19); a = a + c
                c = c - b; c = c ^ _rot(b, 4); b = b + a
            a = a + m[:, words - 3]; b = b + m[:, words - 2]; c = c + m[:, words - 1]
            c = c ^ b; c = c - _rot(b, 14)
            a = a ^ c; a = a - _rot(c, 11)
            b = b ^ a; b = b - _rot(a, 25)
            c = c ^ b; c = c - _rot(b, 16)
            a = a ^ c; a = a - _rot(c, 4)
            b = b ^ a; b = b - _rot(a, 14)
            c = c ^ b; c = c - _rot(b, 24)
            out[idx] = (b.astype(np.uint64) << np.uint64(32)) | c.astype(np.uint64)
    return out


def key(path: str) -> int:
    return int(keys([canonical(path)])[0])


def pack(d: bytes) -> bytes:
    return _zstd.compress(d) if "_zstd" in globals() else zstandard.ZstdCompressor().compress(d)


def unpack(d: bytes) -> bytes:
    return _unpack(d)


class Slot(NamedTuple):
    """Where one file lies: enough to read it in another process, without the archives' tables."""
    key: int
    archive: str
    offset: int
    packed: int
    method: int


def read_slot(f, s: Slot, accept=None, head: int = 400) -> Optional[bytes]:
    """The file's bytes from the open archive f. accept(first bytes) false: None, without unpacking the rest."""
    f.seek(s.offset)
    if accept is None or s.packed <= 65536:
        d = f.read(s.packed)
        if accept is not None and not accept(_start(d, head) if s.method else d[:head]):
            return None
        return _unpack(d) if s.method else d
    d = f.read(65536)
    if not accept(_start(d, head) if s.method else d[:head]):
        return None
    d += f.read(s.packed - len(d))
    return _unpack(d) if s.method else d


class Where(NamedTuple):
    archive: str
    size: int
    key: int


class Archives:
    """Every .tor of an Assets folder. When two archives hold the same path, the alphabetically first one is used and
    the others are listed by duplicates(), so the choice is the same every time and can be seen."""

    def __init__(self, assets: str):
        self.assets = assets
        self.names = sorted(n for n in os.listdir(assets) if n.lower().endswith(".tor"))
        if not self.names:
            raise FileNotFoundError(f"no .tor archives in {assets}")
        tabs = [self._table(os.path.join(assets, n)) for n in self.names]
        self.rows = np.concatenate(tabs)
        self.archive = np.concatenate([np.full(len(t), i, np.int32) for i, t in enumerate(tabs)])
        self.keys = (self.rows["hi"].astype(np.uint64) << np.uint64(32)) | self.rows["lo"].astype(np.uint64)
        self.order = np.argsort(self.keys, kind="stable")
        self.sorted = self.keys[self.order]
        self._files = threading.local()

    @staticmethod
    def _table(path: str) -> np.ndarray:
        out, seen = [], set()
        size = os.path.getsize(path)
        with open(path, "rb") as f:
            head = f.read(28)
            if head[:4] != b"MYP\0":
                raise ValueError(f"{path}: not a MYP archive")
            at = struct.unpack_from("<Q", head, 12)[0]
            while at and at not in seen:
                seen.add(at)
                if at + 12 > size:
                    raise ValueError(f"{path}: file table outside the archive")
                f.seek(at)
                cap, nxt = struct.unpack("<IQ", f.read(12))
                if cap * ROW.itemsize > size:
                    raise ValueError(f"{path}: impossible table size")
                t = np.frombuffer(f.read(cap * ROW.itemsize), ROW)
                out.append(t[t["offset"] != 0])
                at = nxt
        return np.concatenate(out) if out else np.zeros(0, ROW)

    def build(self) -> str:
        """An identity of the installed build: the archives' names, sizes and times."""
        import hashlib
        h = hashlib.sha256()
        for n in self.names:
            s = os.stat(os.path.join(self.assets, n))
            h.update(f"{n}:{s.st_size}:{int(s.st_mtime)};".encode())
        return h.hexdigest()[:16]

    def row(self, k: int) -> int:
        i = int(np.searchsorted(self.sorted, np.uint64(k)))
        return int(self.order[i]) if i < len(self.sorted) and int(self.sorted[i]) == k else -1

    def has(self, ks: np.ndarray) -> np.ndarray:
        i = np.minimum(np.searchsorted(self.sorted, ks), len(self.sorted) - 1)
        return self.sorted[i] == ks

    def duplicates(self) -> np.ndarray:
        """Keys held more than once."""
        return np.unique(self.sorted[1:][self.sorted[1:] == self.sorted[:-1]])

    def slot(self, r: int) -> Slot:
        e = self.rows[r]
        return Slot(int(self.keys[r]), self.names[int(self.archive[r])], int(e["offset"]) + int(e["header"]),
                    int(e["packed"]), int(e["method"]))

    def file(self, archive: str):
        """The open archive (one handle for each thread)."""
        files = self._files.__dict__
        if archive not in files:
            files[archive] = open(os.path.join(self.assets, archive), "rb")
        return files[archive]

    def read_row(self, r: int) -> bytes:
        e = self.rows[r]
        if int(e["size"]) > MAX_FILE or int(e["packed"]) > MAX_FILE:
            raise ValueError("file too large")
        f = self.file(self.names[int(self.archive[r])])
        f.seek(int(e["offset"]) + int(e["header"]))
        d = f.read(int(e["packed"]))
        return _unpack(d) if e["method"] else d

    def read(self, path: str) -> Optional[bytes]:
        r = self.row(key(path))
        return None if r < 0 else self.read_row(r)

    def where(self, path: str) -> Optional[Where]:
        k = key(path)
        r = self.row(k)
        return None if r < 0 else Where(self.names[int(self.archive[r])], int(self.rows[r]["size"]), k)
