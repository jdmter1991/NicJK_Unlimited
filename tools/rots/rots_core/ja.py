"""The original characters as ordinary Jedi Academy player models: JA's skeleton, the game's meshes and moves.

Every fighter has a skeleton set of his own, an independent humanoid (docs/NICJK_ANIMREMAP.md). It starts with all frames of
the user's own Jedi Academy, so everything that is not replaced looks as ever; the game's clips follow. Its animation.cfg
gives them the names of Jedi Academy's moves as profiles/ja_moves.json says.

  models/players/_humanoid_rots_anakin/   _humanoid.gla, animation.cfg, animevents.cfg   (the set)
                                          clips.txt        where each clip of the game lies in the .gla
                                          rootmotion.cfg   the ways the game's code has to make, see ja_root.py
                                          hips.cfg         where the hips look in every frame, see ja_root.py
                                          rootway.txt      the complete way of every clip
  models/players/rots_anakin_ja/          model.glm, skins, icons, textures, sounds.cfg
  shaders/rots_anakin_ja.shader

ja_rest.py brings the bodies to JA's rest pose, ja_body.py makes the models, ja_clips.py the animations, ja_blend.py what
Jedi Academy plays between two strokes; ja_cape.py lets the capes swing, ja_floor.py puts bodies on the floor, ja_nicjk.py knows the moves of NicJK.
"""
import fnmatch
import os
import re
import zipfile

import numpy as np

from . import ban, bnm, coords, ghoul2, ja_blend, ja_body, ja_cape, ja_clips, ja_files, ja_floor, ja_gait, ja_map, ja_nicjk, ja_rest, ja_root, native, provenance, stx
from .common import FormatError
from .skeleton import LOCK_TO_GROUND, REMOVE_TRANSLATION, Pose, Skeleton

HUMANOID = 'models/players/_humanoid/'
STEP = 2                       # ticks from frame to frame: 30 frames a second
RATE = 30.4                    # what animation.cfg says for 30, because the engine rounds a frame up to whole milliseconds
MOST_FRAMES = 65535            # frame numbers of an animation.cfg have 16 bits
MOVES = ja_map.packaged('ja_moves.json')
for _plan in MOVES['sets'].values():               # a set with a base has all moves of that one except those it names
    if 'base' in _plan:
        _merged = {**MOVES['sets'][_plan['base']]['moves'], **_plan['moves']}
        _plan['moves'] = {_name: _entry for _name, _entry in _merged.items() if _entry}      # null: Jedi Academy's own frames
# {first word of a clip's name: the body for whose legs it was made}; all other clips were made for people
# Jedi Brute has its own rig. Its bind hip is 1.2 times the height of
# Anakin's. The Knight and Sentinel have the ordinary human leg length.
MADE_FOR = {'yoda': 'yoda', 'grievous': 'grievous', 'gbguard': 'grievous', 'jedib': 'jdbrute_b'}
PEOPLE = 'anakin'              # a body of the size of people
FARTHEST = 130.0               # units that a clip of a dwarf may take people


class JaBase:
    """Jedi Academy's own files, out of the assets*.pk3 of the user's base folder. Only read."""

    def __init__(self, folder, nicjk=None, maps=()):
        """nicjk: NicJK's japro-assets.pk3 or its folder; looked for beside `folder` when it is not given
        maps: files or folders with a user's own mappings of the bones (ja_map.py)"""
        self.folder, self.nicjk, self.maps = folder, ja_nicjk.find(folder, nicjk), list(maps)
        self._ledges, self.more_sources = None, {}
        self.archives = [zipfile.ZipFile(os.path.join(folder, name)) for name in sorted(os.listdir(folder), reverse=True)
                         if re.fullmatch(r'assets\d\.pk3', name.lower())]
        if not self.archives:
            raise FormatError('no assets0.pk3 to assets3.pk3 in ' + folder)
        self.where = {}
        for archive in self.archives:                  # the highest number wins, as in the engine
            for name in archive.namelist():
                self.where.setdefault(name.lower(), (archive, name))

    def read(self, name):
        if name.lower() not in self.where:
            raise FormatError('Jedi Academy has no ' + name)
        archive, stored = self.where[name.lower()]
        return archive.read(stored)

    def archive_of(self, name):
        return os.path.basename(self.where[name.lower()][0].filename)

    def text(self, name):
        return self.read(name).decode('latin1')

    def humanoid(self):
        return ja_rest.Humanoid(ghoul2.SkeletonFile.read(self.read(HUMANOID + '_humanoid.gla')))

    def ledges(self, humanoid):
        """The moves for climbing a ledge out of NicJK's pack, or None without it."""
        if self._ledges is None and self.nicjk:
            self._ledges = ja_nicjk.read(self.nicjk, humanoid.file, read_animations)
            with open(self.nicjk, 'rb') as file:
                self.more_sources[ja_nicjk.PACK] = provenance.digest(file.read()), ja_nicjk.PACK
        return self._ledges

    def close(self):
        for archive in self.archives:
            archive.close()


def read_animations(text):
    """animation.cfg: {name: (first, count, loop, rate)}; a name that comes twice keeps its first line, as in the game."""
    out = {}
    for line in text.splitlines():
        words = line.split('//')[0].split()
        if len(words) >= 5 and re.fullmatch(r'-?\d+', words[1]):
            out.setdefault(words[0], (int(words[1]), int(words[2]), int(words[3]), float(words[4])))
    return out


# ---------------------------------------------------------------------------------------------------------- one fighter
class Clip:
    """A clip on the humanoid.

    frames [n, bones, 7] u16    ground, air: its way and flight (ja_root.py)    kind: its class
    errors: ja_clips.Mover.compare    given: how far shoulders and hips gave way"""


def resize(pose, size):
    """Fits a clip to longer or shorter legs than those it was made for. The game stores how high the hips are and how far they go, both
    for the legs of its owner; on others the feet would hang in the air or slide. Where the engine locks a clip to the
    ground it did that already for this body, so its lowest bone stays at that height."""
    back, first = np.linalg.inv(pose.origin), pose.world[:, 0, 3]
    shift = (first[:, None] @ back)[:, 0, :3] * (size - 1)
    standing = pose.standing()
    lowest = standing[:, :, 3, 1].min()
    standing[:, :, 3, :3] += shift[:, None]
    if pose.animation.root_mode in (LOCK_TO_GROUND, REMOVE_TRANSLATION):
        standing[:, :, 3, 1] += lowest - standing[:, :, 3, 1].min()
    pose.origin[:, 3, :3] *= size
    pose.world[:] = standing @ pose.origin[:, None]


def enlarge(pose, size, legs):
    """Fits a clip of a dwarf to people. Two and a half times his leaps would be the leaps of a giant: what is higher than he
    stands stays as high as it was, and the way grows only to FARTHEST. legs: how high his hips are."""
    back, first = np.linalg.inv(pose.origin), pose.world[:, 0, 3]
    place = (first[:, None] @ back)[:, 0, :3]
    flat = first[:, [0, 2]]
    far = np.linalg.norm(flat - flat[0], axis=1).max()
    way = float(np.clip(FARTHEST / max(far, 0.01), 1, size))
    shift = place * (way - 1)
    shift[:, 1] = np.minimum(place[:, 1], 1.15 * legs) * (size - 1)
    standing = pose.standing()
    standing[:, :, 3, :3] += shift[:, None]
    pose.origin[:, 3, [0, 2]] *= way
    pose.world[:] = standing @ pose.origin[:, None]


class Fighter:
    """A skeleton set and what is needed to fill it."""

    def __init__(self, game, base, name, humanoid=None, bones=None, fit_arms=False):
        """bones: ja_map.Bones instead of those that the user's folders give"""
        self.game, self.base, self.name, self.plan = game, base, name, MOVES['sets'][name]
        self.humanoid = humanoid or base.humanoid()
        self.kyle = ghoul2.ModelFile(base.read('models/players/kyle/model.glm'))
        # a set without a body of its own holds the moves of "like", played by the skeleton of people: for any model of Jedi Academy
        self.like = self.plan.get('like', name)
        self.bodies = self.plan['bodies'] or [PEOPLE]
        self.own_joints = self.plan.get('own_joints', False)
        self.skeleton = Skeleton(native.body_mesh(game, self.bodies[0]).bones)
        self.bones = bones or ja_map.load(base.maps, name)
        if self.bones.changed:
            self.bones.check({bone.name for body in self.bodies for bone in native.body_mesh(game, body).bones}, self.humanoid.number)
        self.rest = ja_rest.Rest(self.skeleton, self.humanoid, self.own_joints, bones=self.bones)
        self.bone_names, keys = bnm.BoneNames(game.text(bnm.BoneNames.PATH)), ban.animation_keys(game)
        self.legs, self.records, self.paths = {}, {}, {}
        for body in self.plan.get('clips_of', self.bodies):
            for path, record in native.body_bindings(game, body, keys).items():
                self.records.setdefault(path, record)
                self.paths.setdefault(native.short(path).rsplit('/', 1)[-1], path)
        still = np.repeat(np.eye(3, 4)[None], len(self.humanoid.names), 0)
        points = dict(ja_body.tags(self.kyle, self.rest))
        self.hilts = {side: ghoul2.bolt_matrix(points['*%s_hand' % side], still) for side in 'rl'}
        grip_fit = None
        if fit_arms:
            if self.own_joints:
                raise ValueError("JA grip calibration requires the stock human joints")
            from . import ja_arms
            grip_fit = ja_arms.calibrate(self.humanoid.file, read_animations(base.text(HUMANOID + 'animation.cfg')), self.hilts)
        self.mover = ja_clips.Mover(self.rest, self.hilts, self._grips(), grip_fit)
        self.base_pose = self.humanoid.file.base.copy()
        self.base_pose[:, :, 3] = self.rest.joints
        self.clips, self.whole, self._flesh = {}, {}, None
        wearer = next((body for body in self.bodies if ja_cape.wears(Skeleton(native.body_mesh(game, body).bones))), None)
        self.cape = ja_cape.Cape(self, wearer) if wearer else None

    def path(self):
        return '%s_humanoid_rots_%s/_humanoid' % (native.PLAYERS, self.name)

    def pose(self, clip, ticks=None):
        if clip not in self.paths:
            raise FormatError('%s has no clip %s' % (self.name, clip))
        path = self.paths[clip]
        animation = bnm.Animation(self.game.read(path), path)
        pose = Pose(self.skeleton, animation, self.bone_names, np.arange(0, animation.ticks, STEP) if ticks is None else ticks, self.records[path])
        owner = MADE_FOR.get(clip.split('_')[0], PEOPLE)
        size = self._size(owner)
        if size > 1.5:
            enlarge(pose, size, self._hip(owner))
        elif size != 1:
            resize(pose, size)
        return pose

    def rest_of(self, skeleton):
        """Another body of the set in the rest pose, with its cape as it hangs"""
        rest = ja_rest.Rest(skeleton, self.humanoid, joints=(self.rest.joints, self.rest.scales), own_joints=self.own_joints, bones=self.bones)
        rest.drape = self.cape.drape_on(skeleton) if self.cape and ja_cape.wears(skeleton) else None
        return rest

    def _size(self, body):
        """How long the legs are against those of a body. All people count as equal."""
        mine = MADE_FOR.get(self.bodies[0], PEOPLE)
        if mine == body:
            return 1.0
        return self._hip(self.bodies[0]) / self._hip(body)

    def _hip(self, body):
        """How high the hips of a body are"""
        if body not in self.legs:
            skeleton = Skeleton(native.body_mesh(self.game, body).bones)
            self.legs[body] = coords.points(skeleton.bind[skeleton.index('hip_L_g'), 3, :3][None])[0, 2]
        return self.legs[body]

    def _grips(self):
        """How the hands hold their weapons in the fighter's stance."""
        pose = self.pose(self.plan['grip'], [0])
        mover = ja_clips.Mover(self.rest, self.hilts, {'r': np.eye(3, 4)})
        moves = mover.moves(pose)
        found = {side: ghoul2.multiply(ghoul2.invert(moves[0, self.rest.source[side + 'hand']]), weapon[0])
                 for side, weapon in mover.weapons(pose).items()}
        if 'r' not in found:
            raise FormatError('%s: %s says nothing about the right hand' % (self.name, self.plan['grip']))
        return found

    def convert(self, clip, low=False):
        """A clip on the humanoid. low: without the height of its flights, for moves that the controller lifts."""
        if (clip, low) not in self.clips:
            self.clips[clip, low] = self._converted(clip, low)
        return self.clips[clip, low]

    def fine(self, clip, low, first, end):
        """[2 * (end - first) + 1, bones, 3, 4]: a piece of a clip with every tick of the original. A quick blade turns by 50 degrees and
        more from one picture of `convert` to the next, and what it does between the two cannot be guessed."""
        if (clip, low) not in self.whole:
            self.whole[clip, low] = self._converted(clip, low, np.arange(0, STEP * len(self.convert(clip, low).frames) - 1)).final
        return self.whole[clip, low][STEP * first:STEP * end + 1]

    def _converted(self, clip, low, ticks=None):
        pose, out = self.pose(clip, ticks), Clip()
        moves = self.mover.moves(pose)
        track = ja_root.way(pose)
        height = lambda bone, point: moves[:, bone][:, 2, :3] @ self.rest.bind[point] + moves[:, bone][:, 2, 3]
        lowest = np.minimum(*(height(self.rest.source[side + 'talus'], self.rest.toe[side]) for side in 'lr'))
        hands = [height(bone, bone) for bone in (self.rest.source[name] for name in ('lhand', 'rhand', 'cranium'))]
        lowest = np.minimum(lowest, np.minimum.reduce(hands) - 2)
        hips = moves[:, self.rest.source['pelvis']] @ np.append(self.rest.carry['pelvis'].point, 1)
        out.air = ja_root.flight(hips[:, 2], lowest)
        out.ground, out.name, out.low, out.ticks = track, clip, low, pose.animation.ticks
        out.kind = ja_root.classify(track, out.air)
        stay = None
        if out.kind == 'bones':
            stay = ja_root.matrices(track * [1, 1, 0, 1])
        elif low:
            stay = ja_root.matrices(np.stack([0 * out.air, 0 * out.air, -out.air, 0 * out.air], 1))
        moves, weapons = self.mover.moves(pose, stay), self.mover.weapons(pose, stay)
        final = self.mover.final(moves, weapons)
        if self.cape:
            out.cape = self.cape.dress(clip, pose.ticks, final, None if out.kind == 'bones' else track)
        out.given = dict(self.mover.given)
        out.frames = ghoul2.pack_frames(self.humanoid.parents, final)
        out.final = self.unpacked(out.frames)
        out.errors = self.mover.compare(moves, weapons, out.final)
        out.hands = ''.join(sorted(weapons))
        return out

    def flesh(self):
        """The first body of the set, for places on the floor"""
        self._flesh = self._flesh or ja_floor.Flesh(self.game, self.bodies[0], self.rest)
        return self._flesh

    def unpacked(self, frames):
        return ghoul2.SkeletonFile('', self.humanoid.names, self.humanoid.parents, self.base_pose, frames).final()

    def stock(self, frames=None):
        """The humanoid's own frames for this fighter: [frames, bones, 7] u16"""
        packed = self.humanoid.file.packed
        return self.on_joints(packed if frames is None else packed[frames])

    def on_joints(self, packed):
        """Frames of the humanoid on the joints of this fighter"""
        file = self.humanoid.file
        if not self.own_joints:
            return packed
        whole = self.humanoid if packed is file.packed else ja_rest.Humanoid(
            ghoul2.SkeletonFile(file.name, file.names, file.parents, file.base, packed, file.scale, file.flags))
        return ja_rest.stock_frames(whole, self.rest.joints, self.rest.scales)

    # ------------------------------------------------------------------------------------------------------- the moves
    def moves(self):
        """{name of Jedi Academy: entry of ja_moves.json}"""
        return self.plan['moves']

    def wanted(self):
        """[(clip, low)] all clips of the set: those with a name and everything of the fighter's own."""
        named = {(entry['clip'], bool(entry.get('lifted'))) for entry in self.moves().values()}
        own = {(clip, False) for clip, path in self.paths.items()
               if any(fnmatch.fnmatchcase(clip, pattern) for pattern in self.plan['own']) and not fnmatch.fnmatchcase(clip, '*facialanim*')
               and not clip.endswith('_ck')}
        return sorted(named | own)


def piece(entry, clip):
    """First and last frame of an entry in its clip (both are played)."""
    last = len(clip.frames) - 1
    if entry.get('loop'):
        last -= 1                                      # the last picture of a loop is its first one again
    first, end = entry.get('from', 0) // STEP, min(entry.get('to', 1 << 20) // STEP, last)
    if not 0 <= first <= end:
        raise FormatError('%s: ticks %s to %s of %d' % (clip.name, entry.get('from'), entry.get('to'), clip.ticks))
    return first, end


def animation_line(name, entry, clip, at, stock):
    """The line of a move. stock: (first, count, loop, rate) in Jedi Academy. Whatever does not loop is played over the
    length it has in Jedi Academy; the rate says the same for everyone who reads the file himself."""
    first, end = piece(entry, clip)
    count = end - first + 1
    if entry.get('loop'):
        rate = RATE * entry.get('speed', 1)
    elif entry.get('free') or not stock or not stock[3]:
        rate = RATE
    else:
        rate = count / (stock[1] / abs(stock[3]))
    if entry.get('back'):
        rate = -rate
    return '%-32s %6d %5d %4d %8.2f' % (name, at + first, count, 0 if entry.get('loop') else -1, rate)


def footsteps(fighter, clip, first, end, loop):
    """[(frame from first on, 'l' or 'r')]: where a foot comes down in a piece of a clip. A foot that
    only trembles on the ground makes one step."""
    out, mover, number = [], fighter.mover, fighter.humanoid.number
    for side, _ in ja_rest.SIDES:
        points, _ = mover.soles[side]
        carry = fighter.rest.carry[side + 'talus']
        final = clip.final[first:end + 1, number[side + 'talus']]
        low = np.stack([(final[:, 2, :3] @ carry.places(p[None])[0] + final[:, 2, 3] + native.FLOOR) for p in points[:2]]).min(0)
        down = low < 0.8
        before = np.roll(down, 1) if loop else np.concatenate([[True], down[:-1]])
        steps = np.flatnonzero(down & ~before)
        out += [(int(f), side) for f, last in zip(steps, np.concatenate([[-99], steps])) if f - last > 4]
    return sorted(out)


def animation_events(text, fighter, pieces, stock, counts={}):
    """animevents.cfg with the frames of the moves that changed. pieces: {name: (entry, clip, first, end)}
    The feet of a landing or a get-up are heard where they come down in the clip; if they stand all the time, where Jedi
    Academy has the sound. counts: {name: pictures} of the moves that have not as many as their piece"""
    out, depth, steps_done, own = [], 0, set(), {}

    def steps(entry, clip, first, end):
        if entry.get('steps') and entry.get('loop') and not fighter.own_joints:
            low = ja_gait.feet(fighter.humanoid.file, clip.final[first:end + 1])
            if entry.get('physics') and ja_gait.high_leap(low):
                # Yoda's converted approach and retreat are a series of jumps.
                # Preserve actual landings, including two on the same foot.
                return footsteps(fighter, clip, first, end, True)
            return ja_gait.contacts(low)
        # Shared walk cycles above key both directions to one physical frame.
        # Other mappings, including reversed landings, retain playback order.
        found = footsteps(fighter, clip, first, end, entry.get('loop'))
        if entry.get('back'):
            return [(end - first - frame, side) for frame, side in found]
        return found

    at = lambda name, frame, last: int(round(frame / max(last, 1) * (counts[name] - 1))) if name in counts else frame
    for line in text.splitlines():
        words = line.split('//')[0].split()
        name = words[0] if words else ''
        if len(words) > 2 and words[1].startswith('AEV_') and name in pieces and name in stock:
            entry, clip, first, end = pieces[name]
            if words[1] == 'AEV_FOOTSTEP' and end > first:
                if (depth, name) not in own:
                    steps_done.add(name)
                    own[depth, name] = steps(entry, clip, first, end)
                    out += ['\t%s AEV_FOOTSTEP %d footstep_%s 0' % (name, at(name, frame, end - first), side) for frame, side in sorted(own[depth, name])]
                if own[depth, name]:
                    continue
            count = max(stock[name][1] - 1, 1)
            frame = at(name, round(min(int(words[2]), count) / count * (end - first)), end - first)
            out.append('\t%s %s %d %s' % (name, words[1], frame, ' '.join(words[3:])))
            continue
        if len(words) > 2 and words[1].startswith('AEV_') and name in counts and name in stock:       # fitted to its neighbours
            out.append('\t%s %s %d %s' % (name, words[1], at(name, min(int(words[2]), stock[name][1] - 1), stock[name][1] - 1), ' '.join(words[3:])))
            continue
        if line.strip() == '}' and depth and 'LOWEREVENTS' in out[depth - 1]:
            for name, (entry, clip, first, end) in pieces.items():
                if entry.get('steps') and name not in steps_done:
                    steps_done.add(name)
                    for frame, side in steps(entry, clip, first, end):
                        out.append('\t%s AEV_FOOTSTEP %d footstep_%s 0' % (name, at(name, frame, end - first), side))
        if line.strip() == '{':
            depth = len(out)
        out.append(line.rstrip())
    return '\n'.join(out) + '\n'


def numbers_line(name, first, count, loop, rate):
    return '%-32s %6d %5d %4d %8.2f' % (name, first, count, loop, rate)


FLOW = 60.0                    # pictures a second of the moves with the lightsaber
SWORDPLAY = re.compile(r'BOTH_[A-Z][1-7]_(?!SPECIAL|STAB|SOUL|KICK|FATAL)[SBTLRF_0-9]')

FINE = re.compile(r'BOTH_A[1-7]_[TBLR_]+$')      # the strokes; what comes before and after them: ja_blend.from_the_stance


def pictures(name, line):
    """How many pictures a move with the lightsaber gets. line: its (first, count, loop, rate) in Jedi Academy, whose game goes
    on to the next move one picture before the end, except after a return to the stance (BG_SaberMoveTime)"""
    _, count, _, rate = line
    seconds = (count if name[5] == 'R' else max(count - 1, 1)) / abs(rate)
    return max(int(round(seconds * FLOW)) + 1, 3)


def default_moves(profile, choices):
    """Select JA replacements without removing source clips from the picker."""
    own_run = profile in ('yoda', 'yoda_k', 'yoda_people', 'serra', 'serra_people', 'grievous', 'grievous_k')
    own_dual = profile in ('serra', 'serra_people', 'grievous', 'grievous_k')

    def replace(slot):
        if slot in ('BOTH_SABERDESANN_STANCE', 'BOTH_SABERTAVION_STANCE', 'BOTH_SABERSTAFF_STANCE'):
            return False
        if slot == 'BOTH_SABERDUAL_STANCE':
            return own_dual
        if slot.startswith('BOTH_RUN'):
            return own_run
        return True

    return {slot: choice for slot, choice in choices.items() if replace(slot)}


def build_set(fighter, write, progress=print):
    """Writes the skeleton set. Returns {name: (entry, clip, first, end)}, places of the clips and lines for the report."""
    text = fighter.base.text(HUMANOID + 'animation.cfg')
    stock, moves = read_animations(text), default_moves(fighter.name, fighter.moves())
    packed, places, at = [fighter.stock()], {}, len(fighter.humanoid.file.packed)
    if fighter.cape:
        progress('%s: the cape in the frames of Jedi Academy' % fighter.name)
        packed[0] = fighter.cape.stock(packed[0], stock)
    ja_floor.lift_stock(fighter, packed[0], stock)
    chosen = fighter.wanted()
    for number, key in enumerate(chosen):
        if number % 100 == 0:
            progress('%s: clip %d of %d' % (fighter.name, number, len(chosen)))
        fighter.convert(*key)
        places[key] = at
        at += len(fighter.clips[key].frames)
    pieces = {name: (entry, fighter.clips[clip_key(entry)]) + piece(entry, fighter.clips[clip_key(entry)]) for name, entry in moves.items()}
    for lying in sorted({clip_key(entry) for name, entry in moves.items() if ja_floor.LYING.match(name)}):
        ja_floor.lift_lying(fighter, fighter.clips[lying])
    if not fighter.plan.get('own_joints'):
        for goes in sorted({clip_key(entry) for entry in moves.values()
                            if entry.get('loop') and entry.get('steps') and entry['clip'].startswith('jedib_')}):
            ja_gait.center_walk(fighter, fighter.clips[goes])
        for goes in sorted({clip_key(entry) for entry in moves.values() if entry.get('loop')}):
            ja_floor.tilt_blades(fighter, fighter.clips[goes])
    packed += [fighter.clips[key].frames for key in chosen]
    lines, ways = ['// written by tools/rots of NicJK: Jedi Academy\'s own animations, some of them replaced', ''], []

    def more(name, frames, count, loop, rate, first=0):
        """A move with frames of its own, behind all others"""
        nonlocal at
        lines.append(numbers_line(name, at + first, count, loop, rate))
        packed.append(frames)
        at += len(frames)
    beside = ja_blend.Neighbours(fighter, stock, {name: value[:2] for name, value in pieces.items()}, piece, packed[0])
    fitted, timed = ja_blend.from_the_stance(beside)

    counts = {}

    def flow(name, frames, back=False):
        """The frames of a move with the lightsaber at FLOW pictures a second, on curves through the pictures of the original, which
        are as few as 19 a second where a move is shown slowly; the game itself goes straight from one to the next"""
        if name not in stock or not stock[name][3] or not SWORDPLAY.match(name) or len(frames) < 3:
            return frames[::-1] if back else frames
        frames = frames[::-1] if back else frames
        counts[name] = max(pictures(name, stock[name]), len(frames))
        made = beside.joiner.curved(fighter.unpacked(frames), np.linspace(0, len(frames) - 1, counts[name]))
        return ghoul2.pack_frames(fighter.humanoid.parents, made)

    def smooth(name, frames, final, rate):
        """Frames of a move with the lightsaber without jolts; frames, if there are none"""
        if fighter.plan.get('own_joints') or not re.match(r'BOTH_[ASRT]\d_', name):
            return frames
        made = beside.joiner.soften(final if frames is None else fighter.unpacked(frames), 1 / abs(rate))
        return frames if made is None else ghoul2.pack_frames(fighter.humanoid.parents, made)
    for name, entry in moves.items():
        clip, first, end = pieces[name][1:]
        line = animation_line(name, entry, clip, places[clip_key(entry)], stock.get(name))
        put_down = ja_floor.standing(fighter, clip.final[first:end + 1]) if ja_floor.POSE.match(name) else None
        if put_down is not None:
            more(name, ghoul2.pack_frames(fighter.humanoid.parents, put_down), end - first + 1, -1, float(line.split()[4]))
            continue
        taken = in_the_bones(entry, clip, first, end)
        if taken is not None:
            count, loop, rate = line.split()[2:5]
            more(name, ghoul2.pack_frames(fighter.humanoid.parents, taken), int(count), int(loop), float(rate))
            ways += root_entry(name, entry, clip, first, end)
            continue
        rate = float(line.split()[4])
        final, given = clip.final[first:end + 1], fitted.get(name)
        if given is not None:
            rate *= len(given) / (end - first + 1)
        elif FINE.match(name) and not entry.get('loop') and end > first:
            final = fighter.fine(entry['clip'], bool(entry.get('lifted')), first, end)
            rate *= len(final) / (end - first + 1)
        frames = smooth(name, given, final, rate) if not entry.get('loop') else None
        if frames is None and name in stock and SWORDPLAY.match(name) and end - first > 1 and not entry.get('loop') and not entry.get('free'):
            frames = ghoul2.pack_frames(fighter.humanoid.parents, final)
        if frames is not None:
            count, loop, rate = line.split()[2:5]
            count, rate = int(count), float(rate)
            if name not in fitted or not entry.get('back'):
                frames = flow(name, frames, bool(entry.get('back')))
                rate = abs(rate) if entry.get('back') else rate
            more(name, frames, len(frames), int(loop), rate * len(frames) / count)
        else:
            lines.append(line)
        ways += root_entry(name, entry, clip, first, end, timed.get(name))
    joined = ja_blend.between(beside)
    if joined:
        lines += ['', '// Jedi Academy\'s own, fitted to the moves before and after them']
    for name, frames, (_, count, loop, rate) in joined:
        made = flow(name, smooth(name, frames, None, rate))
        more(name, made, len(made), loop, abs(rate) * len(made) / count)
    written = {line.split()[0]: line for line in lines if line.startswith('BOTH_')}
    lines += ['', '// as in Jedi Academy']
    lines += ['%-32s %6d %5d %4d %8g' % ((name,) + values) for name, values in stock.items() if name not in written]
    lines += ['', '// moves of NicJK']
    lines += list(nicjk_lines(stock, written))
    ledges = fighter.base.ledges(fighter.humanoid)
    if ledges and 'box' not in fighter.plan:           # the engine hangs everybody up as high as a grown man
        start = at
        climbs = fighter.on_joints(ledges.packed)
        packed.append(fighter.cape.stock(climbs, ledges.moves) if fighter.cape else climbs)
        at += len(ledges.packed)
        lines += [numbers_line(name, start + first, count, loop, rate) for name, (first, count, loop, rate) in ledges.moves.items()]
    if at > MOST_FRAMES:
        raise FormatError('%s: %d frames; animation.cfg can name %d' % (fighter.name, at, MOST_FRAMES))
    folder = fighter.path().rsplit('/', 1)[0]
    file = fighter.humanoid.file
    data = ghoul2.SkeletonFile(fighter.path(), file.names, file.parents, fighter.base_pose, np.concatenate(packed), file.scale,
                               [flag | ghoul2.TURN_AT_JOINT for flag in file.flags]).write()
    write(fighter.path() + '.gla', data)
    write(folder + '/animation.cfg', ('\n'.join(lines) + '\n').encode())
    write(folder + '/animevents.cfg', animation_events(fighter.base.text(HUMANOID + 'animevents.cfg'), fighter, pieces, stock, counts).encode())
    listed = [('%s%s' % (clip, '_lifted' if low else ''), places[clip, low], fighter.clips[clip, low]) for clip, low in chosen]
    write(folder + '/clips.txt', ('\n'.join(['// name of the clip, first frame, frames, length in ticks (60 a second)', 'step %d' % STEP]
                                            + ['%s %d %d %d' % (name, first, len(c.frames), c.ticks) for name, first, c in listed]) + '\n').encode())
    pelvis = fighter.humanoid.number['pelvis']
    hips = np.concatenate([fighter.unpacked(some[i:i + 4000])[:, pelvis, :, :3] for some in packed for i in range(0, len(some), 4000)])
    looks = ja_root.looks(hips)
    spins = [name for name, (first, count, _, _) in read_animations('\n'.join(lines)).items()
             if name in moves and re.match(r'BOTH_[ASRT][1-7]_', name) and ja_root.spun(looks[first:first + max(count, 1)])]
    write(folder + '/rootmotion.cfg', ja_root.table(ways, 'yoda' in fighter.name, spins).encode())
    write(folder + '/hips.cfg', ja_root.hips(hips).encode())
    write(folder + '/rootway.txt', ja_root.side_file([(name, c.kind, c.ground, c.air) for name, _, c in listed if not c.low]).encode())
    return pieces, places, '%s: %d frames (%d of Jedi Academy), %d clips, %d moves replaced, %d fitted between them, %d ways, %.1f MB%s' % (
        fighter.name, at, len(file.packed), len(chosen), len(pieces), len(joined), len(ways), len(data) / 1e6,
        '' if ledges else '\n  no %s of NicJK was found, so the moves for ledges are missing; name it with --nicjk' % ja_nicjk.PACK)


def clip_key(entry):
    """Name of a converted clip in Fighter.clips"""
    return entry['clip'], bool(entry.get('lifted'))


def nicjk_lines(stock, written):
    """Lines for the names that only NicJK knows and that mean a move of Jedi Academy. written: {name: line} of the fighter"""
    for name, (like, last) in ja_nicjk.ALIKE.items():
        if like in written:
            first, count, loop, rate = (float(word) for word in written[like].split()[1:5])
        elif like in stock:
            first, count, loop, rate = stock[like]
        else:
            continue
        yield numbers_line(name, *((first + (count - 1 if rate > 0 else 0), 1, 1, 30) if last else (first, count, loop, rate)))


def in_the_bones(entry, clip, first, end):
    """The final frames of a move whose way stays in the bones, all of it or a part ("way" in ja_moves.json), None for all others."""
    if not entry.get('way') or clip.kind in ('place', 'bones'):
        return None
    if entry['way'] == 'home':
        track = ja_root.homeward(ja_root.from_start(clip.ground[first:end + 1]))
    else:                                              # 'turn', from the start of the clip: how he lies then fits to how he fell
        track = ja_root.from_start(clip.ground)[first:end + 1] * [0, 0, 0, 1]
    return ja_root.carried(clip.final[first:end + 1], track)


def root_entry(name, entry, clip, first, end, times=None):
    """[the entry of rootmotion.cfg] for a move, or [] where the bones do it all.
    times: which moment of the piece each picture shows, if they do not follow evenly"""
    if clip.kind in ('place', 'bones') or entry.get('way') == 'home' or entry.get('loop') and entry.get('back') or end - first < 2:
        return []
    track = clip.ground[first:end + 1].copy()
    if clip.low:
        track[:, 2] += clip.air[first:end + 1]
    if times is not None:
        track = np.stack([np.interp(times, np.arange(len(track)), column) for column in track.T], 1)
    track = ja_root.from_start(track)
    if entry.get('back'):
        track = ja_root.from_start(track[::-1])
    track[:, 3] = 0                                    # where a player looks is his own business
    parts = ja_root.parts_of(track)
    if not parts:
        return []
    return [(name, track, parts, bool(entry.get('physics')), clip.name)]


# --------------------------------------------------------------------------------------------------------------- export
def build_model(fighter, body, write, lod=None):
    """Writes a player model on the set. Returns a line for the report."""
    game, folder = fighter.game, '%srots_%s_ja' % (native.PLAYERS, body)
    skeleton = Skeleton(native.body_mesh(game, body).bones)
    rest = fighter.rest_of(skeleton)
    materials = native.Materials(game)
    data, skins = ja_body.build(game, body, rest, fighter.kyle, fighter.path(), materials, folder)
    data = lod(data) if lod else data
    model, info = ghoul2.ModelFile(data), native.BODIES[body]
    write(folder + '/model.glm', data)
    portrait = native.portrait_of(body, materials)
    for name, text in skins.items():
        write('%s/model_%s.skin' % (folder, name), text.encode())
        write('%s/icon_%s.png' % (folder, name), portrait)
    write(folder + '/sounds.cfg', ('%s\n%s\n' % (info.voice, 'f' if body == 'serra' else 'm')).encode())
    native.finish(write, 'rots_%s_ja' % body, materials)
    ja_files.write_all(body, write, fighter.plan.get('box', 1))
    return '  %s: %d surfaces, triangles %s' % (body, len(model.surfaces), ' / '.join(
        str(sum(len(s.lods[level].triangles) for s in model.surfaces if not s.flags)) for level in range(len(model.surfaces[0].lods))))


def export(game, base, write, bodies=None, lod=None, progress=print, options=None, sets=None):
    """write(path, bytes) gets every file. lod: makes the lower levels of detail of a .glm. Returns lines for a report.
    sets: names of sets to be written without a body, for models of Jedi Academy; with neither bodies nor sets everything is written
    options: what the user chose, for provenance.py"""
    everything = bodies is None and sets is None
    report, recorded, hilts = [], provenance.Recorder(game, write, 'ja', options or {}, base), []
    with recorded.common():
        humanoid = base.humanoid()
    for name, plan in MOVES['sets'].items():
        mine = [body for body in plan['bodies'] if everything or body in (bodies or ())]
        if not (mine or everything or name in (sets or ())):
            continue
        with recorded('%s_humanoid_rots_%s/' % (native.PLAYERS, name)) as writing:
            fighter = Fighter(game, base, name, humanoid)
            report.append(build_set(fighter, writing, progress)[2])
        if fighter.bones.changed:
            report.append('  with the bones as in ' + (fighter.bones.path or 'the mapping of the window'))
        for body in mine:
            with recorded('%srots_%s_ja/' % (native.PLAYERS, body), bones=dict(drives=fighter.bones.drives, follows=fighter.bones.said)) as writing:
                report.append(build_model(fighter, body, writing, lod))
        hilts += mine
        if mine and 'box' in plan:                              # Jedi Academy gives every player a box of 64 units
            report += ['  modelscale.cfg of the server needs: rots_%s_ja 1.0 %s   (height of his box and his eyes)' % (body, plan['box']) for body in mine]
    return report + native.export_hilts(game, hilts, recorded)
