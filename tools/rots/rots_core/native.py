"""The original characters as Jedi Academy models: original skeletons, original animations, original meshes.

Bodies whose bones agree share one skeleton file with all their animations (a rig). Where the resting place of a moving
bone differs between bodies (Dooku's head, Vader's skirt) the rig holds a copy of that bone for the body.

In a rig every animation stands on the spot and looks forward. The way over the ground and the turns of the whole
character are left out; the combat code moves the player with them.

  models/players/rots_rig_human/  rots_rig_human.gla, animation.cfg, clips.txt, behavior.beh  (the rig)
  models/players/rots_dooku/      model.glm, skins, textures, behavior.beh, rots.cfg, sounds.cfg
  models/weapons2/rots_dooku/     saber_w.glm, texture
  ext_data/npcs/rots_dooku.npc    the character as an NPC, enemy or friend
  scripts/rots_dooku.bot          the character as a bot
  ext_data/sabers/, shaders/, gfx/rots/shine_*.png
"""
import io
import os

import numpy as np
from PIL import Image

from . import attach, ban, bnm, coords, ghoul2, msh, provenance, stx
from .bnm import LEFT_HAND, LOWER_LEFT, LOWER_RIGHT, RIGHT_HAND
from .common import FormatError
from .skeleton import Pose, Skeleton

PLAYERS = 'models/players/'
FLOOR = 24.0                   # the origin of a Jedi Academy player lies so far above the floor
SAME_PLACE, SAME_TURN = 0.02, 0.0005      # bones that rest closer together than this count as one bone
TOO_FAR = 400                  # a weapon this far from its hand (units of the game) is broken data
WEAPONS = {RIGHT_HAND: ('weapon_R', 'wrist_R_g'), LEFT_HAND: ('weapon_L', 'wrist_L_g'),
           LOWER_RIGHT: ('weapon_B_R', 'wrist_B_R_g'), LOWER_LEFT: ('weapon_B_L', 'wrist_B_L_g')}
LONGEST_NAME = 63              # letters in the name of a shader
MOST_FRAMES = 99999            # G2API_SetBoneAnim takes no higher frame
TWO_SIDED = 0x20               # flag of a part of a mesh; every cape has it (inferred, not seen in the original's code)


class Rig:
    """bodies share the skeleton. grips: the clip from which a hand takes its hold where a clip says nothing."""

    def __init__(self, name, bodies, grips, stand_ins):
        self.name, self.bodies, self.grips, self.stand_ins = 'rots_rig_' + name, bodies, grips, stand_ins


class Body:
    """rules: name of the character's class in the original. hilts: (mesh of the hilt, colour) for each hand."""

    def __init__(self, title, rules, hilts, voice, stand_in):
        self.title, self.rules, self.hilts, self.voice, self.stand_in = title, rules, hilts, voice, stand_in


PORTRAITS = {'obi': 'obiwan01', 'obiold': 'oldobi01', 'obiduel': 'obiwan01', 'obicloak': 'obiwan01', 'dooku': 'dooku01', 'mace': 'mace01',
             'cin': 'cin01', 'darthvader': 'vader01', 'serra': 'serra01', 'yoda': 'unlock_yoda01', 'grievous': 'grievous01'}

# Lightsabers that the game does not have, with the hilt of the game that stands in for them until a finer one is there (hilts.py)
MESHES = {'lsaberchancellor': 'lsaberanakin'}

# Pictures that hold more than a face: (picture, left edge, size)
BUSTS = {'palpatine_grey': ('interfc\\front_end\\s_selduel_palpatinebust.stx', 48, 128)}

BODIES = {
    'anakin': Body('Anakin Skywalker', 'Anakin', [('lsaberanakin', 'blue')], 'jaden_male', 'jedi_hm'),
    'anakinduel': Body('Anakin Skywalker (Mustafar)', 'Anakin', [('lsaberanakinduel', 'blue')], 'jaden_male', 'jedi_hm'),
    'anakincloak': Body('Anakin Skywalker (hood)', 'Anakin', [('lsaberanakin', 'blue')], 'jaden_male', 'jedi_hm'),
    'anakinhooddown': Body('Anakin Skywalker (cloak)', 'Anakin', [('lsaberanakin', 'blue')], 'jaden_male', 'jedi_hm'),
    'obi': Body('Obi-Wan Kenobi', 'Obiwan', [('lsaberobi', 'blue')], 'kyle', 'kyle'),
    'obiduel': Body('Obi-Wan Kenobi (Mustafar)', 'Obiwan', [('lsaberobiduel', 'blue')], 'kyle', 'kyle'),
    'obicloak': Body('Obi-Wan Kenobi (cloak)', 'Obiwan', [('lsaberobi', 'blue')], 'kyle', 'kyle'),
    'obiold': Body('Ben Kenobi', 'OldObiwan', [('lsaberobiduel', 'blue')], 'kyle', 'kyle'),
    'dooku': Body('Count Dooku', 'Dooku', [('lsaberdooku', 'red')], 'rax', 'rax_joris'),
    'mace': Body('Mace Windu', 'Mace', [('lsabermace', 'purple')], 'kyle', 'kyle'),
    'cin': Body('Cin Drallig', 'CinDrallig', [('lsaberobi', 'green')], 'luke', 'luke'),
    'palpatine_grey': Body('Chancellor Palpatine', 'Chancellor', [('lsaberchancellor', 'red')], 'rax', 'rax_joris'),     # his class: xbe/variants.py
    'darthvader': Body('Darth Vader', 'Vader', [('lsaberanakin', 'red')], 'cultist1', 'desann'),
    'serra': Body('Serra Keto', 'Serra', [('lsaberknight', 'green')] * 2, 'jaden_fmle', 'jedi_hf'),
    'yoda': Body('Yoda', 'Yoda', [('lsaberyoda', 'green')], 'luke', 'luke'),
    'grievous': Body('General Grievous', 'Grievous', [('lsaberknight', 'green'), ('lsaberknight', 'blue')] * 2,
                     'cultist1', 'desann'),
    # those the computer plays in the original; each has a class of its own there, and no picture
    'jdknight_a': Body('Jedi Knight', 'JediKnight', [('lsaberobi', 'blue')], 'jaden_male', 'jedi_hm'),
    'jdknight_b': Body('Jedi Knight (second)', 'JediKnight', [('lsaberobi', 'blue')], 'jaden_male', 'jedi_hm'),
    'jdsniper': Body('Jedi Sentinel', 'jdsniper', [('lsabersniper', 'green')], 'jaden_male', 'jedi_hm'),
    'padwfem': Body('Jedi Padawan', 'PadwFem', [('lsaberanakin', 'green')], 'jaden_fmle', 'jedi_hf'),
    'jdbrute_b': Body('Jedi Brute', 'JDBrute', [('lsaberjdbrute', 'green')], 'kyle', 'kyle'),
    'grievbguard': Body('MagnaGuard', 'GrievBGuard', [('grievousbgstaff', 'purple')], 'cultist1', 'desann'),
}

# Jedi Academy's own names for the few animations other code asks for (previews, a client without ROTS support ...).
# Each group of names takes the first clip that the rig has.
_STAND_INS = (
    ('BOTH_STAND1 BOTH_STAND2 BOTH_STAND3 BOTH_STAND4 BOTH_STAND1IDLE1 BOTH_STAND2IDLE1 BOTH_SABERFAST_STANCE '
     'BOTH_SABERSLOW_STANCE BOTH_SABERDUAL_STANCE BOTH_SABERSTAFF_STANCE BOTH_CROUCH1 BOTH_CROUCH1IDLE BOTH_SWIM_IDLE1', 'idle', 1),
    ('BOTH_WALK1 BOTH_WALK2 BOTH_WALK_DUAL BOTH_WALK_STAFF BOTH_CROUCH1WALK', 'walk', 1),
    ('BOTH_WALKBACK1 BOTH_WALKBACK2 BOTH_WALKBACK_DUAL BOTH_WALKBACK_STAFF BOTH_CROUCH1WALKBACK', 'walk', -1),
    ('BOTH_RUN1 BOTH_RUN2 BOTH_RUN_DUAL BOTH_RUN_STAFF BOTH_RUNSTRAFE_LEFT1 BOTH_RUNSTRAFE_RIGHT1 BOTH_SWIMFORWARD', 'run', 1),
    ('BOTH_RUNBACK1 BOTH_RUNBACK2 BOTH_RUNBACK_DUAL BOTH_RUNBACK_STAFF', 'run', -1),
    ('BOTH_JUMP1 BOTH_JUMPBACK1 BOTH_JUMPLEFT1 BOTH_JUMPRIGHT1 BOTH_FORCEJUMP1', 'jump', 0),
    ('BOTH_INAIR1 BOTH_INAIRBACK1 BOTH_INAIRLEFT1 BOTH_INAIRRIGHT1 BOTH_FORCEINAIR1', 'fall', 1),
    ('BOTH_LAND1 BOTH_LANDBACK1 BOTH_LANDLEFT1 BOTH_LANDRIGHT1 BOTH_FORCELAND1', 'land', 0),
    ('BOTH_PAIN1 BOTH_PAIN2 BOTH_PAIN3', 'pain', 0),
    ('BOTH_KNOCKDOWN1 BOTH_KNOCKDOWN2 BOTH_KNOCKDOWN3 BOTH_DEATH1 BOTH_DEATH2 BOTH_DEATH3 BOTH_DEATHBACKWARD1 '
     'BOTH_DEATHFORWARD1', 'death', 0),
    ('BOTH_GETUP1 BOTH_GETUP2 BOTH_GETUP3', 'getup', 0),
    ('BOTH_DEAD1 BOTH_DEAD2 BOTH_DEAD3 BOTH_DEADBACKWARD1 BOTH_DEADFORWARD1', 'death', None),       # its last frame
)

# Whose animations a body plays besides its own. The Chancellor never fights in the game; what he shares with the others has the
# same heights to the last digit, so theirs hold for him.
LENDERS = {'palpatine_grey': ('cin', 'anakin', 'dooku', 'obi', 'mace', 'obiold', 'darthvader')}

RIGS = (
    Rig('human', ('anakinduel', 'anakin', 'anakincloak', 'anakinhooddown', 'obiduel', 'obi', 'obicloak', 'obiold', 'dooku', 'mace',
                  'cin', 'darthvader'),
        {RIGHT_HAND: 'anakin_nav_idle_combat'},
        dict(idle='anakin_nav_idle_combat', walk='anakin_nav_walk', run='anakin_nav_run_loop', jump='anakin_nav_jump_in',
             fall='anakin_nav_fall_loop', land='anakin_nav_jump_out', pain='anakin_hitre1_f', death='anakin_death_quick_b',
             getup='anakin_nav_onback_flipup')),
    # other proportions than the rest: on the skeleton above he would need 18 bones more, which all of them would carry
    Rig('chancellor', ('palpatine_grey',), {RIGHT_HAND: 'anakin_nav_idle_combat'},
        dict(idle='anakin_nav_idle_combat', walk='anakin_nav_walk', run='anakin_nav_run_loop', jump='anakin_nav_jump_in',
             fall='anakin_nav_fall_loop', land='anakin_nav_jump_out', pain='anakin_hitre1_f', death='anakin_death_quick_b',
             getup='anakin_nav_onback_flipup')),
    Rig('female', ('serra',), {RIGHT_HAND: 'serra_nav_altidle', LEFT_HAND: 'serra_nav_altidle'},
        dict(idle='serra_nav_altidle', walk='serra_nav_walk', run='serra_nav_run', jump='anakin_nav_jump_in',
             fall='anakin_nav_fall_loop', land='anakin_nav_jump_out', pain='anakin_hitre1_f', death='anakin_death_quick_b',
             getup='anakin_nav_onback_flipup')),
    Rig('yoda', ('yoda',), {RIGHT_HAND: 'yoda_nav_idle'},
        dict(idle='yoda_nav_idle', walk='yoda_nav_stalkf', run='yoda_nav_run', jump='anakin_nav_jump_in', fall='yoda_nav_fall_loop',
             land='yoda_nav_jump_out', pain='anakin_hitre1_f', death='anakin_death_quick_b', getup='anakin_nav_onback_flipup')),
    Rig('grievous', ('grievous',), dict.fromkeys((RIGHT_HAND, LEFT_HAND, LOWER_RIGHT, LOWER_LEFT), 'grievous_nav_combatidle'),
        dict(idle='grievous_nav_combatidle', walk='grievous_nav_walk', run='grievous_nav_run', jump='grievous_nav_jump_in',
             fall='grievous_nav_fall_loop', land='grievous_nav_jump_out', pain='anakin_hitre1_f', death='anakin_death_quick_b',
             getup='anakin_nav_onback_flipup')),
    # the Jedi of the computer have few bones: no fingers, no face
    Rig('knight', ('jdknight_a', 'jdknight_b', 'jdsniper'), {RIGHT_HAND: 'jedik_nav_idle'},
        dict(idle='jedik_nav_idle', walk='jedik_nav_walk', run='obi_nav_run2', jump='anakin_nav_jump_in', fall='anakin_nav_fall_loop',
             land='anakin_nav_jump_out', pain='anakin_hitre1_f', death='anakin_death_quick_b', getup='anakin_nav_onback_flipup')),
    Rig('padawan', ('padwfem',), {RIGHT_HAND: 'jedip_nav_idle'},
        dict(idle='jedip_nav_idle', walk='jedip_nav_walk', run='serra_nav_run', jump='anakin_nav_jump_in', fall='anakin_nav_fall_loop',
             land='anakin_nav_jump_out', pain='anakin_hitre1_f', death='anakin_death_quick_b', getup='anakin_nav_onback_flipup')),
    Rig('brute', ('jdbrute_b',), {RIGHT_HAND: 'jedib_nav_idle'},
        dict(idle='jedib_nav_idle', walk='jedib_nav_walk', run='jedib_nav_run', jump='anakin_nav_jump_in', fall='anakin_nav_fall_loop',
             land='anakin_nav_jump_out', pain='anakin_hitre1_f', death='jedib_death_quick_b', getup='jedib_kd_b_getup_v1')),
    Rig('guard', ('grievbguard',), {RIGHT_HAND: 'gbguard_nav_combatidle'},
        dict(idle='gbguard_nav_combatidle', walk='gbguard_nav_walk', run='gbguard_nav_run', jump='gbguard_nav_jump_launch',
             fall='gbguard_nav_jump_inair', land='gbguard_nav_jump_land', pain='anakin_hitre1_f', death='gbguard_kd_b_hitground_v1',
             getup='gbguard_kd_b_getup_v1')),
)


def body_mesh(game, body):
    path = 'meshes\\chars\\%s\\%s.msh' % (body, body)
    return msh.MeshFile(game.read(path), path).models[0]


def draw_portrait(body, materials, size=128, finer=3):
    """A picture of the head and shoulders, drawn from the model: for those whom the original's menu does not show."""
    game, folder, edge = materials.game, 'meshes\\chars\\' + body, size * finer
    mesh_file = body_mesh(game, body)
    skeleton = Skeleton(mesh_file.bones)
    head = skeleton.bind[skeleton.index('head_g'), 3, :3]
    centre, span = head + [0, 1.0, 0], head[1] * 0.27         # what is seen, in the units of the original
    turn = np.radians(25.0)
    side, front = np.array([np.cos(turn), 0, -np.sin(turn)]), np.array([np.sin(turn), 0, np.cos(turn)])
    picture = np.zeros((edge, edge, 3)) + np.linspace(46, 14, edge)[:, None, None]
    depth = np.full((edge, edge), -1e9)
    for mesh in mesh_file.meshes:
        for group in () if mesh.is_shadow else mesh.groups:
            layers = [layer for layer in group.layers if layer.texture]
            triangles = np.asarray(group.triangles())
            if not len(triangles) or not layers:
                continue
            texture = materials.picture(_resource(folder, layers[0].texture)).astype(float)
            places, uvs = np.asarray(group.positions) - centre, np.asarray(group.uvs)
            light = np.clip(np.asarray(group.normals) @ (0.55 * front - 0.45 * side + [0, 0.6, 0]), 0, 1) * 0.75 + 0.45
            x, y, z = (places @ side / span + 0.5) * edge, (0.5 - places[:, 1] / span) * edge, places @ front
            for a, b, c in triangles:
                left, right = int(max(min(x[a], x[b], x[c]), 0)), int(min(max(x[a], x[b], x[c]) + 1, edge))
                top, bottom = int(max(min(y[a], y[b], y[c]), 0)), int(min(max(y[a], y[b], y[c]) + 1, edge))
                area = (x[b] - x[a]) * (y[c] - y[a]) - (x[c] - x[a]) * (y[b] - y[a])
                if left >= right or top >= bottom or abs(area) < 1e-9:
                    continue
                row, column = np.mgrid[top:bottom, left:right]
                second = ((column + 0.5 - x[a]) * (y[c] - y[a]) - (x[c] - x[a]) * (row + 0.5 - y[a])) / area
                third = ((x[b] - x[a]) * (row + 0.5 - y[a]) - (column + 0.5 - x[a]) * (y[b] - y[a])) / area
                parts = np.stack([1 - second - third, second, third], -1)
                far = parts @ z[[a, b, c]]
                spot = parts @ uvs[[a, b, c]] % 1.0
                colour = texture[(spot[..., 1] * texture.shape[0]).astype(int) % texture.shape[0],
                                 (spot[..., 0] * texture.shape[1]).astype(int) % texture.shape[1]]
                seen = (parts >= -1e-6).all(-1) & (far > depth[top:bottom, left:right])
                depth[top:bottom, left:right][seen] = far[seen]
                picture[top:bottom, left:right][seen] = (colour[..., :3] * (parts @ light[[a, b, c]])[..., None])[seen]
    out = io.BytesIO()
    Image.fromarray(np.clip(picture, 0, 255).astype(np.uint8)).resize((size, size), Image.LANCZOS).save(out, 'PNG')
    return out.getvalue()


def portrait_of(body, materials):
    """The picture for the menu, as bytes of a .png"""
    if body not in BUSTS and body not in PORTRAITS and not body.startswith('anakin'):
        return draw_portrait(body, materials)
    if body not in BUSTS:
        return stx.png(materials.picture('interfc\\hud_b\\hud_face_%s.stx' % PORTRAITS.get(body, 'anakin01')))
    path, left, size = BUSTS[body]
    picture = Image.open(io.BytesIO(stx.png(materials.picture(path)))).convert('RGBA').crop((left, 0, left + size, size))
    out = io.BytesIO()
    Image.alpha_composite(Image.new('RGBA', picture.size, (0, 0, 0, 255)), picture).convert('RGB').save(out, 'PNG')
    return out.getvalue()


def body_bindings(game, body, keys):
    """{name of a clip: its record} for the animations this body may play."""
    path = 'meshes\\chars\\%s\\%s.ban' % (body, body)
    records = ban.BindingFile(game.read(path), path)
    out = {clip: record for clip, record in zip(records.resolve(keys), records.records) if clip}
    for other in LENDERS.get(body, ()):
        for clip, record in body_bindings(game, other, keys).items():
            out.setdefault(clip, record)
    return out


def short(clip):
    """animation\\anakin\\anakin_nav_walk.bnm -> anakin/anakin_nav_walk"""
    return clip[len('animation\\'):-len('.bnm')].replace('\\', '/').lower()


# ----------------------------------------------------------------------------------------------------------------- rigs
def _rigid(matrices):
    """The same places with pure turns. A few keys of the game are up to half a percent too long, which a .gla cannot hold."""
    turns = matrices[..., :3, :3]
    off = np.abs(np.einsum('...ij,...kj->...ik', turns, turns) - np.eye(3)).max((-2, -1)) > 1e-4
    if not off.any():
        return matrices
    out = matrices.copy()
    u, _, v = np.linalg.svd(turns[off])
    out[off, :3, :3] = u @ v
    return out


class RigSkeleton:
    """The bones of several bodies in one skeleton.

    bones      Skeleton with the bones of the game (without root and weapons)
    names      the bones of the .gla: model_root, the bones of the game, the weapons
    numbers    {body: number in the .gla for each bone of its mesh}"""

    def __init__(self, rig, skeletons):
        names, sources, parents, binds, self.numbers = [], [], [], [], {}
        for body, skeleton in skeletons.items():
            mine = []
            for i, name in enumerate(skeleton.names):
                parent = mine[skeleton.parents[i]] if skeleton.parents[i] >= 0 else -1
                same = [n for n, source in enumerate(sources) if source.lower() == name.lower() and parents[n] == parent]
                near = [n for n in same if self._rests_there(skeleton, i, binds, n, parent)]
                if name.lower().startswith('f_') and same:
                    near = same            # a face plays the clips of its own body only, see clip_frames
                if not near:
                    near = [len(names)]
                    taken = any(source.lower() == name.lower() for source in sources)
                    names.append(name + '_' + body if taken else name)
                    sources.append(name)
                    parents.append(parent)
                    binds.append(skeleton.bind[i])
                mine.append(near[0])
            self.numbers[body] = [n + 1 for n in mine]
        self.bones, self.skeletons = Skeleton.merged(sources, parents, binds), skeletons
        self.names = ['model_root'] + names
        self.parents = [-1] + [p + 1 for p in parents]
        self.hands = []
        for slot in sorted(rig.grips):
            name, hand = WEAPONS[slot]
            self.hands.append((slot, self.bones.index(hand)))
            self.parents.append(self.names.index(names[self.bones.index(hand)]))
            self.names.append(name)
        self.grips = {}
        if len(self.names) > 256:
            raise FormatError('%s: %d bones' % (rig.name, len(self.names)))

    @staticmethod
    def _rests_there(skeleton, i, binds, n, parent):
        rest = binds[n] if parent < 0 else binds[n] @ np.linalg.inv(binds[parent])
        gap = np.abs(rest - skeleton.rest[i])
        return gap[3].max() < SAME_PLACE and gap[:3].max() < SAME_TURN

    def set_grip(self, slot, pose):
        hand = dict(self.hands)[slot]
        weapon = pose.weapon(slot)
        if weapon is None:
            raise FormatError('%s says nothing about hand %d' % (pose.animation.name, slot))
        self.grips[slot] = _rigid(weapon[0] @ np.linalg.inv(pose.world[0, hand]))

    def base(self):
        """[bones, 3, 4] of the .gla"""
        binds = [np.eye(4)] + list(self.bones.bind) + [self.grips[slot] @ self.bones.bind[hand] for slot, hand in self.hands]
        return ghoul2.from_rows(coords.matrices(np.stack(binds)))

    def frames(self, pose, face=None):
        """The packed frames of a pose. face: (numbers, pose) with bones that follow another skeleton."""
        back = np.linalg.inv(pose.origin)
        moves = self.bones.inverse_bind[None] @ _rigid(pose.world)
        if face:
            body, other = face
            for i, number in enumerate(self.numbers[body]):
                if other.skeleton.names[i].lower().startswith('f_'):
                    moves[:, number - 1] = other.skeleton.inverse_bind[i] @ _rigid(other.world[:, i])
        weapons = []
        for slot, hand in self.hands:
            weapon, held = pose.weapon(slot), self.grips[slot] @ pose.world[:, hand]
            # in grievous_grapplechain_gb the two lower sabers are 800 to 1200 units away: they stay in their hands
            if weapon is None or np.abs(weapon[:, 3, :3] - held[:, 3, :3]).max() > TOO_FAR:
                weapon = held
            weapon = _rigid(weapon)
            weapons.append(np.linalg.inv(self.grips[slot] @ self.bones.bind[hand]) @ weapon)
        moves = np.concatenate([moves, np.stack(weapons, 1)], 1) @ back[:, None]
        final = ghoul2.from_rows(coords.matrices(moves))
        final[:, :, 2, 3] -= FLOOR
        root = np.zeros((len(final), 1, 3, 4))
        root[:, 0, :, :3] = np.eye(3)
        root[:, 0, 2, 3] = -FLOOR
        return ghoul2.pack_frames(self.parents, np.concatenate([root, final], 1))


class Clip:
    """name (short), first (frame), count (frames), ticks (of the original), rate (frames a second)"""

    def __init__(self, name, first, count, ticks):
        self.name, self.first, self.count, self.ticks = name, first, count, ticks


def sample_ticks(length, step, keep_end=False):
    """The loop period is length - 1. Include the last, shorter interval on upgraded readers."""
    if length <= 0 or step <= 0:
        raise ValueError("A clip and its sampling interval must be positive")
    ticks = np.arange(0, length, step)
    if keep_end and ticks[-1] != length - 1:
        ticks = np.append(ticks, length - 1)
    return ticks


def build_rig(game, rig, step=2, only=None, progress=lambda text: None, *, keep_end=False):
    """step: ticks from frame to frame (60 ticks are a second). only: a test on short names. -> SkeletonFile, clips, RigSkeleton"""
    names, keys = bnm.BoneNames(game.text(bnm.BoneNames.PATH)), ban.animation_keys(game)
    skeletons = {body: Skeleton(body_mesh(game, body).bones) for body in rig.bodies}
    made = RigSkeleton(rig, skeletons)
    records, owners = {}, {}
    for body in rig.bodies:
        for clip, record in body_bindings(game, body, keys).items():
            records.setdefault(clip, record)
            owners.setdefault(clip, body)

    def find(wanted):
        for clip in records:
            if short(clip).rsplit('/', 1)[-1] == wanted:
                return clip
        raise FormatError('%s: no clip %s' % (rig.name, wanted))
    for slot, wanted in rig.grips.items():
        clip = find(wanted)
        made.set_grip(slot, Pose(made.bones, bnm.Animation(game.read(clip), clip), names, [0], records[clip]))
    keep = {find(wanted) for wanted in rig.stand_ins.values()}
    chosen = sorted(clip for clip in records if only is None or only(short(clip)) or clip in keep)
    packed, clips, first = [], [], 0
    for number, clip in enumerate(chosen):
        if number % 200 == 0:
            progress('%s: clip %d of %d' % (rig.name, number, len(chosen)))
        animation = bnm.Animation(game.read(clip), clip)
        ticks = sample_ticks(animation.ticks, step, keep_end)
        pose = Pose(made.bones, animation, names, ticks, records[clip])
        face = None
        if any(names[track.bone].lower().startswith('f_') for track in animation.tracks):
            body = owners[clip]
            face = body, Pose(skeletons[body], animation, names, ticks, records[clip])
        packed.append(made.frames(pose, face))
        clips.append(Clip(short(clip), first, len(ticks), animation.ticks))
        first += len(ticks)
    if first > MOST_FRAMES:
        raise FormatError('%s: %d frames; the engine plays %d at most' % (rig.name, first, MOST_FRAMES))
    path = '%s%s/%s' % (PLAYERS, rig.name, rig.name)
    flags = [ghoul2.TURN_AT_JOINT] * len(made.names)
    return ghoul2.SkeletonFile(path, made.names, made.parents, made.base(), np.concatenate(packed), flags=flags), clips, made


def animation_cfg(rig, clips, step):
    """Only the stand-ins under Jedi Academy's names. The clips themselves are played by number, see clips.txt."""
    known = {clip.name.rsplit('/', 1)[-1]: clip for clip in clips}
    lines = ['// written by tools/rots of NicJK: stand-ins; the moves of the game are in clips.txt', '']
    for names, kind, way in _STAND_INS:
        clip = known[rig.stand_ins[kind]]
        dense = clip.count == clip.ticks and clip.ticks > 2
        first, count, loop = clip.first, clip.count, -1 if way in (0, None) else 0
        rate = bnm.TICKS_PER_SECOND // (1 if dense else step)
        if way is None:
            first, count, rate = first + count - 1, 1, 20
        elif way < 0:
            rate = -rate
        lines += ['%-28s %6d %5d %3d %4d' % (name, first, count, loop, rate) for name in names.split()]
    return '\n'.join(lines) + '\n'


def clips_txt(clips, step):
    lines = ['// name of the clip, first frame, frames, length in ticks (60 a second); %d ticks from frame to frame' % step,
             'step %d' % step]
    return '\n'.join(lines + ['%s %d %d %d' % (c.name, c.first, c.count, c.ticks) for c in clips]) + '\n'


# --------------------------------------------------------------------------------------------------------------- meshes
class Materials:
    """Shaders and textures of the exported models. files: {path: bytes}"""

    def __init__(self, game):
        self.game, self.files, self.shaders, self._pictures = game, {}, {}, {}

    def picture(self, path):
        if path not in self._pictures:
            self._pictures[path] = stx.Texture(self.game.read(path), path).rgba()
        return self._pictures[path]

    def texture(self, folder, path):
        """Path of the exported picture, without its ending."""
        name = '%s/%s' % (folder, path.rsplit('\\', 1)[1][:-len('.stx')].lower())
        if name + '.png' not in self.files:
            self.files[name + '.png'] = stx.png(self.picture(path))
        return name

    def shine(self, path, strength):
        """The picture of a highlight, made as strong as the mesh wants it."""
        name = 'gfx/rots/%s_%03d' % ('brushed' if 'brushed' in path.lower() else 'shine', strength)
        if name + '.png' not in self.files:
            picture = self.picture(path).copy()
            picture[..., :3] = np.rint(picture[..., :3] * (strength / 255.0))
            picture[..., 3] = 255
            self.files[name + '.png'] = stx.png(picture)
        return name

    def shader(self, folder, mesh_folder, group, variant=''):
        """Name of the shader of one part of a mesh. variant: ending of other textures ("_duel"), used where they exist."""
        layers = [layer for layer in group.layers if layer.texture]
        path = _resource(mesh_folder, layers[0].texture)
        if variant and self.game.has(path[:-len('.stx')] + variant + '.stx'):
            path = path[:-len('.stx')] + variant + '.stx'
        texture = self.texture(folder, path)
        two_sided, cut = bool(group.flags & TWO_SIDED), self._has_holes(path, group, layers)
        shine = self.shine(_resource(mesh_folder, layers[1].texture), layers[1].strength) if len(layers) > 1 and not cut else None
        name = texture + ('_holes' if cut else '') + ('_' + shine.rsplit('/', 1)[1] if shine else '') + ('_two' if two_sided else '')
        if len(name) > LONGEST_NAME:
            name = name.replace('_shine_', '_s').replace('_brushed_', '_b')
        lines = ['\tcull\ttwosided'] if two_sided else []
        if shine:
            # the highlight lies below; the picture is added and lets it through as far as its alpha says
            lines += ['\t{', '\t\tmap ' + shine, '\t\ttcGen environment', '\t\trgbGen lightingDiffuse', '\t}',
                      '\t{', '\t\tmap ' + texture, '\t\tblendFunc GL_ONE GL_SRC_ALPHA', '\t\trgbGen lightingDiffuse', '\t}']
        else:
            lines += ['\t{', '\t\tmap ' + texture] + (['\t\talphaFunc GE128', '\t\tdepthWrite'] if cut else []) + \
                ['\t\trgbGen lightingDiffuse', '\t}']
        self.shaders[name] = '%s\n{\n%s\n}\n' % (name, '\n'.join(lines))
        return name

    def _has_holes(self, path, group, layers):
        """Alpha is the shine of a surface, or holes in hair. Hair has no shine layer, or hardly any."""
        if len(layers) > 1 and layers[1].strength > 5:
            return False
        picture, triangles = self.picture(path), group.triangles()
        weights = np.random.default_rng(1).dirichlet((1, 1, 1), (len(triangles), 16))
        uv = np.einsum('tkc,tcu->tku', weights, group.uvs[triangles]).reshape(-1, 2)
        height, width = picture.shape[:2]
        alpha = picture[np.floor(uv[:, 1] * height).astype(int) % height, np.floor(uv[:, 0] * width).astype(int) % width, 3]
        return (alpha < 128).mean() > 0.05


def _resource(folder, texture):
    return os.path.normpath(folder.replace('\\', '/') + '/' + texture.replace('\\', '/')).replace(os.sep, '\\').lower() + '.stx'


def _group_part(group, numbers=None):
    """numbers: bones of the .gla for the bones of the mesh; None for a thing without bones."""
    count = group.count
    if numbers is None:
        bones, weights = np.zeros((count, 4), int), np.tile([1.0, 0, 0, 0], (count, 1))
    else:
        bones, weights = group.skin
        bones = np.where(weights > 0, np.asarray(numbers)[bones], 0)
    return ghoul2.Part(coords.points(group.positions), coords.directions(group.normals), group.uvs, bones, weights,
                       coords.triangles(group.triangles()))


def _root_surface():
    """The first surface of a Jedi Academy model draws nothing; all others hang on it."""
    part = ghoul2.Part([[0, 0, 0], [0, 0, 1], [0, 1, 0]], [[0, 0, 1]] * 3, np.zeros((3, 2)), np.zeros((3, 4), int),
                       [[1, 0, 0, 0]] * 3, [[0, 1, 2]])
    return ghoul2.Surface('stupidtriangle_off', '[nomaterial]', [part], -1, ghoul2.OFF)


def _matrix(place, x=(1, 0, 0), y=(0, 1, 0)):
    x, y = np.asarray(x, float), np.asarray(y, float)
    return np.stack([x, y, np.cross(x, y), place], 1)


def _tags(made, body):
    """The points at which Jedi Academy hangs things on a model. Axes as on Jedi Academy's own models."""
    skeleton, base = made.skeletons[body], made.base()

    def number(name):
        return made.numbers[body][skeleton.index(name)]

    def place(name, x=0, forward=0, up=0):
        return base[number(name)][:, 3] + [x, -forward, up]
    size = skeleton.bind[skeleton.index('head_g'), 3, 1] / 65.0        # the points below are for a human of 65 units
    out = []
    for name, slot in (('*r_hand', RIGHT_HAND), ('*l_hand', LEFT_HAND), ('*r_hand2', LOWER_RIGHT), ('*l_hand2', LOWER_LEFT)):
        if WEAPONS[slot][0] in made.names:
            bone = made.names.index(WEAPONS[slot][0])
            out.append((name, base[bone], bone))         # a hilt lies in the hand as the original's: blade along +Z
        elif slot == LEFT_HAND:
            out.append((name, _matrix(place('wrist_L_g')), number('wrist_L_g')))
    chest = 'spine3_g' if skeleton.index('spine3_g') >= 0 else 'spine2_g'
    out += [('lower_lumbar', _matrix(place('spine1_g')), number('spine1_g')),         # without it the game refuses a player model
            ('*chestg', _matrix(place(chest, forward=4 * size)), number(chest)),
            ('*back', _matrix(place(chest, forward=-6 * size), (-1, 0, 0), (0, -1, 0)), number(chest)),
            ('*head_top', _matrix(place('head_g', up=8 * size)), number('head_g')),
            ('*head_eyes', _matrix(place('head_g', forward=4 * size, up=4 * size)), number('head_g'))]
    for side, x in (('r', 1), ('l', -1)):
        ankle, hip = 'ankle_%s_g' % side.upper(), 'hip_%s_g' % side.upper()
        foot = place(ankle) * [1, 1, 0]
        out += [('*%s_leg_foot' % side, _matrix(foot, (1, 0, 0), (0, 0, 1)), number(ankle)),
                ('*hip_' + side, _matrix(place(hip, up=2 * size), (0, -x, 0), (x, 0, 0)), number('root_pelvis_g'))]
    return out


def build_body(game, body, rig_name, made, materials):
    """The .glm of a body and its skins {name: text}."""
    folder, source = '%srots_%s' % (PLAYERS, body), 'meshes\\chars\\' + body
    surfaces, skins, used = [_root_surface()], {'default': [], 'p2': []}, {}
    for mesh in body_mesh(game, body).meshes:
        if mesh.is_shadow:
            continue
        for group in mesh.groups:
            if not len(group.triangles()):
                continue
            shaders = [materials.shader(folder, source, group, variant) for variant in ('', '_duel')]
            for part in ghoul2.split(ghoul2.weld(_group_part(group, made.numbers[body]))):
                base = mesh.name.lower().replace(' ', '_')
                used[base] = used.get(base, 0) + 1
                name = '%s_%02d' % (base, used[base])
                surfaces.append(ghoul2.Surface(name, shaders[0], [part]))
                skins['default'].append('%s,%s' % (name, shaders[0]))
                skins['p2'].append('%s,%s' % (name, shaders[1]))
    for name, matrix, bone in _tags(made, body):
        surfaces.append(ghoul2.tag(name, matrix, bone, 1))
    if skins['p2'] == skins['default']:
        del skins['p2']
    data = ghoul2.write_glm(folder + '/model.glm', '%s%s/%s' % (PLAYERS, rig_name, rig_name), len(made.names), surfaces)
    return data, {name: '\n'.join(lines) + '\n' for name, lines in skins.items()}


def build_hilt(game, hilt, materials):
    """A hilt with its blades. Its origin lies in the hand, its blade runs up."""
    shape = MESHES.get(hilt, hilt)
    source = 'meshes\\weapons\\' + shape
    folder = 'models/weapons2/' + hilt_name(hilt)
    mesh_file = msh.MeshFile(game.read('%s\\%s.msh' % (source, shape)), shape).models[0]
    surfaces = [_root_surface()]
    for mesh in mesh_file.meshes:
        for group in mesh.groups:
            if mesh.is_shadow or not len(group.triangles()):
                continue
            shader = materials.shader(folder, source, group)
            surfaces += [ghoul2.Surface('hilt_%02d' % (len(surfaces) + i), shader, [part])
                         for i, part in enumerate(ghoul2.split(ghoul2.weld(_group_part(group))))]
    points = {p.name.lower(): p.position for p in attach.attachments(game.read('%s\\%s.xbl_gat' % (source, shape)))}
    blades = []
    for start, middle, sign in (('att_saber_base', 'att_saber_middle', 1), ('att_saber_base2', 'att_saber_middle2', -1),
                                ('att_grievousbgstafffxb2', 'att_grievousbgstafffxb1', 1),        # the ends of the electrostaff glow
                                ('att_grievousbgstafffxa2', 'att_grievousbgstafffxa1', -1)):
        if start not in points:
            continue
        number = len(blades) + 1
        # the engine lets a blade run along -X of its tag
        surfaces.append(ghoul2.tag('*blade%d' % number, _matrix(coords.points(points[start]), (0, 0, -sign), (0, 1, 0)), 0, 1))
        end = points.get('att_sabertip' if sign > 0 else '', None)
        start_y, middle_y = points[start][1], points[middle][1]
        blades.append(abs((end[1] if end else 2 * middle_y - start_y) - start_y) * coords.SCALE)
    return ghoul2.write_glm(folder + '/saber_w.glm', '*default', 1, surfaces), blades


def hilt_name(hilt):
    return 'rots_' + hilt.removeprefix('lsaber')


def hilt_title(hilt):
    return 'Electrostaff' if hilt == 'grievousbgstaff' else hilt.removeprefix('lsaber').capitalize()


def saber_entry(name, title, hilt, colour, blades):
    kind = 'SABER_STAFF' if len(blades) > 1 else 'SABER_SINGLE'
    lines = ['name\t\t"%s"' % title, 'saberType\t' + kind, 'saberModel\t"models/weapons2/%s/saber_w.glm"' % hilt_name(hilt),
             'soundOn\t\t"sound/weapons/saber/saberon.wav"', 'soundLoop\t"sound/weapons/saber/saberhum4.wav"',
             'soundOff\t"sound/weapons/saber/saberoff.wav"']
    if len(blades) > 1:
        lines.append('numBlades\t%d' % len(blades))
    lines += ['saberLength\t%.1f' % max(blades), 'saberColor\t' + colour]
    return '%s\n{\n\t%s\n}\n' % (name, '\n\t'.join(lines))


# --------------------------------------------------------------------------------------------------------------- export
# A body with a cape names the bone on which it hangs; the game then plays the "_ck" animations from there on.
CAPE = 'ec_cape_01_g'
CAPE_LINE = 'cape %s\n' % CAPE
# Beside a model it says that the skeleton is its own; the engine reads the upper body from the one beside animation.cfg.
BEHAVIOR = '// NicJK: this model keeps its own skeleton\ninherit default\nmask upperbody spine1_g\n'


def wears_cape(model):
    """Whether something of a body hangs on the bones that the "_ck" animations move. Yoda's robe has other bones."""
    names = [bone.name.lower() for bone in model.bones]
    if CAPE not in names:
        return False
    cape = [i for i, name in enumerate(names) if name.startswith('ec_cape')]
    skins = [group.skin for mesh in model.meshes if not mesh.is_shadow for group in mesh.groups]
    return any((np.isin(bones, cape) & (weights > 0)).any() for bones, weights in filter(None, skins))


def body_files(body, made, cape=False):
    """Small text files of a player model."""
    info = BODIES[body]
    copies = ''.join('bone %s %s\n' % (bone, made.names[number])        # bones of which this body has its own copy in the rig
                     for bone, number in zip(made.skeletons[body].names, made.numbers[body]) if made.names[number] != bone)
    hilts = [hilt_name(hilt) + '_' + colour for hilt, colour in info.hilts]
    return {
        'behavior.beh': BEHAVIOR,
        'sounds.cfg': '%s\n%s\n' % (info.voice, 'f' if body == 'serra' else 'm'),
        'rots.cfg': '// NicJK: a fighter of "Revenge of the Sith"\nname "%s"\nclass %s\nhilts %s\nstandin %s\n%s%s' % (
            info.title, info.rules, ' '.join(hilts), info.stand_in, CAPE_LINE if cape else '', copies),
    }


def npc_file(body):
    return npc_text('rots_' + body, BODIES[body].title, BODIES[body].hilts, BODIES[body].voice)


def npc_text(model, title, hilts, voice, skin=''):
    """A fighter as an NPC: an enemy of the players, and with "_ally" a friend. Health and Force come from the rules."""
    sabers = [hilt_name(hilt) + '_' + colour for hilt, colour in hilts[:2]]
    entries = []
    for ending, team, enemy, kind in (('', 'TEAM_ENEMY', 'TEAM_PLAYER', 'CLASS_REBORN'), ('_ally', 'TEAM_PLAYER', 'TEAM_ENEMY', 'CLASS_JEDI')):
        lines = ['playerModel\t' + model] + ['customSkin\t"%s"' % skin] * bool(skin) + ['fullName\t"%s"' % title, 'weapon\t\tWP_SABER']
        lines += ['saber%s\t\t%s' % ('2' if i else '', name) for i, name in enumerate(sabers)]
        lines += ['rank\t\tcaptain', 'playerTeam\t' + team, 'enemyTeam\t' + enemy, 'class\t\t' + kind, 'health\t\t100',
                  'hfov\t\t160', 'vfov\t\t160', 'yawSpeed\t120', 'walkSpeed\t55', 'runSpeed\t200'] + [
                  '%s\t%s' % (key, voice) for key in ('snd\t', 'sndcombat', 'sndjedi')]
        entries.append('%s%s\n{\n\t%s\n}\n' % (model, ending, '\n\t'.join(lines)))
    return '// written by tools/rots of NicJK: npc spawn %s\n\n%s' % (model, '\n'.join(entries))


def bot_file(body):
    return bot_text('rots_' + body, BODIES[body].title, BODIES[body].hilts)


def bot_text(model, title, hilts, first='ROTS'):
    """A fighter for "addbot" and the menu of bots. The first word keeps the name apart from other bots of that person."""
    sabers = [hilt_name(hilt) + '_' + colour for hilt, colour in hilts[:2]]
    colours = ['red', 'orange', 'yellow', 'green', 'blue', 'purple']
    lines = ['name\t\t"%s %s"' % (first, title), 'model\t\t' + model]
    lines += ['color%d\t\t%d' % (i + 1, colours.index(hilts[min(i, len(hilts) - 1)][1])) for i in range(2)]
    lines += ['saber%d\t\t"%s"' % (i + 1, sabers[i] if i < len(sabers) else 'none') for i in range(2)]
    return '// written by tools/rots of NicJK\n\n{\n%s\npersonality\t/botfiles/Jedi.jkb\n}\n' % '\n'.join(lines)


def finish(write, name, materials):
    write('shaders/%s.shader' % name, '\n'.join(text for _, text in sorted(materials.shaders.items())).encode())
    for path, data in sorted(materials.files.items()):
        write(path, data)


def export_hilts(game, bodies, recorded):
    """The hilts of these bodies as lightsabers of Jedi Academy. recorded: provenance.Recorder. Returns lines for a report."""
    report = []
    for hilt in sorted({hilt for body in bodies for hilt, _ in BODIES[body].hilts}):
        materials, name = Materials(game), hilt_name(hilt)
        with recorded('models/weapons2/%s/' % name) as write:
            data, blades = build_hilt(game, hilt, materials)
            write('models/weapons2/%s/saber_w.glm' % name, data)
            finish(write, name.replace('rots_', 'rots_hilt_'), materials)
            entries = [saber_entry('%s_%s' % (name, colour), '%s (Episode III, %s)' % (hilt_title(hilt), colour), hilt, colour, blades)
                       for colour in sorted({colour for info in BODIES.values() for other, colour in info.hilts if other == hilt})]
            write('ext_data/sabers/%s.sab' % name, '\n'.join(['// written by tools/rots of NicJK\n'] + entries).encode())
        report.append('hilt %s: blades %s' % (hilt, ', '.join('%.1f' % blade for blade in blades)))
    return report


def export(game, write, step=2, bodies=None, only=None, lod=None, progress=print, with_rigs=True, options=None):
    """write(path, bytes) gets every file. lod: makes the lower levels of detail of a .glm. Returns lines for a report.
    Bodies and hilts have shader and saber files of their own, so that a part can be exported again alone.
    with_rigs=False leaves out the skeletons and their animations. options: what the user chose, for provenance.py"""
    report, recorded = [], provenance.Recorder(game, write, 'native', options or {})
    wanted = [body for rig in RIGS for body in rig.bodies if bodies is None or body in bodies]
    for rig in RIGS:
        mine = [body for body in rig.bodies if body in wanted]
        if not mine:
            continue
        folder = PLAYERS + rig.name
        if not with_rigs:
            _, _, made = build_rig(game, rig, step, lambda clip: False, progress)
        else:
            with recorded(folder + '/') as write:
                skeleton, clips, made = build_rig(game, rig, step, only, progress)
                data = skeleton.write()
                write('%s/%s.gla' % (folder, rig.name), data)
                write(folder + '/animation.cfg', animation_cfg(rig, clips, step).encode())
                write(folder + '/clips.txt', clips_txt(clips, step).encode())
                write(folder + '/behavior.beh', BEHAVIOR.encode())
            report.append('%s: %d bones, %d clips, %d frames, %.1f MB' % (rig.name, len(made.names), len(clips), len(skeleton.packed), len(data) / 1e6))
        for body in mine:
            materials, folder = Materials(game), '%srots_%s/' % (PLAYERS, body)
            with recorded(folder) as write:
                data, skins = build_body(game, body, rig.name, made, materials)
                data = lod(data) if lod else data
                model = ghoul2.ModelFile(data)
                write(folder + 'model.glm', data)
                for name, text in skins.items():
                    write('%smodel_%s.skin' % (folder, name), text.encode())
                for name, text in body_files(body, made, wears_cape(body_mesh(game, body))).items():
                    write(folder + name, text.encode())
                write('ext_data/npcs/rots_%s.npc' % body, npc_file(body).encode())
                write('scripts/rots_%s.bot' % body, bot_file(body).encode())
                portrait = portrait_of(body, materials)
                for name in skins:
                    write('%sicon_%s.png' % (folder, name), portrait)
                finish(write, 'rots_' + body, materials)
            report.append('  %s: %d surfaces, triangles %s' % (body, len(model.surfaces), ' / '.join(
                str(sum(len(s.lods[level].triangles) for s in model.surfaces if not s.flags)) for level in range(len(model.surfaces[0].lods)))))
    return report + export_hilts(game, wanted, recorded)
