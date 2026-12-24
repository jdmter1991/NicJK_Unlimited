"""Bodies on the floor: what lies too deep is lifted, a pose that hangs in the air is put down.

The clips of the game were made for the body of one fighter. On another one a back or a hand may come to lie under the
floor, and a pose of two pictures that is cut out of a leap would stand in the air on its own.
"""
import re

import numpy as np

from . import coords, ghoul2, ja_blend, ja_body, native
from .ja_rest import SIDES
from .native import FLOOR

LYING = re.compile(r'BOTH_(DEATH|DEAD|KNOCKDOWN|GETUP|FORCE_GETUP)')
POSE = re.compile(r'BOTH_[BD]\d_')
DEEP = 3.0                     # units under the floor that nobody sees; Jedi Academy's own bodies lie so deep
SOFT = 1.0                     # a body is not lifted faster than this from picture to picture
STANDS = 0.5                   # a body so near to the floor stands on it
HANGS = 1.5                    # a foot that is higher than this does not stand
ARM = re.compile(r'([lr])(humerus|humerusX|radius|radiusX|hand|_d\d_j\d)$')
POINT, TILT = 7.0, 8            # units: so far a blade of 40 stays above the floor while he stands or goes, if it need not lean farther than this (degrees)
CLOTH = re.compile(r'c_hip|ec_cape|c_sleeve')


class Flesh:
    """The vertices of a body without its cloth: a hem may lie in the floor, that is no reason to lift anyone."""

    def __init__(self, game, body, rest):
        parts, cloth = [], np.array([CLOTH.match(name.lower()) is not None for name in rest.skeleton.names])
        for mesh in native.body_mesh(game, body).meshes:
            if mesh.is_shadow or mesh.name.lower() in ja_body.LEFT_OUT:
                continue
            for group in mesh.groups:
                if not len(group.triangles()):
                    continue
                old, shares = group.skin
                places, normals = coords.points(group.positions), coords.directions(group.normals)
                bones, weights = rest.skin(places, old, shares)
                hard = (cloth[old] * shares).sum(1) < 0.3
                parts.append((rest.move(places, normals, bones, weights)[0][hard], bones[hard], weights[hard]))
        self.places, self.bones, self.weights = (np.concatenate([part[i] for part in parts]) for i in range(3))
        found = [ARM.match(name) for name in rest.humanoid.names]
        heaviest = self.bones[np.arange(len(self.bones)), self.weights.argmax(1)]
        self.part = np.array([part.group(1) if part else '' for part in found])[heaviest]     # 'l', 'r': an arm

    def lowest(self, final, part=None):
        """[frames] height of the lowest vertex above the floor; part: only of this arm, '': of everything but the arms"""
        of = slice(None) if part is None else self.part == part
        places, bones, weights = self.places[of], self.bones[of], self.weights[of]
        return np.concatenate([ja_body.skinned(places, bones, weights, final[i:i + 32])[..., 2].min(1) for i in range(0, len(final), 32)]) + FLOOR


def lift(lowest, deep=DEEP, soft=SOFT):
    """[frames] by how much a body has to be lifted, so that nothing lies deeper than `deep`: without a jump."""
    needed = np.maximum(-deep - np.asarray(lowest, float), 0)
    if not needed.any():
        return needed
    frames = np.arange(len(needed))
    return np.maximum((needed[None] - soft * np.abs(frames[:, None] - frames[None])).max(1), 0)


def between(low, stock, soft):
    """[frames] by how much the frames between two poses are lifted (or lowered, below 0), so that they neither hang in the air
    nor sink into the floor more than their two ends or Jedi Academy's own frames do. low, stock: [frames] their lowest places"""
    frames = np.arange(len(low))
    ends = low[0] + (low[-1] - low[0]) * frames / max(len(low) - 1, 1)
    way = lambda needed: (needed[None] + soft * np.abs(frames[:, None] - frames[None])).min(1)      # no jump, and nothing at the ends
    top, deep = np.maximum(np.maximum(stock, ends), 0) + STANDS, np.minimum(np.minimum(stock, ends), -DEEP)
    needed = np.maximum(deep - low, 0)
    lifted = lift(-needed, 0, soft) if needed.any() else needed
    return np.minimum(lifted, soft * np.minimum(frames, frames[::-1])) - way(np.maximum(low - top, 0))


def raised(final, by):
    out = np.array(final, float)
    out[:, :, 2, 3] += np.asarray(by, float)[..., None]
    return out


def held_up(flesh, joiner, final, soft):
    """The body is lifted for trunk, head and legs only. An arm that is still too deep is bent, it does not carry him."""
    final = raised(final, lift(flesh.lowest(final, ''), soft=soft))
    for side, _ in SIDES:
        for _ in range(3):                             # the elbow may be what is too deep, so once is not always enough
            by = lift(flesh.lowest(final, side), soft=2 * soft)
            if by.max() < 0.05:
                break
            joiner.raise_arm(final, side, by)
    return final


def soles(fighter, final):
    """[frames] height of the lower foot above the floor"""
    out = []
    for side, _ in SIDES:
        points = fighter.rest.carry[side + 'talus'].places(fighter.mover.soles[side][0])
        foot = final[:, fighter.humanoid.number[side + 'talus']]
        out.append((foot[:, 2, :3] @ points.T).min(1) + foot[:, 2, 3] + FLOOR)
    return np.minimum(*out)


def lift_lying(fighter, clip):
    """Changes a Clip in which somebody lies or falls. -> the most that it was lifted"""
    by = lift(fighter.flesh().lowest(clip.final))
    if by.any():
        clip.final = raised(clip.final, by)
        clip.frames = ghoul2.pack_frames(fighter.humanoid.parents, clip.final)
        clip.final = fighter.unpacked(clip.frames)
    return float(by.max())


def tilt_blades(fighter, clip, blade=40.0):
    """Changes a Clip in which somebody stands or goes, so that no blade drags its point over the floor. The body keeps the pose of
    the original; only the weapon leans in the grip, all the time by the same small angle. -> the angle in degrees"""
    most = 0
    for side in clip.hands:
        tag = fighter.humanoid.number[side + 'hang_tag_bone']
        hilt = ghoul2.multiply(clip.final[:, tag], fighter.hilts[side][None])
        line = hilt[:, :, 2]
        across = np.stack([line[:, 1], -line[:, 0], 0 * line[:, 0]], 1)         # to turn about it brings the point up
        flat = np.linalg.norm(across, axis=1, keepdims=True)
        across = across / np.maximum(flat, 1e-9) * np.minimum(1, flat / 0.3)    # a blade that hangs straight down has no side to lean to
        for angle in range(TILT + 1):
            turned = ja_blend.turns_of(np.radians(angle) * across) @ hilt[:, :, :3]
            if (hilt[:, 2, 3] + blade * turned[:, 2, 2] + FLOOR).min() >= POINT:
                break
        if angle:
            made = np.concatenate([turned, hilt[:, :, 3:]], 2)
            clip.final[:, tag] = ghoul2.multiply(made, ghoul2.invert(fighter.hilts[side])[None])
            most = max(most, angle)
    if most:
        clip.frames = ghoul2.pack_frames(fighter.humanoid.parents, clip.final)
        clip.final = fighter.unpacked(clip.frames)
    return most


def lift_stock(fighter, packed, lines):
    """The same in Jedi Academy's own frames, where a thicker or smaller body lies deeper than hers. Changes packed
    [frames, bones, 7] u16; lines {name: (first, count, loop, rate)}"""
    by, ranges = np.zeros(len(packed)), sorted({line[:2] for name, line in lines.items() if LYING.match(name) and line[1] > 0})
    seen = {}                                          # the lowest place of every frame; many moves share theirs
    for first, count in ranges:
        fresh = [i for i in range(first, first + count) if i not in seen]
        if fresh:
            seen.update(zip(fresh, fighter.flesh().lowest(fighter.unpacked(packed[fresh]))))
        by[first:first + count] = np.maximum(by[first:first + count], lift([seen[i] for i in range(first, first + count)]))
    changed = np.flatnonzero(by)
    if len(changed):
        packed[changed] = ghoul2.pack_frames(fighter.humanoid.parents, raised(fighter.unpacked(packed[changed]), by[changed]))
    return packed


def standing(fighter, final):
    """A pose of a few pictures, put down on the floor; None when it is there already. A head or a hip may be lower than the feet."""
    height = fighter.flesh().lowest(final, '').min()
    return raised(final, np.full(len(final), -height)) if height > HANGS else None
