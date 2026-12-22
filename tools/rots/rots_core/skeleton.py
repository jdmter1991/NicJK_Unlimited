"""Bones, rest pose and posing, by the rules of the original engine.

Row vectors: v' = v * M, translation in the last row of a 4x4 matrix. world[i] = local[i] * world[parent].

  local rotation of a bone  = its track, or the rest rotation without one
  local position of a bone  = rest position + track; for the FIRST bone the track alone
  world of the first bone   = local * origin          (origin = track 0, the way over the ground)
"""
import numpy as np

from .bnm import LEFT_HAND, LOWER_LEFT, LOWER_RIGHT, RIGHT_HAND

LEAVE_TRANSLATION, LOCK_TO_GROUND, REMOVE_TRANSLATION = 0, 1, 2
WEAPON_SLOTS = (RIGHT_HAND, LEFT_HAND, LOWER_RIGHT, LOWER_LEFT)


def matrix4(m43):
    out = np.eye(4)
    out[:, :3] = m43
    return out


def rotation_matrices(quaternions):
    """[n, 4] x y z w -> [n, 3, 3], written the way the game writes them (used with row vectors)."""
    x, y, z, w = np.asarray(quaternions, float).reshape(-1, 4).T
    m = np.empty((len(x), 3, 3))
    m[:, 0] = np.stack([1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)], 1)
    m[:, 1] = np.stack([2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)], 1)
    m[:, 2] = np.stack([2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)], 1)
    return m


def track_matrices(track, ticks):
    """[ticks, 4, 4] of one track; the identity where it has no keys."""
    out = np.repeat(np.eye(4)[None], len(ticks), 0)
    turn, place = track.rotations(ticks), track.positions(ticks)
    if turn is not None:
        out[:, :3, :3] = rotation_matrices(turn)
    if place is not None:
        out[:, 3, :3] = place
    return out


class Skeleton:
    """names, parents, inverse_bind [n, 4, 4], bind (world, rest), rest (local, rest)."""

    def __init__(self, bones):
        self.names = [b.name for b in bones]
        self.parents = [b.parent for b in bones]
        self.inverse_bind = np.stack([matrix4(b.inverse_bind) for b in bones])
        self.bind = np.linalg.inv(self.inverse_bind)
        self.rest = np.stack([self.bind[i] if p < 0 else self.bind[i] @ self.inverse_bind[p]
                              for i, p in enumerate(self.parents)])
        self._number_all()

    @classmethod
    def merged(cls, names, parents, bind):
        """From lists. Several bones may have the same name; they all follow the track of that name."""
        out = cls.__new__(cls)
        out.names, out.parents, out.bind = list(names), list(parents), np.asarray(bind, float)
        out.inverse_bind = np.linalg.inv(out.bind)
        out.rest = np.stack([out.bind[i] if p < 0 else out.bind[i] @ out.inverse_bind[p] for i, p in enumerate(out.parents)])
        out._number_all()
        return out

    def _number_all(self):
        self._numbers = {}
        for i, name in enumerate(self.names):
            self._numbers.setdefault(name.lower(), []).append(i)

    def __len__(self):
        return len(self.names)

    def index(self, name):
        """Number of a bone by name (any case), or -1."""
        return self.numbers(name)[0] if self.numbers(name) else -1

    def numbers(self, name):
        """All bones of that name (any case)."""
        return self._numbers.get(name.lower(), [])


class Pose:
    """One animation on one skeleton at some ticks.

    world    [ticks, bones, 4, 4] with the way over the ground
    origin   [ticks, 4, 4] the way over the ground alone; local = world * inverse(origin) stands on the spot
    unknown  names of tracks for which the skeleton has no bone

    binding is the record of the body's .ban file for this animation. engine_rules=False leaves out what the engine adds
    for the root mode; that is the pose for which the .ban files store the height of the lowest bone."""

    def __init__(self, skeleton, animation, bone_names, ticks=None, binding=None, engine_rules=True):
        self.skeleton, self.animation, self.bone_names = skeleton, animation, bone_names
        self.ticks = np.arange(animation.ticks, dtype=float) if ticks is None else np.atleast_1d(np.asarray(ticks, float))
        tracks, self.unknown = {}, []
        for track in animation.tracks[1:]:
            name = bone_names[track.bone].lower()
            if skeleton.index(name) < 0:
                self.unknown.append(name)
            else:
                tracks.setdefault(name, track)
        local = np.repeat(skeleton.rest[None], len(self.ticks), 0)
        for name, track in tracks.items():
            turn, place = track.rotations(self.ticks), track.positions(self.ticks)
            turn = None if turn is None else rotation_matrices(turn)
            for i in skeleton.numbers(name):
                if turn is not None:
                    local[:, i, :3, :3] = turn
                if i == 0:
                    local[:, 0, 3, :3] = 0 if place is None else place
                elif place is not None:
                    local[:, i, 3, :3] += place
        self.origin = track_matrices(animation.tracks[0], self.ticks)
        self.world = np.empty_like(local)
        for i, parent in enumerate(skeleton.parents):
            self.world[:, i] = local[:, i] @ (self.origin if parent < 0 else self.world[:, parent])
        if engine_rules:
            self._root_mode(binding)

    def _root_mode(self, binding):
        """What the engine adds for the three modes that need the floor height or the curve of the .ban record."""
        mode, floor = self.animation.root_mode, 0.0
        if binding is not None and binding.floor is not None:
            floor = binding.floor
        rise = sink = np.zeros(len(self.ticks))        # rise moves the character, sink the body inside
        if mode == LEAVE_TRANSLATION and binding is not None and binding.curve is not None:
            rise = np.interp(self.ticks, binding.curve_t, binding.curve)
            sink = -rise
        elif mode == LOCK_TO_GROUND:
            sink = np.full(len(self.ticks), -floor)
        elif mode == REMOVE_TRANSLATION:
            rise = np.full(len(self.ticks), self.skeleton.bind[0, 3, 1] + floor)
            sink = np.full(len(self.ticks), -floor)
        self.origin[:, 3, 1] += rise
        self.world[:, :, 3, 1] += (rise + sink)[:, None]

    def standing(self):
        """The bones without the way over the ground: [ticks, bones, 4, 4]."""
        return self.world @ np.linalg.inv(self.origin)[:, None]

    def heading(self):
        """Degrees the character has turned at each tick, positive to the right, without jumps of 360."""
        return np.degrees(np.unwrap(np.arctan2(self.origin[:, 2, 0], self.origin[:, 2, 2])))

    def weapon(self, slot):
        """World matrices of the weapon in a hand (slot RIGHT_HAND ...), or None. The blade runs along its +Y."""
        track = self.animation.auxiliary.get(slot)
        if track is None:
            return None
        bone = self.skeleton.index(self.bone_names[self.animation.tracks[track.parent].bone])
        return None if bone < 0 else track_matrices(track, self.ticks) @ self.world[:, bone]

    def partner(self):
        """World matrices of the partner's first bone in a paired move, or None."""
        track = self.animation.auxiliary.get(0)
        if track is None:
            return None
        bone = self.skeleton.index(self.bone_names[self.animation.tracks[track.parent].bone])
        return None if bone < 0 else track_matrices(track, self.ticks) @ self.world[:, bone]

    def skin(self):
        """[ticks, bones, 4, 4]: moves a vertex of the mesh to its place."""
        return self.skeleton.inverse_bind[None] @ self.world


def skin_vertices(positions, bones, weights, matrices):
    """positions [v, 3], bones and weights [v, 4], matrices [bones, 4, 4] of one tick -> [v, 3]"""
    points = np.concatenate([positions, np.ones((len(positions), 1))], 1)
    moved = np.einsum('vi,vkij->vkj', points, matrices[bones])
    return (moved * weights[:, :, None]).sum(1)[:, :3]
