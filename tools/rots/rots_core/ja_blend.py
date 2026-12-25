"""Moves that the game does not have, made to fit between those that it has.

Between two strokes Jedi Academy plays a transition (BOTH_T1_BR__L: from where a stroke ended, bottom right, to where the
next one starts, left), before the first stroke and after the last one a start (BOTH_S1_S1_BR) and a return (BOTH_R1_BR_S1).
Where the strokes beside them are clips of the game, Jedi Academy's own frames would begin and end in other poses, and the
blade would jump. So its frames get the difference to the pose before them at their beginning and the difference to the pose
after them at their end, both faded over the length. Turns are changed joint by joint, so limbs stay connected; feet go from
their old place to the new one, and a foot that has far to go is lifted.
"""
import re

import numpy as np

from . import ghoul2, ja_floor
from .ghoul2 import invert, multiply
from .ja_clips import REACH, _apply, bend
from .ja_rest import SIDES, chain_parents, moved, shortest_turn
from .native import FLOOR

# the stroke that ends in a quarter and the one that starts there; nothing ends at the top, so there its start counts
ENDS = {'BR': 'TL_BR', '_R': '_L__R', 'TR': 'BL_TR', 'TL': 'BR_TL', '_L': '_R__L', 'BL': 'TR_BL', 'B_': 'T__B_'}
STARTS = {'BR': 'BR_TL', '_R': '_R__L', 'TR': 'TR_BL', 'T_': 'T__B_', 'TL': 'TL_BR', '_L': '_L__R', 'BL': 'BL_TR'}
# getting up in Jedi Academy's way after a fall: which fall leaves him lying as the move begins
FALLS = {'1': '1', '2': '2', '3': '3', '4': '4', '5': '5', '_B': '1', '_F': '3', '_CROUCH_B': '1', '_CROUCH_F': '3'}
STANCES = {1: 'BOTH_SABERFAST_STANCE', 2: 'BOTH_STAND2', 3: 'BOTH_SABERSLOW_STANCE', 4: 'BOTH_STAND2', 5: 'BOTH_SABERFAST_STANCE',
           6: 'BOTH_SABERDUAL_STANCE', 7: 'BOTH_SABERSTAFF_STANCE'}
BLADE, CLEAR = 40.0, 6.0       # length of a blade; how far it should stay from the middle of the body
SWUNG, CARRIED = np.radians(15), 4.0     # a joint (the body: units) leaves its way at most so far to keep the speed of the stroke beside it
JOLT = 15000.0                 # units a second, each second: a joint that changes its speed faster than this is softened
SOFTENED = 6                    # times at most
KEPT = np.radians(6)           # and no joint is taken farther from the original than this
EASE = 0.22                    # seconds in which a clip comes out of the stance or goes back into it
SETTLE = 4.0                   # units from picture to picture by which the body between two strokes may be put on the floor
RISE = 6.0                     # units from picture to picture by which somebody who gets up may be kept out of the floor
LIMBS, SIDE = 0.25, 0.6        # the parts of a get-up after which the limbs and the side he lies to are as in Jedi Academy
DOWN, FORWARD = np.array([0.0, 0, -1]), np.array([0.0, -1, 0])
LONG, EACH = 8, 0.6            # from so many pictures on two feet that have far to go do so one after the other, each in this part of the time
FOLDED = 0.3                   # a foot does not come nearer to the hip than this part of the leg
ASIDE = np.radians(75)         # a knee does not point farther away from its foot; one that seems to belongs to a stretched leg
JERK = np.radians(60)          # no joint turns farther from one picture to the next to keep the way of Jedi Academy
WILD = np.radians(100)         # a joint that turns farther than this from one picture to the next goes straight between them
STEP_LIFT = 0.12, 3.5, 4.0     # a foot is lifted by this part of its way, at most so high, when it goes farther than this


def neighbours(name):
    """((move, its last picture?), (move, its last picture?)) between which this move is played, or None"""
    found = re.fullmatch(r'BOTH_T(\d)_(..)_(..)', name)
    if found:
        style, end, start = found.groups()
        before = ('BOTH_A%s_%s' % (style, ENDS[end]), True) if end in ENDS else ('BOTH_A%s_%s' % (style, STARTS[end]), False)
        return before, ('BOTH_A%s_%s' % (style, STARTS[start]), False)
    found = re.fullmatch(r'BOTH_S(\d)_S\d_(..)', name)
    if found and found.group(2) in STARTS:
        return (STANCES[int(found.group(1))], False), ('BOTH_A%s_%s' % (found.group(1), STARTS[found.group(2)]), False)
    found = re.fullmatch(r'BOTH_R(\d)_(..)_S\d', name)
    if found and found.group(2) in ENDS:
        return ('BOTH_A%s_%s' % (found.group(1), ENDS[found.group(2)]), True), (STANCES[int(found.group(1))], False)
    found = re.fullmatch(r'BOTH_(?:FORCE_)?GETUP(\d|_[BF](?=\d$|ROLL_[FBLR]$)|_CROUCH_[BF](?=1$))(ROLL_.|\d)?', name)
    if found:
        return ('BOTH_KNOCKDOWN%s' % FALLS[found.group(1)], True), (name, True)
    if name == 'BOTH_FORCE_DRAIN_RELEASE':
        return ('BOTH_FORCE_DRAIN_HOLD', True), (name, True)
    return None


def wanted(stock, moves):
    """{name: the two neighbours} for every move that keeps its frames although a neighbour was replaced."""
    out = {}
    for name in stock:
        pair = neighbours(name) if name not in moves and stock[name][1] > 2 else None
        if pair and all(move in stock for move, _ in pair) and any(move in moves for move, _ in pair):
            out[name] = pair
    return out


def logs(turns):
    """[..., 3, 3] -> [..., 3] axis times angle"""
    q = ghoul2.quaternions(turns)
    size = np.linalg.norm(q[..., 1:], axis=-1, keepdims=True)
    angle = 2 * np.arctan2(size, q[..., :1])
    return q[..., 1:] * np.where(size > 1e-9, angle / np.maximum(size, 1e-9), 2)


def followed(turns, at=None):
    """[frames, ..., 3, 3] -> [frames, ..., 3]: logs() of turns that are followed from picture to picture, so more than half a
    turn is not taken for the other way round. at: the picture in which the turn is the shorter one of the two, else the first"""
    q = ghoul2.quaternions(turns)
    same = np.sign((q[1:] * q[:-1]).sum(-1))
    q[1:] *= np.cumprod(np.where(same == 0, 1, same), 0)[..., None]
    if at is not None:
        q *= np.where(q[at, ..., :1] < 0, -1, 1)[None]
    size = np.linalg.norm(q[..., 1:], axis=-1, keepdims=True)
    angle = 2 * np.arctan2(size, q[..., :1])
    return q[..., 1:] * np.where(size > 1e-9, angle / np.maximum(size, 1e-9), 2)


def turns_of(vectors):
    angle = np.linalg.norm(vectors, axis=-1, keepdims=True)
    return ghoul2._rotations(np.concatenate([np.cos(angle / 2), vectors * (0.5 * np.sinc(angle / 2 / np.pi))], -1))


def fades(count):
    """How much of the two differences belongs to every picture: all of the first one at the beginning, none at the end."""
    t = np.linspace(0, 1, count)
    late = t * t * (3 - 2 * t)
    return 1 - late, late


def straight(first, last, late):
    """[frames, ..., 3, 3] the shortest way from one turn to another"""
    return turns_of(late.reshape((-1,) + (1,) * (np.ndim(first) - 1)) * logs(last @ np.swapaxes(first, -1, -2))) @ first


def limited(turns, most):
    """[frames, ..., 3, 3] turns that go from nothing to nothing; where they become larger than most (radians) they are made
    smaller as a whole."""
    vectors = followed(turns)
    return turns_of(vectors * np.minimum(1, most / np.maximum(np.linalg.norm(vectors, axis=-1, keepdims=True).max(0, keepdims=True), 1e-9)))


def joined_turns(turns, first, last, late, most):
    """turns made to begin with first and to end with last. The two differences are added as they fade; how far the result may
    leave the straight way from first to last is limited by most (radians)."""
    weight = late.reshape((-1,) + (1,) * (turns.ndim - 2))
    across = lambda a, b: logs(a @ np.swapaxes(b, -1, -2))
    way = straight(first, last, late)
    if most <= 0:
        return way
    added = turns_of((1 - weight) * across(first, turns[0]) + weight * across(last, turns[-1])) @ turns
    made = limited(added @ np.swapaxes(way, -1, -2), most) @ way
    quickest = lambda some: np.linalg.norm(across(some[1:], some[:-1]), axis=-1).max(0)
    jumps = quickest(made) > np.maximum(quickest(way), JERK)       # in a spin the two ways may lie on opposite sides
    return np.where(jumps[None, ..., None, None], way, made)


def segments_apart(a, b, c, d, parts=12):
    """[frames] the distance between two lines, from a to b and from c to d, all [frames, 3]"""
    s = np.linspace(0, 1, parts)[None, :, None]
    one, two = a[:, None] + s * (b - a)[:, None], c[:, None] + s * (d - c)[:, None]
    return np.linalg.norm(one[:, :, None] - two[:, None], axis=3).min((1, 2))


class Joiner:
    """Changes the frames of a fighter's skeleton so that they begin and end in given poses."""

    def __init__(self, humanoid, joints, base, soles=None):
        """joints: of this fighter    base: base pose of his skeleton    soles: {'l': points of the resting foot of the humanoid}"""
        self.number, self.joints, self.base, self.soles = humanoid.number, joints, base, soles or {}
        self.parents = np.array(chain_parents(humanoid))
        self.groups = ghoul2.steps(self.parents)

    def _apart(self, final):
        """Every bone as its parent sees it"""
        world = multiply(final, self.base[None])
        out = world.copy()
        for bones in self.groups[1:]:
            out[:, bones] = multiply(invert(world[:, self.parents[bones]]), world[:, bones])
        return out

    def _together(self, own):
        world = own.copy()
        for bones in self.groups[1:]:
            world[:, bones] = multiply(world[:, self.parents[bones]], own[:, bones])
        return multiply(world, invert(self.base)[None])

    def fit(self, final, first, last, most=np.radians(40), over=None, share=0.0, speeds=None):
        """final [frames, bones, 3, 4] as the engine unpacks them; first, last [bones, 3, 4]: the poses at both ends.
        most: how far a joint may leave the straight way between them (radians); over: a pose that is passed on the way,
        with this share in the middle; speeds: for flowing()"""
        own, (start, end) = self._apart(final), [self._apart(pose[None])[0] for pose in (first, last)]
        weights = fades(len(final))
        new = np.empty_like(own)
        new[..., :3] = joined_turns(own[..., :3], start[..., :3], end[..., :3], weights[1], most)
        if over is not None:
            bow = share * np.sin(np.linspace(0, np.pi, len(final)))
            passed = self._apart(over[None])[0]
            new[..., :3] = turns_of(bow[:, None, None] * logs(passed[None, :, :, :3] @ np.swapaxes(new[..., :3], -1, -2))) @ new[..., :3]
        for weight, pose, picture in zip(weights, (start, end), (own[0], own[-1])):
            own[..., 3] += weight[:, None, None] * (pose[:, :, 3] - picture[:, :, 3])
        new[..., 3] = own[..., 3]
        out = self._together(new)
        steps = [(side, self._step(final, first, last, side)) for side, _ in SIDES]
        t, turns = np.linspace(0, 1, len(final)), {}
        if len(final) >= LONG and all(np.linalg.norm(step[:2]) > STEP_LIFT[2] for _, step in steps):
            pelvis = self.number['pelvis']                            # both go: first the one on the side to which the body goes
            goes = (last[pelvis] - first[pelvis]) @ np.append(self.joints[pelvis], 1)
            steps.sort(key=lambda one: -(self._ankle(last, one[0]) - self._ankle(last, 'l' if one[0] == 'r' else 'r'))[:2] @ goes[:2])
            turns = {steps[0][0]: np.clip(t / EACH, 0, 1), steps[1][0]: np.clip((t - 1 + EACH) / EACH, 0, 1)}
        for side, step in steps:
            self._stand(out, final, first, last, turns.get(side, t), np.linalg.norm(step[:2]), side)
        out[0], out[-1] = first, last
        return out if speeds is None else self.flowing(out, *speeds)

    def flowing(self, final, before, after):
        """The same way, but with the speed of the moves beside it at both ends: a stroke that begins or ends at full speed is
        not stopped by the move before or after it. before, after: going() of those moves, None where he stands still"""
        if len(final) < 4:
            return final
        own, t, count = self._apart(final), np.linspace(0, 1, len(final)), len(final) - 1
        turns, ways = np.zeros(own.shape[:2] + (3,)), np.zeros(own.shape[:2] + (3,))
        still = (np.zeros(own.shape[1:2] + (3,)),) * 2
        for beside, a, b, shape in ((before, 0, 1, t * (1 - t) ** 2), (after, -2, -1, -t * t * (1 - t))):
            turn, way = beside or still
            for into, wanted_, here, most in ((turns, turn, logs(own[b, :, :, :3] @ np.swapaxes(own[a, :, :, :3], -1, -2)), SWUNG),
                                              (ways, way, own[b, :, :, 3] - own[a, :, :, 3], CARRIED)):
                apart = count * (wanted_ - here)
                size = 4 / 27 * np.linalg.norm(apart, axis=-1, keepdims=True)        # the greatest value of both shapes
                into += shape[:, None, None] * apart * np.minimum(1, most / np.maximum(size, 1e-9))
        own[..., :3] = turns_of(turns) @ own[..., :3]
        own[..., 3] += ways
        out = self._together(own)
        out[0], out[-1] = final[0], final[-1]
        return out

    def soften(self, final, seconds):
        """The same move without jolts: where a joint changes its speed faster than JOLT, the pictures there move towards the
        middle of their neighbours. seconds: how long a picture is seen. The first and last one stay. -> None: nothing to do"""
        if len(final) < 3:
            return None
        changed, start = False, final
        for _ in range(SOFTENED):
            places = np.einsum('fbij,bj->fbi', final[..., :3], self.base[..., 3]) + final[..., 3]
            jolt = np.linalg.norm(places[2:] - 2 * places[1:-1] + places[:-2], axis=-1).max(1) / seconds ** 2
            if jolt.max() <= JOLT:
                break
            part = np.zeros(len(final))
            part[1:-1] = np.clip(jolt / JOLT - 1, 0, 1)
            part[1:-1] = np.maximum(part[1:-1], 0.5 * np.maximum(part[:-2], part[2:]))
            own, changed = self._apart(final), True
            here = np.swapaxes(own[1:-1, :, :, :3], -1, -2)
            turn = logs(own[:-2, :, :, :3] @ here) + logs(own[2:, :, :, :3] @ here)
            way = own[:-2, :, :, 3] + own[2:, :, :, 3] - 2 * own[1:-1, :, :, 3]
            part = part[1:-1, None, None] / 4
            own[1:-1, :, :, :3] = turns_of(part * turn) @ own[1:-1, :, :, :3]
            own[1:-1, :, :, 3] += part * way
            made = self._together(own)
            made[0], made[-1] = final[0], final[-1]
            final = made
        if not changed:
            return None
        old, own = self._apart(start), self._apart(final)
        apart = logs(own[..., :3] @ np.swapaxes(old[..., :3], -1, -2))
        size = np.linalg.norm(apart, axis=-1, keepdims=True)
        own[..., :3] = turns_of(apart * np.minimum(1, KEPT / np.maximum(size, 1e-9))) @ old[..., :3]
        out = self._together(own)
        for tag in (self.number['lhang_tag_bone'], self.number['rhang_tag_bone']):      # the small turns of all joints of an arm add up:
            grip = out[:, tag, :, :3] @ self.base[tag, :, 3] + out[:, tag, :, 3]        # a weapon keeps the direction it had
            out[:, tag, :, :3] = start[:, tag, :, :3]
            out[:, tag, :, 3] = grip - out[:, tag, :, :3] @ self.base[tag, :, 3]        # and stays in the hand
        out[0], out[-1] = start[0], start[-1]
        return out

    def between_poses(self, one, other, part, flows=False):
        """[frames, bones, 3, 4] on the way from the poses one to the poses other, part [frames] of it, joint by joint.
        flows: the poses are pictures of one move, and so is what is made: no joint changes to the other way round on its way"""
        a, b = self._apart(one), self._apart(other)
        part = np.asarray(part, float)[:, None, None]
        out = a.copy()
        turns = b[..., :3] @ np.swapaxes(a[..., :3], -1, -2)
        turns = followed(turns, int(np.abs(part[:, 0, 0] - 0.5).argmin())) if flows else logs(turns)
        out[..., :3] = turns_of(part * turns) @ a[..., :3]
        out[..., 3] = a[..., 3] + part * (b[..., 3] - a[..., 3])
        return self._together(out)

    def at_times(self, final, times):
        low = np.minimum(np.floor(times).astype(int), len(final) - 2)
        return self.between_poses(final[low], final[low + 1], times - low)

    def curved(self, final, times):
        """The same as at_times, but on a curve through the pictures: no joint changes its speed at once when a picture is
        reached. Between two pictures it goes on with the mean speed of the ways before and after each of them."""
        own, count = self._apart(final), len(final)
        low = np.clip(np.floor(times).astype(int), 0, count - 2)
        t = (np.asarray(times, float) - low)[:, None, None]
        turns = logs(own[1:, :, :, :3] @ np.swapaxes(own[:-1, :, :, :3], -1, -2))
        ways = own[1:, :, :, 3] - own[:-1, :, :, 3]
        out = np.empty((len(low),) + own.shape[1:])
        shapes = t * t * (3 - 2 * t), t * (1 - t) ** 2, -t * t * (1 - t)
        for steps, turned in ((turns, True), (ways, False)):
            speeds = np.concatenate([steps[:1], (steps[1:] + steps[:-1]) / 2, steps[-1:]])
            if turned:                                 # where a joint turns back or jumps to another turn the straight way is the safe one
                wild = np.linalg.norm(steps, axis=-1, keepdims=True).max(0, keepdims=True) > WILD
                part = np.where(wild, t * steps[low], shapes[0] * steps[low] + shapes[1] * speeds[low] + shapes[2] * speeds[low + 1])
                out[..., :3] = turns_of(part) @ own[low][..., :3]
            else:
                out[..., 3] = own[low][..., 3] + shapes[0] * steps[low] + shapes[1] * speeds[low] + shapes[2] * speeds[low + 1]
        return self._together(out)

    def eased(self, final, stance, part, start):
        """A clip that comes out of a stance (start) or goes into it within this part of its length; all other pictures stay"""
        t = np.linspace(0, 1, len(final)) / part
        t = np.clip(t if start else t[::-1], 0, 1)
        return self.between_poses(np.repeat(stance[None], len(final), 0), final, t * t * (3 - 2 * t), flows=True)

    def going(self, one, other, part):
        """(turns, ways) of every joint from one pose to the next one, times part"""
        a, b = (self._apart(pose[None])[0] for pose in (one, other))
        return part * logs(b[..., :3] @ np.swapaxes(a[..., :3], -1, -2)), part * (b[..., 3] - a[..., 3])

    def _ankle(self, pose, side):
        bone = self.number[side + 'talus']
        return _apply(pose[..., bone, :, :], self.joints[bone])

    def _step(self, final, first, last, side):
        """How far a foot has to go beside the way that it goes in final anyway"""
        return self._ankle(last, side) - self._ankle(first, side) - self._ankle(final[-1], side) + self._ankle(final[0], side)

    def _about(self, final, side):
        """[frames, 4] How the leg lies about its own length: the knee, the shin and the two bones of the thigh, each as an
        angle against what the foot below it would do. So a knee that goes from one pose to another stays over its toes."""
        bone = lambda name: final[:, self.number[side + name]]
        joint = lambda name: self.joints[self.number[side + name]]
        hip, knee, ankle = (_apply(bone(name), joint(name)) for name in ('femurYZ', 'tibia', 'talus'))
        upper, lower = joint('tibia') - joint('femurYZ'), joint('talus') - joint('tibia')
        foot = bone('talus')[..., :3]
        line = (ankle - hip) / np.linalg.norm(ankle - hip, axis=1, keepdims=True)
        out = knee - hip
        front = shortest_turn(foot @ DOWN, line) @ foot @ FORWARD
        across = np.linalg.norm(np.cross(line, out), axis=1)
        angle = np.arctan2((np.cross(front, out) * line).sum(1), (front * out).sum(1) - (front * line).sum(1) * (out * line).sum(1))
        angles = [angle.clip(-ASIDE, ASIDE) * np.minimum(across / (0.1 * np.linalg.norm(upper)), 1)]          # a straight leg shows nothing
        shin = bone('tibia')[..., :3]
        for turn, below, along, way in ((shin, foot, lower, ankle - knee), (bone('femurYZ')[..., :3], shin, upper, knee - hip),
                                        (bone('femurX')[..., :3], shin, upper, knee - hip)):
            q = ghoul2.quaternions(turn @ np.swapaxes(shortest_turn(below @ along, way) @ below, 1, 2))
            angles.append(2 * np.arctan2((q[:, 1:] * way).sum(1) / np.linalg.norm(way, axis=1), q[:, 0]))
        return np.unwrap(np.stack(angles, 1), axis=0)

    def _stand(self, out, final, first, last, t, far, side):
        """A foot goes straight from its old place to the new one, and the leg follows. t: the part of its way in every
        picture, far: how long that is"""
        number, joint = self.number, lambda bone: self.joints[self.number[side + bone]]
        foot, hip_bone, shin = (number[side + bone] for bone in ('talus', 'femurYZ', 'tibia'))
        late, height = t * t * (3 - 2 * t), fades(len(final))[1]           # its height goes with the body, or it would hang behind
        ankle, about = self._ankle(final, side), self._about(final, side)
        for weight, pose, at in ((1 - late, first, 0), (late, last, -1)):
            up = height if at else 1 - height
            ankle = ankle + np.stack([weight, weight, up], 1) * (self._ankle(pose, side) - self._ankle(final[at], side))
            apart = self._about(pose[None], side)[0] - self._about(final[at][None], side)[0]
            about = about + weight[:, None] * ((apart + np.pi) % (2 * np.pi) - np.pi)
        turn = joined_turns(final[:, foot, :, :3], first[foot, :, :3], last[foot, :, :3], late, np.radians(40))
        share, most, least = STEP_LIFT
        if far > least:
            ankle[:, 2] += min(share * far, most) * 4 * t * (1 - t)
        if side in self.soles:
            low = lambda turns, places: (turns @ (self.soles[side] - joint('talus')).T)[..., 2, :].min(-1) + places[..., 2] + FLOOR
            floor = np.minimum(0, np.interp(t, [0, 1], [low(pose[foot, :, :3], self._ankle(pose, side)) for pose in (first, last)]))
            ankle[:, 2] += np.maximum(floor - low(turn, ankle), 0)
        tail = multiply(invert(out[:, hip_bone]), out[:, number[side + 'tail']])
        hip = _apply(out[:, number['pelvis']], joint('femurYZ'))
        thigh, calf = joint('tibia') - joint('femurYZ'), joint('talus') - joint('tibia')
        upper, lower = np.linalg.norm(thigh), np.linalg.norm(calf)
        line = ankle - hip
        length = np.linalg.norm(line, axis=1, keepdims=True)
        ankle = ankle + (np.clip(length, FOLDED * (upper + lower), REACH * (upper + lower)) - length) * line / length
        line = line / length
        turned = lambda ways, angles: turns_of(ways / np.linalg.norm(ways, axis=1, keepdims=True) * angles[:, None])
        out_of_line = (turned(line, about[:, 0]) @ shortest_turn(turn @ DOWN, line) @ turn) @ FORWARD
        knee = bend(hip, ankle, upper, lower, (hip + ankle) / 2 + upper * out_of_line)
        below = turned(ankle - knee, about[:, 1]) @ shortest_turn(turn @ calf, ankle - knee) @ turn
        out[:, shin] = moved(below, joint('tibia'), knee)
        for angles, bone in ((about[:, 2], 'femurYZ'), (about[:, 3], 'femurX')):
            place = hip if bone == 'femurYZ' else _apply(out[:, hip_bone], joint(bone))
            out[:, number[side + bone]] = moved(turned(knee - hip, angles) @ shortest_turn(below @ thigh, knee - hip) @ below, joint(bone), place)
        out[:, foot] = moved(turn, joint('talus'), ankle)
        out[:, number[side + 'tail']] = multiply(out[:, hip_bone], tail)

    def from_the_floor(self, final, first):
        """The same for somebody who lies as he begins and gets up as in final. All joints are soon on their way there: who rolls
        over does it with limbs that belong to the roll. Only the side to which he lies and his place change slowly, and the
        turn for it is one about the vertical, so it does not take him through the floor."""
        own, start = self._apart(final), self._apart(first[None])[0]
        soon, slow = (np.pad(fades(max(int(round(part * len(final))), 2))[0], (0, len(final)))[:len(final)] for part in (LIMBS, SIDE))
        new = own.copy()
        new[..., :3] = turns_of(soon[:, None, None] * logs(start[:, :, :3] @ np.swapaxes(own[0, ..., :3], -1, -2))) @ own[..., :3]
        new[..., 3] += soon[:, None, None] * (start[..., 3] - own[0, ..., 3])
        pelvis, root = self.number['pelvis'], self.parents[self.number['pelvis']]
        world, there = multiply(final[:, pelvis], self.base[pelvis][None]), multiply(first[pelvis], self.base[pelvis])
        apart = there[:, :3] @ world[0, :, :3].T
        w, z = ghoul2.quaternions(apart)[[0, 3]]
        about = lambda angles: turns_of(np.stack([0 * angles, 0 * angles, angles], -1))
        side = 2 * np.arctan2(z, w)
        side = np.array([(side + np.pi) % (2 * np.pi) - np.pi])
        turned = turns_of(soon[:, None] * logs(apart @ about(side)[0].T)) @ about(slow * side)
        place = world[..., 3] + np.stack([slow, slow, soon], 1) * (there[:, 3] - world[0, :, 3])
        new[:, pelvis] = np.concatenate([turned @ world[..., :3], place[..., None]], 2)
        if root >= 0:
            new[:, pelvis] = multiply(invert(multiply(self._together(new)[:, root], self.base[root][None])), new[:, pelvis])
        out = self._together(new)
        out[0], out[-1] = first, final[-1]
        return out

    def raise_arm(self, final, side, by):
        """Lifts a hand [frames] units; the elbow follows, and what hangs on the arm goes with it."""
        number, joint = self.number, lambda bone: self.joints[self.number[side + bone]]
        shoulder, elbow, wrist = (_apply(final[:, number[side + bone]], joint(bone)) for bone in ('humerus', 'radius', 'hand'))
        upper, lower = np.linalg.norm(joint('radius') - joint('humerus')), np.linalg.norm(joint('hand') - joint('radius'))
        up = np.stack([0 * by, 0 * by, by], 1)
        line = wrist + up - shoulder
        length = np.linalg.norm(line, axis=1, keepdims=True)
        to = shoulder + line * np.minimum(1, REACH * (upper + lower) / np.maximum(length, 1e-9))
        bent = bend(shoulder, to, upper, lower, elbow + up)
        changed = by > 0
        for part, (a, b, c, d) in dict(humerus=(shoulder, elbow, shoulder, bent), radius=(elbow, wrist, bent, to)).items():
            turn = shortest_turn(b - a, d - c)
            for bone in (part, part + 'X'):
                old = final[:, number[side + bone]]
                final[changed, number[side + bone]] = np.concatenate([turn @ old[..., :3], (c + (turn @ (old[..., 3] - a)[..., None])[..., 0])[..., None]], 2)[changed]
        for name, bone in number.items():
            if name[0] == side and re.match(r'.(hand|_d\d_j\d|hang_tag_bone)$', name):
                final[changed, bone, :, 3] += (to - wrist)[changed]

    def clear(self, final, blades):
        """How far the blades stay from the middle of the body, and the largest turn of one between two pictures (degrees).
        blades: {side: [3, 4] of the hilt in the rest pose}"""
        at = lambda bone: _apply(final[:, self.number[bone]], self.joints[self.number[bone]])
        low, neck, head = at('pelvis'), at('cervical'), at('cranium') + [0, 0, 0.08 * self.joints[self.number['cranium']][2]]
        near, most = np.inf, 0.0
        for side, hilt in blades.items():
            weapon = multiply(final[:, self.number[side + 'hang_tag_bone']], hilt[None])
            start, line = weapon[..., 3], weapon[..., 2]
            for a, b in (low, neck), (neck, head):
                near = min(near, segments_apart(start, start + BLADE * line, a, b).min())
            most = max(most, np.degrees(np.arccos(np.clip((line[1:] * line[:-1]).sum(1), -1, 1))).max())
        return float(near), float(most)

    def best(self, final, first, last, blades, stance=None, limits=(40, 20, 0), speeds=None):
        """The way that keeps the blade clear of the body and turns it least from picture to picture. limits: how far a
        joint may leave the straight way (degrees), the most wanted first"""
        tries = [dict(most=np.radians(most)) for most in limits]
        if stance is not None:
            tries += [dict(most=np.radians(20), over=stance, share=share) for share in (0.4, 0.8)]
        found, clear = [], CLEAR * min(self.joints[self.number['cranium']][2] / 59.6, 1)
        for number, how in enumerate(tries):
            made = self.fit(final, first, last, speeds=speeds, **how)
            near, most = self.clear(made, blades)
            if near >= clear and most < 30:
                return made
            found.append((10 * max(clear - near, 0) + most + 3 * number, number, made))
        return min(found, key=lambda one: one[:2])[2]


def joiner(fighter):
    """The Joiner of a ja.Fighter"""
    soles = {side: fighter.rest.carry[side + 'talus'].places(fighter.mover.soles[side][0]) for side, _ in SIDES}
    return Joiner(fighter.humanoid, fighter.rest.joints, fighter.base_pose, soles)


class Neighbours:
    """The poses beside a move, as this fighter has them. moves: {name: (entry, clip)}, piece: ja.piece,
    packed: Jedi Academy's frames for this fighter"""

    def __init__(self, fighter, stock, moves, piece, packed):
        self.fighter, self.stock, self.moves, self.piece, self.packed = fighter, stock, moves, piece, packed
        self.joiner = joiner(fighter)

    def picture(self, name, last):
        """[bones, 3, 4]: the first or the last picture of a move as it is played"""
        if name in self.moves:
            entry, clip = self.moves[name]
            first, end = self.piece(entry, clip)
            return clip.final[end if last != bool(entry.get('back')) else first]
        first, count, _, rate = self.stock[name]
        return self.fighter.unpacked(self.packed[[first + count - 1 if last != (rate < 0) else first]])[0]

    def seconds(self, name):
        """How long one picture of a move is seen"""
        _, count, _, rate = self.stock[name]
        if name not in self.moves:
            return 1 / abs(rate)
        first, end = self.piece(*self.moves[name])
        return count / abs(rate) / (end - first + 1)

    def speed(self, name, neighbour, last):
        """How the joints go at the first or last picture of the neighbour, for one picture of the move; None for a stance"""
        if neighbour in STANCES.values():
            return None
        if neighbour in self.moves:
            entry, clip = self.moves[neighbour]
            first, end = self.piece(entry, clip)
            pictures = clip.final[first:end + 1][::-1 if entry.get('back') else 1]
        else:
            first, count, _, rate = self.stock[neighbour]
            pictures = self.fighter.unpacked(self.packed[first:first + count][::-1 if rate < 0 else 1])
        if len(pictures) < 3:
            return None
        return self.joiner.going(*(pictures[-2:] if last else pictures[:2]), self.seconds(name) / self.seconds(neighbour))

    def speeds(self, name):
        """For the ways between strokes: the speeds of the two moves beside it; None for all other moves"""
        pair = neighbours(name) if re.match(r'BOTH_[TSR]\d_', name) else None
        if not pair or not all(move in self.stock for move, _ in pair):
            return None
        return tuple(self.speed(name, *one) for one in pair)

    def stance(self, name):
        return self.picture(STANCES[int(name[6])], False)

    def join(self, name, final, before, after, **how):
        """-> frames [n, bones, 7] u16. Who gets up from another place than Jedi Academy's body lay on stays on the floor."""
        blades = {side: self.fighter.hilts[side] for side in ('rl' if name[6] == '6' else 'r')}
        if ja_floor.LYING.match(name):
            made = ja_floor.held_up(self.fighter.flesh(), self.joiner, self.joiner.from_the_floor(np.asarray(final, float), before), RISE)
        else:
            made = self.joiner.best(np.asarray(final, float), before, after, blades, speeds=self.speeds(name), **how)
            if re.match(r'BOTH_[TSR]\d_', name):
                low = self.fighter.flesh().lowest
                made = ja_floor.raised(made, ja_floor.between(low(made, ''), low(np.asarray(final, float), ''), SETTLE))
        return self.finished(name, made)

    def finished(self, name, made):
        if self.fighter.cape:
            rate = abs(self.stock[name][3]) or 20
            self.fighter.cape.join(made, self.stock[name][1] / rate / max(len(made), 1))
        return ghoul2.pack_frames(self.fighter.humanoid.parents, made)


def between(beside):
    """[(name, frames [n, bones, 7] u16, its line of Jedi Academy)] for all moves of wanted(). beside: Neighbours"""
    out = []
    for name, (before, after) in wanted(beside.stock, beside.moves).items():
        first, count, _, rate = beside.stock[name]
        frames = beside.packed[first:first + count]
        final = beside.fighter.unpacked(frames[::-1] if rate < 0 else frames)
        how = dict(stance=beside.stance(name)) if re.match(r'BOTH_[TSR]\d_', name) else dict(limits=(180, 90))
        out.append((name, beside.join(name, final, beside.picture(*before), beside.picture(*after), **how), beside.stock[name]))
    return out


def from_the_stance(beside):
    """({name: frames}, {name: which moment of the piece each picture shows}) of the starts, transitions and returns that are cut
    out of a clip. They keep the poses of the original. Only out of the stance and into it the pose passes over from one to the
    other within EASE; and the time runs so that the speed at the seam is that of the stroke."""
    out, times = {}, {}
    for name, (entry, clip) in beside.moves.items():
        kind = re.fullmatch(r'BOTH_([SRT])\d_(S\d_..|.._S\d|.._..)', name)
        first, end = beside.piece(entry, clip)
        if not kind or entry.get('back') or end - first < 2:
            continue
        final = beside.fighter.fine(entry['clip'], bool(entry.get('lifted')), first, end)      # every tick: two for a picture
        rates = [beside.seconds(name) / beside.seconds(stroke) if stroke in beside.moves and stroke in beside.stock and follows else 1.0
                 for (stroke, _), follows in zip(neighbours(name), (kind.group(1) != 'S', kind.group(1) != 'R'))]
        times[name] = paced(end - first + 1, *rates)
        final = beside.joiner.at_times(final, paced(len(final), *rates))
        part = min(EASE / (beside.seconds(name) * (end - first)), 0.9)
        if kind.group(1) != 'T':
            final = beside.joiner.eased(final, beside.stance(name), part, kind.group(1) == 'S')
        out[name] = beside.finished(name, final)
    return out, times


def paced(count, before, after):
    """[count] moments from 0 to count - 1. before, after: how fast the time runs at both ends against an even one"""
    t = np.linspace(0, 1, count)
    a, b = (float(np.clip(rate, 0.4, 2.5)) for rate in (before, after))         # up to 3 it never runs backwards
    way = t * (1 - t) ** 2 * a + t * t * (3 - 2 * t) - t * t * (1 - t) * b
    return np.maximum.accumulate(np.clip(way, 0, 1)) * (count - 1)
