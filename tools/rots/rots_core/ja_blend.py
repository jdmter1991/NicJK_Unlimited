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
RISE = 6.0                     # units from picture to picture by which somebody who gets up may be kept out of the floor
LIMBS, SIDE = 0.25, 0.6        # the parts of a get-up after which the limbs and the side he lies to are as in Jedi Academy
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
    smaller as a whole. They are followed from picture to picture, so more than half a turn is not taken for the other way round."""
    q = ghoul2.quaternions(turns)
    same = np.sign((q[1:] * q[:-1]).sum(-1))
    q[1:] *= np.cumprod(np.where(same == 0, 1, same), 0)[..., None]
    size = np.linalg.norm(q[..., 1:], axis=-1, keepdims=True)
    angle = 2 * np.arctan2(size, q[..., :1])
    vectors = q[..., 1:] * np.where(size > 1e-9, angle / np.maximum(size, 1e-9), 2)
    return turns_of(vectors * np.minimum(1, most / np.maximum(np.abs(angle).max(0, keepdims=True), 1e-9)))


def joined_turns(turns, first, last, late, most):
    """turns made to begin with first and to end with last. The two differences are added as they fade; how far the result may
    leave the straight way from first to last is limited by most (radians)."""
    weight = late.reshape((-1,) + (1,) * (turns.ndim - 2))
    across = lambda a, b: logs(a @ np.swapaxes(b, -1, -2))
    way = straight(first, last, late)
    if most <= 0:
        return way
    added = turns_of((1 - weight) * across(first, turns[0]) + weight * across(last, turns[-1])) @ turns
    return limited(added @ np.swapaxes(way, -1, -2), most) @ way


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

    def fit(self, final, first, last, most=np.radians(40), over=None, share=0.0):
        """final [frames, bones, 3, 4] as the engine unpacks them; first, last [bones, 3, 4]: the poses at both ends.
        most: how far a joint may leave the straight way between them (radians); over: a pose that is passed on the way,
        with this share in the middle"""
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
        for side, _ in SIDES:
            self._stand(out, final, first, last, weights, side)
        out[0], out[-1] = first, last
        return out

    def _stand(self, out, final, first, last, weights, side):
        """The feet go straight from their old places to the new ones, and the knees follow."""
        number, joint = self.number, lambda bone: self.joints[self.number[side + bone]]
        foot, hip_bone, shin = (number[side + bone] for bone in ('talus', 'femurYZ', 'tibia'))
        at = lambda pose: _apply(pose[..., foot, :, :], joint('talus'))
        ankle, turn = at(final), final[:, foot, :, :3]
        step = 0
        for weight, pose, picture in zip(weights, (first, last), (final[0], final[-1])):
            step = step + weight[:, None] * (at(pose) - at(picture))
        ankle, turn = ankle + step, joined_turns(turn, first[foot, :, :3], last[foot, :, :3], weights[1], np.radians(40))
        added = at(last) - at(first) - at(final[-1]) + at(final[0])                        # beside the way that the foot goes anyway
        far, t = np.linalg.norm(added[:2]), np.linspace(0, 1, len(final))
        share, most, least = STEP_LIFT
        if far > least:
            ankle[:, 2] += min(share * far, most) * 4 * t * (1 - t)
        if side in self.soles:
            low = lambda turns, places: (turns @ (self.soles[side] - joint('talus')).T)[..., 2, :].min(-1) + places[..., 2] + FLOOR
            floor = np.minimum(0, np.interp(t, [0, 1], [low(first[foot, :, :3], at(first)), low(last[foot, :, :3], at(last))]))
            ankle[:, 2] += np.maximum(floor - low(turn, ankle), 0)
        tail = multiply(invert(out[:, hip_bone]), out[:, number[side + 'tail']])
        hip = _apply(out[:, number['pelvis']], joint('femurYZ'))
        upper, lower = np.linalg.norm(joint('tibia') - joint('femurYZ')), np.linalg.norm(joint('talus') - joint('tibia'))
        line = ankle - hip
        length = np.linalg.norm(line, axis=1, keepdims=True)
        ankle = ankle - np.maximum(length - REACH * (upper + lower), 0) * line / length
        knee = bend(hip, ankle, upper, lower, _apply(out[:, shin], joint('tibia')))
        for bone in ('femurYZ', 'femurX'):
            old = out[:, number[side + bone], :, :3]
            place = hip if bone == 'femurYZ' else _apply(out[:, hip_bone], joint(bone))
            out[:, number[side + bone]] = moved(shortest_turn(old @ (joint('tibia') - joint('femurYZ')), knee - hip) @ old, joint(bone), place)
        old = out[:, shin, :, :3]
        out[:, shin] = moved(shortest_turn(old @ (joint('talus') - joint('tibia')), ankle - knee) @ old, joint('tibia'), knee)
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

    def best(self, final, first, last, blades, stance=None, limits=(40, 20, 0)):
        """The way that keeps the blade clear of the body and turns it least from picture to picture. limits: how far a
        joint may leave the straight way (degrees), the most wanted first"""
        tries = [dict(most=np.radians(most)) for most in limits]
        if stance is not None:
            tries += [dict(most=np.radians(20), over=stance, share=share) for share in (0.4, 0.8)]
        found, clear = [], CLEAR * min(self.joints[self.number['cranium']][2] / 59.6, 1)
        for number, how in enumerate(tries):
            made = self.fit(final, first, last, **how)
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

    def stance(self, name):
        return self.picture(STANCES[int(name[6])], False)

    def join(self, name, final, before, after, **how):
        """-> frames [n, bones, 7] u16. Who gets up from another place than Jedi Academy's body lay on stays on the floor."""
        blades = {side: self.fighter.hilts[side] for side in ('rl' if name[6] == '6' else 'r')}
        if ja_floor.LYING.match(name):
            made = ja_floor.held_up(self.fighter.flesh(), self.joiner, self.joiner.from_the_floor(np.asarray(final, float), before), RISE)
        else:
            made = self.joiner.best(np.asarray(final, float), before, after, blades, **how)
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
    """{name: frames} of the starts and returns that are cut out of a clip. The clip begins and ends somewhere else than the
    fighter stands; here the start comes out of his stance and the return leads into it."""
    out = {}
    for name, (entry, clip) in beside.moves.items():
        kind = re.fullmatch(r'BOTH_([SR])\d_(S\d_..|.._S\d)', name)
        first, end = beside.piece(entry, clip)
        if not kind or entry.get('back') or end - first < 2:
            continue
        final, stance = clip.final[first:end + 1], beside.stance(name)
        ends = (stance, final[-1]) if kind.group(1) == 'S' else (final[0], stance)
        out[name] = beside.join(name, final, *ends, limits=(180, 90, 40, 0))
    return out
