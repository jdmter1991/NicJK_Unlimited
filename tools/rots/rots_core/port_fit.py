"""Puts the mesh of a Jedi Academy model onto a skeleton of the game.

  1. The skeleton of the game is turned into the pose in which the model was built (arms half down, legs apart), limb by limb.
  2. In that pose the joints of the two are close to each other. The model is moved so that its joints lie on those of the
     skeleton; what is needed fades from joint to joint along the limb.
  3. The weights go to the bones of the game.
  4. The mesh is brought into the rest pose by taking back what the bones do to it. So the model looks exactly as its author
     made it whenever the skeleton stands in the author's pose, and nothing is lost by bending the mesh twice.

Space of a Jedi Academy model: +X its left, -Y forward, +Z up. Matrices for column vectors, as in ghoul2.py."""
import numpy as np

from . import ghoul2
from .common import FormatError

FORWARD, UP = np.array([0, -1.0, 0]), np.array([0, 0, 1.0])
STRAIGHT = 0.2                 # sine of the bend of an elbow below which its axis comes from "forward"
MOST_WEIGHTS = 4
SQUEEZED = 0.15                    # determinant of the blended matrix; two bones 135 degrees apart, half and half
FINGERS = ('d1', 'd2', 'd4')
SIDES = ('l', 'r')
# How much of the way from the model's joints to those of the skeleton is gone: 1 = all of it, 0 = the model keeps its own.
SLIDERS = {'arms': 1.0, 'legs': 1.0, 'shoulders': 1.0, 'hips': 1.0, 'trunk': 1.0, 'hands': 1.0}


def unit(v):
    v = np.asarray(v, float)
    length = np.linalg.norm(v)
    if length < 1e-9:
        raise FormatError('two joints lie on the same place')
    return v / length


def frame(along, beside):
    """A turn whose first axis runs along, the second as far beside as it can. Columns are the axes."""
    x = unit(along)
    y = np.asarray(beside, float)
    y = y - (y @ x) * x
    if np.linalg.norm(y) < 1e-6:
        y = np.cross(x, UP if abs(x[2]) < 0.9 else FORWARD)
    y = unit(y)
    return np.stack([x, y, np.cross(x, y)], 1)


def smooth(x):
    x = np.clip(x, 0, 1)
    return x * x * (3 - 2 * x)


class Body:
    """Joints of one skeleton by part of the body, whatever the bones are called.

    joint {part: place}, tip {part: direction in which the last joint of a finger points}"""

    def __init__(self, joint, tip=None):
        self.joint, self.tip = dict(joint), dict(tip or {})

    def has(self, *parts):
        return all(part in self.joint for part in parts)

    def only(self, parts):
        """The same body with fewer joints. Two bodies can be compared only by joints that both have."""
        return Body({p: v for p, v in self.joint.items() if p in parts}, {p: v for p, v in self.tip.items() if p in parts})

    def hips(self):
        return (self.joint['lfemurYZ'] + self.joint['rfemurYZ']) / 2

    def neck(self):
        """The upper end of the trunk."""
        if 'cervical' in self.joint:
            return self.joint['cervical']
        return (self.joint['lhumerus'] + self.joint['rhumerus']) / 2 + 0.05 * (self.joint['lhumerus'] - self.hips()) * [0, 0, 1]

    def hinge(self, side):
        """The axis about which the elbow bends."""
        upper, lower = self.joint[side + 'radius'] - self.joint[side + 'humerus'], None
        if side + 'hand' in self.joint:
            lower = self.joint[side + 'hand'] - self.joint[side + 'radius']
            bend = np.cross(unit(upper), unit(lower))
            if np.linalg.norm(bend) > STRAIGHT:
                return bend
        return np.cross(upper, FORWARD)

    def knuckles(self, side):
        found = [self.joint[p] for p in (side + '_d2_j1', side + '_d4_j1') if p in self.joint]
        return sum(found) / len(found) if found else None

    def across(self, side):
        """From the outer fingers to the index finger, or None."""
        if self.has(side + '_d2_j1', side + '_d4_j1'):
            return self.joint[side + '_d2_j1'] - self.joint[side + '_d4_j1']
        return None

    def frames(self):
        """{part: turn [3, 3]}: how each limb lies. Two bodies compared give the turn of every limb."""
        j, out = self.joint, {}
        out['trunk'] = frame(self.neck() - self.hips(), j['lfemurYZ'] - j['rfemurYZ'])
        for s in SIDES:
            hinge = self.hinge(s)
            out[s + 'humerus'] = frame(j[s + 'radius'] - j[s + 'humerus'], hinge)
            if s + 'hand' in j:
                out[s + 'radius'] = frame(j[s + 'hand'] - j[s + 'radius'], hinge)
            if s + 'hand' in j and self.knuckles(s) is not None:
                across = self.across(s)
                along = self.knuckles(s) - j[s + 'hand']
                out[s + 'hand'] = frame(along, np.cross(hinge, along) if across is None else across)
            for finger in FINGERS:
                first, last = '%s_%s_j1' % (s, finger), '%s_%s_j2' % (s, finger)
                if s + 'hand' not in out or first not in j:
                    continue
                beside = out[s + 'hand'][:, 1 if finger != 'd1' else 2]
                if last in j and np.linalg.norm(j[last] - j[first]) > 1e-3:
                    out[first] = frame(j[last] - j[first], beside)
                if last in self.tip:
                    out[last] = frame(self.tip[last], beside)
            out[s + 'femurYZ'] = frame(j[s + 'tibia'] - j[s + 'femurYZ'], np.cross(j[s + 'tibia'] - j[s + 'femurYZ'], FORWARD))
            out[s + 'tibia'] = frame(j[s + 'talus'] - j[s + 'tibia'], np.cross(j[s + 'talus'] - j[s + 'tibia'], FORWARD))
            # a foot leans to the side with its leg, but keeps its sole level otherwise
            leg = (j[s + 'talus'] - j[s + 'femurYZ']) * [1, 0, 1]
            out[s + 'talus'] = frame(leg, np.cross(leg, FORWARD))
        return out

    def lengths(self):
        """{name: length} of the limbs, for the report and for the choice of a skeleton."""
        j = self.joint
        gap = lambda a, b: float(np.linalg.norm(j[a] - j[b])) if a in j and b in j else 0.0
        two = lambda a, b: (gap('l' + a, 'l' + b) + gap('r' + a, 'r' + b)) / (2 if gap('l' + a, 'l' + b) and gap('r' + a, 'r' + b) else 1)
        return {'trunk': float(np.linalg.norm(self.neck() - self.hips())), 'upper arm': two('humerus', 'radius'),
                'forearm': two('radius', 'hand'), 'thigh': two('femurYZ', 'tibia'), 'shin': two('tibia', 'talus'),
                'shoulder width': gap('lhumerus', 'rhumerus'), 'hip width': gap('lfemurYZ', 'rfemurYZ')}


# A part without a turn of its own turns with the next one in this list.
_TURNS_WITH = {'pelvis': 'trunk', 'lower_lumbar': 'trunk', 'upper_lumbar': 'trunk', 'thoracic': 'trunk', 'cervical': 'trunk', 'cranium': 'trunk'}
for _s in SIDES:
    _TURNS_WITH.update({_s + 'clavical': 'trunk', _s + 'humerus': 'trunk', _s + 'humerusX': _s + 'humerus', _s + 'radius': _s + 'humerus',
                        _s + 'radiusX': _s + 'radius', _s + 'hand': _s + 'radius', _s + 'femurX': _s + 'femurYZ', _s + 'tibia': _s + 'femurYZ',
                        _s + 'talus': _s + 'tibia', _s + 'tarsal': _s + 'talus', _s + 'tail': _s + 'femurYZ'})
    for _f in FINGERS:
        _TURNS_WITH.update({'%s_%s_j1' % (_s, _f): _s + 'hand', '%s_%s_j2' % (_s, _f): '%s_%s_j1' % (_s, _f)})


LIMBS = {'trunk'} | set(_TURNS_WITH)                   # what can be turned by hand


def turns(model, rest, corrections=None):
    """{part: turn [3, 3]} from the rest pose of the skeleton to the pose of the model.

    corrections {part: degrees about X, Y, Z of the model} come on top; they are the calibration by hand."""
    both = set(model.joint) & set(rest.joint)
    a, b, out = model.only(both).frames(), rest.only(both).frames(), {}
    for part in set(a) & set(b):
        out[part] = a[part] @ b[part].T
    if np.degrees(np.arccos(np.clip((np.trace(out['trunk']) - 1) / 2, -1, 1))) < 4:
        out['trunk'] = np.eye(3)              # both stand upright; so small a lean is only the shape of the back
    for part, angles in (corrections or {}).items():
        out[part] = _euler(angles) @ out.get(part, turn_of(out, part))
    return out


def turn_of(found, part):
    while part not in found:
        part = _TURNS_WITH.get(part, 'trunk')
    return found[part]


def _euler(degrees):
    out = np.eye(3)
    for axis, angle in enumerate(np.radians(degrees)):
        a, b = [i for i in range(3) if i != axis]
        m = np.eye(3)
        sign = -1 if axis == 1 else 1
        m[a, a] = m[b, b] = np.cos(angle)
        m[a, b], m[b, a] = -sign * np.sin(angle), sign * np.sin(angle)
        out = m @ out
    return out


class Posed:
    """The skeleton of the game standing as the model does.

    moves [bones, 3, 4]: from the rest pose to that pose (what a frame of a .gla would do); joint {part: place}"""

    def __init__(self, base, parents, parts, found, rest):
        """parts {number of a bone: part of the body}; found: the result of turns()."""
        self.turn = {}
        places, self.moves = {}, np.zeros((len(parents), 3, 4))
        for bones in ghoul2.steps(parents):
            for i in bones.tolist():
                above = parents[i]
                if i in parts:
                    self.turn[i] = turn_of(found, parts[i])
                else:
                    self.turn[i] = self.turn[above] if above >= 0 else np.eye(3)
                here = base[i][:, 3]
                places[i] = here if above < 0 else places[above] + self.turn[above] @ (here - base[above][:, 3])
                self.moves[i, :, :3] = self.turn[i]
                self.moves[i, :, 3] = places[i] - self.turn[i] @ here
        self.joint = {}
        for i, part in parts.items():
            if part in rest.joint:
                self.joint[part] = self.moves[i, :, :3] @ rest.joint[part] + self.moves[i, :, 3]

    hips, neck = Body.hips, Body.neck


# ------------------------------------------------------------------------------------------------------------ shape
class Shape:
    """Moves the mesh so that the joints of the model come to lie on those of the posed skeleton.

    A point keeps its distance from the bone (times size); along the limb the shift of one joint fades into the next one's."""

    def __init__(self, model, posed, size, sliders=None, soles=None):
        """soles: {side: (depth of the model's sole below its ankle, that of the skeleton)}"""
        self.model, self.size = model.only(posed.joint), size
        self.sliders = dict(SLIDERS, **(sliders or {}))
        self.soles = soles or {}
        self.shift = self._shifts(self.model, posed)

    def _shifts(self, model, posed):
        s, out = self.sliders, {}
        gap = {part: posed.joint[part] - self.size * place for part, place in model.joint.items() if part in posed.joint}
        out['hips'] = (gap['lfemurYZ'] + gap['rfemurYZ']) / 2
        neck = posed.joint['cervical'] - self.size * model.joint['cervical'] if 'cervical' in gap else \
            (gap['lhumerus'] + gap['rhumerus']) / 2
        out['neck'] = out['hips'] + s['trunk'] * (neck - out['hips'])
        out['head'] = out['neck'] + s['trunk'] * (gap.get('cranium', neck) - neck)
        for side in SIDES:
            level = self._trunk(model.joint[side + 'humerus'][None], out)[0]
            out[side + 'humerus'] = level + s['shoulders'] * (gap[side + 'humerus'] - level)
            for part, before, slider in ((side + 'radius', side + 'humerus', 'arms'), (side + 'hand', side + 'radius', 'arms'),
                                         (side + 'femurYZ', None, 'hips'), (side + 'tibia', side + 'femurYZ', 'legs'),
                                         (side + 'talus', side + 'tibia', 'legs')):
                start = out['hips'] if before is None else out[before]
                wanted = gap.get(part, gap.get(before, out['hips']))
                own = out['hips'] if before is None else gap.get(before, wanted)
                out[part] = start + s[slider] * (wanted - own)
            for finger in FINGERS:
                first, last = '%s_%s_j1' % (side, finger), '%s_%s_j2' % (side, finger)
                hand = out[side + 'hand']
                out[first] = hand + s['hands'] * (gap.get(first, gap.get(side + 'hand', hand)) - gap.get(side + 'hand', hand))
                out[last] = out[first] + s['hands'] * (gap.get(last, gap.get(first, hand)) - gap.get(first, gap.get(last, hand)))
        return out

    def _trunk(self, points, shift=None):
        shift = shift or self.shift
        a, b = self.model.hips(), self.model.neck()
        t = np.clip((points - a) @ (b - a) / ((b - a) @ (b - a)), 0, 1)[:, None]
        return shift['hips'] + t * (shift['neck'] - shift['hips'])

    def _between(self, points, first, last):
        """The shift between two joints of a limb."""
        a, b = self.model.joint[first], self.model.joint[last]
        t = np.clip((points - a) @ (b - a) / ((b - a) @ (b - a)), 0, 1)[:, None]
        return self.shift[first] + t * (self.shift[last] - self.shift[first])

    def of_part(self, part, points):
        """The shift that a part of the body gives to points [n, 3] of the model."""
        side = part[0] if part[1:] in _LIMBS or part[1:2] == '_' else ''
        limb = part[1:] if side else part
        have = self.model.joint
        if limb in ('pelvis', 'lower_lumbar', 'upper_lumbar', 'thoracic', 'clavical'):
            shift = self._trunk(points)
            wide = ((side,) if side else SIDES) if limb == 'clavical' else ()
            for s in wide:                                      # the shoulder joint pulls its side along
                shift = shift + self._sideways(points, s + 'humerus', self._trunk(have[s + 'humerus'][None])[0])
            if limb == 'pelvis':
                a, b = self.model.hips(), self.model.neck()
                fade = 1 - smooth(((points - a) @ (b - a) / ((b - a) @ (b - a)))[:, None] / 0.3)
                for s in SIDES:
                    shift = shift + fade * self._sideways(points, s + 'femurYZ', self.shift['hips'])
            return shift
        if limb == 'cervical' and 'cranium' in have:
            a, b = self.model.neck(), have['cranium']
            t = np.clip((points - a) @ (b - a) / max((b - a) @ (b - a), 1e-9), 0, 1)[:, None]
            return self.shift['neck'] + t * (self.shift['head'] - self.shift['neck'])
        if limb in ('humerus', 'humerusX'):
            return self._between(points, side + 'humerus', side + 'radius')
        if limb in ('radius', 'radiusX') and side + 'hand' in have:
            return self._between(points, side + 'radius', side + 'hand')
        if limb in ('radius', 'radiusX'):
            return np.repeat(self.shift[side + 'radius'][None], len(points), 0)
        if limb == 'hand':
            first = side + '_d4_j1'
            if side + 'hand' in have and first in have:
                return self._between(points, side + 'hand', first)
            return np.repeat(self.shift[side + 'hand'][None], len(points), 0)
        if limb.startswith('_d'):
            first, last = part[:-1] + '1', part[:-1] + '2'
            if part.endswith('1') and first in have and last in have:
                return self._between(points, first, last)
            return np.repeat(self.shift[last if part.endswith('2') else first][None], len(points), 0)
        if limb in ('femurYZ', 'femurX', 'tail'):
            return self._between(points, side + 'femurYZ', side + 'tibia')
        if limb == 'tibia':
            return self._between(points, side + 'tibia', side + 'talus')
        if limb in ('talus', 'tarsal'):
            return self.shift[side + 'talus'] + self._sole(points, side)
        return np.repeat(self.shift['head'][None], len(points), 0)

    def _sideways(self, points, joint, level):
        """The shift at a joint beside the trunk, fading towards the middle."""
        middle = self.model.hips()
        across = (self.model.joint[joint] - middle) * [1, 0, 0]
        t = np.clip((points - middle) @ across / (across @ across), 0, 1)[:, None]
        return t * (self.shift[joint] - level)

    def _sole(self, points, side):
        """A foot reaches from the ankle to the floor on both."""
        if side not in self.soles:
            return 0.0
        down, own, wanted = self.soles[side]
        t = np.clip((points - self.model.joint[side + 'talus']) @ down / own, 0, 1)[:, None]
        return t * (wanted - own * self.size) * down * self.sliders['legs']

    def move(self, points, parts, bones, weights):
        """points [n, 3] of the model, weights [n, 4] on source bones -> their places in the pose of the skeleton."""
        points = np.asarray(points, float)
        shift = np.zeros_like(points)
        for part in sorted({parts[b] for b in np.unique(bones[weights > 0]).tolist()}):
            share = np.where(np.isin(bones, [b for b, p in enumerate(parts) if p == part]), weights, 0).sum(1)
            chosen = share > 0
            shift[chosen] += share[chosen, None] * self.of_part(part, points[chosen])
        return self.size * points + shift


_LIMBS = {'clavical', 'humerus', 'humerusX', 'radius', 'radiusX', 'hand', 'femurYZ', 'femurX', 'tibia', 'talus', 'tarsal', 'tail'}


def carry_normals(before, after, normals, triangles, points):
    """Normals after a change of shape that is known only by its result: each one is turned as the surface round it turned.

    points: the same number for vertices on one place, so that seams stay smooth."""
    turned, a, b = np.zeros((len(before), 3, 3)), before[triangles], after[triangles]
    turn = np.einsum('tij,tkj->tik', _corner_frames(b), _corner_frames(a))
    area = np.linalg.norm(np.cross(a[:, 1] - a[:, 0], a[:, 2] - a[:, 0]), axis=1)
    for corner in range(3):
        np.add.at(turned, points[triangles[:, corner]], turn * area[:, None, None])
    turned = turned[points]
    lost = np.abs(turned).sum((1, 2)) < 1e-9
    turned[lost] = np.eye(3)
    out = np.einsum('nij,nj->ni', turned, normals)
    length = np.linalg.norm(out, axis=1, keepdims=True)
    return np.where(length > 1e-9, out / np.maximum(length, 1e-9), normals)


def _corner_frames(t):
    x = t[:, 1] - t[:, 0]
    x = x / np.maximum(np.linalg.norm(x, axis=1, keepdims=True), 1e-9)
    z = np.cross(x, t[:, 2] - t[:, 0])
    z = z / np.maximum(np.linalg.norm(z, axis=1, keepdims=True), 1e-9)
    return np.stack([x, np.cross(z, x), z], 2)


# ----------------------------------------------------------------------------------------------------------- weights
def gather(bones, weights, most=MOST_WEIGHTS):
    """Weights [n, k] on bones [n, k], the same bone possibly several times -> at most four different ones, sum 1.
    Also returns the part that was cut off, for each vertex."""
    bones, weights = np.asarray(bones), np.where(np.asarray(weights) > 0, weights, 0.0)
    order = np.argsort(bones, axis=1, kind='stable')
    bones, weights = np.take_along_axis(bones, order, 1), np.take_along_axis(weights, order, 1)
    for k in range(bones.shape[1] - 1, 0, -1):             # equal bones lie side by side: the left one takes it all
        same = bones[:, k] == bones[:, k - 1]
        weights[:, k - 1] += np.where(same, weights[:, k], 0)
        weights[:, k] = np.where(same, 0, weights[:, k])
    order = np.argsort(-weights, axis=1, kind='stable')[:, :most]
    total = weights.sum(1)
    bones, weights = np.take_along_axis(bones, order, 1), np.take_along_axis(weights, order, 1)
    kept = weights.sum(1, keepdims=True)
    lost = 1 - kept[:, 0] / np.maximum(total, 1e-9)
    weights = np.where(weights / np.maximum(kept, 1e-9) < 1 / 1024, 0, weights)         # less than a .glm can hold
    weights = weights / np.maximum(weights.sum(1, keepdims=True), 1e-9)
    if bones.shape[1] < most:
        pad = ((0, 0), (0, most - bones.shape[1]))
        bones, weights = np.pad(bones, pad), np.pad(weights, pad)
    return np.where(weights > 0, bones, 0), weights, lost


def bend(moves, bones, weights):
    """The matrix [n, 3, 4] that the bones make for each vertex."""
    return (moves[bones] * weights[..., None, None]).sum(1)


def steady(moves, bones, weights):
    """Two bones turned far apart squeeze a vertex between them to a point, and nothing brings it back from there. Such a
    vertex follows its strongest bone alone. -> weights, how many vertices that were"""
    squeezed = np.linalg.det(bend(moves, bones, weights)[:, :, :3]) < SQUEEZED
    alone = np.zeros_like(weights)
    alone[np.arange(len(weights)), weights.argmax(1)] = 1
    return np.where(squeezed[:, None], alone, weights), int(squeezed.sum())


def unbend(points, normals, moves, bones, weights):
    """Where a vertex has to rest so that the bones bring it to points. Normals likewise."""
    matrix = bend(moves, bones, weights)
    back = np.linalg.inv(matrix[:, :, :3])
    places = np.einsum('nij,nj->ni', back, points - matrix[:, :, 3])
    normals = np.einsum('nji,nj->ni', matrix[:, :, :3], normals)              # inverse transpose of the inverse
    return places, normals / np.maximum(np.linalg.norm(normals, axis=1, keepdims=True), 1e-9)


def carry(points, normals, moves, bones, weights):
    """What the engine does with a mesh in one frame: moves [bones, 3, 4]."""
    matrix = bend(moves, bones, weights)
    places = np.einsum('nij,nj->ni', matrix[:, :, :3], points) + matrix[:, :, 3]
    if normals is None:
        return places, None
    normals = np.einsum('nij,nj->ni', matrix[:, :, :3], normals)
    return places, normals / np.maximum(np.linalg.norm(normals, axis=1, keepdims=True), 1e-9)
