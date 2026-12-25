"""Reads SWTOR's animations (.jba, "JAWB" version 2) and the skeletons of its figures (.gr2).

The layout was first described by SWTOR Slicers for the older 32-bit files (https://github.com/SWTOR-Slicers) and checked here against the
64-bit ones. Little-endian:
  0x10 seconds, frames a second, blocks    0x30 animated bones    0x50 for each block: its first frame, bytes; then 8 bytes more for each
  then, 8 bytes behind the next multiple of 128, 12 floats for each bone: step and base of its places, step and base of its turns
  a block, 8 bytes behind a multiple of 128 or more: bones, 12 bytes; for each bone keys of turns, 12 bytes, keys of places, 12 bytes; then for
  each bone its turns (3 x u16) and, from a multiple of 4 on, its places (u32, 11 + 11 + 10 bits)
A bone without keys keeps its base. Lengths are in thousandths of the skeleton's units, with y and z of the turns and places exchanged.
"""

from __future__ import annotations

import struct
from typing import List, NamedTuple, Tuple

import numpy as np

from .nodexml import FormatError

# The order of the animated bones is not in a clip; all the clips of the player's bodies that are used here have one of these.
_HAND = "{0}Collar {0}Shoulder {0}Elbow {0}Ulna {0}Wrist " + " ".join("{0}%sFinger%s" % (f, i) for f in ("Thumb", "Pink", "Index", "Middle", "Ring") for i in ("", 1, 2)) + " {0}Weapon {0}ShoulderTwist1 {0}BlendShoulder "
BONES = ("Master Bip01 Root Pelvis RightHip RightKnee RightAnkle RightToe RightHipTwist1 LeftHip LeftKnee LeftAnkle LeftToe LeftHipTwist1 Skirt1 Skirt2 RootSpine "
         "LowerBack Chest Chest1 Chest2 " + _HAND.format("Right") + _HAND.format("Left") + "Neck Neck1 Head").split()


class Clip(NamedTuple):
    seconds: float
    fps: float
    turns: np.ndarray           # bones x frames x 4: x y z w
    places: np.ndarray          # bones x frames x 3, in the skeleton's units


class Bone(NamedTuple):
    name: str
    parent: int
    local: np.ndarray           # 4 x 4 for row vectors


def _up(o: int) -> int:
    return (o + 127) // 128 * 128 + 8


def read(d: bytes) -> Clip:
    try:
        return _read(d)
    except (struct.error, ValueError, IndexError) as e:
        raise FormatError(f"a damaged animation: {e}") from None


def _read(d: bytes) -> Clip:
    if d[:4] != b"JAWB" or struct.unpack_from("<I", d, 4)[0] != 2:
        raise FormatError("not an animation of SWTOR")
    seconds, fps, blocks = struct.unpack_from("<ffI", d, 0x10)
    n, = struct.unpack_from("<I", d, 0x30)
    if not (0 < seconds < 600 and 0 < fps <= 120 and 0 < blocks < 4096 and 0 < n < 1024):
        raise FormatError("an animation with impossible numbers")
    firsts = [struct.unpack_from("<I", d, 0x50 + 8 * i)[0] for i in range(blocks)]
    table = _up(0x50 + 16 * blocks)
    base = np.frombuffer(d, "<f4", 12 * n, table).reshape(n, 4, 3).astype(np.float64)
    o, turns, places = _up(table + 48 * n), [], []
    for i in range(blocks):
        want = firsts[i + 1] - firsts[i] if i + 1 < blocks else None
        for at in range(o, min(o + 256, len(d) - 32 * n), 4):
            if struct.unpack_from("<I", d, at)[0] != n:
                continue
            keys = np.frombuffer(d, "<u4", 8 * n, at + 16).reshape(n, 8)[:, (0, 4)].astype(np.int64)
            f = int(keys.max())
            if f and ((keys == 0) | (keys == f)).all() and (want is None or f in (want, want + 1)):
                break
        else:
            raise FormatError(f"block {i} of an animation is not found")
        o = at + 16 + 32 * n
        t, p = np.empty((n, f, 3)), np.empty((n, f, 3))
        w = np.ones((n, f))
        for b in range(n):
            step, start, tstep, tstart = base[b]
            if keys[b, 0]:
                k = np.frombuffer(d, "<u2", 3 * f, o).reshape(f, 3)
                o += 6 * f
                t[b] = tstart + (k & (0x7FFF, 0xFFFF, 0xFFFF)) * tstep
                w[b] = np.where(k[:, 0] >> 15, -1, 1)
            else:
                t[b] = tstart
            o = (o + 3) & ~3
            if keys[b, 1]:
                k = np.frombuffer(d, "<u4", f, o)
                o += 4 * f
                p[b] = start + np.stack([k >> 21, k >> 10 & 2047, k & 1023], 1) * step
            else:
                p[b] = start + step * (2047, 2047, 1023)
        q = np.concatenate([t, (w * np.sqrt(np.clip(1 - (t * t).sum(2), 0, None)))[..., None]], 2)
        keep = slice(0, want)
        turns.append((q / np.linalg.norm(q, axis=2, keepdims=True))[:, keep])
        places.append(p[:, keep])
    q, p = np.concatenate(turns, 1), np.concatenate(places, 1) / 1000
    return Clip(seconds, fps, np.stack([q[..., 0], q[..., 2], -q[..., 1], q[..., 3]], 2), np.stack([p[..., 0], p[..., 2], -p[..., 1]], 2))


def skeleton(d: bytes) -> List[Bone]:
    if d[:4] != b"GAWB":
        raise FormatError("not a skeleton of SWTOR")
    n, at = struct.unpack_from("<H", d, 0x1C)[0], struct.unpack_from("<Q", d, 0x68)[0]
    if at + 0x90 * n > len(d):
        raise FormatError("a skeleton without an end")
    out = []
    for i in range(n):
        name, parent = struct.unpack_from("<Qi", d, at + 0x90 * i)
        if name >= len(d) or parent >= i:
            raise FormatError("a damaged skeleton")
        out.append(Bone(d[name:d.index(b"\0", name)].decode("latin-1"), parent, np.frombuffer(d, "<f4", 16, at + 0x90 * i + 16).reshape(4, 4).astype(np.float64)))
    return out
