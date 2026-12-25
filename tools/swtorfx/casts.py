"""Puts SWTOR's cast animations behind the frames of a skeleton of Jedi Academy, for the drawing of the Force powers (cg_swtorcast.c).

Each bone of the game turns with one bone of SWTOR's and hangs on its neighbour: cast_bones.txt says how. cast_clips.txt lists the clips. The
frames that a skeleton file has are kept byte for byte, so no animation of the game changes; swtor_casts.cfg beside it tells where each clip
begins. The clips are data of SWTOR: the files are for the user's own machine and must not be published.
"""

from __future__ import annotations

import os
import re
import struct
from typing import Callable, List, NamedTuple, Optional, Sequence, Tuple

import numpy as np

from . import jba
from .nodexml import FormatError

HERE = os.path.dirname(os.path.abspath(__file__))
BODY = "bms"                                                # the player's body whose build is nearest to the game's figure
RATE = 20.0                                                 # frames a second
SIZE = 273.0                                                # units of the game for one of SWTOR's, in the way of the body
FLOOR = -19.24                                              # height of the lowest point of the feet of a standing figure, seen from the skeleton's middle
ROOT = -20.9                                                # height of the root, under the feet
LEAP = 0.62                                                 # of the height of a leap with the saber: the game itself lifts him as well
SETTLE = 0.4                                                # seconds: slower ways of a saber move are the game's
AXES = np.array([[1, 0, 0], [0, 0, -1], [0, 1, 0]], float)  # SWTOR's axes in those of the game
OWN_WAY = re.compile(r"cb_(2?saber|pole)_|dg_force_pull")   # the game moves the body itself
WEAPON = re.compile(r"cb_(2?saber|pole)_(?!ravage)")
STANCE = "cb_saber_idle_knight_01"                          # the hand on the hilt
# Two stances of _humanoid_nicjk are SWTOR's. The skeleton in the repository has the game's own in these frames; here they are put back.
# first frame, frames, clip, what the body stands aside of the rule for saber moves
STANCES = [(22438, 26, "cb_2saber_idle_right_1", (-0.02, 0.38, -0.33)), (22469, 24, "cb_saber_idle_warrior_01", (-0.01, 0.36, -0.15))]
# The hands of the first close around two hilts: a turn for each bone of hand and fingers, w x y z, measured
HILTS = dict(rradiusX=(0.9987, 0.0282, -0.0018, 0.0432), rhand=(0.9990, -0.0069, 0.0424, -0.0130), lradiusX=(0.9996, 0.0180, 0.0026, -0.0226),
             lhand=(0.9978, -0.0251, -0.0075, 0.0611),
             r_d1_j1=(0.9620, -0.1547, 0.0976, -0.2028), r_d1_j2=(0.9992, 0.0145, -0.0369, -0.0099), r_d2_j1=(0.9817, 0.1763, 0.0687, 0.0211),
             r_d2_j2=(0.9943, 0.0956, -0.0474, 0.0050), r_d4_j1=(0.9934, 0.0929, -0.0627, 0.0243), r_d4_j2=(0.9894, -0.0650, -0.1262, -0.0296),
             l_d4_j1=(0.9799, 0.1832, 0.0719, -0.0337), l_d4_j2=(0.9940, -0.0591, 0.0759, 0.0528), l_d2_j1=(0.9895, 0.1388, -0.0379, -0.0140),
             l_d2_j2=(0.9994, 0.0298, 0.0164, 0.0082), l_d1_j1=(0.9766, -0.1425, -0.0087, 0.1607), l_d1_j2=(0.9989, 0.0268, 0.0300, 0.0246))
NOTE = """// SWTOR's cast clips in _humanoid.gla, behind the frames that animation.cfg knows. For drawing only.
// clip  first frame  frames  loop (0 goes round, -1 once)  frames a second  strikes in ms from the clip's beginning, 233,1200 if it has two (-1: none)  leading hand (left right both none)
"""


class Part(NamedTuple):
    name: str
    first: float
    last: Optional[float]


class Cast(NamedTuple):
    name: str
    loop: bool
    strikes: str
    hand: str
    parts: List[Part]


class Link(NamedTuple):
    bone: str
    source: str
    parent: str
    turn: np.ndarray            # 3 x 3
    near: np.ndarray            # in the parent's frame
    own: np.ndarray             # in its own
    third: str
    far: np.ndarray


def _lines(name: str) -> List[str]:
    with open(os.path.join(HERE, name), encoding="utf-8") as f:
        return [x for x in (line.partition("#")[0].strip() for line in f) if x]


def clips() -> List[Cast]:
    out = []
    for line in _lines("cast_clips.txt"):
        name, loop, strikes, hand, *parts = line.split()
        cut = [p.split(":") for p in parts] or [[name]]
        out.append(Cast(name, loop == "loop", "-1" if strikes == "-" else strikes, hand,
                        [Part(p[0], float(p[1]) if len(p) > 1 else 0.0, float(p[2]) if len(p) > 2 else None) for p in cut]))
    return out


def _turns(q: np.ndarray) -> np.ndarray:
    """x y z w -> 3 x 3 for column vectors"""
    x, y, z, w = np.moveaxis(q, -1, 0)
    return np.stack([1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w), 2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w),
                     2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)], -1).reshape(q.shape[:-1] + (3, 3))


def _quaternions(m: np.ndarray) -> np.ndarray:
    """3 x 3 -> w x y z"""
    t = np.stack([1 + m[..., 0, 0] + m[..., 1, 1] + m[..., 2, 2], 1 + m[..., 0, 0] - m[..., 1, 1] - m[..., 2, 2],
                  1 - m[..., 0, 0] + m[..., 1, 1] - m[..., 2, 2], 1 - m[..., 0, 0] - m[..., 1, 1] + m[..., 2, 2]], -1)
    a, b, c = m[..., 2, 1] - m[..., 1, 2], m[..., 0, 2] - m[..., 2, 0], m[..., 1, 0] - m[..., 0, 1]
    d, e, f = m[..., 0, 1] + m[..., 1, 0], m[..., 0, 2] + m[..., 2, 0], m[..., 1, 2] + m[..., 2, 1]
    ways = np.stack([np.stack(r, -1) for r in ((t[..., 0], a, b, c), (a, t[..., 1], d, e), (b, d, t[..., 2], f), (c, e, f, t[..., 3]))], -2)
    q = np.take_along_axis(ways, t.argmax(-1)[..., None, None], -2)[..., 0, :]
    q = q / np.linalg.norm(q, axis=-1, keepdims=True)
    return np.where(q[..., :1] < 0, -q, q)


def _between(q: np.ndarray, i: np.ndarray, j: np.ndarray, f: np.ndarray) -> np.ndarray:
    a, b = q[:, i], q[:, j]
    d = (a * b).sum(-1, keepdims=True)
    b, d = np.where(d < 0, -b, b), np.clip(np.abs(d), 0, 1)
    angle = np.arccos(d)
    s = np.sin(angle)
    small = s < 1e-6
    s = np.where(small, 1, s)
    r = np.where(small, a, (np.sin((1 - f) * angle) * a + np.sin(f * angle) * b) / s)
    return r / np.linalg.norm(r, axis=-1, keepdims=True)


class Animator:
    """Clips of SWTOR's as frames of the game's skeleton."""

    def __init__(self, read: Callable[[str], Optional[bytes]]):
        self.read = read
        self.bones = jba.skeleton(self._file(f"/art/dynamic/spec/{BODY}new_skeleton.gr2"))
        self.at = {b.name: i for i, b in enumerate(self.bones)}
        self.key = {n: i for i, n in enumerate(jba.BONES)}
        self.rest = self._chain(np.array([b.local for b in self.bones])[:, None])
        self.back = np.linalg.inv(self.rest[:, 0])
        self.links = []
        for line in _lines("cast_bones.txt"):
            who, turn, *places = [p.split() for p in line.split("|")]
            near, own = ([np.array(p, float) for p in places[:2]] or [np.zeros(3)] * 2)
            third = places[2] if len(places) > 2 else ["", 0, 0, 0]
            q = np.array(turn, float)
            self.links.append(Link(*who, _turns(q / np.linalg.norm(q)), near, own, third[0], np.array(third[1:], float)))
        self.grips = [i for i, b in enumerate(self.bones) if re.match(r"Right(Index|Middle|Ring|Pink|Thumb)Finger\d*$", b.name)]
        self.stance = self._locals(STANCE, np.zeros(1))[:, 0]

    def _file(self, path: str) -> bytes:
        d = self.read(path) or self.read("/resources" + path)
        if not d:
            raise FileNotFoundError(f"{path} is not in this installation")
        return d

    def _chain(self, local: np.ndarray) -> np.ndarray:
        out = np.empty_like(local)
        for i, b in enumerate(self.bones):
            out[i] = local[i] if b.parent < 0 else local[i] @ out[b.parent]
        return out

    def clip(self, name: str) -> jba.Clip:
        c = jba.read(self._file(f"/anim/humanoid/{BODY}new/{name}.jba"))
        if len(c.turns) < len(jba.BONES):
            raise FormatError(f"{name}: {len(c.turns)} bones")
        return c

    def _locals(self, name: str, times: np.ndarray, parts: Optional[List[Part]] = None) -> np.ndarray:
        """bones x frames x 4 x 4, for row vectors"""
        got = [self.clip(p.name) for p in parts] if parts else [self.clip(name)]
        q = np.concatenate([got[0].turns[:len(jba.BONES)]] + [c.turns[:len(jba.BONES), 1:] for c in got[1:]], 1)
        p = np.concatenate([got[0].places[:len(jba.BONES)]] + [c.places[:len(jba.BONES), 1:] for c in got[1:]], 1)
        n = q.shape[1]
        x = np.clip(times * got[0].fps, 0, n - 1)
        i = np.minimum(x.astype(int), n - 1)
        j, f = np.minimum(i + 1, n - 1), (x - i)[:, None]
        out = np.repeat(np.array([b.local for b in self.bones])[:, None], len(times), 1)
        put = [self.at[b] for b in jba.BONES]
        out[put, :, :3, :3] = np.swapaxes(_turns(_between(q, i, j, f)), -1, -2)
        out[put, :, 3, :3] = p[:, i] * (1 - f) + p[:, j] * f
        return out

    def _grip(self, local: np.ndarray):
        """A saber move that opens the hand by much keeps it on the hilt."""
        turn = np.einsum("bij,bfij->bf", self.stance[self.grips][:, :3, :3], local[self.grips][:, :, :3, :3])
        if np.degrees(np.arccos(np.clip((turn - 1) / 2, -1, 1))).mean() > 18:
            for i in self.grips + [self.at["RightWeapon"]]:
                local[i] = self.stance[i]

    def frames(self, c: Cast) -> Tuple[np.ndarray, np.ndarray, List[str], float]:
        """Turns (frames x bones x 3 x 3) and places of the game's bones against its base pose, their names, frames a second."""
        whole = len(c.parts) > 1
        rate, piece = RATE, c.parts[0]
        if whole:
            got = [self.clip(p.name) for p in c.parts]
            seconds = (sum(g.turns.shape[1] for g in got) - len(got)) / got[0].fps
            times = np.arange(round(seconds * RATE) + 1) / RATE
        elif piece.last is not None:
            there = np.arange(round(piece.first * RATE), round(piece.last * RATE) + 1)
            if c.loop:                                  # there and back again
                there = np.concatenate([there, there[-2::-1]])
            times = there / RATE
        else:
            seconds = self.clip(piece.name).seconds
            if c.loop:                                  # whole steps in exactly its length
                rate = max(1, round(seconds * RATE)) / seconds
            times = np.arange(round(seconds * rate) + 1) / rate
        local = self._locals(piece.name, times, c.parts if whole else None)
        if WEAPON.match(c.name):
            self._grip(local)
        world = self._chain(local)
        moved = np.swapaxes(self.back[:, None] @ world, -1, -2)             # from the pose at rest, for column vectors
        turn = AXES @ moved[..., :3, :3] @ AXES.T
        place = world[:, :, 3, :3] @ AXES.T
        n, names = len(times), ["model_root"]
        R, T = {"model_root": np.tile(np.eye(3), (n, 1, 1))}, {"model_root": np.tile((0, 0, ROOT), (n, 1))}
        for k in self.links:
            R[k.bone] = turn[self.at[k.source]] @ k.turn
            names.append(k.bone)
        for k in self.links:
            if k.parent == "-":
                T[k.bone] = np.zeros((n, 3))            # it goes its way below
                continue
            T[k.bone] = T[k.parent] + R[k.parent] @ k.near + R[k.bone] @ k.own
            if k.third:
                T[k.bone] = T[k.bone] + (R[k.third] if k.third in R else turn[self.at[k.third]]) @ k.far
        way = SIZE * place[self.at["Pelvis"]]
        own = OWN_WAY.match(c.name)
        if own:
            way = way - _slow(way, rate)
        else:
            way = way + (-0.01, -0.78, 0)
        shift = R["pelvis"] @ HIP + way
        soles, lift = self._soles(R, T), SIZE * self._lift(place)
        if own:                                         # the feet as high as SWTOR's
            shift[:, 2] = LEAP * lift + FLOOR - soles
        else:                                           # the body as it goes, and the feet on the floor where they stand
            down = lift < lift.min() + 1
            shift[:, 2] += FLOOR + lift.min() - np.median((soles + shift[:, 2])[down])
        for b in names[1:]:
            T[b] = T[b] + shift
        keep = slice(0, n - 1) if c.loop else slice(None)
        return np.stack([R[b] for b in names], 1)[keep], np.stack([T[b] for b in names], 1)[keep], names, rate

    def _lift(self, place: np.ndarray) -> np.ndarray:
        """how far the lower foot is above the floor, in SWTOR's units"""
        feet = [self.at[s + b] for s in ("Left", "Right") for b in ("Ankle", "Toe")]
        rest = self.rest[feet, 0, 3, :3] @ AXES.T
        return (place[feet, :, 2] - rest[:, 2:]).min(0)

    def _soles(self, R, T) -> np.ndarray:
        low = []
        for side, ankle, toe in FEET:
            low += [(T[side] + R[side] @ p)[:, 2] for p in (ankle, toe)]
        return np.min(low, 0)


HIP = np.array([0, -0.36, -35.68])          # what of the pelvis goes the way of SWTOR's
# ankle and ball of the foot in the base pose of the game
FEET = [(f"{s}talus", np.array([x, 1.828, 7.466]), np.array([x + turn, 10.768, 7.466])) for s, x, turn in (("l", 11.15, 0.061), ("r", -11.15, -0.061))]


def _slow(way: np.ndarray, rate: float) -> np.ndarray:
    h = max(1, round(SETTLE * rate / 2))
    q = np.clip(np.arange(-h, len(way) + h), 0, len(way) - 1)
    return np.stack([np.convolve(way[q, i], np.ones(2 * h + 1) / (2 * h + 1), "valid") for i in range(3)], 1)


class Gla:
    """The file of a skeleton with its frames."""

    def __init__(self, d: bytes):
        if d[:4] != b"2LGA" or len(d) < 100:
            raise FormatError("not a skeleton of the game")
        self.d = d
        self.frames, self.at, self.bones, self.pool, _, self.end = struct.unpack_from("<6i", d, 76)
        if self.bones != 53 or self.end != len(d) or not 100 < self.at < self.pool < self.end:
            raise FormatError(f"a skeleton with {self.bones} bones, or of a strange layout")
        self.names, self.parents, self.base = [], [], []
        for o in struct.unpack_from("<53i", d, 100):
            o += 100
            self.names.append(d[o:o + 64].split(b"\0")[0].decode("latin-1"))
            self.parents.append(struct.unpack_from("<i", d, o + 68)[0])
            self.base.append(np.frombuffer(d, "<f4", 12, o + 72).reshape(3, 4))

    def with_frames(self, new: np.ndarray, put: Sequence[Tuple[int, np.ndarray]] = ()) -> bytes:
        """new: frames x bones x 7 of u16, as they are stored. put: frames that take the place of old ones, from which on"""
        total = self.frames + len(new)
        if total > 65535:
            raise FormatError(f"{total} frames, a skeleton takes 65535")
        pool = self.d[self.pool:self.end]
        pool = pool[:len(pool) // 14 * 14]
        every = np.concatenate([new.reshape(-1, 7)] + [p.reshape(-1, 7) for _, p in put])
        rows, back = np.unique(np.ascontiguousarray(every).view("V14").ravel(), return_inverse=True)
        i = (back.reshape(-1) + len(pool) // 14).astype(np.int64)
        if i.max() >= 1 << 24:
            raise FormatError("too many bones in the frames")
        where = np.stack([i & 255, i >> 8 & 255, i >> 16], 1).astype(np.uint8).tobytes()
        table, at = self.d[self.at:self.at + self.frames * 159] + where[:len(new) * 159], len(new) * 159
        for first, p in put:
            if first + len(p) > self.frames:
                raise FormatError(f"the skeleton has no frame {first + len(p) - 1}")
            table = table[:first * 159] + where[at:at + len(p) * 159] + table[(first + len(p)) * 159:]
            at += len(p) * 159
        table += b"\0" * (-len(table) % 4)
        pool += rows.tobytes()
        pool += b"\0" * (-len(pool) % 4)
        head = bytearray(self.d[:self.at])
        struct.pack_into("<i", head, 76, total)
        struct.pack_into("<i", head, 88, self.at + len(table))
        struct.pack_into("<i", head, 96, self.at + len(table) + len(pool))
        return bytes(head) + table + pool


def stored(R: np.ndarray, T: np.ndarray, names: List[str], g: Gla) -> np.ndarray:
    """Frames as a file has them: each bone against its parent, turn and place as u16."""
    order = [names.index(n) for n in g.names]
    R, T = R[:, order], T[:, order]
    lr, lt = R.copy(), T.copy()
    for i, p in enumerate(g.parents):
        if p >= 0:
            back = np.swapaxes(R[:, p], 1, 2)
            lr[:, i] = back @ R[:, i]
            lt[:, i] = np.einsum("fij,fj->fi", back, T[:, i] - T[:, p])
    q = np.round((_quaternions(lr) + 2) * 16383)
    return np.concatenate([q, np.clip(np.round((lt + 512) * 64), 0, 65535)], 2).astype("<u2")


class Casts:
    """All clips, made once and then put on any skeleton of the game's build."""

    def __init__(self, read: Callable[[str], Optional[bytes]], say: Callable[[str], None] = print):
        a = self.animator = Animator(read)
        self.made = []
        for i, c in enumerate(clips()):
            self.made.append((c,) + a.frames(c))
            if i % 40 == 39:
                say(f"  {i + 1} animations")

    def _stances(self, g: Gla) -> List[Tuple[int, np.ndarray]]:
        out = []
        for first, n, clip, aside in STANCES:
            R, T, names, _ = self.animator.frames(Cast(clip, False, "-1", "none", [Part(clip, 0.0, (n - 1) / RATE)]))
            T[:, 1:] += aside
            u = stored(R, T, names, g)
            if clip.startswith("cb_2saber"):
                for bone, q in HILTS.items():
                    i = g.names.index(bone)
                    q0, joint = u[:, i, :4] / 16383 - 2, g.base[i][:, 3]
                    old = _turns(q0[:, [1, 2, 3, 0]] / np.linalg.norm(q0, axis=1, keepdims=True))
                    turn = old @ _turns(np.array(q)[[1, 2, 3, 0]])
                    u[:, i, :4] = np.round((_quaternions(turn) + 2) * 16383)
                    u[:, i, 4:] = np.round(u[:, i, 4:] + 64 * (old - turn) @ joint)         # the joint stays
            out.append((first, u))
        return out

    def onto(self, gla: bytes, stances: bool = False) -> Tuple[bytes, bytes]:
        """-> the skeleton with the clips, and its swtor_casts.cfg. stances: it is NicJK's own, with two stances of SWTOR's"""
        g = Gla(gla)
        rows, new, at = [], [], g.frames
        for c, R, T, names, rate in self.made:
            new.append(stored(R, T, names, g))
            rows.append("%s %d %d %d %s %s %s" % (c.name, at, len(R), 0 if c.loop else -1, f"{rate:.4f}".rstrip("0").rstrip("."), c.strikes, c.hand))
            at += len(R)
        return g.with_frames(np.concatenate(new), self._stances(g) if stances else ()), (NOTE + "\n".join(rows) + "\n").encode()
