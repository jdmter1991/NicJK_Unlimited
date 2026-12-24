"""Capes of the characters for Jedi Academy.

In the game a cape hangs on eight bones of its own, and most animations of a body have a second one for the cape (the same name
with "_ck"), which shows the tick of the body's. The humanoid has no bones for cloth. But it has two that move nothing in Jedi
Academy, ltail and rtail, and here each of them carries one half of a cape. Their frames come from the animation of the cape:
the two rigid moves that follow its vertices best. For clips without one, and for all frames of Jedi Academy itself, the cape
hangs: down and against the way that the fighter goes, behind his legs, on the floor and not in it.

The bones belong to the legs of the skeleton. While legs and torso play two animations, the cape follows the one of the legs.
"""
import re

import numpy as np

from . import bnm, coords, ghoul2, native
from .ghoul2 import invert, multiply
from .ja_rest import LOOSE, halves
from .native import FLOOR
from .skeleton import Pose, Skeleton

ROOT = 'ec_cape_01_g'
TAILS = 'ltail', 'rtail'
BONE = re.compile(r'ec_cape_0\d_')
WIND = 0.0028                  # leaning of the cloth at one unit a second, as a part of its weight
MOST_WIND = 1.6
BLOCK = 4096                   # frames that are unpacked at a time
BACK, SIDE = (-20, 110), 25    # degrees that it may swing back and to the side
LAID = (-50, 110), 45          # the same for somebody who lies: the floor counts more than the way it would hang
DEEP, TURN = 8.0, 1.0          # what a unit under the floor and a degree of turning cost, against a degree away from hanging
LEGS = (('femurYZ', 'tibia', 0.5, 4.5), ('femurYZ', 'tibia', 1.0, 3.4), ('tibia', 'talus', 0.5, 3.6), ('tibia', 'talus', 1.0, 3.0))   # a part of the way, radius
# how fast somebody goes in Jedi Academy's own frames, where he runs on the spot: units a second, forwards and to his left
GOES = ((re.compile(r'BOTH_RUNBACK|BOTH_WALKBACK'), (-150, 0)), (re.compile(r'BOTH_RUNSTRAFE_LEFT|BOTH_STRAFE_LEFT'), (0, 180)),
        (re.compile(r'BOTH_RUNSTRAFE_RIGHT|BOTH_STRAFE_RIGHT'), (0, -180)), (re.compile(r'BOTH_RUN|BOTH_SPRINT'), (260, 0)),
        (re.compile(r'BOTH_WALK|BOTH_CROUCH1WALK'), (90, 0)))


def wears(skeleton):
    return skeleton.index(ROOT) >= 0


def smooth(values, width):
    """[frames, ...] mixed with their neighbours; the ends go on as they are"""
    reach = int(np.ceil(3 * width))
    kernel = np.exp(-0.5 * (np.arange(-reach, reach + 1) / width) ** 2)
    padded = np.concatenate([np.repeat(values[:1], reach, 0), values, np.repeat(values[-1:], reach, 0)])
    return np.stack([(padded[i:i + len(values)] * share) for i, share in enumerate(kernel / kernel.sum())]).sum(0)


def rigid(points, shares, goals):
    """[frames, 3, 4]: the turns and shifts that bring points [n, 3] closest to goals [frames, n, 3]"""
    shares = shares / shares.sum()
    middle, to = shares @ points, np.einsum('n,fnk->fk', shares, goals)
    u, _, v = np.linalg.svd(np.einsum('n,fni,nj->fij', shares, goals - to[:, None], points - middle))
    sign = np.sign(np.linalg.det(u @ v))
    u[..., 2] *= sign[:, None]
    turns = u @ v
    return np.concatenate([turns, (to - turns @ middle)[..., None]], 2)


def settled(cost, turn):
    """[frames] which state is taken in every frame, so that the costs [frames, states] and those of all changes
    [states, states] are lowest together"""
    best, came = cost[0], np.zeros(cost.shape, int)
    for frame in range(1, len(cost)):
        ways = best[:, None] + turn
        came[frame] = ways.argmin(0)
        best = ways[came[frame], np.arange(cost.shape[1])] + cost[frame]
    out = np.empty(len(cost), int)
    out[-1] = best.argmin()
    for frame in range(len(cost) - 1, 0, -1):
        out[frame - 1] = came[frame, out[frame]]
    return out


class Cape:
    """The cape of a skeleton set. body: the first of its bodies that wears one"""

    def __init__(self, fighter, body):
        self.fighter, self.body = fighter, body
        self.skeleton = Skeleton(native.body_mesh(fighter.game, body).bones)
        self.unbind = invert(ghoul2.from_rows(coords.matrices(self.skeleton.bind)))
        self.chest = fighter.bones.of('thoracic', self.skeleton)
        self.bones = [i for i, name in enumerate(self.skeleton.names) if BONE.match(name.lower())]
        self.number = [fighter.humanoid.number[bone] for bone in TAILS]
        self.carry = fighter.rest.carry['thoracic']
        self.drape = np.repeat(np.eye(3, 4)[None], len(self.skeleton), 0)
        stands = self._clip(fighter.plan['grip'], [0])
        if stands is not None:                         # the cape rests as it hangs in the stance, not spread out as it was built
            self.drape = stands[0]
        self._mesh()

    def drape_on(self, skeleton):
        """The same for another body with this cape"""
        out = np.repeat(np.eye(3, 4)[None], len(skeleton), 0)
        for i in self.bones:
            out[skeleton.index(self.skeleton.names[i])] = self.drape[i]
        return out

    def _mesh(self):
        places, shares, whole = [], [], []
        for mesh in native.body_mesh(self.fighter.game, self.body).meshes:
            for group in mesh.groups if not mesh.is_shadow else ():
                if len(group.triangles()):
                    bones, weights = group.skin
                    on = (np.isin(bones, self.bones) * weights).sum(1) > 0.5
                    full = np.zeros((on.sum(), len(self.skeleton)))
                    for slot in range(4):
                        np.add.at(full, (np.arange(on.sum()), bones[on, slot]), weights[on, slot])
                    places.append(coords.points(group.positions)[on]), whole.append(full)
        self.places, self.whole = np.concatenate(places), np.concatenate(whole)
        self.rest = self.carry.places(self._drawn(self.drape[None])[0])
        loose = self.whole @ np.array([LOOSE.get(name.lower(), 1.0) if BONE.match(name.lower()) else 0 for name in self.skeleton.names])
        self.shares = [loose * half for half in halves(self.rest)]
        self.hinge = self.carry.places(coords.points(self.skeleton.bind[self.skeleton.index(ROOT), 3, :3][None]))[0]
        # the shape of each half as its legs see it: how far below the hinge, how far behind it
        self.shape = []
        for shares in self.shares:
            on = shares > 0.4
            depth, behind = self.hinge[2] - self.rest[on, 2], self.rest[on, 1] - self.hinge[1]
            line = np.polyfit(depth, behind, 1, w=shares[on])
            self.shape.append((line, float(depth.max()), self.rest[on][np.argsort(-depth)[:6]]))

    def _drawn(self, moves):
        """[frames, vertices, 3] in the space of the game. moves [frames, bones, 3, 4]"""
        seen = np.einsum('fbij,nj->fnbi', moves[..., :3], self.places) + moves[:, None, :, :, 3]
        return np.einsum('nb,fnbi->fni', self.whole, seen)

    def _clip(self, clip, ticks):
        """[ticks, bones, 3, 4]: what moves the vertices of the resting cape, as the chest sees it, or None without a clip"""
        path = self.fighter.paths.get(clip + '_ck')
        if path is None:
            return None
        animation = bnm.Animation(self.fighter.game.read(path), path)
        pose = Pose(self.skeleton, animation, self.fighter.bone_names, np.minimum(ticks, animation.ticks - 1), self.fighter.records.get(path))
        moves = multiply(ghoul2.from_rows(coords.matrices(pose.standing())), self.unbind[None])
        seen = multiply(invert(moves[:, self.chest])[:, None], moves)
        seen[:, [i for i in range(len(self.skeleton)) if i not in self.bones]] = np.eye(3, 4)
        return seen

    def dress(self, clip, ticks, final, ground=None):
        """Writes the frames of the cape into the final frames of a clip. ground [ticks, 4]: its way, from ja_root
        -> how far a vertex is from where the game has it (90 % of them), None where the cape only hangs"""
        moves = self._clip(clip, ticks)
        if moves is None:
            step = float(ticks[1] - ticks[0]) / 60 if len(ticks) > 1 else 1.0
            speed = np.zeros((len(final), 3))
            if ground is not None and len(ground) > 2:
                ahead, left = (np.gradient(ground[:, :2], axis=0) / step).T
                c, s = np.cos(np.radians(ground[:, 3])), np.sin(np.radians(ground[:, 3]))      # the frames look ahead all the time
                speed[:, 0], speed[:, 1] = c * left - s * ahead, -(c * ahead + s * left)       # x to the left, y backwards
            self.hang(final, step, speed)
            return None
        goals = self.carry.places(self._drawn(moves).reshape(-1, 3)).reshape(len(final), -1, 3)
        chest, off = final[:, self.fighter.humanoid.number['thoracic']], 0
        for number, shares in zip(self.number, self.shares):
            found = rigid(self.rest, shares, goals)
            final[:, number] = multiply(chest, found)
            off = off + shares[None, :, None] * (np.einsum('fij,nj->fni', found[..., :3], self.rest) + found[:, None, :, 3])
        whole = sum(self.shares)[None, :, None]
        return float(np.percentile(np.linalg.norm(off + (1 - whole) * self.rest - goals, axis=2), 90))

    # ------------------------------------------------------------------------------------------------ without a clip
    def hang(self, final, step, speed=None, ends=False):
        """Lets the cape hang in frames that follow each other. final [frames, bones, 3, 4] is changed; step: seconds
        between two of them; speed [frames, 3]: how the fighter goes beside what the frames show; ends: it hangs still at
        both ends, because other frames go on from there that do not know how fast these are"""
        number, joints = self.fighter.humanoid.number, self.fighter.rest.joints
        chest = final[:, number['thoracic']]
        hinge = np.einsum('fij,j->fi', chest[..., :3], self.hinge) + chest[..., 3]
        goes = np.zeros_like(hinge) if speed is None else np.array(speed, float)
        if len(hinge) > 2:
            goes = goes + np.gradient(hinge, axis=0) / step
            goes = smooth(goes, 0.06 / step)
            if ends:
                time = np.arange(len(goes)) * step
                goes = goes * np.minimum(np.minimum(time, time[::-1]) / 0.1, 1)[:, None]
        wind = -WIND * goes
        wind *= np.minimum(1, MOST_WIND / np.maximum(np.linalg.norm(wind, axis=1, keepdims=True), 1e-9))
        pull = np.einsum('fji,fj->fi', chest[..., :3], wind + [0, 0, -1.0])          # as the chest sees it
        aside = np.degrees(np.arctan2(pull[:, 0], np.hypot(pull[:, 1], pull[:, 2]))).clip(-SIDE, SIDE)
        back = np.degrees(np.arctan2(pull[:, 1], -pull[:, 2]))
        back = np.where(back < -120, 180, back)                                       # upside down it falls over the back
        at = lambda bone: (np.einsum('fij,j->fi', final[:, number[bone], :, :3], joints[number[bone]]) + final[:, number[bone], :, 3])
        places, radii = [], []
        for side in 'lr':
            for upper, lower, share, radius in LEGS:
                places.append(at(side + upper) + share * (at(side + lower) - at(side + upper))), radii.append(radius)
        legs = np.einsum('fji,fpj->fpi', chest[..., :3], np.stack(places, 1) - chest[:, None, :, 3]) - self.hinge
        angles, sides = np.arange(LAID[0][0], LAID[0][1] + 1, 4), np.linspace(-LAID[1], LAID[1], 5)
        states = np.stack(np.meshgrid(angles, sides, indexing='ij'), -1).reshape(-1, 2)
        turn = TURN * np.abs(states[:, None] - states[None]).sum(2)
        for half, (tail, (line, length, hem)) in enumerate(zip(self.number, self.shape)):
            sign = 1 if half == 0 else -1
            mine = np.abs(legs[..., 0] - sign * 5) < 10                               # the legs that this half would touch
            far = np.hypot(legs[..., 1], legs[..., 2])
            flat = np.degrees(np.arctan2(np.polyval(line, far), far))
            need = np.degrees(np.arctan2(legs[..., 1], -legs[..., 2])) + np.degrees(np.arcsin(np.clip(np.array(radii) / np.maximum(far, 1), 0, 1))) - flat
            touches = mine & (far < length + 2) & (legs[..., 2] < 4)
            need = np.where(touches, need, BACK[0]).max(1)
            want = np.maximum(np.clip(back, *BACK), np.minimum(need, 95))
            low = np.stack([self._lowest(chest, angles, np.full(len(chest), side), hem) for side in sides], 2).reshape(len(chest), -1) + FLOOR
            cost = np.abs(states[:, 0] - want[:, None]) + np.abs(states[:, 1] - aside[:, None]) + DEEP * np.maximum(0.4 - low, 0)
            width = 0.05 / step
            if (low.min(1) > 0).all():                                                # nothing is in the way: it just hangs
                chosen, across = want, aside
            else:
                chosen, across = states[settled(cost * step / 0.05, turn)].T
                free = self._height(chest, want, aside, hem) > 0.4                    # nor here
                chosen, across = np.where(free & (np.abs(chosen - want) < 12), want, chosen), np.where(free & (np.abs(chosen - want) < 12), aside, across)
            most = np.max([np.roll(np.pad(chosen, 1, 'edge'), shift)[1:-1] for shift in (-1, 0, 1)], 0)
            soft, wide = smooth(most, width), smooth(across, width)
            under = np.minimum(self._height(chest, chosen, across, hem), 0) - self._height(chest, soft, wide, hem) > 1
            final[:, tail] = self._swing(chest, np.where(under, chosen, soft), np.where(under, across, wide))

    def _swing(self, chest, back, aside):
        a, b = np.radians(np.broadcast_to(back, len(chest))), np.radians(np.broadcast_to(aside, len(chest)))
        zero, one = np.zeros(len(chest)), np.ones(len(chest))
        turns = (np.stack([np.cos(b), zero, -np.sin(b), zero, one, zero, np.sin(b), zero, np.cos(b)], 1).reshape(-1, 3, 3)
                 @ np.stack([one, zero, zero, zero, np.cos(a), -np.sin(a), zero, np.sin(a), np.cos(a)], 1).reshape(-1, 3, 3))
        return multiply(chest, np.concatenate([turns, (self.hinge - turns @ self.hinge)[..., None]], 2))

    def _height(self, chest, back, aside, points):
        """[frames] the height of the lowest of some points of the cape over the floor"""
        swing = self._swing(chest, back, aside)
        return (np.einsum('fj,nj->fn', swing[:, 2, :3], points) + swing[:, 2, 3:]).min(1) + FLOOR

    def _lowest(self, chest, angles, aside, points):
        """[frames, angles] the height of the lowest of some points of the cape, for each angle to the back"""
        a, b, (x, y, z) = np.radians(angles), np.radians(aside)[:, None, None], (points - self.hinge).T
        behind, up = np.cos(a)[:, None] * y - np.sin(a)[:, None] * z, np.sin(a)[:, None] * y + np.cos(a)[:, None] * z
        across, up = np.cos(b) * x - np.sin(b) * up, np.sin(b) * x + np.cos(b) * up
        row = chest[:, 2, None, None, :]
        heights = row[..., 0] * (across + self.hinge[0]) + row[..., 1] * (behind + self.hinge[1]) + row[..., 2] * (up + self.hinge[2]) + row[..., 3]
        return heights.min(2)

    def join(self, final, step, fade=0.1):
        """Frames between two poses: the cape leaves the first as it is there, hangs, and comes to the last."""
        chest = final[:, self.fighter.humanoid.number['thoracic']]
        ends = [multiply(invert(chest[i]), final[i, self.number]) for i in (0, -1)]
        self.hang(final, step)
        time = np.arange(len(final)) * step
        fade = min(fade, max(time[-1] / 2, 1e-6))
        for end, late in zip(ends, (time, time[-1] - time)):
            share = np.clip(1 - late / fade, 0, 1)[:, None, None, None]
            mixed = (1 - share) * multiply(invert(chest)[:, None], final[:, self.number]) + share * end[None]
            u, _, v = np.linalg.svd(mixed[..., :3])
            mixed[..., :3] = u @ v
            final[:, self.number] = multiply(chest[:, None], mixed)

    def stock(self, packed, lines):
        """Jedi Academy's own frames with a cape that hangs: only the two bones change. packed [frames, bones, 7] u16,
        lines {name: (first, count, loop, rate)}"""
        cuts, rates, goes, loops = {0, len(packed)}, np.full(len(packed), 20.0), np.zeros((len(packed), 3)), set()
        for name, (first, count, loop, rate) in sorted(lines.items(), key=lambda line: -('BACK' in line[0])):     # forwards counts where both share frames
            if count > 0 and first + count <= len(packed):
                cuts |= {first, first + count}
                rates[first:first + count] = max(abs(rate), 5)
                loops |= {(first, first + count)} if loop == 0 and count > 2 else set()
        for one in sorted(loops, key=lambda one: one[0] - one[1]):         # a loop is not cut by what shares its frames
            if one in loops:
                loops -= {other for other in loops if other != one and other[0] < one[1] and other[1] > one[0]}
                cuts -= set(range(one[0] + 1, one[1]))
                cuts |= set(one)
                way = next((way for pattern, way in GOES if pattern.match(name)), None)
                if way:
                    goes[first:first + count] = way[1], -way[0], 0
        out, cuts, parents = packed.copy(), sorted(cuts), self.fighter.humanoid.parents
        for block in range(0, len(packed), BLOCK):         # blocks overlap by nothing but the moves that lie across their ends
            mine = [(first, end) for first, end in zip(cuts, cuts[1:]) if block <= first < block + BLOCK]
            if not mine:
                continue
            start = mine[0][0]
            final = self.fighter.unpacked(packed[start:mine[-1][1]])
            for first, end in mine:
                move = final[first - start:end - start]
                if (first, end) in loops:                                      # its end goes on with its beginning
                    three = np.concatenate([move] * 3)
                    self.hang(three, 1 / rates[first], np.concatenate([goes[first:end]] * 3))
                    move[:, self.number] = three[len(move):2 * len(move), self.number]
                else:
                    self.hang(move, 1 / rates[first], goes[first:end], ends=True)
            for tail in self.number:
                out[start:mine[-1][1], tail] = ghoul2.pack(multiply(invert(final[:, parents[tail]]), final[:, tail]))
        return out
