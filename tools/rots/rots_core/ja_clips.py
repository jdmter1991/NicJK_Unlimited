"""The game's animations on Jedi Academy's humanoid.

A bone takes the turn that the matching part of the body has in the game, not the numbers of the game's bone: the rest
poses differ (ja_rest.py), so what counts is where a limb points. Then the places are put right:

  feet    stand exactly where they stand in the game; the knees bend a little more or less for it
  hands   stay where they are in the game, seen from the chest; the elbow keeps its side, and where an arm is too short
          for a stretched blow the shoulder gives way
  blade   the bone of the hilt takes the game's own track of the weapon, so its direction is that of the game
"""
import numpy as np

from . import coords, ghoul2
from .bnm import LEFT_HAND, RIGHT_HAND
from .ghoul2 import invert, multiply
from .ja_rest import HEAD_BONES, SIDES, moved, shortest_turn, unit
from .native import FLOOR

HANDS = (('r', RIGHT_HAND), ('l', LEFT_HAND))
LOOSE = 14.0                   # a weapon farther from the wrist than this has left the hand; it is shown in the hand instead
REACH = 0.9995                 # an arm or leg is never straighter than this part of its length
MIRROR = np.diag([-1.0, 1, 1])


def _apply(m, point):
    return (m[..., :3] @ np.asarray(point, float)[..., None])[..., 0] + m[..., 3]


def _middle(a, b):
    """The turn halfway between two."""
    qa, qb = ghoul2.quaternions(a), ghoul2.quaternions(b)
    q = qa + np.where((qa * qb).sum(-1, keepdims=True) < 0, -qb, qb)
    return ghoul2._rotations(q / np.linalg.norm(q, axis=-1, keepdims=True))


def bend(start, end, upper, lower, hint):
    """Place of an elbow or knee between two ends that lie within reach. hint: a place on the side it bends to."""
    line = end - start
    far = np.linalg.norm(line, axis=-1, keepdims=True)
    along = line / far
    part = (far ** 2 + upper ** 2 - lower ** 2) / (2 * far)
    side = hint - start
    side = side - (side * along).sum(-1, keepdims=True) * along
    return start + part * along + np.sqrt(np.maximum(upper ** 2 - part ** 2, 0)) * unit(side)


class Mover:
    """Brings poses of one body to the humanoid. hilts: {'r': [3, 4], 'l': ...} the points *r_hand and *l_hand of the
    model in the rest pose. grips: {'r': the weapon in the space of the resting hand}; the other hand mirrors it."""

    def __init__(self, rest, hilts, grips):
        self.rest, self.humanoid, self.hilts, self.grips = rest, rest.humanoid, hilts, dict(grips)
        for side, other in ('lr', 'rl'):
            if side not in self.grips:
                self.grips[side] = np.concatenate([MIRROR @ grips[other][:, :3] @ MIRROR, MIRROR @ grips[other][:, 3:]], 1)
        self.unbind = invert(ghoul2.from_rows(coords.matrices(rest.skeleton.bind)))
        self.back = {bone: invert(carry.rigid()) for bone, carry in rest.carry.items()}
        self._soles()

    def _soles(self):
        """Heel, ball and tip of each foot as points of the resting body, with the bone that carries them."""
        self.soles, self.toes = {}, {}
        for side, _ in SIDES:
            ankle, toe = self.rest.source[side + 'talus'], self.rest.toe[side]
            place = self.rest.bind[ankle]
            size = (place[2] if self.rest.own_joints else 5.0) / 5.0
            points = np.array([[place[0], place[1] + 1.8 * size, 0], [place[0], place[1] - 4.7 * size, 0], [place[0], place[1] - 8.4 * size, 0]])
            self.soles[side] = points, (ankle, ankle, toe)

    def moves(self, pose, way=None):
        """[ticks, bones of the game, 3, 4]: what moves a vertex of the resting body to its place, standing on the spot.
        way: [ticks, 4, 4] row-vector matrices of a way that stays in the bones."""
        world = pose.standing() if way is None else pose.standing() @ way[:, None]
        return multiply(ghoul2.from_rows(coords.matrices(world)), self.unbind[None])

    def weapons(self, pose, way=None):
        """{side: [ticks, 3, 4]} the game's weapon tracks, for the hands that really hold their weapon."""
        out, back = {}, np.linalg.inv(pose.origin) if way is None else np.linalg.inv(pose.origin) @ way
        for side, slot in HANDS:
            weapon = pose.weapon(slot)
            if weapon is None or np.linalg.norm(weapon[:, 3, :3] - pose.world[:, self.rest.source[side + 'hand'], 3, :3], axis=1).max() * coords.SCALE > LOOSE:
                continue
            weapon = ghoul2.from_rows(coords.matrices(weapon @ back))
            u, _, v = np.linalg.svd(weapon[..., :3])
            weapon[..., :3] = u @ v
            out[side] = weapon
        return out

    def final(self, moves, weapons):
        """[ticks, bones, 3, 4] for a .gla, the floor at -24."""
        rest, number = self.rest, self.humanoid.number
        joint = lambda bone: rest.joints[number[bone]]
        out = np.zeros((len(moves), len(number), 3, 4))
        turn = lambda bone: self._turn(moves, bone)

        def put(bone, turns, place):
            out[:, number[bone]] = moved(turns, joint(bone), place)

        def follow(bone, above, turns=None):
            put(bone, turn(bone) if turns is None else turns, _apply(out[:, number[above]], joint(bone)))
        out[:, number['model_root']] = np.eye(3, 4)
        pelvis = rest.carry['pelvis']
        put('pelvis', turn('pelvis'), _apply(moves[:, rest.source['pelvis']], pelvis.point))
        put('Motion', np.eye(3), _apply(out[:, number['pelvis']], joint('Motion')))
        for bone, above in (('lower_lumbar', 'pelvis'), ('upper_lumbar', 'lower_lumbar'), ('thoracic', 'upper_lumbar'),
                            ('cervical', 'thoracic'), ('cranium', 'cervical')):
            follow(bone, above)
        for bone in HEAD_BONES:
            out[:, number[bone]] = out[:, number['cranium']]
        self.given = {}
        # from the game's body to ours, as the chest sees it
        chest = multiply(multiply(out[:, number['thoracic']], rest.carry['thoracic'].rigid()), invert(moves[:, rest.source['thoracic']]))
        for side, _ in SIDES:
            self._arm(side, moves, multiply(chest[:, None], moves), out, put, joint)
            self._hand(side, moves, multiply(chest, weapons[side]) if side in weapons else None, out, put, joint)
            self._leg(side, moves, out, put, joint)
        out[:, :, 2, 3] -= FLOOR
        return out

    def _turn(self, moves, bone):
        source = self.rest.source[bone]
        turns = moves[:, source, :, :3] if not isinstance(source, tuple) else _middle(*(moves[:, s, :, :3] for s in source))
        return turns @ self.rest.carry[bone].turn.T

    def _lean(self, turns, old, new):
        """A limb whose far end had to move: the same turn, leaned over to the new line."""
        return shortest_turn(old, new) @ turns

    def _arm(self, side, moves, seen, out, put, joint):
        """seen: the moves as the chest of our body sees them (a little lower or higher than in the game)"""
        rest, number = self.rest, self.humanoid.number
        clavicle = rest.carry[side + 'clavical']
        out[:, number[side + 'clavical']] = multiply(seen[:, rest.source[side + 'clavical']], self.back[side + 'clavical'])
        upper, lower = rest.source[side + 'humerus'], rest.source[side + 'radius']
        shoulder = _apply(seen[:, upper], rest.bind[upper])
        elbow = _apply(seen[:, lower], rest.bind[lower])
        wrist = _apply(seen[:, rest.source[side + 'hand']], rest.carry[side + 'hand'].point)
        first = np.linalg.norm(joint(side + 'radius') - joint(side + 'humerus'))
        second = np.linalg.norm(joint(side + 'hand') - joint(side + 'radius'))
        line = wrist - shoulder
        far = np.linalg.norm(line, axis=1, keepdims=True)
        missing = np.maximum(far - REACH * (first + second), 0)
        self.given[side] = float(missing.max())
        shoulder = shoulder + missing * line / far
        ours = bend(shoulder, wrist, first, second, elbow + (shoulder - _apply(seen[:, upper], rest.bind[upper])))
        for bone in ('humerus', 'humerusX'):
            old = self._turn(seen, side + bone)
            along = joint(side + 'radius') - joint(side + 'humerus')
            turns = self._lean(old, old @ along, ours - shoulder)
            place = shoulder if bone == 'humerus' else _apply(out[:, number[side + 'humerus']], joint(side + bone))
            put(side + bone, turns, place)
        for bone in ('radius', 'radiusX'):
            old = self._turn(seen, side + bone)
            along = joint(side + 'hand') - joint(side + 'radius')
            turns = self._lean(old, old @ along, wrist - ours)
            put(side + bone, turns, ours if bone == 'radius' else _apply(out[:, number[side + 'radius']], joint(side + bone)))
        put(side + 'hand', self._turn(seen, side + 'hand'), wrist)
        for finger in ('_d1', '_d2', '_d4'):
            for knuckle, above in (('_j1', 'hand'), ('_j2', finger + '_j1')):
                bone = side + finger + knuckle
                put(bone, self._turn(seen, bone), _apply(out[:, number[side + above]], joint(bone)))

    def _hand(self, side, moves, weapon, out, put, joint):
        number = self.humanoid.number
        if weapon is None:
            hand = multiply(out[:, number[side + 'hand']], self.rest.carry[side + 'hand'].rigid())
            weapon = multiply(hand, self.grips[side][None])
        out[:, number[side + 'hang_tag_bone']] = multiply(weapon, invert(self.hilts[side])[None])

    def _leg(self, side, moves, out, put, joint):
        rest, number = self.rest, self.humanoid.number
        foot, knee = rest.source[side + 'talus'], rest.source[side + 'tibia']
        hip = _apply(out[:, number['pelvis']], joint(side + 'femurYZ'))
        turns = self._turn(moves, side + 'talus')
        ankle = _apply(moves[:, foot], rest.carry[side + 'talus'].point)
        # our foot has no toes that bend: where the tip would dip into the floor the ankle rises
        points, bones = self.soles[side]
        theirs = np.stack([_apply(moves[:, b], p)[:, 2] for p, b in zip(points, bones)]).min(0)
        ours = np.stack([(turns @ (rest.carry[side + 'talus'].turn @ (p - rest.carry[side + 'talus'].point)))[:, 2] for p in points]).min(0) + ankle[:, 2]
        ankle = ankle + np.maximum(theirs - ours, 0)[:, None] * [0, 0, 1]
        first = np.linalg.norm(joint(side + 'tibia') - joint(side + 'femurYZ'))
        second = np.linalg.norm(joint(side + 'talus') - joint(side + 'tibia'))
        line = ankle - hip
        far = np.linalg.norm(line, axis=1, keepdims=True)
        missing = np.maximum(far - REACH * (first + second), 0)
        self.given[side + 'leg'] = float(missing.max())
        ankle = ankle - missing * line / far
        ours = bend(hip, ankle, first, second, _apply(moves[:, knee], rest.bind[knee]))
        for bone in ('femurYZ', 'femurX'):
            old = self._turn(moves, side + bone)
            along = joint(side + 'tibia') - joint(side + 'femurYZ')
            put(side + bone, self._lean(old, old @ along, ours - hip),
                hip if bone == 'femurYZ' else _apply(out[:, number[side + 'femurYZ']], joint(side + bone)))
        old = self._turn(moves, side + 'tibia')
        put(side + 'tibia', self._lean(old, old @ (joint(side + 'talus') - joint(side + 'tibia')), ankle - ours), ours)
        put(side + 'talus', turns, ankle)
        out[:, number[side + 'tail']] = out[:, number[side + 'femurYZ']]

    # ------------------------------------------------------------------------------------------------------- measuring
    def compare(self, moves, weapons, final, way=None):
        """How far the finished frames are from the game. final: as the engine unpacks them. Degrees and units.
        blade: direction, held: place of the hilt seen from the chest, sole: ball of a standing foot on the floor,
        slide: how much more a standing foot slides from frame to frame than in the game, floor: how far a foot is under it"""
        rest, number, floor = self.rest, self.humanoid.number, [0, 0, FLOOR]
        out = {'blade': 0.0, 'held': 0.0, 'sole': 0.0, 'slide': 0.0, 'floor': 0.0}
        chest = multiply(multiply(final[:, number['thoracic']], rest.carry['thoracic'].rigid()), invert(moves[:, rest.source['thoracic']]))
        for side, weapon in weapons.items():
            made = multiply(final[:, number[side + 'hang_tag_bone']], self.hilts[side][None])
            cosine = (unit(made[:, :, 2]) * unit(weapon[:, :, 2])).sum(1)
            out['blade'] = max(out['blade'], float(np.degrees(np.arccos(np.clip(cosine, -1, 1))).max()))
            out['held'] = max(out['held'], float(np.linalg.norm(made[:, :, 3] - _apply(chest, weapon[:, :, 3]), axis=1).max()))
        for side, _ in SIDES:
            points, bones = self.soles[side]
            carry = rest.carry[side + 'talus']
            theirs = _apply(moves[:, bones[1]], points[1])
            ours = _apply(final[:, number[side + 'talus']], carry.places(points[1][None])[0]) + floor
            low = np.stack([_apply(final[:, number[side + 'talus']], carry.places(p[None])[0])[:, 2] + FLOOR for p in points]).min(0)
            low_theirs = np.stack([_apply(moves[:, b], p)[:, 2] for p, b in zip(points, bones)]).min(0)
            stands = theirs[:, 2] < 1.2
            if stands.any():
                away = (ours - theirs)[:, :2]
                out['sole'] = max(out['sole'], float(np.linalg.norm(away[stands], axis=1).max()))
                both = stands[1:] & stands[:-1]
                if both.any():
                    out['slide'] = max(out['slide'], float(np.linalg.norm(np.diff(away, axis=0)[both], axis=1).max()))
            out['floor'] = max(out['floor'], float((np.minimum(low_theirs, 0) - low).max()))
        return out
