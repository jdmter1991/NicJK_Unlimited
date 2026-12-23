"""Which bone of a Jedi Academy skeleton belongs to which bone of a skeleton of the game.

Every source bone gets a part of the body, called after the bone of Jedi Academy's humanoid (profiles/port_parts.json), and the
part says the bone of the game. The parts come from the names first, then from the place in the tree; what is left follows its
nearest ancestor that has a part. Any line can be set by hand and kept in a profile."""
import json
import os
import re

import numpy as np

from .common import FormatError

HERE = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'profiles')
SIDES = (('l', 'L', 1.0), ('r', 'R', -1.0))            # letter in Jedi Academy's names, in the game's, sign of X
PROFILE_VERSION = 1
EXACT, WORD, LATE, PLACE, FOLLOWS, BY_HAND = 1.0, 0.9, 0.75, 0.6, 0.3, 1.0
TRUNK = ('lower_lumbar', 'upper_lumbar', 'thoracic')
TRUNK_HEIGHTS = (0.27, 0.52, 0.76)                     # where these three lie between the hips and the neck of the humanoid


class Table:
    """profiles/port_parts.json with both sides written out."""

    def __init__(self, path=None):
        with open(path or os.path.join(HERE, 'port_parts.json'), encoding='utf8') as handle:
            data = json.load(handle)
        self.to, self.also, self.words, self.late, self.side = {}, {}, {}, {}, {}
        for name, entry in data['parts'].items():
            for part, small, large in self._sides(name):
                fill = lambda texts: [t.replace('{S}', large) for t in texts]
                self.to[part], self.also[part] = fill(entry['to']), fill(entry.get('also', ()))
                self.words[part], self.late[part], self.side[part] = entry['words'], entry.get('late', []), small
        self.fingers = {name: entry['words'] for name, entry in data['fingers'].items()}
        for name, entry in data['fingers'].items():
            for small, large, _ in SIDES:
                for joint in '12':
                    part = '%s_%s_j%s' % (small, name, joint)
                    self.to[part] = [t.replace('{S}', large).replace('{n}', joint) for t in entry['to']]
                    self.also[part], self.words[part], self.late[part], self.side[part] = [], [], [], small
        self.digits, self.same, self.noise = data['digits'], data['same'], set(data['noise'])
        self.trunk, self.needed, self.wished = set(data['trunk']), data['needed'], data['wished']
        self.known = {part.lower(): part for part in self.to}

    @staticmethod
    def _sides(name):
        if '{s}' not in name:
            return [(name, '', '')]
        return [(name.replace('{s}', small), small, large) for small, large, _ in SIDES]


class Line:
    """One source bone: name, part (or None), confidence 0..1, why. to: bone of the game set by hand, or None."""

    def __init__(self, name, part=None, confidence=0.0, why='', to=None):
        self.name, self.part, self.confidence, self.why, self.to = name, part, confidence, why, to


# ----------------------------------------------------------------------------------------------------- reading of names
def split_name(name, table):
    """'Left_Thumb_02' -> ('l', 'thumb', '02'). The side is '' where the name has none."""
    tokens = [t.lower() for t in re.findall(r'[A-Z]?[a-z]+|[A-Z]+(?![a-z])|\d+', name)]
    side = ''
    for word, small in (('left', 'l'), ('right', 'r'), ('l', 'l'), ('r', 'r')):
        if word in tokens and not side:
            side = small
            tokens.remove(word)
    letters = [t for t in tokens if t.isalpha() and t not in table.noise]
    digits = ''.join(t for t in tokens if t.isdigit())
    word = ''.join(letters)
    if not side and word[:1] in ('l', 'r') and word[1:] in _all_words(table):
        side, word = word[0], word[1:]
    return side, word, digits


def _all_words(table):
    if not hasattr(table, 'all_words'):
        table.all_words = {w for words in list(table.words.values()) + list(table.fingers.values()) for w in words}
    return table.all_words


# ------------------------------------------------------------------------------------------------------------- mapping
def assign(names, parents, base, table=None):
    """[Line] for the bones of a skeleton. base [n, 3, 4]."""
    table = table or Table()
    lines = [Line(name) for name in names]
    parts, places = {}, np.asarray(base)[:, :, 3]

    def take(i, part, confidence, why):
        lines[i].part, lines[i].confidence, lines[i].why = part, confidence, why
        parts.setdefault(part, i)
    for i, name in enumerate(names):
        low = name.lower()
        digit = re.match(r'^([lr])_(d\d)_j(\d)$', low)
        if low in table.known:
            take(i, table.known[low], EXACT, 'the same name as in the humanoid')
        elif low in table.same:
            take(i, table.same[low], WORD, 'a helper of ' + table.same[low])
        elif digit and digit.group(2) in table.digits:
            joint = '1' if digit.group(3) == '1' else '2'
            take(i, '%s_%s_j%s' % (digit.group(1), table.digits[digit.group(2)], joint), WORD, 'a finger of the older humanoid')
    read = [split_name(name, table) for name in names]
    for i, (side, word, digits) in enumerate(read):       # "Wrist_Bone" below "Right_Forearm" is the right wrist
        if not side and word in _all_words(table) and parents[i] >= 0 and table.side.get(word) is None:
            read[i] = _side_above(parents, read, i), word, digits
        elif any(word in words for words in table.fingers.values()):       # a "Left_Thumb" that hangs on the right hand is a right one
            read[i] = _side_above(parents, read, i) or side, word, digits
    for kind, confidence in ((table.words, WORD), (table.late, LATE)):
        for part in table.to:
            for i, (side, word, _) in enumerate(read):
                if lines[i].part is None and side == table.side[part] and word in kind[part] and (part not in parts or kind is table.words):
                    take(i, part, confidence, 'by its name')
    _fingers(names, parents, read, lines, take, table)
    _trunk(parents, read, places, lines, parts, take, table)
    _followers(names, parents, places, lines, parts)
    question(lines, base)
    return lines


def _side_above(parents, read, i):
    while parents[i] >= 0:
        i = parents[i]
        if read[i][0]:
            return read[i][0]
    return ''


def _depth(parents, i):
    depth = 0
    while parents[i] >= 0 and depth < len(parents):
        i, depth = parents[i], depth + 1
    return depth


def _fingers(names, parents, read, lines, take, table):
    """The first joint of a finger is j1, everything beyond it j2."""
    for small, _, _ in SIDES:
        for finger, words in table.fingers.items():
            for word in words:
                chain = sorted((i for i, (side, w, _) in enumerate(read) if side == small and w == word and lines[i].part is None),
                               key=lambda i: (_depth(parents, i), names[i].lower()))
                for number, i in enumerate(chain):
                    take(i, '%s_%s_j%d' % (small, finger, min(number, 1) + 1), WORD, 'joint %d of a finger' % (number + 1))


def _trunk(parents, read, places, lines, parts, take, table):
    """Bones between hips and neck without a known name: by their height."""
    thighs = [parts[p] for p in ('lfemurYZ', 'rfemurYZ') if p in parts]
    top = parts.get('cervical', parts.get('cranium'))
    if len(thighs) < 2 or top is None:
        return
    hips = places[thighs].mean(0)
    axis = places[top] - hips
    length = axis @ axis
    if length < 1e-6:
        return
    for i, (side, word, _) in enumerate(read):
        if lines[i].part is None and not side and word in table.trunk:
            height = float((places[i] - hips) @ axis / length)
            if height < 0.12:
                part = 'pelvis'
            else:
                part = TRUNK[int(np.argmin([abs(height - h) for h in TRUNK_HEIGHTS]))]
            take(i, part, PLACE, 'by its height in the trunk')


def _followers(names, parents, places, lines, parts):
    """What has no part moves with its nearest ancestor that has one, or else with the nearest bone."""
    owners = {i: line for i, line in enumerate(lines) if line.part}
    for i, line in enumerate(lines):
        if line.part or not owners:
            continue
        above = parents[i]
        while above >= 0 and above not in owners:
            above = parents[above]
        if above >= 0:
            line.part, line.why = owners[above].part, 'follows its parent ' + names[above]
        elif any(_below(parents, k, i) for k in owners):
            line.part, line.why = 'pelvis', 'the root of the body'
        else:
            near = min(owners, key=lambda k: float(np.linalg.norm(places[k] - places[i])))
            line.part, line.why = owners[near].part, 'follows the nearest bone ' + names[near]
        line.confidence = FOLLOWS


def _below(parents, i, wanted):
    while i >= 0 and i != wanted:
        i = parents[i]
    return i == wanted


def joints(lines, base):
    """{part: place of its joint}: from the bone that has the part most surely."""
    out, sure = {}, {}
    for i, line in enumerate(lines):
        if line.part and line.confidence > FOLLOWS and line.confidence > sure.get(line.part, 0):
            out[line.part], sure[line.part] = np.asarray(base)[i, :, 3], line.confidence
    return out


def doubts(joint):
    """{part: why its joint cannot be right}. A name can mislead: the bones have to lie as in an upright body."""
    out = {}
    if 'lfemurYZ' not in joint or 'rfemurYZ' not in joint:
        return out
    hips = (joint['lfemurYZ'] + joint['rfemurYZ']) / 2
    top = joint.get('cranium', joint.get('lhumerus', hips))
    size = float(np.linalg.norm(top - hips))
    for part in ('cranium', 'cervical', 'lhumerus', 'rhumerus'):
        if part in joint and joint[part][2] < hips[2] + 0.3 * size:
            out[part] = 'does not lie above the hips'
    for side, _, sign in SIDES:
        for part in ('humerus', 'radius', 'hand', 'femurYZ', 'tibia', 'talus'):
            if side + part in joint and sign * (joint[side + part] - hips)[0] < -0.02 * size:
                out[side + part] = 'lies on the other side of the body'
        for upper, lower in (('femurYZ', 'tibia'), ('tibia', 'talus'), ('humerus', 'radius'), ('radius', 'hand')):
            if side + upper in joint and side + lower in joint:
                if np.linalg.norm(joint[side + upper] - joint[side + lower]) < 0.02 * size:
                    out[side + lower] = 'lies on the same place as the joint before it'
                elif lower in ('tibia', 'talus') and joint[side + lower][2] > joint[side + upper][2]:
                    out[side + lower] = 'lies above the joint before it'
    return out


def question(lines, base):
    """Takes confidence from the lines whose joint lies wrong. -> doubts()"""
    found = doubts(joints(lines, base))
    for line in lines:
        if line.part in found and line.why != 'set by hand' and line.confidence > FOLLOWS:
            line.confidence, line.why = FOLLOWS + 0.1, '%s, but it %s' % (line.why, found[line.part])
    return found


# ------------------------------------------------------------------------------------------------------------ profiles
def correct(lines, changes, table, rig_bones):
    """changes: {source bone: part of the body or bone of the game}; rig_bones: Target.own_names()"""
    numbers = {line.name.lower(): line for line in lines}
    bones = {b.lower(): own for b, own in rig_bones.items()}
    for name, wanted in changes.items():
        line = numbers.get(name.lower())
        if line is None:
            raise FormatError('the model has no bone "%s"' % name)
        if wanted.lower() in table.known:
            line.part, line.to = table.known[wanted.lower()], None
        elif wanted.lower() in bones:
            line.to = bones[wanted.lower()]
            line.part = next((p for p, to in table.to.items() if to[0].lower() == line.to.lower()), line.part)
        else:
            raise FormatError('"%s" is neither a part of the body nor a bone of the skeleton' % wanted)
        line.confidence, line.why = BY_HAND, 'set by hand'
    return lines


def profile_name(bones_id, rig):
    return 'port_map_%s_%s.json' % (bones_id, rig)


def find_profile(folders, bones_id, rig):
    """The first profile for this pair in the given folders and in those that come with the tool, or None."""
    for folder in [f for f in folders if f] + [HERE]:
        path = os.path.join(folder, profile_name(bones_id, rig))
        if os.path.isfile(path):
            return path
    return None


def read_profile(path):
    try:
        with open(path, encoding='utf8') as handle:
            data = json.load(handle)
    except ValueError as error:
        raise FormatError('%s: a damaged profile (%s)' % (path, error)) from None
    if not isinstance(data, dict) or data.get('version') != PROFILE_VERSION or not isinstance(data.get('bones'), dict) \
            or not all(isinstance(to, str) for to in data['bones'].values()) or not isinstance(data.setdefault('settings', {}), dict):
        raise FormatError(path + ': no profile of this tool')
    return data


def write_profile(path, bones_id, rig, lines, settings=None):
    """Only what was set by hand is kept as such; the other lines are written for the reader."""
    data = {'version': PROFILE_VERSION, 'source': bones_id, 'rig': rig,
            'bones': {line.name: line.to or line.part for line in lines if line.why == 'set by hand'},
            'automatic': {line.name: [line.part, line.confidence] for line in lines if line.why != 'set by hand'},
            'settings': settings or {}}
    with open(path, 'w', encoding='utf8') as handle:
        json.dump(data, handle, indent=1)
        handle.write('\n')


_WORDS = {'pelvis': 'the hips', 'cranium': 'the head', 'cervical': 'the neck', 'clavical': 'collar bone', 'humerus': 'upper arm', 'radius': 'forearm',
          'hand': 'hand', 'femurYZ': 'thigh', 'tibia': 'shin', 'talus': 'foot', 'tarsal': 'toes'}


def name_of(part):
    """'lhumerus' -> 'the left upper arm'"""
    if part in _WORDS:
        return _WORDS[part]
    side = {'l': 'left', 'r': 'right'}.get(part[:1])
    return 'the %s %s' % (side, _WORDS[part[1:]]) if side and part[1:] in _WORDS else part


def missing(lines, table):
    """Parts of the body without a bone that the skeleton of a fighter cannot do without."""
    sure = {line.part for line in lines if line.confidence > FOLLOWS}
    return [part for part in table.needed if part not in sure]
