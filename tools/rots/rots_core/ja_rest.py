"""The rest pose: how a body of the game lies in the rest pose of Jedi Academy's humanoid.

The game's bodies stand with their arms stretched out sideways, Jedi Academy's with hanging arms and the legs apart. For
every bone of Jedi Academy a Carry says where the part of the body that follows the bone goes:

  place(p) = to + turn * (p - point), after a stretch by `stretch` along `axis` (limbs only, so that elbows, wrists, knees
  and ankles meet the joints of Jedi Academy's animations)

People keep the joints of the humanoid. Yoda, Serra and Grievous have other proportions; they get joints of their own:
the directions of the humanoid with the lengths of the body.

All matrices are 3x4 for column vectors in the space of Jedi Academy's models, see ghoul2.py and coords.py.
"""
import numpy as np

from . import coords, ghoul2, ja_map
from .common import FormatError

SIDES = (('l', 'L'), ('r', 'R'))
ANKLE_HEIGHT = 4.07            # of the humanoid's ankle joint above the floor in its standing animations (measured)
SOLE_UP = (0.285, -0.025, 0.955)          # which way is up for its right foot in the rest pose (measured in the same frames)
TWIST = 0.35, 0.65             # between these parts of a limb the weight goes over to the bone that carries its twist
CLOTH = {'skirt': (0.7, 13.0), 'cape': (0.5, 26.0)}      # share of the thighs at the lower edge, width of the change of sides
LOOSE = {'ec_cape_01_g': 0.35}  # how much of a vertex on this bone of a cape swings with the lower part; on all others: 1
HALVES = 8.0                   # width over which the left half of a cape becomes the right one
WAIST = 42.5, 4.0              # above the first height the waist belongs to the spine, a second number lower to the pelvis
HEAD_BONES = ('face', 'ceyebrow', 'jaw', 'lblip2', 'leye', 'rblip2', 'ltlip2', 'rtlip2', 'reye')


def unit(v):
    v = np.asarray(v, float)
    return v / np.linalg.norm(v, axis=-1, keepdims=True)


def shortest_turn(a, b):
    """[..., 3, 3] that turns the directions a to b the shortest way."""
    a, b = np.broadcast_arrays(unit(a), unit(b))
    cross, cosine = np.cross(a, b), (a * b).sum(-1)
    away = cosine < -0.999999
    if away.any():                                     # any axis across a will do
        other = np.where(np.abs(a[..., :1]) < 0.9, [1.0, 0, 0], [0, 1.0, 0])
        cross = np.where(away[..., None], 0, cross)
        axis = unit(np.cross(a, other))
    skew = np.zeros(cross.shape + (3,))
    skew[..., 0, 1], skew[..., 0, 2], skew[..., 1, 2] = -cross[..., 2], cross[..., 1], -cross[..., 0]
    skew -= np.swapaxes(skew, -1, -2)
    out = np.eye(3) + skew + skew @ skew / np.where(away, 1, 1 + cosine)[..., None, None]
    if away.any():
        out = np.where(away[..., None, None], 2 * axis[..., :, None] * axis[..., None, :] - np.eye(3), out)
    return out


def moved(turn, point, to):
    """[..., 3, 4]: turns about a point and brings it to another place."""
    turn = np.asarray(turn, float)
    out = np.empty(np.broadcast_shapes(turn.shape[:-1], np.shape(to)) + (4,))
    out[..., :3] = turn
    out[..., 3] = to - (turn @ np.asarray(point, float)[..., None])[..., 0]
    return out


def halves(places):
    """How much of each place on a cape belongs to its left and to its right half"""
    left = np.clip(0.5 + places[:, 0] / HALVES, 0, 1)
    return left, 1 - left


class Carry:
    def __init__(self, turn, point, to, axis=None, stretch=1.0):
        self.turn, self.point, self.to = np.asarray(turn, float), np.asarray(point, float), np.asarray(to, float)
        self.axis, self.stretch = axis, stretch

    def rigid(self):
        """[3, 4] without the stretch: what the animations have to undo."""
        return moved(self.turn, self.point, self.to)

    def places(self, points):
        d = points - self.point
        if self.axis is not None:
            d = d + (self.stretch - 1) * (d @ self.axis)[:, None] * self.axis
        return self.to + d @ self.turn.T


class Humanoid:
    """Jedi Academy's own skeleton file with quick ways to its bones."""

    def __init__(self, skeleton):
        self.file, self.names, self.parents = skeleton, skeleton.names, skeleton.parents
        self.number = {name: i for i, name in enumerate(skeleton.names)}
        self.joints = skeleton.base[:, :, 3].copy()
        needed = [side + bone for side in 'lr' for bone in ('humerus', 'radius', 'hand', 'femurYZ', 'tibia', 'talus', 'hang_tag_bone')]
        missing = [n for n in ['model_root', 'pelvis', 'Motion', 'thoracic', 'cranium'] + needed if n not in self.number]
        if missing:
            raise FormatError('no humanoid of Jedi Academy: it has no bone ' + ', '.join(missing))

    def joint(self, name):
        return self.joints[self.number[name]]


def _first(skeleton, names):
    for name in [names] if isinstance(names, str) else names:
        if skeleton.index(name) >= 0:
            return skeleton.index(name)
    raise FormatError('the body has none of the bones ' + str(names))


class Rest:
    """One body on the humanoid.

    bones    ja_map.Bones: which bones of the two skeletons belong together
    joints   [bones, 3] the joints of the skeleton this body moves with
    scales   [bones] how much larger its limbs are than the humanoid's (1 for people)
    carry    {bone: Carry}
    source   {bone: number of the game's bone whose turns it takes, or a pair of numbers to take the middle of}"""

    def __init__(self, skeleton, humanoid, own_joints=False, joints=None, bones=None):
        self.skeleton, self.humanoid, self.own_joints, self.bones = skeleton, humanoid, own_joints, bones or ja_map.Bones()
        self.bind = coords.points(skeleton.bind[:, 3, :3])
        self.joints, self.scales = humanoid.joints.copy(), np.ones(len(humanoid.names))
        if joints is not None:
            self.joints, self.scales = joints
        elif own_joints:
            self._own_joints()
        self.carry, self.source, self.toe, self.drape = {}, {}, {}, None
        self._carry_torso()
        for side in 'lr':
            self._carry_arm(side)
            self._carry_leg(side)
            self.carry[side + 'tail'] = self.carry['thoracic']          # half a cape, see ja_cape.py

    # ---------------------------------------------------------------------------------------------- joints of its own
    def at(self, names):
        """Rest place of a bone of the game (the first name that exists)."""
        return self.bind[_first(self.skeleton, names)]

    def part(self, side, bone):
        """Rest place of the bone of the game that moves a bone of the humanoid's limbs"""
        return self.at(self.bones.names(side + bone))

    def _torso_joint(self, bone):
        names = self.bones.joint(bone)
        return (self.at(names[0]) + self.at(names[1])) / 2 if bone == 'pelvis' else self.at(names)

    def _set(self, bone, place, scale=1.0):
        number = self.humanoid.number[bone]
        self.joints[number], self.scales[number] = place, scale

    def _grow(self, start, old, bones, length):
        """Puts a chain of joints on a line of the humanoid, from the place start on. Returns the last place."""
        old_end = self.humanoid.joint(bones[-1])
        scale = length / np.linalg.norm(old_end - old)
        for bone in bones:
            self._set(bone, start + scale * (self.humanoid.joint(bone) - old), scale)
        return start + scale * (old_end - old)

    def _own_joints(self):
        for bone in ja_map.TRUNK:
            self._set(bone, self._torso_joint(bone))
        crown = self._torso_joint('cranium')
        shoulders = (self.part('l', 'humerus') + self.part('r', 'humerus')) / 2
        head = np.linalg.norm(crown - self._torso_joint('pelvis')) / 24.0
        for bone in HEAD_BONES:
            self._set(bone, crown + head * (self.humanoid.joint(bone) - self.humanoid.joint('cranium')), head)
        for side in 'lr':
            length = lambda a, b: np.linalg.norm(self.part(side, b) - self.part(side, a))
            old = lambda bone: self.humanoid.joint(side + bone)
            self._set(side + 'clavical', shoulders)
            self._set(side + 'humerus', self.part(side, 'humerus'))
            place = self._grow(self.part(side, 'humerus'), old('humerus'), [side + 'humerusX', side + 'radius'], length('humerus', 'radius'))
            place = self._grow(place, old('radius'), [side + 'radiusX', side + 'hand'], length('radius', 'hand'))
            hand = length('hand', '_d4_j1') / np.linalg.norm(old('_d4_j1') - old('hand'))
            for bone in ['_d%d_j%d' % (d, j) for d in (1, 2, 4) for j in (1, 2)] + ['hang_tag_bone']:
                self._set(side + bone, place + hand * (old(bone) - old('hand')), hand)
            hip = self.part(side, 'femurYZ')
            self._set(side + 'femurYZ', hip)
            place = self._grow(hip, old('femurYZ'), [side + 'femurX', side + 'tibia'], length('femurYZ', 'tibia'))
            leg = length('tibia', 'talus')
            place = self._grow(place, old('tibia'), [side + 'talus'], leg)
            self._set(side + 'tail', hip + leg / 14.5 * (old('tail') - old('femurYZ')), leg / 14.5)
        self._set('Motion', self._torso_joint('pelvis') + [0, 0, 0.8 * head])

    # ------------------------------------------------------------------------------------------- where each part goes
    def _add(self, bone, source, turn, point, to=None, axis=None, stretch=1.0):
        self.source[bone] = source
        self.carry[bone] = Carry(turn, point, self.joints[self.humanoid.number[bone]] if to is None else to, axis, stretch)

    def _carry_torso(self):
        """The torso stays upright. It is moved so that hips and neck lie on their joints, and evenly between them."""
        low, high = self._torso_joint('pelvis'), self._torso_joint('cervical')
        lift = [self.joints[self.humanoid.number[bone]] - place for bone, place in (('pelvis', low), ('cervical', high))]
        self.lift = lambda place: lift[0] + (lift[1] - lift[0]) * np.clip((place[2] - low[2]) / (high[2] - low[2]), 0, 1)
        for bone in ja_map.TRUNK:
            place = self._torso_joint(bone)
            to = self.joints[self.humanoid.number['cranium']] if bone == 'cranium' else place + self.lift(place)
            self._add(bone, self.bones.of(bone, self.skeleton), np.eye(3), place, to)
        for bone in HEAD_BONES:
            self.source[bone], self.carry[bone] = self.source['cranium'], self.carry['cranium']

    def _limb(self, bones, sources, start, end, to, turn=None, end_to=None):
        """A part of a limb: its line in the rest pose is turned to the line between two joints and stretched to fit."""
        line, goal = end - start, (self.joints[self.humanoid.number[to]] if end_to is None else end_to) - self.joints[self.humanoid.number[bones[0]]]
        turn = shortest_turn(line, goal) if turn is None else turn
        for bone, source in zip(bones, sources):
            self._add(bone, source, turn, start, self.joints[self.humanoid.number[bones[0]]], unit(line),
                      np.linalg.norm(goal) / np.linalg.norm(line))
        return turn

    def _carry_arm(self, side):
        names = {part: self.bones.names(side + bone) for bone, (limb, part) in ja_map.LIMBS.items() if limb == 'arm'}
        number = {part: _first(self.skeleton, value) for part, value in names.items()}
        shoulder, elbow, wrist = (self.bind[number[part]] for part in ('upper', 'lower', 'end'))
        place = self.bind[number['clavicle']] if self.skeleton.index(names['clavicle'][0]) >= 0 else shoulder * [0.25, 1, 1]
        to = place + self.lift(place)
        shift = self.joints[self.humanoid.number[side + 'humerus']] - shoulder
        # the collar bone lifts the shoulder to the humanoid's joint
        self._add(side + 'clavical', number['clavicle'], shortest_turn(shoulder - place, shoulder + shift - to), place, to)
        self._limb([side + 'humerus', side + 'humerusX'], [number['upper']] * 2, shoulder, elbow, side + 'radius')
        self._limb([side + 'radius', side + 'radiusX'], [number['lower'], number['lower_twist']], elbow, wrist, side + 'hand')
        self._carry_hand(side, number['end'], wrist)

    def _carry_hand(self, side, number, wrist):
        joint = lambda bone: self.joints[self.humanoid.number[side + bone]]
        fingers = {finger: {'from': self.part(side, finger + '_j1'), 'to': self.part(side, finger + '_j2')} for finger in ('_d1', '_d2', '_d4')}
        ours = np.array([unit(fingers[f]['from'] - wrist) for f in ('_d4', '_d2', '_d1')])
        theirs = np.array([unit(joint(f + '_j1') - joint('hand')) for f in ('_d4', '_d2', '_d1')])
        u, _, v = np.linalg.svd((theirs * [[2], [2], [1]]).T @ ours)
        turn = u @ np.diag([1, 1, np.sign(np.linalg.det(u @ v))]) @ v
        self._add(side + 'hand', number, turn, wrist)
        hand = self.carry[side + 'hand']
        for finger, ends in fingers.items():
            curl = shortest_turn(turn @ (ends['to'] - ends['from']), joint(finger + '_j2') - joint(finger + '_j1')) @ turn
            first, second = (_first(self.skeleton, self.bones.names(side + finger + joint)) for joint in ('_j1', '_j2'))
            start = hand.places(ends['from'][None])[0]
            self._add(side + finger + '_j1', first, curl, ends['from'], start)
            tip = start + curl @ (ends['to'] - ends['from'])
            self._add(side + finger + '_j2', second, curl, ends['to'], tip)

    def _carry_leg(self, side):
        number = {part: _first(self.skeleton, self.bones.names(side + bone)) for bone, (limb, part) in ja_map.LIMBS.items() if limb == 'leg'}
        self.toe[side] = number['toe']
        hip, knee, ankle = (self.bind[number[part]] for part in ('upper', 'lower', 'end'))
        joint = self.joints[self.humanoid.number[side + 'talus']]
        up = unit(np.array(SOLE_UP) * [1 if side == 'r' else -1, 1, 1])
        floor = 0.0 if self.own_joints else ankle[2] - ANKLE_HEIGHT       # how far our ankle lies above the humanoid's
        self.foot_drop = floor
        self._limb([side + 'femurYZ', side + 'femurX'], [number['upper']] * 2, hip, knee, side + 'tibia')
        self._limb([side + 'tibia'], [number['lower']], knee, ankle, side + 'talus', end_to=joint + floor * up)
        self._add(side + 'talus', number['end'], shortest_turn([0, 0, 1], up), ankle - [0, 0, floor], joint)

    # --------------------------------------------------------------------------------------------------------- weights
    def _cloth(self, places, share, width):
        """Weights of skirts and capes, for which the humanoid has no bones: the back above the hips, then the thighs, more
        and more, each side its own. share: of the thighs at the lower edge; width: over which one side becomes the other"""
        number = self.humanoid.number
        out = np.zeros((len(places), len(self.humanoid.names)))
        hip = self.part('l', 'femurYZ')
        heights = [self._torso_joint(bone)[2] for bone in ('pelvis', 'lower_lumbar', 'upper_lumbar', 'thoracic')]
        for i, bone in enumerate(('pelvis', 'lower_lumbar', 'upper_lumbar', 'thoracic')):
            out[:, number[bone]] = np.interp(places[:, 2], heights, np.eye(4)[i])
        legs = share * np.clip((hip[2] - places[:, 2]) / (0.45 * hip[2]), 0, 1)
        left = np.clip(0.5 + places[:, 0] / width, 0, 1)
        out *= (1 - legs)[:, None]
        out[:, number['lfemurYZ']] += legs * left
        out[:, number['rfemurYZ']] += legs * (1 - left)
        return out

    def _split(self, places, side, start, end, first, second):
        """Weights of a limb with a bone for its twist."""
        start, end, first, second = self.part(side, start), self.part(side, end), side + first, side + second
        line = end - start
        part = np.clip(((places - start) @ line / (line @ line) - TWIST[0]) / (TWIST[1] - TWIST[0]), 0, 1)
        out = np.zeros((len(places), len(self.humanoid.names)))
        out[:, self.humanoid.number[first]], out[:, self.humanoid.number[second]] = 1 - part, part
        return out

    def _rule(self, bone, places):
        """[places, bones] the humanoid's bones for something that follows this bone of the game."""
        name = self.skeleton.names[bone].lower()
        rule, side = self.bones.rule(name)
        number, one = self.humanoid.number, np.zeros((len(places), len(self.humanoid.names)))
        if rule in CLOTH:
            return self._cloth(places, *CLOTH[rule])
        if rule == 'swinging':
            loose = LOOSE.get(name, 1.0)
            one[:, number['thoracic']] = 1 - loose
            for tail, half in zip(('ltail', 'rtail'), halves(places)):
                one[:, number[tail]] = loose * half
            return one
        if rule == 'upper_arm':
            return self._split(places, side, 'humerus', 'radius', 'humerus', 'humerusX')
        if rule == 'thigh':
            return self._split(places, side, 'femurYZ', 'tibia', 'femurYZ', 'femurX')
        if rule == 'forearm':
            if self.source[side + 'radius'] == self.source[side + 'radiusX']:        # no bone of the body carries the twist
                return self._split(places, side, 'radius', 'hand', 'radius', 'radiusX')
            rule = side + 'radius'
        if rule == 'waist':
            high, span = WAIST if not self.own_joints else (self._torso_joint('lower_lumbar')[2] + 1, 4.0)
            share = np.clip((high - (places[:, 2] + (0 if self.own_joints else 3.1))) / span, 0, 1)
            one[:, number['pelvis']], one[:, number['lower_lumbar']] = share, 1 - share
        elif rule in ('neck', 'knee_pad'):
            for half in (('cervical', 'cranium') if rule == 'neck' else (side + 'femurX', side + 'tibia')):
                one[:, number[half]] = 0.5
        else:
            one[:, number[rule]] = 1
        return one

    def skin(self, places, bones, weights):
        """The weights of the game's vertices on the humanoid: (bones [n, 4], weights [n, 4])"""
        out = np.zeros((len(places), len(self.humanoid.names)))
        for bone in np.unique(bones[weights > 0]):
            share = np.where(bones == bone, weights, 0).sum(1)
            mine = share > 0
            out[mine] += share[mine, None] * self._rule(bone, places[mine])
        best = np.argsort(-out, 1, kind='stable')[:, :4]
        chosen = np.take_along_axis(out, best, 1)
        chosen = np.where(chosen < 0.02, 0, chosen)
        return np.where(chosen > 0, best, 0), chosen / chosen.sum(1, keepdims=True)

    def draped(self, places, normals, bones, weights):
        """Vertices of the game as they hang before anything moves them. drape: [bones of the game, 3, 4] or None"""
        if self.drape is None:
            return places, normals
        turn = lambda values, shift: sum(weights[:, slot, None] * (np.einsum('nij,nj->ni', self.drape[bones[:, slot], :, :3], values)
                                                                   + shift * self.drape[bones[:, slot], :, 3]) for slot in range(4))
        return turn(places, 1), unit(turn(normals, 0))

    def move(self, places, normals, bones, weights):
        """The vertices in the humanoid's rest pose."""
        out, turned = np.zeros_like(places), np.zeros_like(places)
        for bone in np.unique(bones[weights > 0]):
            carry, share = self.carry[self.humanoid.names[bone]], np.where(bones == bone, weights, 0).sum(1)[:, None]
            out += share * carry.places(places)
            turned += share * (normals @ carry.turn.T)
        return out, unit(turned)


# ------------------------------------------------------------------------------------ the humanoid's own animations
def chain_parents(humanoid):
    """What each bone really hangs on. In the file the fingers hang on the forearm, but they move with the hand."""
    out = list(humanoid.parents)
    for side in 'lr':
        hand = humanoid.number[side + 'hand']
        for i, name in enumerate(humanoid.names):
            if name.startswith(side + '_d') or name == side + 'hang_tag_bone':
                out[i] = hand
    return out


def stock_frames(humanoid, joints, scales, part=2000):
    """The humanoid's animations on other joints: every turn stays, every bone sits on its new joint, and what a bone
    moves away from its joint is scaled with the limb. [frames, bones, 7] u16"""
    file, parents, out = humanoid.file, chain_parents(humanoid), []
    old, pelvis = humanoid.joints, humanoid.number['pelvis']
    leg = np.linalg.norm
    knee, ankle, hip = (humanoid.number['l' + n] for n in ('tibia', 'talus', 'femurYZ'))
    length = lambda j: leg(j[knee] - j[hip]) + leg(j[ankle] - j[knee])
    ratio = length(joints) / length(old)
    for first in range(0, len(file.packed), part):
        final = file.final(slice(first, first + part))
        new = final.copy()
        for group in ghoul2.steps(parents):
            for i in group:
                above = parents[i]
                if above < 0:
                    continue
                if i == pelvis:                        # its height above the floor follows the length of the legs
                    floor = np.array([0, 0, final[0, 0, 2, 3]])
                    place = ((final[:, i, :, :3] @ old[i] + final[:, i, :, 3]) - floor) * ratio + floor
                    new[:, i, :, 3] = place - final[:, i, :, :3] @ joints[i]
                    continue
                step = ghoul2.multiply(ghoul2.invert(final[:, above]), final[:, i])
                away = step[..., :3] @ old[i] + step[..., 3] - old[i]
                step[..., 3] = joints[i] + scales[i] * away - step[..., :3] @ joints[i]
                new[:, i] = ghoul2.multiply(new[:, above], step)
        out.append(ghoul2.pack_frames(file.parents, new))
    return np.concatenate(out)
