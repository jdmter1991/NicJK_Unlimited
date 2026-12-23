"""Tries a ported model in clips of the original and says what is wrong with it. Next to every number stands that of the
original character in the same frames: its own clothes stretch and sink too."""
import itertools
import json
import os
import re

import numpy as np

from . import ghoul2, port_build, port_convert
from .port_bones import HERE, TRUNK
from .port_fit import SIDES, SLIDERS, carry, unit

FLOOR = -24.0                      # height of the floor in the frames of a skeleton file
FRAMES = 6                         # that are looked at in each clip
FEWER = 3                          # when it is all clips of a class
LAYERS = {'_ck$': 'ec_cape', '_meshanim_': 'f_'}          # clips that move only the bones whose names begin so
LONGER, AT_LEAST = 2.0, 1.0        # an edge counts as stretched from this factor and this many units on
ENOUGH, PAIRS = 60, 150000         # points of the arms that are tried against the trunk; fewer when it has very many triangles
AROUND = np.array([way for way in itertools.product((-1, 0, 1), repeat=3) if way > (0, 0, 0)])
OK, LOOK, BAD = 'ok', 'look', 'bad'
LIMBS = {'trunk': 'trunk', 'upper arm': 'arms', 'forearm': 'arms', 'thigh': 'legs', 'shin': 'legs', 'shoulder width': 'shoulders', 'hip width': 'hips'}      # and their sliders
JOINTS = (('humerus', 'radius'), ('radius', 'hand'), ('femurYZ', 'tibia'), ('tibia', 'talus'))


def plan():
    with open(os.path.join(HERE, 'port_checks.json'), encoding='utf8') as handle:
        return json.load(handle)


class Trial:
    """The clips of a class with which its ported models are tried. target.clips has to hold them, see wanted().

    missing: kinds of which this class has no clip; every: all other clips of the class as well, with fewer frames."""

    def __init__(self, target, checks=None, every=False):
        self.target, self.plan, self.every = target, checks or plan(), every
        known = {clip.name.rsplit('/', 1)[-1]: clip for clip in target.clips if clip.name in target.playable}
        self.clips, self.missing, taken = [], [], set()                      # clips: (kind, clip, frames, ground)
        for entry in self.plan['clips']:
            clip = next((known[n] for n in names_of(entry, target.fighter.body, self.plan) if n in known), None)
            if clip is None:
                self.missing.append(entry['kind'])
            elif clip.name not in taken:
                taken.add(clip.name)
                places = np.linspace(0, clip.count - 1, min(FRAMES, clip.count)).round().astype(int)
                self.clips.append((entry['kind'], clip, clip.first + places, entry.get('ground', False)))
        self.frames = np.concatenate([f for _, _, f, _ in self.clips]) if self.clips else np.zeros(0, int)
        self.kinds = [k for k, _, f, _ in self.clips for _ in f]
        self.final, at = target.skeleton.final(self.frames), 0
        stance = self.final[:1]
        for _, clip, places, _ in self.clips:
            self.final[at:at + len(places)] = on_top(target, clip.name, self.final[at:at + len(places)], stance)
            at += len(places)
        ground = [g for _, _, f, g in self.clips for _ in f]
        if every:
            more = [(name, on_top(target, name, target.play(name, FEWER), stance)) for name in sorted(target.playable - taken)]
            self.kinds += [name.rsplit('/', 1)[-1] for name, final in more for _ in final]
            self.final = np.concatenate([self.final] + [final for _, final in more])
            ground += [False] * (len(self.final) - len(ground))
        self.ground = np.array(ground, bool)
        self.count = len(self.clips) if not every else len(target.playable)
        self.world = ghoul2.multiply(self.final, target.base[None])
        self.native, self.inside = _Numbers(_join(target.native), self), arms_inside(_join(target.native), self)

    def picture_frames(self):
        """[(kind, number of the frame in the .gla)] for the preview."""
        out = []
        for entry in self.plan['clips']:
            for kind, clip, _, _ in self.clips:
                if entry.get('picture') and kind == entry['kind']:
                    out.append((kind, clip.first + int(entry['picture'] * (clip.count - 1))))
        return out


def on_top(target, clip, final, stance):
    """A clip of the cloak or of the face alone moves nothing else: the rest of the body stands as in the stance, and what the
    clip moves keeps its place on the bone that carries it. Any other clip comes back as it is."""
    begin = next((begin for sign, begin in LAYERS.items() if re.search(sign, clip.rsplit('/', 1)[-1])), None)
    mine = [begin is not None and name.lower().startswith(begin) for name in target.names]
    if not any(mine):
        return final
    out = np.repeat(stance, len(final), 0)
    for i in np.nonzero(mine)[0]:
        carrier = target.parents[i]
        while mine[carrier]:
            carrier = target.parents[carrier]
        out[:, i] = ghoul2.multiply(stance[:, carrier], ghoul2.multiply(ghoul2.invert(final[:, carrier]), final[:, i]))
    return out


def names_of(entry, body, checks):
    """The names of the clips to look for, the best first. Not every character's clips are called as its body."""
    return [name.replace('{who}', who) for name in entry['names'] for who in checks.get('called', {}).get(body, [body])]


def wanted(fighter, checks=None):
    """A test for port_target.Target: which clips to load."""
    checks = checks or plan()
    names = {name for entry in checks['clips'] for name in names_of(entry, fighter.body, checks)}
    return lambda clip: clip.rsplit('/', 1)[-1] in names


def _join(parts):
    """Several meshes as one."""
    start = np.cumsum([0] + [len(p.places) for p in parts])
    join = lambda name: np.concatenate([getattr(p, name) for p in parts])
    out = ghoul2.Part(join('places'), join('normals'), join('uvs'), join('bones'), join('weights'),
                      np.concatenate([p.triangles + at for p, at in zip(parts, start)]))
    out.start = start
    return out


def edges_of(triangles):
    edges = np.sort(np.concatenate([triangles[:, [0, 1]], triangles[:, [1, 2]], triangles[:, [2, 0]]]), 1)
    return np.unique(edges, axis=0)


class _Numbers:
    """What a mesh does in the frames of a trial.

    stretched [frames]: share of edges that get much longer; longest [edges]: factor in the worst frame; grown [frames]: units
    that the worst edge gets longer; lowest [frames]: of the feet;
    hand {weapon bone: distance to the nearest point of its hand [frames]}"""

    def __init__(self, part, trial, length=None):
        self.edges = edges_of(part.triangles)
        ends = lambda places: np.linalg.norm(places[self.edges[:, 0]] - places[self.edges[:, 1]], axis=1)
        self.length = ends(part.places) if length is None else ends(length)
        self.stretched, self.lowest, self.grown = np.zeros((3, len(trial.final)))
        self.longest, self.when = np.zeros(len(self.edges)), np.zeros(len(self.edges), int)
        feet = self._on(part, [i for i, p in trial.target.parts.items() if p[1:] in ('talus', 'tarsal')], trial)
        feet = feet if len(feet) else np.arange(len(part.places))
        hands = {}
        for name, i in trial.target.number.items():
            if name.startswith('weapon_'):
                near = self._on(part, [trial.target.parents[i]], trial)
                if len(near):
                    hands[name] = i, near
        self.hand = {name: np.zeros(len(trial.final)) for name in hands}
        for f, final in enumerate(trial.final):
            places, _ = carry(part.places, None, final, part.bones, part.weights)
            now = ends(places)
            factor = now / np.maximum(self.length, 0.05)
            much = (factor > LONGER) & (now - self.length > AT_LEAST)
            self.stretched[f], self.lowest[f] = 100.0 * much.mean() if len(much) else 0, places[feet, 2].min()
            self.grown[f] = (now - self.length).max() if len(now) else 0
            factor = np.where(now - self.length > AT_LEAST, factor, 1)
            better = factor > self.longest
            self.longest[better], self.when[better] = factor[better], f
            for name, (i, near) in hands.items():
                self.hand[name][f] = np.linalg.norm(places[near] - trial.world[f, i][:, 3], axis=1).min()

    @staticmethod
    def _on(part, bones, trial):
        """Vertices that hang mainly on these bones or on what is below them."""
        below = [k for k in range(len(trial.target.names)) if any(_above(trial.target.parents, k, b) for b in bones)]
        return np.flatnonzero((np.isin(part.bones, below) * part.weights).sum(1) > 0.5)


def _above(parents, bone, wanted):
    while bone >= 0 and bone != wanted:
        bone = parents[bone]
    return bone == wanted


def arms_inside(part, trial):
    """[frames]: percent of the forearms and hands that is inside the trunk"""
    parts, out = trial.target.parts.items(), np.zeros(len(trial.final))
    arms = _Numbers._on(part, [i for i, p in parts if p[1:] == 'radius'], trial)
    trunk = (np.isin(part.bones, [i for i, p in parts if p in ('pelvis',) + TRUNK]) * part.weights).sum(1) > 0.5
    faces = part.triangles[trunk[part.triangles].all(1)]
    if len(arms) and len(faces):
        arms, body = arms[::1 + len(arms) // min(ENOUGH, 1 + PAIRS // len(faces))], np.unique(faces)
        used, faces = np.concatenate([arms, body]), np.searchsorted(body, faces)
        for f, final in enumerate(trial.final):
            places, _ = carry(part.places[used], None, final, part.bones[used], part.weights[used])
            points, body = places[:len(arms)], places[len(arms):]
            at, reach = points @ AROUND.T, body @ AROUND.T
            near = points[((at > reach.min(0)) & (at < reach.max(0))).all(1)]              # the others are outside for sure
            out[f] = 100 * (surrounded(near, body[faces]) > 0.5).sum() / len(arms)
    return out


def surrounded(points, corners):
    """How much of the view from each point the triangles [m, 3, 3] take: 1 inside a body, 0 outside, a little less where it has holes."""
    a, b, c = (corners[:, k].astype(np.float32).T[:, None] - points.astype(np.float32).T[:, :, None] for k in range(3))
    dot = lambda v, w: v[0] * w[0] + v[1] * w[1] + v[2] * w[2]
    x, y, z = (np.sqrt(dot(v, v)) for v in (a, b, c))
    volume = a[0] * (b[1] * c[2] - b[2] * c[1]) + a[1] * (b[2] * c[0] - b[0] * c[2]) + a[2] * (b[0] * c[1] - b[1] * c[0])
    return np.abs(np.arctan2(volume, x * y * z + dot(a, b) * z + dot(b, c) * x + dot(c, a) * y).sum(1)) / (2 * np.pi)


# ------------------------------------------------------------------------------------------------------------- checks
class Verdict:
    """lines: [dict(level 'ok' | 'look' | 'bad', what, text)], level: the worst of them, numbers {name: value}"""

    def __init__(self):
        self.lines, self.numbers = [], {}

    def add(self, level, what, text):
        self.lines.append(dict(level=level, what=what, text=text))

    def measure(self, what, value, limits, text):
        """limits: [from here on somebody should look, from here on it is bad]. A value that is no number is bad."""
        self.numbers[what] = round(float(value), 3) if np.isfinite(value) else None
        self.add(BAD if not value <= limits[1] else LOOK if value > limits[0] else OK, what, text)

    @property
    def level(self):
        return max((line['level'] for line in self.lines), key=(OK, LOOK, BAD).index, default=OK)

    def data(self):
        return dict(level=self.level, lines=self.lines, numbers=self.numbers)


def check(ported, trial):
    """-> Verdict"""
    out, limits, facts = Verdict(), trial.plan['limits'], ported.facts
    broken = no_numbers(ported.surfaces)
    if broken:
        out.add(BAD, 'numbers', 'places or weights that make no sense in ' + ', '.join(broken))
        return out
    if not len(trial.frames):
        out.add(BAD, 'not tried', 'the skeleton has none of the clips with which a result is tried')
        return out
    drawn = [(s, o) for s, o in zip(ported.surfaces, ported.source.model.surfaces)
             if not port_convert.is_tag(s) and not s.flags & ghoul2.OFF and len(s.lods[0].places)]
    shown, built = [s for s, _ in drawn], _join([o.lods[0] for _, o in drawn])
    mesh = _join([s.lods[0] for s in shown])
    posed, normals = carry(mesh.places, mesh.normals, ported.posed.moves, mesh.bones, mesh.weights)
    mine, other = _Numbers(mesh, trial, ported.size * built.places), trial.native
    _stretch(out, limits, trial, mine, other, mesh, shown)
    over = 100 * float((_front(built.places, built.normals, built.triangles) != _front(posed, normals, mesh.triangles)).mean())
    out.measure('turned over', over, limits['turned over'], '%.1f %% of the triangles show their back where the model shows its front' % over)
    sunk = (other.lowest - mine.lowest)[trial.ground]
    if len(sunk):
        out.measure('floor', max(sunk.max(), 0), limits['floor'],
                    'the feet reach %.1f units deeper than those of the original at most, standing and running' % max(0, sunk.max()))
        high = float(np.median(-sunk))
        out.numbers['above_floor'] = round(high, 2)
        if high > limits['floor'][0]:
            out.add(LOOK, 'floating', 'the feet are %.1f units higher than those of the original' % high)
    for name, gap in mine.hand.items():
        if name in other.hand:
            worst = float(np.percentile(gap - other.hand[name], 95))
            out.measure('hand ' + name, max(worst, 0), limits['hand'],
                        'the hilt lies %.1f units from the hand, with the original %.1f' % (np.median(gap), np.median(other.hand[name])))
    empty = [name for name in other.hand if name not in mine.hand]
    if empty:
        out.add(LOOK, 'hands', 'the model has no hand at %s: %d of the %d hilts of this class float in the air' % (
            ', '.join(empty), len(empty), len(other.hand)))
    worn = {name.lower(): shader for name, shader in ported.source.default_skin()}
    seen = [s.lods[0] for s in shown if worn.get(s.name.lower(), s.shader) != '*off' and not s.name.lower().endswith('_off')]
    inside = arms_inside(_join(seen) if seen else mesh, trial)
    worst, more = int((inside - trial.inside).argmax()), max((inside - trial.inside).max(), 0)
    out.measure('arms inside', more, limits['arms inside'], '%.0f %% of the forearms and hands is inside the trunk (%s), with the original %.0f %%' % (
        inside[worst], trial.kinds[worst], trial.inside[worst]) if more >= 2 else 'the forearms and hands go no deeper into the trunk than those of the original')
    _limbs(out, limits, ported)
    _joints(out, ported, mesh, posed)
    loose = 100 * facts['weights_by_neighbour']
    out.measure('neighbour', loose, limits['neighbour'], '%.0f %% of the weights lie on bones without a partner; they follow the nearest one' % loose)
    cut = 100.0 * facts['weights_cut'] / max(facts['vertices'], 1)
    out.measure('cut', cut, limits['cut'],
                'weights cut off at %d of %d vertices, %.0f %% at most' % (facts['weights_cut'], facts['vertices'], 100 * facts['weights_cut_most']))
    if facts['strays']:
        out.add(OK, 'repaired', '%d vertices hung on a hand though they belong to a robe; they follow their neighbours now' % facts['strays'])
    for part, why in ported.target.table.wished.items():
        if not any(line.part == part and line.confidence > 0.5 for line in ported.lines):
            out.add(LOOK, 'bones', why)
    missing = sorted({name for look in ported.source.looks().values() for name in look.missing})
    if missing:
        out.add(LOOK, 'textures', 'missing in the installation: ' + ', '.join(missing[:5]) + (' and %d more' % (len(missing) - 5) if len(missing) > 5 else ''))
    over = [s.name for s in shown if not port_build.fits(s)]
    out.add(OK, 'limits', 'over the limits of a surface and cut into pieces: ' + ', '.join(over) if over else 'no surface is over the limits')
    out.add(OK, 'tried', '%d clips of %s in %d frames: %s' % (trial.count, ported.target.fighter.title, len(trial.final), ', '.join(k for k, _, _, _ in trial.clips))
            + (' and all others' if trial.every else ''))
    if trial.missing:
        out.add(OK, 'not tried', 'this class has no such clip: ' + ', '.join(trial.missing))
    return out


def no_numbers(surfaces):
    """Names of the surfaces with values that are no numbers, or weights that do not make up a whole."""
    return [s.name for s in surfaces if not all(np.isfinite(v).all() for part in s.lods for v in (part.places, part.normals, part.weights))
            or not all(np.abs(part.weights.sum(1) - 1).max(initial=0) < 0.01 for part in s.lods)]


def _front(places, normals, triangles):
    """Does each triangle look to the side to which its normals point?"""
    a, b, c = (places[triangles[:, k]] for k in range(3))
    return (np.cross(c - a, b - a) * normals[triangles].sum(1)).sum(1) >= 0


def _stretch(out, limits, trial, mine, other, mesh, shown):
    worst = int(mine.stretched.argmax()) if len(mine.stretched) else 0
    more = float((mine.stretched - other.stretched).max()) if len(mine.stretched) else 0
    text = 'at worst %.2f %% of the edges get twice as long (%s; the original %.2f %%)' % (
        mine.stretched.max(), trial.kinds[worst], other.stretched.max())
    if len(mine.longest) and mine.longest.max() > LONGER:
        edge = int(mine.longest.argmax())
        vertex = mine.edges[edge, 0]
        surface = shown[int(np.searchsorted(mesh.start, vertex, 'right')) - 1].name
        bone = trial.target.names[mesh.bones[vertex][mesh.weights[vertex].argmax()]]
        text += '; the longest is %.1f times as long, on %s at %s (%s)' % (mine.longest.max(), surface, bone, trial.kinds[mine.when[edge]])
    out.measure('stretch', max(more, 0), limits['stretch'], text)
    if len(mine.grown):
        out.measure('spikes', mine.grown.max(), limits['spikes'], 'no edge gets more than %.1f units longer (%s; with the original %.1f)' % (
            mine.grown.max(), trial.kinds[int(mine.grown.argmax())], other.grown.max()))
    out.numbers['stretch_worst'], out.numbers['stretch_original'] = round(float(mine.stretched.max()), 3), round(float(other.stretched.max()), 3)


def _limbs(out, limits, ported):
    """How much the proportions had to change."""
    model, rest, sliders = ported.model.lengths(), ported.target.rest.lengths(), dict(SLIDERS, **ported.settings['fit'])
    factors = {name: 1 + float(sliders[LIMBS[name]]) * (rest[name] / (model[name] * ported.size) - 1)
               for name in model if model[name] > 1e-3 and rest[name] > 1e-3}
    size = float(np.exp(np.median(np.log(list(factors.values())))))
    worst = max(factors, key=lambda n: abs(np.log(factors[n])))
    value = float(np.exp(abs(np.log(factors[worst]))))
    out.numbers['limbs'] = {name: round(f, 2) for name, f in factors.items()}
    out.measure('limb', value, limits['limb'], 'proportions: the largest change is %s x %.2f (all limbs together x %.2f, whole model x %.2f); '
                '--fit %s=0 to 1, now %g: the lower, the more of its own shape the model keeps' % (worst, factors[worst], size, ported.size, LIMBS[worst], sliders[LIMBS[worst]]))


def _joints(out, ported, mesh, posed):
    """A joint has to lie inside the limb: seen from it, there are points of the mesh on all sides."""
    outside, joint = [], ported.posed.joint
    for side in SIDES:
        for part, next_part in JOINTS:
            if side + part not in joint or side + next_part not in joint:
                continue
            place = joint[side + next_part]
            along = unit(joint[side + next_part] - joint[side + part])
            offset = posed - place
            height = offset @ along
            length = np.linalg.norm(joint[side + next_part] - joint[side + part])
            across = offset - height[:, None] * along
            near = (np.abs(height) < 0.18 * length) & (np.linalg.norm(across, axis=1) < 0.6 * length)
            if near.sum() < 6:
                continue
            x = unit(np.cross(along, [0, 1.0, 0.01]))
            angle = np.sort(np.arctan2(across[near] @ np.cross(along, x), across[near] @ x))
            gap = np.degrees(np.append(np.diff(angle), angle[0] + 2 * np.pi - angle[-1]).max())
            if gap > 200:
                outside.append('%s %s' % ({'l': 'left', 'r': 'right'}[side], {'radius': 'elbow', 'hand': 'wrist', 'tibia': 'knee', 'talus': 'ankle'}[next_part]))
    if outside:
        out.add(LOOK, 'joints', 'outside the mesh: ' + ', '.join(outside))
    else:
        out.add(OK, 'joints', 'elbows, wrists, knees and ankles lie inside the mesh')
