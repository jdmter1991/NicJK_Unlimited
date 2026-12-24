"""One Jedi Academy model on one skeleton of the game: mapping, pose, shape and weights put together (port_fit, port_skin).

Everything here works in memory and returns plain numbers; nothing is written."""
import copy
import math
import re

import numpy as np

from . import ghoul2, port_bones, port_fit, port_skin
from .common import FormatError
from .port_fit import SIDES, Body

# What the user may set. It is stored with the result, so that a port can be repeated.
SETTINGS = {
    'size': None,              # factor for the whole model; None = the height of the head decides
    'fit': {},                 # {'arms': 0..1 ...}, see port_fit.SLIDERS
    'turns': {},               # {part of the body: [degrees about X, Y, Z]} on top of what was found
    'bones': {},               # {bone of the model: part of the body or bone of the game}
    'face': True,              # mouth, jaw and eyes move with the face of the original character
    'cape': 'auto',            # 'auto', 'off', or names of surfaces with commas
    'sabers': [], 'blade': None,              # names of lightsabers instead of those of the class, in the order of its different hilts
    'textures': 'keep',        # 'keep': shaders and textures stay in the pack of the model; 'copy': they come along
}
# Where a slider stands for a skeleton unless the user moves it. The shoulders of Serra are so narrow that a woman of Jedi Academy
# would lose a third of her width; with half of the way her hands still reach the hilts.
START = {'rots_rig_female': {'shoulders': 0.5}}
FACE = ('jaw', 'ceyebrow', 'leye', 'reye', 'lblip2', 'rblip2', 'ltlip2', 'rtlip2')
CAPE = re.compile(r'(^|_)(cape|cloak|mantle)\d*(_|$)', re.I)
CAPE_TOP = 0.15                # so much of a cape, from its top, stays with the body as in the original model
FROM_RIG = ('*r_hand', '*l_hand', '*r_hand2', '*l_hand2', '*r_leg_foot', '*l_leg_foot', 'lower_lumbar')
SMALL = 0.02                   # a vertex may lose this much of its weights without being counted
MOST_SIZE = 1000
BLADES = ('red', 'orange', 'yellow', 'green', 'blue', 'purple')          # in the order of color1 of Jedi Academy


def settings(**changes):
    out = copy.deepcopy(SETTINGS)
    unknown = set(changes) - set(out)
    if unknown:
        raise FormatError('unknown setting ' + ', '.join(sorted(unknown)))
    out.update({k: copy.deepcopy(v) for k, v in changes.items() if v is not None})
    for name in ('fit', 'turns', 'bones'):
        if not isinstance(out[name], dict):
            raise FormatError('%s: {name: value} expected, not %s' % (name, out[name]))
    if not isinstance(out['sabers'], list) or not all(isinstance(n, str) and re.fullmatch(r'\w{1,63}', n, re.A) for n in out['sabers']):
        raise FormatError('sabers: names as in the .sab files expected')
    if out['blade'] not in (None,) + BLADES:
        raise FormatError('blade %s: there are %s' % (out['blade'], ', '.join(BLADES)))
    if out['size'] is not None:
        out['size'] = _number(out['size'], 'size')
        if not 1 / MOST_SIZE <= out['size'] <= MOST_SIZE:
            raise FormatError('size %g: it has to lie between %g and %g' % (out['size'], 1 / MOST_SIZE, MOST_SIZE))
    for name, value in out['fit'].items():
        if name not in port_fit.SLIDERS or not 0 <= _number(value, 'fit ' + name) <= 1:
            raise FormatError('fit %s=%s: there are %s, from 0 to 1' % (name, value, ', '.join(port_fit.SLIDERS)))
    out['turns'] = dict(_turn(name, angles) for name, angles in out['turns'].items())
    if not all(isinstance(text, str) for line in out['bones'].items() for text in line):
        raise FormatError('bones: names expected')
    if not isinstance(out['cape'], str) or not isinstance(out['face'], bool) or out['textures'] not in ('keep', 'copy'):
        raise FormatError('cape: a text, face: yes or no, textures: keep or copy')
    return out


def _number(value, what):
    try:
        number = math.nan if isinstance(value, bool) else float(value)
    except (TypeError, ValueError):
        number = math.nan
    if not math.isfinite(number):
        raise FormatError('%s: a number expected, not %s' % (what, value))
    return number


def _turn(name, angles):
    limb = next((known for known in port_fit.LIMBS if known.lower() == name.lower()), None)
    if limb is None:
        raise FormatError('turn %s: no such limb; there are %s' % (name, ', '.join(sorted(port_fit.LIMBS))))
    if not isinstance(angles, (list, tuple)) or len(angles) != 3:
        raise FormatError('turn %s: three angles expected' % name)
    return limb, [_number(angle, 'turn ' + name) for angle in angles]


def body_of(source, lines):
    """The joints of a source model as port_fit wants them."""
    base, parents = source.bones.base, source.bones.parents
    tips = {}
    for i, line in enumerate(lines):
        if not line.part or not line.part.endswith('_j2') or line.part in tips or line.confidence <= port_bones.FOLLOWS:
            continue
        beyond = [k for k, p in enumerate(parents) if p == i and lines[k].part == line.part]
        if beyond:
            tips[line.part] = base[beyond[0]][:, 3] - base[i][:, 3]
        elif line.name.lower() == line.part:                       # the humanoid: X of a bone runs along it
            tips[line.part] = base[i][:, 0]
    return Body(port_bones.joints(lines, base), {p: t for p, t in tips.items() if np.linalg.norm(t) > 1e-3})


def is_tag(surface):
    return bool(surface.flags & ghoul2.BOLT) or surface.name.startswith('*')


def is_lid(surface):
    """The lids over the ends of cut limbs are drawn only after a cut."""
    return bool(surface.flags & ghoul2.OFF) or '_cap_' in surface.name.lower()


class Level:
    """All surfaces of one level of detail as one mesh. start[i]:start[i+1] are the vertices of surface i."""

    def __init__(self, surfaces, level):
        parts = [s.lods[level] for s in surfaces]
        self.start = np.cumsum([0] + [len(p.places) for p in parts])
        join = lambda name: np.concatenate([getattr(p, name) for p in parts])
        self.places, self.normals, self.uvs, self.bones, self.weights = map(join, ('places', 'normals', 'uvs', 'bones', 'weights'))
        self.triangles = np.concatenate([p.triangles + at for p, at in zip(parts, self.start)])
        self.counts = [len(p.triangles) for p in parts]

    def parts(self, places, normals, bones, weights):
        """The surfaces again, with new values."""
        out, at = [], 0
        for i, count in enumerate(self.counts):
            a, b = self.start[i], self.start[i + 1]
            out.append(ghoul2.Part(places[a:b], normals[a:b], self.uvs[a:b], bones[a:b], weights[a:b], self.triangles[at:at + count] - a))
            at += count
        return out


class Ported:
    """The result. surfaces: ghoul2.Surface in the order and with the parents of the model, tags included, lines: the mapping,
    posed: the skeleton in the pose of the model, size, facts: numbers for the report,
    before: for level 0 the places of the original mesh (times size), after: those in the pose of the model"""

    def __init__(self, source, target, chosen=None):
        self.source, self.target = source, target
        self.settings = chosen = copy.deepcopy(chosen or settings())
        chosen['fit'] = dict(START.get(target.fighter.rig.name, {}), **chosen['fit'])
        table = target.table
        self.lines = port_bones.assign(source.bones.names, source.bones.parents, source.bones.base, table)
        port_bones.correct(self.lines, chosen['bones'], table, target.own_names())
        lacking = port_bones.missing(self.lines, table)
        if lacking:
            raise FormatError('%s: no bone for %s' % (source.name, ', '.join(port_bones.name_of(part) for part in lacking)))
        self.model = body_of(source, self.lines)
        found = port_fit.turns(self.model, target.rest, chosen['turns'])
        self.posed = port_fit.Posed(target.base, target.parents, target.parts, found, target.rest)
        self.drawn = [s for s in source.model.surfaces if not is_tag(s) and s.lods and len(s.lods[0].places)]
        level = Level(self.drawn, 0)
        self.sole = self._sole(level)
        self.size = float(chosen['size'] or self._size())
        self.shape = port_fit.Shape(self.model, self.posed, self.size, chosen['fit'], self._soles(level, found))
        self.shares = port_skin.Shares(target, self.posed, self._effective_lines())
        self.facts = {'size': round(self.size, 4), 'pose': self._pose_facts(found)}
        self._convert()

    # ----------------------------------------------------------------------------------------------------- sizes
    def _owner(self, level):
        return level.bones[np.arange(len(level.bones)), level.weights.argmax(1)]

    def _sole(self, level):
        """The height of the floor below the model: its lowest point at a foot."""
        feet = [i for i, line in enumerate(self.lines) if line.part and line.part[1:] in ('talus', 'tarsal')]
        low = level.places[np.isin(self._owner(level), feet)]
        low = low if len(low) else level.places
        return float(low[:, 2].min())

    def _size(self):
        top = 'cranium' if 'cranium' in self.model.joint and 'cranium' in self.target.rest.joint else 'lhumerus'
        return (self.target.rest.joint[top][2] - self.target.floor) / (self.model.joint[top][2] - self.sole)

    def _soles(self, level, found):
        """How deep the sole lies below the ankle, for the model and for the skeleton, see port_fit.Shape."""
        out, owner = {}, self._owner(level)
        for side in SIDES:
            down = port_fit.turn_of(found, side + 'talus') @ [0, 0, -1.0]
            bones = [i for i, line in enumerate(self.lines) if line.part in (side + 'talus', side + 'tarsal')]
            mine = level.places[np.isin(owner, bones)]
            if len(mine):
                own = float(((mine - self.model.joint[side + 'talus']) @ down).max())
                out[side] = down, max(own, 1e-3), float(self.target.rest.joint[side + 'talus'][2] - self.target.floor)
        return out

    def _pose_facts(self, found):
        return {part: round(float(np.degrees(np.arccos(np.clip((np.trace(turn) - 1) / 2, -1, 1)))), 1) for part, turn in sorted(found.items())}

    def _effective_lines(self):
        """The mapping with the face held still if the user wants that."""
        if self.settings['face']:
            return self.lines
        out = copy.deepcopy(self.lines)
        for line in out:
            if line.part in FACE and not line.to:
                line.part = 'cranium'
        return out

    # --------------------------------------------------------------------------------------------------- the mesh
    def _convert(self):
        parts_of_bones = [line.part or 'pelvis' for line in self.lines]
        capes = self._capes()
        moves, count = self.posed.moves, len(self.target.names)
        fitted, seen = [], [np.concatenate([np.full(len(s.lods[k].places), not is_lid(s)) for s in self.drawn])
                            for k in range(len(self.source.model.surfaces[0].lods))]
        for number in range(len(self.source.model.surfaces[0].lods)):
            level = Level(self.drawn, number)
            strays = self._strays(level)
            after = self.shape.move(level.places, parts_of_bones, level.bones, level.weights)
            after = self._close(level.places, after)
            normals = port_fit.carry_normals(level.places, after, level.normals, level.triangles, port_skin.same_points(level.places))
            bones, weights, lost = self.shares.weights(after, level.bones, level.weights)
            for i in capes:
                a, b = level.start[i], level.start[i + 1]
                bones[a:b], weights[a:b] = self._cape_weights(after[a:b], bones[a:b], weights[a:b])
            bones, weights, joined = port_skin.join_seams(level.places, bones, weights, count, seen[number])
            weights, squeezed = port_fit.steady(moves, bones, weights)
            rest, rest_normals = port_fit.unbend(after, normals, moves, bones, weights)
            fitted.append(level.parts(rest, rest_normals, bones, weights))
            if number == 0:
                self._note(level, after, lost, joined, squeezed)
                self.facts['strays'] = strays
        self.surfaces, drawn = [], {id(s): i for i, s in enumerate(self.drawn)}
        for surface in self.source.model.surfaces:
            if id(surface) in drawn:
                lods = [parts[drawn[id(surface)]] for parts in fitted]
                self.surfaces.append(ghoul2.Surface(surface.name, surface.shader, lods, surface.parent, surface.flags))
            else:
                self.surfaces.append(self._tag(surface))

    def _strays(self, level):
        """Gives vertices of a robe that hang on a hand the weights of the robe beside them. -> how many there were"""
        found = {}
        top = 'cranium' if 'cranium' in self.model.joint else 'lhumerus'
        for side in SIDES:
            if side + 'hand' not in self.model.joint:
                continue
            hand = [i for i, line in enumerate(self.lines) if line.part and (line.part == side + 'hand' or line.part.startswith(side + '_d'))]
            on_hand = (np.isin(level.bones, hand) * level.weights).sum(1)
            for i, start in enumerate(level.start[:-1]):
                a, b = start, level.start[i + 1]
                mine = level.triangles[(level.triangles[:, 0] >= a) & (level.triangles[:, 0] < b)] - a
                if on_hand[a:b].any():
                    pairs = port_skin.strays(level.places[a:b], mine, on_hand[a:b], self.model.joint[side + 'hand'], self.model.joint[top][2] - self.sole)
                    found.update((a + v, a + near) for v, near in pairs)
        if found:
            vertices, near = np.array(list(found)), np.array(list(found.values()))
            level.bones[vertices], level.weights[vertices] = level.bones[near], level.weights[near]
        return len(found)

    @staticmethod
    def _close(before, after):
        """Vertices on one point stay on one point, also where two surfaces follow different bones."""
        groups = port_skin.same_points(before)
        sizes = np.bincount(groups)
        mean = np.stack([np.bincount(groups, after[:, k]) for k in range(3)], 1) / sizes[:, None]
        return np.where((sizes[groups] > 1)[:, None], mean[groups], after)

    def _note(self, level, after, lost, joined, squeezed):
        self.before, self.after, self.triangles = level.places * self.size, after, level.triangles
        parts = np.array([line.confidence for line in self.lines])
        loose = (level.weights * (parts[level.bones] <= port_bones.FOLLOWS)).sum(1)
        rigid = after - self.before
        change = np.linalg.norm(rigid - np.median(rigid, 0), axis=1)
        self.facts.update(
            vertices=len(after), triangles=len(level.triangles), joined_at_seams=joined,
            weights_cut=int((lost > SMALL).sum()), weights_cut_most=round(float(lost.max()), 3),
            weights_by_neighbour=round(float(loose.mean()), 4), on_one_bone_only=squeezed,
            moved_mean=round(float(change.mean()), 2), moved_most=round(float(change.max()), 2),
            capes=[self.drawn[i].name for i in self._capes()])

    # ----------------------------------------------------------------------------------------------------- capes
    def _capes(self):
        wanted = self.settings['cape']
        if wanted not in ('auto', 'off') and self._cape_points() is None:
            raise FormatError('%s has no cape in the original whose movement %s could follow; leave the cape at "auto"' % (self.target.fighter.title, wanted))
        if wanted == 'off' or not self.target.has_cape():
            return []
        if wanted == 'auto':
            chosen = [i for i, s in enumerate(self.drawn) if CAPE.search(s.name) and not is_lid(s) and self._hangs_behind(s)]
        else:
            names = [n.strip().lower() for n in wanted.split(',')]
            chosen = [i for i, s in enumerate(self.drawn) if s.name.lower() in names]
            if len(chosen) != len(names):
                raise FormatError('%s: not all of these are surfaces of the model: %s' % (self.source.name, wanted))
        return chosen if self._cape_points() is not None else []

    def _hangs_behind(self, surface):
        """A cape hangs down the back. What is only named so and lies round the shoulders or the hips stays as it is."""
        places = surface.lods[0].places
        return (places[:, 1] > self.model.neck()[1]).mean() > 0.6 and np.ptp(places[:, 2]) > 0.2 * self.model.joint['cranium'][2]

    def _cape_points(self):
        """The cape of the original character: places in the pose of the model and weights on its cape bones."""
        if not hasattr(self, '_cape'):
            numbers = [i for name, i in self.target.number.items() if name.startswith('ec_cape')]
            self._cape = None
            found = [(p, np.isin(p.bones, numbers) & (p.weights > 0)) for p in self.target.native]
            found = [(p, m) for p, m in found if (p.weights * m).sum(1).mean() > 0.5]
            if found:
                places = np.concatenate([p.places for p, _ in found])
                bones, weights = np.concatenate([p.bones for p, _ in found]), np.concatenate([p.weights for p, _ in found])
                places, _ = port_fit.carry(places, None, self.posed.moves, bones, weights)
                self._cape = places, bones, weights
        return self._cape

    def _cape_weights(self, points, bones, weights):
        """From the nearest three points of the original cape."""
        places, other_bones, other_weights = self._cape_points()
        gap = ((points[:, None] - places[None]) ** 2).sum(2)
        near = np.argpartition(gap, 3, 1)[:, :3]
        share = 1 / (np.take_along_axis(gap, near, 1) + 0.25)
        share /= share.sum(1, keepdims=True)
        new_bones = other_bones[near].reshape(len(points), -1)
        new_weights = (other_weights[near] * share[..., None]).reshape(len(points), -1)
        depth = (points[:, 2].max() - points[:, 2]) / max(np.ptp(points[:, 2]), 1e-3)
        fade = port_fit.smooth((depth - CAPE_TOP / 3) / CAPE_TOP)[:, None]
        return port_fit.gather(np.concatenate([bones, new_bones], 1), np.concatenate([weights * (1 - fade), new_weights * fade], 1))[:2]

    # ------------------------------------------------------------------------------------------------------ tags
    def _tag(self, surface):
        """A point for bolts, moved with the bone it hangs on."""
        levels = len(self.source.model.surfaces[0].lods)
        part = surface.lods[0]
        if not len(part.places):
            return ghoul2.tag(surface.name, self.target.base[0], 0, levels, surface.parent)
        still = np.zeros((len(self.source.bones.names), 3, 4))
        still[:, :, :3] = np.eye(3)
        matrix = ghoul2.bolt_matrix(part, still)
        origin = matrix[:, 3][None]
        bone = part.bones[2][part.weights[2].argmax()]
        numbers, shares = self.shares.of(int(bone), origin)
        number = numbers[int(shares[0].argmax())]
        place = self.shape.move(origin, [line.part or 'pelvis' for line in self.lines], np.array([[bone]]), np.array([[1.0]]))[0]
        matrix = ghoul2.multiply(ghoul2.invert(self.posed.moves[number]), np.concatenate([matrix[:, :3], place[:, None]], 1))
        out = ghoul2.tag(surface.name, matrix, number, levels, surface.parent)
        out.flags = surface.flags
        return out
