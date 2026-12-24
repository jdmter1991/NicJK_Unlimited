"""What the engine has to know about the animations of the fighters: the way over the ground, where blades and limbs are,
where the partner of a paired move stands, which sounds they make. Input of the compiler (xbe/compile.py).

Places are in units of the game, seen from the character: x forward, y left, z up, origin at the floor.

Files read here that no other module reads (little endian; "text" is u32 length and the characters):
  <hilt>.xbl_gin   u32 0x18, 12 bytes 0, u32 count, then {text, f32 0, radius, from[3], to[3]}: the capsules of a weapon
  <body>.xbl_cap   u32 0x18, u32 count, then {text name, text bone, f32 radius, 0, 0, from[3], to[3]}: capsules of limbs, each in
                   the space of its bone
  s_<class>.xbl_xml  u32 0x18, u32 count, then CharEvent_LoadSound {text, text} or CharEvent_Sequence {text name, u32 is an
                   animation, u32 events, events}; an event is {text kind, u32 frame, u32 at the start, u32 at the end, text sound,
                   for CharEvent_PlaySound u8, f32, f32}
"""
import re
import struct

import numpy as np

from . import attach, ban, bnm, native
from .common import FormatError
from .skeleton import REMOVE_TRANSLATION, Pose, Skeleton, track_matrices
from .xbe.compile import Clip, Track, cape_clip, layer_clips
from .xbe.variants import EXTRAS

COMMON = 'meshes\\chars\\common\\'
HIPS = 'root_g'
SOUND = 2                                          # ROTSCUE_SOUND
WEAPON_CALLS = {'178D80', '178DD0'}                # of the program: a swing of the weapon in the right hand begins or ends
HAND_CALL, LIMB_CALL, OBJECT_CALL = '2BC690', '17A730', '17A850'
WALKS_IN = 41                                      # the flag of a sequence whose clip counts from its own place (0x1F889A)
SLOTS = (bnm.RIGHT_HAND, bnm.LEFT_HAND, bnm.LOWER_RIGHT, bnm.LOWER_LEFT)


# --------------------------------------------------------------------------------------------------------------------- files
class _Reader:
    def __init__(self, data, name):
        self.data, self.name, self.at = data, name, 0

    def take(self, layout):
        values = struct.unpack_from('<' + layout, self.data, self.at)
        self.at += struct.calcsize('<' + layout)
        return values

    def text(self):
        length, = self.take('I')
        self.at += length
        return self.data[self.at - length:self.at].decode('latin1')

    def all_read(self):
        if self.at != len(self.data):
            raise FormatError('%s: %d bytes left' % (self.name, len(self.data) - self.at))


def _read(function):
    def reader(data, name):
        source = _Reader(data, name)
        try:
            result = function(source)
        except struct.error as error:
            raise FormatError('%s: %s' % (name, error)) from None
        source.all_read()
        return result
    return reader


@_read
def weapon_capsules(source):
    """[(radius, from, to)] along the blade of a weapon."""
    out = []
    for _ in range(source.take('I12xI')[1]):
        source.text()
        numbers = source.take('8f')
        out.append((numbers[1], numbers[2:5], numbers[5:8]))
    return out


def one_capsule(capsules):
    """Two blades at the ends of one hilt become one long capsule: the engine has one for each hand. All of it lies on the hilt's axis."""
    ends = [end for capsule in capsules for end in capsule[-2:]]
    return capsules[0][0], min(ends, key=lambda end: end[1]), max(ends, key=lambda end: end[1])


@_read
def limb_capsules(source):
    """{name of a limb in small letters: (bone, radius, from, to)}"""
    out = {}
    for _ in range(source.take('II')[1]):
        name, bone, numbers = source.text(), source.text(), source.take('9f')
        out[name.lower()] = bone, numbers[0], numbers[3:6], numbers[6:9]
    return out


@_read
def event_tree(source):
    """{(is an animation, name in small letters): [(frame, sound)]}. Only sounds that begin inside; those of the entry stand at 0."""
    out = {}
    for _ in range(source.take('II')[1]):
        kind = source.text()
        if kind == 'CharEvent_LoadSound':
            source.text(), source.text()
        elif kind == 'CharEvent_Sequence':
            name, (animation, count) = source.text().lower(), source.take('II')
            out[bool(animation), name] = [event for event in [_event(source) for _ in range(count)] if event]
        else:
            raise FormatError('%s: unknown entry %s' % (source.name, kind))
    return out


def _event(source):
    kind, (frame, at_start, at_end), sound = source.text(), source.take('III'), source.text()
    if kind == 'CharEvent_PlaySound':
        source.take('Bff')
    elif kind != 'CharEvent_StopSound':
        raise FormatError('%s: unknown event %s' % (source.name, kind))
    return (0 if at_start else frame, sound) if kind == 'CharEvent_PlaySound' and not at_end else None


# --------------------------------------------------------------------------------------------------------------------- places
def _seen(points, origin):
    """[ticks, 3] of the world -> seen from the character, axes of Jedi Academy."""
    own = np.einsum('ti,tij->tj', np.concatenate([points, np.ones((len(points), 1))], 1), np.linalg.inv(origin))
    return np.stack([own[:, 2], -own[:, 0], own[:, 1]], 1)


def _heading(matrices):
    return np.unwrap(np.arctan2(matrices[:, 2, 0], matrices[:, 2, 2]))


def way(animation, walks_in=False):
    """[(x, y, yaw)] for each tick, seen from the place at tick 0; None if the character stays there. walks_in: seen from the
    place of the animation, so that the first one counts too."""
    origin = track_matrices(animation.tracks[0], np.arange(animation.ticks, dtype=float))
    turn = _heading(origin)
    x, z = (origin[:, 3, i] - (0 if walks_in else origin[0, 3, i]) for i in (0, 2))
    c, s = np.cos(turn[0]), np.sin(turn[0])
    ahead, right, yaw = z * c + x * s, x * c - z * s, -np.degrees(turn - turn[0])
    if max(np.abs(ahead).max(), np.abs(right).max()) < 0.01 and np.abs(yaw).max() < 0.05:
        return None
    return [tuple(float(v) for v in place) for place in np.stack([ahead, -right, yaw], 1)]


def _hips(animation, names):
    """Height of the hips at each tick."""
    ticks = np.arange(animation.ticks, dtype=float)
    origin = track_matrices(animation.tracks[0], ticks)
    place = next((track.positions(ticks) for track in animation.tracks[1:] if names[track.bone].lower() == HIPS), None)
    height = origin[:, 3, 1] if place is None else np.einsum('ti,ti->t', place, origin[:, :3, 1]) + origin[:, 3, 1]
    return Track(Track.HIPS, 0, 0, [(float(value),) for value in height])


def _ends(matrices, origin, capsule):
    """Samples of a capsule that hangs on a moving thing."""
    ends = [np.einsum('i,tij->tj', np.append(end, 1.0), matrices)[:, :3] for end in capsule[-2:]]
    return np.concatenate([_seen(end, origin) for end in ends], 1).tolist()


class _Body:
    """The figure of a class: its skeleton, its weapons and how it holds them."""

    def __init__(self, game, key, records, names):
        info = native.BODIES[key]
        self.skeleton, self.names = Skeleton(native.body_mesh(game, key).bones), names
        self.records = native.body_bindings(game, key, records)
        self.clips = {native.short(clip).rsplit('/', 1)[-1]: clip for clip in self.records}
        self.weapons = []
        for hilt, _ in info.hilts:
            path = 'meshes\\weapons\\%s\\%s.xbl_gin' % (hilt, hilt)
            found = weapon_capsules(game.read(path), path)
            self.weapons.append(found[0] if len(found) == 1 else one_capsule(found))
        self.grips = {}
        path = 'meshes\\chars\\%s\\%s.xbl_gat' % (key, key)
        self.points = {p.name.lower(): p for p in attach.attachments(game.read(path), path)} if path in game.names(path) else {}

    def place(self, pose, name):
        """[ticks, 3]: where a bone or a point that hangs on one is, None if the body has no such thing."""
        point = self.points.get(name.lower())
        number = self.skeleton.index((point.bone if point else name).lower())
        if number < 0:
            return None
        return np.einsum('i,tij->tj', np.append(point.position if point else np.zeros(3), 1.0), pose.world[:, number])[:, :3]

    def pose(self, game, path):
        return Pose(self.skeleton, bnm.Animation(game.read(path), path), self.names, None, self.records.get(path))

    def hold(self, pose):
        """The usual grips, from the idle clip; for clips that do not say how the weapon is held."""
        for slot in SLOTS[:len(self.weapons)]:
            weapon, wrist = pose.weapon(slot), self.skeleton.index(native.WEAPONS[slot][1])
            if weapon is not None and wrist >= 0:
                self.grips[slot] = weapon[0] @ np.linalg.inv(pose.world[0, wrist])

    def weapon(self, pose, slot):
        """World matrices of a weapon, None if nobody knows them."""
        weapon = pose.weapon(slot)
        if slot not in self.grips:
            return weapon
        held = self.grips[slot] @ pose.world[:, self.skeleton.index(native.WEAPONS[slot][1])]
        if weapon is None or np.abs(weapon[:, 3, :3] - held[:, 3, :3]).max() > native.TOO_FAR:
            return held
        return weapon


# --------------------------------------------------------------------------------------------------------------- what is asked
class Wish:
    """What the sequences that play a clip want to know about it."""

    def __init__(self):
        self.hands, self.limbs, self.bones, self.walks_in = set(), set(), set(), False

    def add(self, sequence):
        self.walks_in |= WALKS_IN in sequence['flags']
        for item in sequence['events']:
            function, args = item.get('fn'), item.get('args', ())
            if function in WEAPON_CALLS:
                self.hands.add(0)
            elif function == HAND_CALL:
                self.hands.update([args[1]] if isinstance(args[1], int) else range(len(SLOTS)))
            elif function == LIMB_CALL and args[0][0] == 'limb' and args[1] is not False:
                self.limbs.add(args[0][1])
            elif function == OBJECT_CALL and args[1][0] == 'place':
                self.bones.add(args[1][1])


def _class_file(game, name):
    """The class's event tree and the capsules of its limbs."""
    path = COMMON + name.lower() + '.xbl_xml'
    source, texts = _Reader(game.read(path), path), []
    source.take('II')
    for _ in range(2):
        source.take('I')
        texts.append(source.text())
    tree, limbs = (re.sub(r'\.(\w+)$', r'.xbl_\1', text) for text in texts)
    return event_tree(game.read(tree), tree), limb_capsules(game.read(limbs), limbs)


class Baker:
    """Baker( game, program ).bake() -> {name of an animation in small letters: Clip}"""

    def __init__(self, game, program, say=lambda text: None):
        self.game, self.program, self.say, self.notes = game, program, say, []
        self.paths = {}
        for path in game.names('animation\\*.bnm'):
            self.paths.setdefault(path.rsplit('\\', 1)[-1][:-4].lower(), path)
        self.records, self.names = ban.animation_keys(game), bnm.BoneNames(game.text(bnm.BoneNames.PATH))
        self.clips = {}
        self.sunk = set()           # clips whose hips stay at one height, which is another one for each body

    def bake(self):
        sequences = {(name, one['slot']): one for one in self.program['sequences'] for name in one['classes']}
        # what several play is measured on the first one's body: the playable characters of the original come before its extras
        for name, info in sorted(self.program['classes'].items(), key=lambda pair: (pair[0] in EXTRAS, pair[1]['index'])):
            if info.get('playable'):
                self._class(name, info, sequences)
                self.say('%s, %d clips' % (name, len(self.clips)))
        for animation in layer_clips(self.program):
            if animation in self.paths and animation not in self.clips:
                self.clips[animation] = self._clip(None, self.paths[animation], Wish(), (), {})
        self._capes()
        return self.clips

    def _capes(self):
        """The animations of capes. They move nothing but the bones of the cape, so name and length are enough."""
        for info in self.program['classes'].values():
            for slot, _, _, animation in info.get('slots', ()):
                name = cape_clip(animation, info.get('capes', {}).get(str(slot)))
                if name in self.paths and name not in self.clips:
                    path = self.paths[name]
                    self.clips[name] = Clip(native.short(path), bnm.Animation(self.game.read(path), path).ticks)

    def _class(self, name, info, sequences):
        """All animations of a class that no class before it plays."""
        tree, limbs = _class_file(self.game, name)
        key = next(key for key, body in native.BODIES.items() if body.rules == name)
        body, wishes, sounds = _Body(self.game, key, self.records, self.names), {}, {}
        for slot, sequence, _, animation in info['slots']:
            animation = (animation or '').lower()
            path = body.clips.get(animation) or self.paths.get(animation)
            if path is None or animation in self.clips or (name, slot) not in sequences:
                continue
            wishes.setdefault((animation, path), Wish()).add(sequences[name, slot])
            sounds.setdefault(animation, set()).update(tree.get((False, sequence.lower()), ()), tree.get((True, animation), ()))
            if sequence == 'Idle':
                body.hold(body.pose(self.game, path))
        for (animation, path), wish in wishes.items():
            self.clips[animation] = self._clip(body, path, wish, sounds[animation], limbs)
        for _, _, _, animation in info['slots']:
            animation = (animation or '').lower()
            record = body.records.get(body.clips.get(animation) or self.paths.get(animation))
            if animation in self.sunk and record is not None and record.floor is not None:
                self.clips[animation].hips[name] = -record.floor

    def _clip(self, body, path, wish, sounds, limbs):
        name, animation = native.short(path), bnm.Animation(self.game.read(path), path)
        tracks = self._partner(path, animation)
        if wish.hands or wish.limbs or wish.bones:
            tracks += self._tracks(body, body.pose(self.game, path), wish, limbs, name)
        if animation.root_mode == REMOVE_TRANSLATION:
            self.sunk.add(name.rsplit('/', 1)[-1])
        elif body:
            tracks.append(_hips(animation, self.names))
        cues = sorted((frame, SOUND, sound) for frame, sound in sounds if frame < animation.ticks)
        return Clip(name, animation.ticks, way(animation, wish.walks_in), tracks, cues, wish.walks_in)

    def _tracks(self, body, pose, wish, limbs, name):
        tracks = []
        for hand in sorted(wish.hands):
            weapon = body.weapon(pose, SLOTS[hand]) if hand < len(body.weapons) else None
            if weapon is not None:
                capsule = body.weapons[hand]
                tracks.append(Track(Track.BLADE, hand, 0, _ends(weapon, pose.origin, capsule), capsule[0]))
        for limb in sorted(wish.limbs):
            bone, radius, start, end = limbs[limb.lower()]
            number = body.skeleton.index(bone.lower())
            if number < 0:
                self.notes.append('%s: this body has no %s' % (name, bone))
                continue
            tracks.append(Track(Track.LIMB, limb, 0, _ends(pose.world[:, number], pose.origin, (radius, start, end)), radius))
        for bone in sorted(wish.bones):
            places = body.place(pose, bone)
            if places is None:
                self.notes.append('%s: this body has no %s' % (name, bone))
            else:
                places = _seen(places, pose.origin)
                tracks.append(Track(Track.PLACE, bone, 0, np.concatenate([places, np.zeros((len(places), 1))], 1).tolist()))
        return tracks

    def _partner(self, path, animation):
        """Both halves of a paired move are made around the same origin (report 05, 6.7), so the partner's own way tells where
        they stand. The halves are called ..._gb... and ..._gr..., or ..._humangb... and ..._humangr..."""
        if 0 not in animation.auxiliary:    # the pulls of the grip are called like that too
            return []
        name = path.rsplit('\\', 1)[-1].lower()[:-4]
        for half in reversed(list(re.finditer(r'g[br](?=_|$)', name))):
            other = name[:half.end() - 1] + 'br'[half.group() == 'gb'] + name[half.end():]
            partner = self.paths.get(other) or self.paths.get(other.rstrip('_'))
            if partner:
                return [self._other_place(animation, bnm.Animation(self.game.read(partner), partner))]
        return []

    @staticmethod
    def _other_place(animation, partner):
        ticks = np.arange(min(animation.ticks, partner.ticks), dtype=float)
        mine, theirs = (track_matrices(one.tracks[0], ticks) for one in (animation, partner))
        between = theirs @ np.linalg.inv(mine)
        yaw = -np.degrees(np.arctan2(between[:, 2, 0], between[:, 2, 2]))
        return Track(Track.PARTNER, 0, 0, np.concatenate([_seen(theirs[:, 3, :3], mine), yaw[:, None]], 1).tolist())
