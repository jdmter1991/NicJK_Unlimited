"""Which bones of the game and of Jedi Academy's humanoid belong together, and a user's own ideas about it.

The table that comes with the tool is profiles/ja_bones.json; it is never written. A profile of the user changes some of its
lines for one skeleton set and lies wherever he likes, as ja_map_<set>.json:

  drives    {bone of the humanoid: bone of the game whose turns it takes, or a list of them for the turn between}
  follows   {bone of the game: what its share of the skin goes to, a bone of the humanoid or one of the words in RULES}

propose() makes such a table from a skeleton alone. It reads the names, and apart from that the tree and the places of the
bones in the rest pose. Where both say the same it is sure; the table that comes with the tool plays no part in it."""
import fnmatch
import json
import os
import re

import numpy as np

from . import coords
from .common import FormatError

PROFILES = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'profiles')
VERSION = 1
SIDES = (('l', 'L', 1), ('r', 'R', -1))                 # in the humanoid's names, in the game's, sign of X
TRUNK = ('pelvis', 'lower_lumbar', 'upper_lumbar', 'thoracic', 'cervical', 'cranium')
LIMBS = {'clavical': ('arm', 'clavicle'), 'humerus': ('arm', 'upper'), 'radius': ('arm', 'lower'), 'radiusX': ('arm', 'lower_twist'),
         'hand': ('arm', 'end'), 'femurYZ': ('leg', 'upper'), 'tibia': ('leg', 'lower'), 'talus': ('leg', 'end'), 'toes': ('leg', 'toe')}
FINGERS = {'_d%d_j%d' % (finger, joint): ('l_d%d' % finger, end) for finger in (1, 2, 4) for joint, end in ((1, 'from'), (2, 'to'))}
DRIVES = TRUNK + tuple(side + bone for side, _, _ in SIDES for bone in (*LIMBS, *FINGERS))
PAIRS = ('lower_lumbar', 'upper_lumbar')                # these can take the turn between two bones of the game
# what the skin can follow besides a single bone of the humanoid
RULES = {'waist': 'hips below, back above', 'neck': 'half neck, half head', 'upper_arm': 'upper arm with its twist', 'forearm': 'forearm with its twist',
         'thigh': 'thigh with its twist', 'knee_pad': 'half thigh, half shin', 'skirt': 'hips and thighs, like a skirt',
         'cape': 'back and thighs, like a robe', 'swinging': 'the two bones of a cape that swing'}
SURE, NAMES, SHAPE, DOUBT, FOLLOWS = 1.0, 0.7, 0.6, 0.4, 0.3


def packaged(name='ja_bones.json'):
    with open(os.path.join(PROFILES, name), encoding='utf-8') as file:
        return json.load(file)


def _sided(value, letter):
    names = [value] if isinstance(value, str) else value
    return [name.replace('_L_', '_%s_' % letter) for name in names]


def side_of(name):
    """'l' or 'r' for a bone of the game, '' for one of the middle"""
    found = re.search(r'_([lr])_', name.lower())
    return found.group(1) if found else ''


class Bones:
    """The table that comes with the tool, with a user's changes. drives, follows: what he said"""

    def __init__(self, data=None, drives=None, follows=None, path=None):
        self.data, self.path = data or packaged(), path
        self.drives = {bone: [names] if isinstance(names, str) else list(names) for bone, names in (drives or {}).items()}
        self.follows = {name.lower(): rule for name, rule in (follows or {}).items()}
        self.said = dict(follows or {})
        for bone in self.drives:
            if bone not in DRIVES:
                raise FormatError('no bone %s in a mapping; there are %s' % (bone, ', '.join(DRIVES)))
            if len(self.drives[bone]) > (2 if bone in PAIRS else 1):
                raise FormatError('%s takes the turns of one bone, only %s can lie between two' % (bone, ' and '.join(PAIRS)))
        self.changed = bool(self.drives or self.follows)

    def names(self, bone):
        """The bones of the game that can move a bone of the humanoid, the wanted one first"""
        if bone in self.drives:
            return self.drives[bone]
        if bone in TRUNK:
            return self.data['turns'][bone]
        letter, rest = bone[0].upper(), bone[1:]
        if rest in LIMBS:
            limb, part = LIMBS[rest]
            return _sided(self.data['limbs'][limb][part], letter)
        finger, end = FINGERS[rest]
        return _sided(self.data['fingers'][finger][end], letter)

    def joint(self, bone):
        """The bones on whose places a joint of the trunk lies"""
        if bone == 'pelvis':
            return self.names('lfemurYZ')[:1] + self.names('rfemurYZ')[:1]
        return self.drives[bone][-1:] if bone in self.drives else self.data['joints'][bone]

    def of(self, bone, skeleton):
        """Number of the bone of a skeleton that moves a bone of the humanoid, or a pair of numbers"""
        found = [skeleton.index(name) for name in self.names(bone) if skeleton.index(name) >= 0]
        if not found:
            raise FormatError('the body has none of the bones ' + ', '.join(self.names(bone)))
        return tuple(found[:2]) if len(found) > 1 and bone in PAIRS else found[0]

    def rule(self, name):
        """What the skin of a bone goes to -> (rule, its side)"""
        name = name.lower()
        said, side = self.follows.get(name), side_of(name) or 'l'
        if said is not None:
            return said, side
        key = name.replace('_r_g', '_l_g')
        rule = next((r for pattern, r in self.data['weights'].items() if fnmatch.fnmatchcase(key, pattern)), None)
        if rule is None:
            raise FormatError('ja_bones.json says nothing about the bone %s; a mapping of your own can, see "rots.py map --help"' % name)
        if rule not in RULES and rule[0] == 'l' and rule != 'lower_lumbar':
            rule = side + rule[1:]
        return rule, side

    def region(self, name):
        """Part of the body (hips, torso, head, r_arm ...) of a bone of the game"""
        name = name.lower()
        said, key = self.follows.get(name), name.replace('_r_g', '_l_g')
        if said is not None:
            return region_of(said, side_of(name) or 'l')
        for part, patterns in self.data['regions'].items():
            if any(fnmatch.fnmatchcase(key, pattern) for pattern in patterns):
                return 'r' + part[1:] if key != name and part.startswith('l_') else part
        raise FormatError('ja_bones.json gives the bone %s to no part of the body' % name)

    def check(self, names, humanoid):
        """names: of all bones of the bodies of a set. A slip of the pen in a profile is told, not passed over."""
        known, where = {name.lower() for name in names}, (self.path or 'the mapping') + ': '
        for name in [n for wanted in self.drives.values() for n in wanted] + list(self.said):
            if name.lower() not in known:
                raise FormatError(where + 'no body of this set has a bone "%s"' % name)
        for name, rule in self.said.items():
            if rule not in RULES and rule not in humanoid:
                raise FormatError(where + '%s: "%s" is neither a bone of the humanoid nor one of %s' % (name, rule, ', '.join(RULES)))


def region_of(rule, side):
    """The part of the body to which a rule belongs"""
    if rule in ('waist', 'pelvis', 'skirt', 'Motion', 'model_root'):
        return 'hips'
    if rule in ('neck', 'cervical', 'cranium', 'face', 'jaw', 'ceyebrow') or re.fullmatch(r'[lr](blip2|tlip2|eye)', rule):
        return 'head'
    side = rule[0] if rule not in RULES and rule[0] in 'lr' and rule != 'lower_lumbar' else side
    if rule in ('thigh', 'knee_pad') or rule[1:] in ('femurYZ', 'femurX', 'tibia', 'talus'):
        return side + '_leg'
    if rule in ('upper_arm', 'forearm') or rule[1:] in ('humerus', 'humerusX', 'radius', 'radiusX'):
        return side + '_arm'
    if rule[1:] in ('hand', 'hang_tag_bone') or rule[1:2] == '_':
        return side + '_hand'
    return 'torso'


# ------------------------------------------------------------------------------------------------- a proposal of the tool
class Guess:
    """to: what was found; confidence 0..1; why: a few words for the reader"""

    def __init__(self, to, confidence, why):
        self.to, self.confidence, self.why = to, confidence, why


# words of names; the longest one that fits counts. Numbers and the letters of the sides are no part of them
WORDS = {'clavical': ('clav', 'clavicle', 'collarbone'), 'humerus': ('shoulder', 'upperarm', 'humerus', 'arm'), 'radius': ('elbow', 'forearm', 'lowerarm'),
         'radiusX': ('forearmtwist', 'elbowtwist'), 'hand': ('wrist', 'hand'), 'femurYZ': ('hip', 'thigh', 'upleg', 'femur'),
         'tibia': ('knee', 'calf', 'shin', 'lowerleg', 'tibia'), 'talus': ('ankle', 'foot'), 'toes': ('toe', 'ball')}
FINGER_WORDS = {'_d1': ('thumb',), '_d2': ('index', 'finger'), '_d4': ('middle', 'ring', 'index', 'finger')}
SPINE, HIPS, NECK, HEAD = ('root', 'spine', 'back'), ('rootpelvis', 'pelvis', 'hips'), ('neck',), ('head', 'skull')
JAW, CAPE, SKIRT = ('jaw', 'tongue', 'lowerlip', 'chin'), ('cape', 'cloak', 'robe'), ('skirt', 'hipf', 'hipr', 'hipb')


class Reader:
    """A skeleton as the proposal sees it: words of the names, the tree, the places."""

    def __init__(self, skeleton):
        self.skeleton, self.names, self.parents = skeleton, list(skeleton.names), list(skeleton.parents)
        self.place = coords.points(skeleton.bind[:, 3, :3])
        self.size = float(np.ptp(self.place[:, 2])) or 1.0
        self.below = [[i for i, p in enumerate(self.parents) if p == n] for n in range(len(self.names))]
        self.middle = np.abs(self.place[:, 0]) < 0.02 * self.size
        self.words = [self._word(name) for name in self.names]

    @staticmethod
    def _word(name):
        """'forearmTwist_L_g' -> ('forearmtwist', 'l', '', other letters)"""
        tokens = [t for t in re.findall(r'[A-Z]?[a-z]+|[A-Z]+(?![a-z])|\d+', name)]
        letters = [t.lower() for t in tokens if t.isalpha()]
        side = next((s for t in letters for s, words in (('l', ('l', 'left')), ('r', ('r', 'right'))) if t in words), '')
        plain = [t for t in letters if t not in ('l', 'r', 'left', 'right', 'g', 'c', 'ec', 'f', 'bone', 'b')]
        digits = ''.join(t for t in tokens if t.isdigit())
        return ''.join(plain), side, int(digits) if digits else 0, 'b' in letters

    def chain(self, i):
        """From the root down to i"""
        out = [i]
        while self.parents[out[-1]] >= 0:
            out.append(self.parents[out[-1]])
        return out[::-1]

    def beneath(self, i):
        out, new = [], [i]
        while new:
            out += new
            new = [k for n in new for k in self.below[n]]
        return out

    # ------------------------------------------------------------------------------------------------------- by names
    def by_names(self):
        """{bone of the humanoid: [numbers]}"""
        out = {}

        def find(words, side=''):
            """Bones with one of the words, the first of a row first, spare limbs last"""
            for word in words:
                found = [i for i, (w, s, _, _) in enumerate(self.words) if w == word and (s == side or not side)]
                if found:
                    return sorted(found, key=lambda i: (self.words[i][3], self.words[i][2], len(self.chain(i)), i))
            return []
        spine = sorted((i for i, (w, s, _, _) in enumerate(self.words) if w in SPINE and not s), key=lambda i: len(self.chain(i)))
        out.update(_trunk(spine))
        for bone, words in (('pelvis', HIPS), ('cervical', NECK), ('cranium', HEAD)):
            found = find(words)
            if found:
                out[bone] = found[:1]
        for side, _, _ in SIDES:
            for bone, words in WORDS.items():
                found = find(words, side)
                if found:
                    out[side + bone] = found[:1]
            for finger, words in FINGER_WORDS.items():
                found = [i for i in find(words, side) if not self.words[i][3]]
                for joint, i in zip('12', found):
                    out['%s%s_j%s' % (side, finger, joint)] = [i]
        return out

    # ------------------------------------------------------------------------------------- by the tree and the places
    def by_shape(self):
        """The same from an upright body with arms stretched out: where the chains of bones begin, end and branch"""
        out, place = {}, self.place
        arms, legs = {}, {}
        for side, _, sign in SIDES:
            mine = [i for i in range(len(self.names)) if sign * place[i, 0] > 0.02 * self.size]
            if not mine:
                return out
            legs[side] = self.chain(min(mine, key=lambda i: (round(place[i, 2] / self.size, 2), len(self.chain(i)))))
            arms[side] = self.chain(max(mine, key=lambda i: sign * place[i, 0]))
        chest, hips = (self._fork(limbs) for limbs in (arms, legs))
        for side, chain in legs.items():
            if len(chain) >= 3:
                out.update({side + 'femurYZ': chain[:1], side + 'tibia': chain[1:2], side + 'talus': chain[2:3]})
                beyond = [i for i in chain[3:] if place[i, 1] < place[chain[2], 1]] or chain[3:]
                if beyond:
                    out[side + 'toes'] = beyond[:1]
        for side, chain in arms.items():
            out.update(self._arm(side, chain))
        if hips is not None:
            out['pelvis'] = [hips]
        if chest is not None:
            up = self._upwards(chest)
            if up:
                out['cervical'], out['cranium'] = up[:1], up[-1:]
            out.update(_trunk(self.chain(chest)))
        return out

    def _fork(self, limbs):
        """The bone on which the limbs of both sides hang; what lies above it is taken from them"""
        both = [i for i in limbs['l'] if i in limbs['r']]
        for side in limbs:
            limbs[side] = [i for i in limbs[side] if i not in both]
        return both[-1] if both else None

    def _upwards(self, chest):
        """The bones of the middle above the chest: neck to head"""
        out, at = [], chest
        while True:
            ahead = [i for i in self.below[at] if self.middle[i] and self.place[i, 2] > self.place[at, 2] + (-0.01 if self.below[i] else 0.02) * self.size]
            if not ahead or len(self.below[at]) > 4 and out:         # a head carries the bones of a face
                return out
            at = max(ahead, key=lambda i: len(self.beneath(i)))
            out.append(at)

    def _arm(self, side, chain):
        """The wrist is where the fingers begin; before it lie the two long bones."""
        out, place, sign = {}, self.place, 1 if side == 'l' else -1
        wrist = next((n for n, i in enumerate(chain) if len([k for k in self.below[i] if self.beneath(k)]) >= 2 and n >= 2
                      and np.linalg.norm(place[self.below[i]] - place[i], axis=1).max() < 0.12 * self.size), None)
        if wrist is None:
            return out
        elbow = max(range(1, wrist), key=lambda n: min(np.linalg.norm(place[chain[n]] - place[chain[wrist]]),
                                                       np.linalg.norm(place[chain[n]] - place[chain[n - 1]])))
        for bone, n in (('humerus', elbow - 1), ('radius', elbow), ('hand', wrist)):
            out[side + bone] = [chain[n]]
        if elbow >= 2:
            out[side + 'clavical'] = [chain[elbow - 2]]
        low, high = sorted(sign * place[chain[n], 0] for n in (elbow, wrist))
        twist = [i for i in self.beneath(chain[elbow]) if low + 0.1 * (high - low) < sign * place[i, 0] < high - 0.1 * (high - low)]
        if twist:
            out[side + 'radiusX'] = twist[:1]
        hand = chain[wrist]
        starts = [i for i in self.below[hand] if sign * place[i, 0] > sign * place[hand, 0]]
        if len(starts) >= 2:
            starts.sort(key=lambda i: sign * place[i, 0])
            thumb, others = starts[0], sorted(starts[1:], key=lambda i: place[i, 1])
            for finger, i in (('_d1', thumb), ('_d2', others[0]), ('_d4', others[-1])):
                out['%s%s_j1' % (side, finger)] = [i]
                if self.below[i]:
                    out['%s%s_j2' % (side, finger)] = self.below[i][:1]
        return out


def _trunk(spine):
    """The bones from the root to the chest on the three of the humanoid's back"""
    if len(spine) < 2:
        return {}
    chest, back = spine[-1:], spine[:-1]
    half = (len(back) + 1) // 2
    return {'thoracic': chest, 'lower_lumbar': back[:half][:2], 'upper_lumbar': back[half:][-1:] or chest}


def propose(skeleton):
    """-> ({bone of the humanoid: Guess}, {bone of the game: Guess}); Guess.to: names of bones, or a rule"""
    reader = Reader(skeleton)
    names, shape = reader.by_names(), reader.by_shape()
    called = lambda numbers: [skeleton.names[i] for i in numbers]
    drives = {}
    for bone in DRIVES:
        a, b = names.get(bone), shape.get(bone)
        if a and b and a == b:
            drives[bone] = Guess(called(a), SURE, 'its name and its place say so')
        elif a and b:
            near = np.linalg.norm(reader.place[a].mean(0) - reader.place[b].mean(0)) < 0.03 * reader.size
            drives[bone] = Guess(called(a), 0.9 if near else DOUBT,
                                 'by its name; %s lies on the same place' % called(b)[0] if near else 'by its name, but its place speaks for ' + ', '.join(called(b)))
        elif a:
            drives[bone] = Guess(called(a), NAMES, 'by its name; the shape of the skeleton does not tell')
        elif b:
            drives[bone] = Guess(called(b), SHAPE, 'by its place; the name says nothing')
    for side, _, _ in SIDES:                               # what a body lacks is moved by the bone before it
        for bone, instead in (('clavical', 'thoracic'), ('radiusX', side + 'radius'), ('toes', side + 'talus')):
            if side + bone not in drives and instead in drives:
                drives[side + bone] = Guess(drives[instead].to, FOLLOWS, 'the body has no such bone; moves with the one before it')
    return drives, _follow(reader, drives)


def _follow(reader, drives):
    """{bone of the game: Guess} for the skin"""
    numbers = {name: i for i, name in enumerate(reader.names)}
    mine = {}                                              # number: (bone of the humanoid that it moves, Guess)
    for bone, guess in drives.items():
        for name in guess.to:
            if guess.confidence > FOLLOWS:
                mine.setdefault(numbers[name], (bone, guess))
    whole = {'humerus': 'upper_arm', 'radius': 'forearm', 'femurYZ': 'thigh', 'toes': 'talus'}
    out, head = {}, next((i for i, (bone, _) in mine.items() if bone == 'cranium'), None)
    hips = next((i for i, (bone, _) in mine.items() if bone == 'pelvis'), None)
    chest = next((i for i, (bone, _) in mine.items() if bone == 'thoracic'), None)
    legs = [i for i, (bone, _) in mine.items() if bone[1:] == 'femurYZ']
    order = sorted(range(len(reader.names)), key=lambda i: len(reader.chain(i)))

    def rule_of(bone):
        side, rest = bone[0], bone[1:]
        rule = bone if bone in TRUNK else whole.get(rest, bone)
        return side + 'talus' if rule == 'talus' else rule
    for i in order:
        name, (word, side, _, spare), place = reader.names[i], reader.words[i], reader.place[i]
        side = side or ('l' if place[0] > 0 else 'r')
        above, chain = reader.parents[i], reader.chain(i)
        if i in mine:
            bone, guess = mine[i]
            rule = rule_of(bone)
            if above < 0 and bone == 'lower_lumbar':
                rule = 'waist'
            out[name] = Guess(rule, guess.confidence, 'moves ' + bone)
        elif head is not None and head in chain:
            jaw = any(w in reader.words[k][0] for k in chain[chain.index(head) + 1:] for w in JAW)
            out[name] = Guess('jaw' if jaw else 'cranium', 0.9, 'a bone of the face' if not jaw else 'part of the lower jaw, by its name')
        elif any(w in word for w in CAPE):
            out[name] = _cape(reader, next(k for k in chain if any(w in reader.words[k][0] for w in CAPE)), SURE)
        elif hips is not None and above == hips and not any(k in chain for k in legs) or above >= 0 and out[reader.names[above]].to == 'skirt':
            cloth = any(word.startswith(w) for w in SKIRT)
            out[name] = Guess('skirt', SURE if cloth else SHAPE, 'hangs from the hips' + (', and its name says so' if cloth else ''))
        elif chest is not None and chest in chain[:-1] and _hangs(reader, chain[chain.index(chest) + 1], chest):
            out[name] = _cape(reader, chain[chain.index(chest) + 1], SHAPE)
        else:
            out[name] = _beside(reader, i, side, spare, mine, rule_of, out, chest, head)
    return out


def _hangs(reader, top, chest):
    """Something that begins on the back and goes down without being a limb"""
    ends = reader.place[reader.beneath(top)]
    return len(ends) > 1 and ends[:, 2].min() < reader.place[chest, 2] - 0.3 * reader.size


def _cape(reader, first, confidence):
    """A cape that begins in the middle of the back can swing as a whole; the lappets of a robe go with back and thighs."""
    if reader.middle[first]:
        return Guess('swinging', confidence, 'a cape that begins in the middle of the back')
    return Guess('cape', confidence, 'a lappet of a robe')


def _beside(reader, i, side, spare, mine, rule_of, out, chest, head):
    """Helpers: a second arm, a sleeve, a knee pad, a second bone of the neck"""
    place, above, word = reader.place[i], reader.parents[i], reader.words[i][0]
    if above < 0:
        return Guess('waist' if chest is not None else 'pelvis', FOLLOWS, 'the root of the body')
    if head is not None and i in reader.chain(head) and chest is not None and chest in reader.chain(i):
        neck = next((k for k, (bone, _) in mine.items() if bone == 'cervical'), None)
        if neck is not None and neck in reader.chain(i):
            return Guess('neck', 0.8, 'between neck and head')
        return Guess('thoracic', 0.8, 'between chest and neck')
    limb = [k for k, (bone, _) in mine.items() if bone not in TRUNK and bone[0] == side]
    twin = [k for k in limb if reader.words[k][0] == word and reader.words[k][2] == reader.words[i][2] and reader.words[k][1] == reader.words[i][1]]
    if twin and spare:
        return Guess(out[reader.names[twin[0]]].to if reader.names[twin[0]] in out else rule_of(mine[twin[0]][0]), 0.9, 'a second %s, moves like %s' % (word, reader.names[twin[0]]))
    if above in mine or reader.names[above] in out:
        bone = mine[above][0] if above in mine else None
        if bone and bone[1:] in ('femurYZ', 'tibia') and np.linalg.norm(place - reader.place[above]) < 0.02 * reader.size and 'pad' in word:
            return Guess('knee_pad', 0.9, 'lies on the knee')
        if bone and bone[1:] in ('radius', 'radiusX') and side + 'hand' in {b for b, _ in mine.values()}:
            return Guess(side + 'radiusX', 0.8, 'a helper of the forearm')
        if bone == 'thoracic':
            return Guess('thoracic', 0.8, 'a helper of the chest')
        return Guess(out[reader.names[above]].to, 0.8 if bone and bone[1:] in ('talus', 'toes') else 0.5, 'goes with ' + reader.names[above])
    return Guess('thoracic', FOLLOWS, 'nothing else is near')


def differences(skeleton, bones, drives=None, follows=None):
    """Where a proposal differs from a table, for this skeleton: [(bone, what the table says, Guess)]"""
    if drives is None:
        drives, follows = propose(skeleton)
    out = []
    for bone, guess in drives.items():
        try:
            of = bones.of(bone, skeleton)
        except FormatError:
            of = ()
        said = [skeleton.names[i] for i in (of if isinstance(of, tuple) else (of,))]
        if said != guess.to and not (guess.confidence <= FOLLOWS and not said):
            out.append((bone, ', '.join(said) or 'nothing', guess))
    for name, guess in follows.items():
        try:
            said = bones.rule(name)[0]
        except FormatError:
            said = 'nothing'
        if said != guess.to:
            out.append((name, said, guess))
    return out


# ------------------------------------------------------------------------------------------------ profiles of the user
def file_name(name):
    return 'ja_map_%s.json' % name


def find(places, name):
    """The user's profile for a set: places are files or folders of them. -> path or None"""
    for place in places or ():
        path = os.path.join(place, file_name(name)) if os.path.isdir(place) else place
        if os.path.isfile(path) and (os.path.isdir(place) or _read(path).get('set') in (name, None)):
            return path
        if not os.path.exists(place):
            raise FormatError('%s: no such mapping' % place)
    return None


def _read(path):
    try:
        with open(path, encoding='utf-8') as file:
            data = json.load(file)
    except ValueError as error:
        raise FormatError('%s: a damaged mapping (%s)' % (path, error)) from None
    good = isinstance(data, dict) and data.get('version') == VERSION and all(isinstance(data.setdefault(k, {}), dict) for k in ('drives', 'follows'))
    text = lambda value: isinstance(value, str) or isinstance(value, list) and value and all(isinstance(v, str) for v in value)
    if not good or not all(map(text, data['drives'].values())) or not all(isinstance(v, str) for v in data['follows'].values()):
        raise FormatError(path + ': no mapping of this tool')
    return data


def load(places, name):
    """The table for a set: the one of the tool with what the user's profile changes"""
    path = find(places, name)
    if path is None:
        return Bones()
    data = _read(path)
    return Bones(None, data['drives'], data['follows'], path)


def save(folder, name, bones, found=None):
    """Writes a user's profile. found: the proposal, kept for the reader only. Never into the folder of the tool. -> path"""
    folder = os.path.abspath(folder)
    if os.path.normcase(os.path.realpath(folder)).startswith(os.path.normcase(os.path.realpath(os.path.dirname(PROFILES)))):
        raise FormatError('%s belongs to the tool; the mapping that comes with it stays as it is. Name another folder' % folder)
    data = {'version': VERSION, 'set': name, 'about': 'Changes to the mapping of tools/rots of NicJK, see docs/rots/JA_VERSIONS.md',
            'drives': {bone: names[0] if len(names) == 1 else names for bone, names in bones.drives.items()}, 'follows': bones.said}
    if found:
        data['found'] = {part: {bone: '%s (%.0f %%, %s)' % (' and '.join(guess.to) if isinstance(guess.to, list) else guess.to, 100 * guess.confidence, guess.why)
                                for bone, guess in guesses.items()} for part, guesses in zip(('drives', 'follows'), found)}
    os.makedirs(folder, exist_ok=True)
    path = os.path.join(folder, file_name(name))
    with open(path, 'w', encoding='utf-8') as file:
        json.dump(data, file, indent=1)
        file.write('\n')
    return path
