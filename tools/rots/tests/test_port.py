"""Checks of the porting tool: player models of Jedi Academy on the skeletons of the game.

A small body of tubes is built here, on a skeleton with the bone names of Jedi Academy, and a second skeleton with those of the
game, in another pose. So most checks need no game file. The last class works with real ones and runs only when both are named:

  set ROTS_GAME=<folder with default.xbe and pak>
  set ROTS_JA_BASE=<folder with assets0.pk3 of Jedi Academy>

Both folders are only read."""
import argparse
import contextlib
import io
import json
import os
import re
import sys
import tempfile
import types
import unittest
import zipfile
from unittest import mock

import numpy as np

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))

from rots_core import ghoul2, native, port, port_bones, port_build, port_check, port_cli, port_convert, port_fit, port_skin       # noqa: E402
from rots_core import port_look, port_report, port_source, port_target, port_view, scene                                  # noqa: E402
from rots_core.common import FormatError                                                                                  # noqa: E402
from rots_core.game import Game                                                                                           # noqa: E402

GAME, JA = os.environ.get('ROTS_GAME'), os.environ.get('ROTS_JA_BASE')

# {bone: (parent, place)}; the names with l and L stand for both sides
JA_BODY = {'model_root': (None, (0, 0, 0)), 'pelvis': ('model_root', (0, 0, 38)), 'lower_lumbar': ('pelvis', (0, 0, 41)),
           'upper_lumbar': ('lower_lumbar', (0, 0, 46)), 'thoracic': ('upper_lumbar', (0, 0, 51)), 'cervical': ('thoracic', (0, 0, 58)),
           'cranium': ('cervical', (0, 0, 61)), 'lfemurYZ': ('pelvis', (4, 0, 36)), 'ltibia': ('lfemurYZ', (6, -0.5, 20)),
           'ltalus': ('ltibia', (8, 0, 6)), 'lclavical': ('thoracic', (2, 0, 55)), 'lhumerus': ('lclavical', (7, 0, 54)),
           'lradius': ('lhumerus', (14, 0.5, 45)), 'lhand': ('lradius', (20, -0.5, 37))}
GAME_BODY = {'root_pelvis_g': (None, (0, 0, 37)), 'root_g': ('root_pelvis_g', (0, 0, 40)), 'spine1_g': ('root_g', (0, 0, 44)),
             'spine2_g': ('spine1_g', (0, 0, 47)), 'spine3_g': ('spine2_g', (0, 0, 51)), 'neck_g': ('spine3_g', (0, 0, 59)),
             'head_g': ('neck_g', (0, 0, 62)), 'hip_L_g': ('root_pelvis_g', (3.5, 0, 36)), 'knee_L_g': ('hip_L_g', (4, -0.5, 20)),
             'ankle_L_g': ('knee_L_g', (4, 0, 5)), 'toe_L_g': ('ankle_L_g', (4, -5, 2)), 'clav_L_g': ('spine3_g', (1.5, 0, 55)),
             'shoulder_L_g': ('clav_L_g', (8, 0, 55)), 'elbow_L_g': ('shoulder_L_g', (19, 0.5, 55)),
             'forearmTwist_L_g': ('elbow_L_g', (23, 0.3, 55)), 'wrist_L_g': ('elbow_L_g', (28, 0, 55)),
             'weapon_L': ('wrist_L_g', (30, 0, 55))}


def mirrored(name):
    if '_L' in name:
        return name.replace('_L', '_R')
    return 'r' + name[1:] if name[0] == 'l' and name != 'lower_lumbar' else name


def skeleton_of(body):
    """names, parents, base [n, 3, 4] with both sides"""
    full = dict(body)
    for name, (parent, place) in body.items():
        if mirrored(name) != name:
            full[mirrored(name)] = mirrored(parent), (-place[0],) + tuple(place[1:])
    names = list(full)
    base = np.zeros((len(names), 3, 4))
    base[:, :, :3], base[:, :, 3] = np.eye(3), [full[n][1] for n in names]
    return names, [names.index(full[n][0]) if full[n][0] else -1 for n in names], base


def tube(points, radius, bones, sides=8, end=None):
    """A Part along points; every ring belongs to the bone of the same number. end: (bone, share) mixes the last ring."""
    points, places, normals, weights, numbers, triangles = np.array(points, float), [], [], [], [], []
    for i, middle in enumerate(points):
        along = points[min(i + 1, len(points) - 1)] - points[max(i - 1, 0)]
        axes = port_fit.frame(along, (0.3, 1, 0.1))
        other, share = end if end and i == len(points) - 1 else (0, 0.0)
        for angle in np.arange(sides) * 2 * np.pi / sides:
            out = axes[:, 1] * np.cos(angle) + axes[:, 2] * np.sin(angle)
            places.append(middle + radius * out)
            normals.append(out)
            numbers.append([bones[i], other, 0, 0])
            weights.append([1 - share, share, 0, 0])
        for k in range(sides if i else 0):
            a, b, c, d = (i - 1) * sides + k, (i - 1) * sides + (k + 1) % sides, i * sides + k, i * sides + (k + 1) % sides
            triangles += [[a, b, c], [b, d, c]]
    return ghoul2.Part(places, normals, np.zeros((len(places), 2)), numbers, weights, triangles)


def line(*points, steps=4):
    """[(place)] with some steps between each two of the points, and which of them lie before each"""
    out, owner = [], []
    for i in range(len(points) - 1):
        for k in range(steps):
            out.append(np.array(points[i], float) + (np.array(points[i + 1], float) - points[i]) * k / steps)
            owner.append(i)
    return out + [np.array(points[-1], float)], owner + [len(points) - 2]


def limb(names, base, chain, radius, last=None, end=None):
    """A tube along a chain of bones; last: where it ends, otherwise at the last bone."""
    numbers = [names.index(n) for n in chain]
    stops = [base[i][:, 3] for i in numbers] + ([np.array(last, float)] if last is not None else [])
    points, owner = line(*stops)
    return tube(points, radius, [numbers[o] for o in owner], end=end)


def ja_model(names, base):
    """The surfaces of a small person. The hands begin on the last ring of the arms, with other weights."""
    n = names.index
    tag = np.concatenate([np.eye(3), np.array([[-20.5], [-1.0], [36.0]])], 1)
    out = [ghoul2.Surface('hips', 'models/players/tester/body', [limb(names, base, ['pelvis', 'lower_lumbar', 'upper_lumbar'], 5)], -1),
           ghoul2.Surface('torso', 'models/players/tester/body', [limb(names, base, ['upper_lumbar', 'thoracic', 'cervical'], 5)], 0),
           ghoul2.Surface('head', 'models/players/tester/face', [limb(names, base, ['cervical', 'cranium'], 3, (0, 0, 68))], 1)]
    for s in 'lr':
        arm = limb(names, base, [s + 'humerus', s + 'radius', s + 'hand'], 1.5, end=(n(s + 'hand'), 0.3))
        wrist = base[n(s + 'hand')][:, 3]
        before = arm.places[-8:]
        hand = tube([wrist, wrist + [0, -0.5, -3]], 1.5, [n(s + 'hand')] * 2)
        hand.places[:8] = before
        out += [ghoul2.Surface(s + '_arm', 'models/players/tester/body', [arm], 1), ghoul2.Surface(s + '_hand', 'models/players/tester/face', [hand], 1),
                ghoul2.Surface(s + '_leg', 'models/players/tester/body',
                               [limb(names, base, [s + 'femurYZ', s + 'tibia', s + 'talus'], 2, base[n(s + 'talus')][:, 3] + [0, -1, -4])], 0)]
    out.append(ghoul2.Surface('torso_cap_head', 'models/players/tester/cap', [tube([(0, 0, 58), (0, 0, 58.5)], 3, [n('cervical')] * 2)], 1, ghoul2.OFF))
    out.append(ghoul2.tag('*r_hand', tag, n('rhand'), 1, 1))
    out.append(ghoul2.tag('*head_top', np.concatenate([np.eye(3), [[0], [0], [68.0]]], 1), n('cranium'), 1, 2))
    return out


def still(count):
    out = np.zeros((1, count, 3, 4))
    out[..., :3] = np.eye(3)
    return out


SKIN = 'hips,models/players/tester/body.tga\ntorso,models/players/tester/body.tga\nhead,models/players/tester/face\nl_arm,models/players/tester/body\n' \
       'r_arm,models/players/tester/body\nl_hand,models/players/tester/face\nr_hand,*off\nl_leg,models/players/tester/body\nr_leg,models/players/tester/body\n'


def installation(folder):
    """A game folder with one person, one thing without arms, a pack in a ja_ folder and a loose file."""
    names, parents, base = skeleton_of(JA_BODY)
    humanoid = 'models/players/_humanoid/_humanoid'
    gla = ghoul2.SkeletonFile.from_final(humanoid, names, parents, base, still(len(names))).write()
    thing = ghoul2.SkeletonFile.from_final('models/players/thing/thing', names[:7], parents[:7], base[:7], still(7)).write()
    body = [ghoul2.Surface('body', 'x', [tube([(0, 0, 0), (0, 0, 30)], 9, [1, 1])], -1)]
    person = ghoul2.write_glm('models/players/tester/model.glm', humanoid, len(names), ja_model(names, base))
    pack(folder, 'assets1.pk3', {humanoid + '.gla': gla, 'models/players/thing/thing.gla': thing, 'gfx/shared.jpg': b'shared',
                                 'models/players/thing/model.glm': ghoul2.write_glm('models/players/thing/model.glm', 'models/players/thing/thing', 7, body)})
    pack(os.path.join(folder, 'ja_people'), 'b_tester.pk3', {
        'models/players/tester/model.glm': person, 'models/players/tester/model_default.skin': SKIN, 'models/players/tester/model_blue.skin': SKIN,
        'models/players/tester/icon_default.jpg': b'icon', 'models/players/tester/body.jpg': b'body', 'models/players/tester/face.jpg': b'face',
        'models/players/tester/sounds.cfg': 'tester\nf\n', 'models/players/tester/notes.txt': 'x',
        'shaders/tester.shader': 'models/players/tester/face\n{\n\tcull none\n\t{\n\t\tmap models/players/tester/face\n\t}\n\t{\n\t\tmap gfx/shared\n'
                                 '\t\tblendFunc GL_SRC_ALPHA GL_ONE\n\t}\n}\n'})
    return folder


PACK = ghoul2._pack_weights


def content(path):
    with open(path, 'rb') as handle:
        return handle.read()


def pack(folder, name, files):
    os.makedirs(folder, exist_ok=True)
    with zipfile.ZipFile(os.path.join(folder, name), 'w') as out:
        for path, data in files.items():
            out.writestr(path, data)
    return os.path.join(folder, name)


def locked(path):
    """The same pack, but every file in it needs a password."""
    data = bytearray(content(path))
    for sign, at in ((b'PK\x03\x04', 6), (b'PK\x01\x02', 8)):
        start = data.find(sign)
        while start >= 0:
            data[start + at] |= 1
            start = data.find(sign, start + 1)
    with open(path, 'wb') as out:
        out.write(data)
    return path


class MadeTarget(port_target.Target):
    """A skeleton of the game without the game: arms stretched out to the sides, one clip that bends an elbow and a knee."""

    def __init__(self, fighter='Anakin'):
        self.fighter, self.table, self.path = port_target.fighter(fighter), port_bones.Table(), 'models/players/rots_rig_human/rots_rig_human'
        self.names, self.parents, self.base = skeleton_of(GAME_BODY)
        self.number = {name: i for i, name in enumerate(self.names)}
        self.native = [limb(self.names, self.base, ['hip_%s_g' % s, 'knee_%s_g' % s, 'ankle_%s_g' % s], 2, (4 if s == 'L' else -4, -1, 0)) for s in 'LR'] + \
            [limb(self.names, self.base, ['shoulder_%s_g' % s, 'elbow_%s_g' % s, 'wrist_%s_g' % s], 1.5, (31 if s == 'L' else -31, 0, 55)) for s in 'LR']
        self.floor, self.height = 0.0, 68.0
        final = np.stack([self.moved(angle) for angle in np.linspace(0, 80, 9)])
        self.skeleton = ghoul2.SkeletonFile.from_final(self.path, self.names, self.parents, self.base, final)
        self.clips = [types.SimpleNamespace(name='made/%s_test' % self.fighter.body, first=0, count=9, ticks=17)]
        self.playable = {self.clips[0].name, 'made/another'}
        self._name_parts()

    def play(self, clip, frames=None):
        return np.stack([self.moved(120)] * (frames or 4))

    def moved(self, degrees):
        """final [bones, 3, 4] with the right elbow and the left knee bent"""
        own = ghoul2.invert(self.base)[:, :, :].copy()
        turn = {self.number['elbow_R_g']: port_fit._euler([0, 0, -degrees]), self.number['knee_L_g']: port_fit._euler([degrees, 0, 0])}
        world, out = {}, np.zeros((len(self.names), 3, 4))
        for i, above in enumerate(self.parents):
            local = self.base[i].copy()
            if above >= 0:
                local[:, 3] -= self.base[above][:, 3]
            if i in turn:
                local[:, :3] = turn[i]
            world[i] = local if above < 0 else ghoul2.multiply(world[above], local)
            out[i] = ghoul2.multiply(world[i], own[i])
        out[:, 2, 3] -= 24                                # the floor of the clips
        return out

    def tags(self):
        return [(name, self.base[self.number[bone]], self.number[bone]) for name, bone in
                (('*r_hand', 'weapon_R'), ('*l_hand', 'weapon_L'), ('lower_lumbar', 'root_g'))]

    def text_files(self):
        return {'rots.cfg': '// made\nname "Anakin Skywalker"\nclass Anakin\nhilts one\nstandin kyle\n', 'sounds.cfg': 'kyle\nm\n', 'behavior.beh': 'x\n'}


PLAN = {'clips': [{'kind': 'test', 'names': ['{who}_test'], 'ground': True, 'picture': 0.5}], 'limits': port_check.plan()['limits']}


class Made(unittest.TestCase):
    """One installation and one ported model for all tests of a class."""

    @classmethod
    def setUpClass(cls):
        cls.place = tempfile.TemporaryDirectory()
        cls.folder = installation(os.path.join(cls.place.name, 'base'))
        cls.files = port_source.Files(cls.folder)
        cls.source, cls.target = port_source.Source(cls.files, 'tester'), MadeTarget()
        cls.ported = port_convert.Ported(cls.source, cls.target)

    @classmethod
    def tearDownClass(cls):
        cls.files.close()
        cls.place.cleanup()

    def room(self):
        place = tempfile.TemporaryDirectory()
        self.addCleanup(place.cleanup)
        return place.name

    def drawn(self):
        return [s for s in self.ported.surfaces if not port_convert.is_tag(s)]


class Names(unittest.TestCase):
    def test_sides_and_words(self):
        table = port_bones.Table()
        for name, wanted in (('Left_Thumb_02', ('l', 'thumb', '02')), ('lhumerus', ('l', 'humerus', '')), ('Bip01 R Forearm', ('r', 'forearm', '01')),
                             ('mixamorig:LeftUpLeg', ('l', 'upleg', '')), ('lower_lumbar', ('', 'lowerlumbar', ''))):
            self.assertEqual(port_bones.split_name(name, table), wanted, name)

    def assign(self, body):
        names, parents, base = [], [], []
        for name, (parent, place) in body.items():
            names.append(name)
            parents.append(names.index(parent) if parent else -1)
            base.append(np.concatenate([np.eye(3), np.array(place, float)[:, None]], 1))
        return {line.name: line for line in port_bones.assign(names, parents, np.array(base))}

    def test_other_skeleton(self):
        """Common names, a wrist without a side, bones of the trunk by height, the rest with its parent."""
        got = self.assign({'Root': (None, (0, 0, 0)), 'Hips': ('Root', (0, 0, 38)), 'Spine1': ('Hips', (0, 0, 42)), 'Spine2': ('Spine1', (0, 0, 51)),
                           'Neck': ('Spine2', (0, 0, 58)), 'Head': ('Neck', (0, 0, 61)), 'Pouch': ('Hips', (3, 0, 35)),
                           'Left_Thigh': ('Hips', (4, 0, 36)), 'Left_Calf': ('Left_Thigh', (4, 0, 20)), 'Left_Foot': ('Left_Calf', (4, 0, 5)),
                           'Right_Thigh': ('Hips', (-4, 0, 36)), 'Right_Calf': ('Right_Thigh', (-4, 0, 20)), 'Right_Foot': ('Right_Calf', (-4, 0, 5)),
                           'Right_UpperArm': ('Spine2', (-7, 0, 54)), 'Right_Forearm': ('Right_UpperArm', (-14, 0, 45)),
                           'Wrist_Bone': ('Right_Forearm', (-20, 0, 37)), 'Right_Thumb1': ('Wrist_Bone', (-21, 0, 36)),
                           'Left_Thumb2': ('Right_Thumb1', (-22, 0, 35))})
        parts = {name: line.part for name, line in got.items()}
        self.assertEqual([parts[n] for n in ('Hips', 'Neck', 'Head', 'Left_Thigh', 'Left_Calf', 'Left_Foot')],
                         ['pelvis', 'cervical', 'cranium', 'lfemurYZ', 'ltibia', 'ltalus'])
        self.assertEqual([parts[n] for n in ('Right_UpperArm', 'Right_Forearm', 'Wrist_Bone')], ['rhumerus', 'rradius', 'rhand'])
        self.assertEqual((parts['Spine1'], parts['Spine2']), ('lower_lumbar', 'thoracic'))
        self.assertEqual((parts['Pouch'], got['Pouch'].confidence), ('pelvis', port_bones.FOLLOWS))
        self.assertEqual((parts['Right_Thumb1'], parts['Left_Thumb2']), ('r_d1_j1', 'r_d1_j2'), 'the side of the hand counts, not that of the name')

    def test_wrong_side_is_doubted(self):
        body = {'pelvis': (None, (0, 0, 38)), 'lfemurYZ': ('pelvis', (4, 0, 36)), 'rfemurYZ': ('pelvis', (-4, 0, 36)), 'cranium': ('pelvis', (0, 0, 61)),
                'lhumerus': ('pelvis', (-9, 0, 54))}
        line = self.assign(body)['lhumerus']
        self.assertLess(line.confidence, 0.5)
        self.assertIn('other side', line.why)

    def test_by_hand_and_profile(self):
        names, parents, base = skeleton_of(JA_BODY)
        table, target = port_bones.Table(), MadeTarget()
        lines = port_bones.correct(port_bones.assign(names, parents, base, table), {'LHAND': 'toe_L_g', 'cranium': 'cervical'}, table, target.own_names())
        with tempfile.TemporaryDirectory() as folder:
            path = os.path.join(folder, port_bones.profile_name('x', 'rig'))
            port_bones.write_profile(path, 'x', 'rig', lines, {'fit': {'arms': 0.5}})
            self.assertEqual(port_bones.find_profile([folder], 'x', 'rig'), path)
            self.assertIsNone(port_bones.find_profile([folder], 'y', 'rig'))
            stored = port_bones.read_profile(path)
        self.assertEqual(stored['bones'], {'lhand': 'toe_L_g', 'cranium': 'cervical'})
        self.assertEqual(stored['settings'], {'fit': {'arms': 0.5}})
        for changes in ({'nobody': 'pelvis'}, {'lhand': 'nowhere'}):
            with self.assertRaises(FormatError):
                port_bones.correct(lines, changes, table, target.own_names())


class Installation(Made):
    def test_later_pack_wins(self):
        folder = self.room()
        pack(folder, 'b.pk3', {'models/a.txt': 'b', 'models/b.txt': 'b'})
        pack(os.path.join(folder, 'ja_more'), 'c.pk3', {'models/a.txt': 'c'})
        pack(folder, 'dl_d.pk3', {'models/a.txt': 'd'})
        pack(os.path.join(folder, 'other'), 'e.pk3', {'models/a.txt': 'e'})
        with open(os.path.join(folder, 'broken.pk3'), 'wb') as out:
            out.write(b'no pack')
        os.makedirs(os.path.join(folder, 'models'))
        for name in ('a.txt', 'c.txt'):
            with open(os.path.join(folder, 'models', name), 'w') as out:
                out.write('loose')
        extra = pack(self.room(), 'aaa.pk3', {'models/c.txt': 'extra'})
        with port_source.Files(folder, [extra]) as files:
            self.assertEqual([files.text('models/%s.txt' % n) for n in 'abc'], ['c', 'b', 'extra'])
            self.assertEqual((len(files.problems), len(files.skipped)), (1, 1))

    def test_list(self):
        found = {entry['name']: entry for entry in port.find(self.files)}
        self.assertEqual(sorted(found), ['tester', 'thing'])
        self.assertTrue(found['tester']['portable'])
        self.assertEqual(found['tester']['skins'], ['model_blue.skin', 'model_default.skin'])
        self.assertFalse(found['thing']['portable'])
        self.assertIn('no bone for the left upper arm', found['thing']['reason'])
        self.assertEqual([e['name'] for e in port.find(self.files, 'TEST*')], ['tester'])

    def test_odd_packs(self):
        """A pack that nobody can read is named; the rest of the installation still works."""
        folder = self.room()
        pack(folder, 'good.pk3', {'models/a.txt': 'a'})
        for name, at, value in (('newer.pk3', b'PK\x01\x02', None), ('marked.pk3', None, None)):
            path = pack(folder, name, {'models/b_\xe9.txt' if at is None else 'models/b.txt': 'b'})
            data = bytearray(content(path))
            head = data.index(b'PK\x01\x02')
            if at is None:
                data[head + 46:head + 46 + len('models/b_')] = b'\xff' * len('models/b_')           # marked as UTF-8, but it is none
            else:
                data[head + 6:head + 8] = bytes([99, 0])                                            # wants version 9.9 of the unpacker
            with open(path, 'wb') as out:
                out.write(data)
        locked = pack(folder, 'locked.pk3', {'models/c.txt': 'c'})
        data = bytearray(content(locked))
        for sign, at in ((b'PK\x03\x04', 6), (b'PK\x01\x02', 8)):
            data[data.index(sign) + at] |= 1                                                       # needs a password
        with open(locked, 'wb') as out:
            out.write(data)
        with port_source.Files(folder) as files:
            self.assertEqual(files.text('models/a.txt'), 'a')
            self.assertEqual(sorted(os.path.basename(p.split('.pk3')[0]) for p in files.problems), ['marked', 'newer'])
            with self.assertRaisesRegex(FormatError, 'c.txt'):
                files.read('models/c.txt')

    def test_text_that_nobody_can_read(self):
        """The list and the shaders read texts from everywhere: one of them with a password does not stop the others."""
        extra = locked(pack(self.room(), 'z.pk3', {'ext_data/npcs/z.npc': 'z {\n}', 'shaders/z.shader': 'z\n{\n}', 'ext_data/sabers/z.sab': 'z\n{\n}'}))
        with port_source.Files(self.folder, [extra]) as files:
            self.assertIn('tester', [entry['name'] for entry in port.find(files)])
            self.assertIn('cull none', files.shader('models/players/tester/face'))
            self.assertEqual(port_source.npc_names(files), set())
            self.assertEqual(sorted(p.split(' ')[0] for p in files.problems), ['ext_data/npcs/z.npc', 'shaders/z.shader'])

    def test_one_model_in_a_good_and_in_a_locked_pack(self):
        """Which of the two can be read does not depend on what the list has measured before."""
        old = {n: self.files.read(n) for n in self.files.names('models/players/tester/')}
        named = lambda name: {n.replace('/tester/', '/%s/' % name): d for n, d in old.items()}
        for bad, good in (('a', 'b'), ('b', 'a')):
            more, cache = [locked(pack(self.room(), 'bad.pk3', named(bad))), pack(self.room(), 'good.pk3', named(good))], self.room()
            for _ in range(2):
                with port_source.Files(self.folder, more) as files:
                    found = {entry['name']: entry for entry in port.find(files, cache=cache)}
                self.assertEqual((found['tester']['portable'], found[good]['portable'], found[bad]['portable']), (True, True, False))
                self.assertIn('password', found[bad]['reason'])

    def test_order_of_equal_names(self):
        """The engine compares "/" where Windows has a backslash: "ja_people/x" comes before "ja_people2/x"."""
        folder = self.room()
        pack(folder, 'a.pk3', {})
        for number, place in enumerate(('ja_people', 'ja_people2')):
            pack(os.path.join(folder, place), 'x.pk3', {'models/a.txt': str(number)})
        with port_source.Files(folder) as files:
            self.assertEqual(files.text('models/a.txt'), '1')

    def damaged(self, change):
        """An installation in which the model "broken" lies beside the good one. change(surfaces)"""
        folder, humanoid = self.room(), 'models/players/_humanoid/_humanoid'
        names, parents, base = skeleton_of(JA_BODY)
        surfaces = ja_model(names, base)
        change(surfaces)
        with mock.patch.object(ghoul2, '_pack_weights', lambda slots, weights: PACK(slots, np.nan_to_num(weights))):
            data = ghoul2.write_glm('models/players/broken/model.glm', humanoid, len(names), surfaces)
        return pack(folder, 'z.pk3', {'models/players/broken/model.glm': data, 'models/players/broken/model_default.skin': SKIN})

    def test_damaged_models(self):
        """Numbers that are none and triangles that point nowhere: the list says so, and nobody converts it."""
        def number(value):
            def change(surfaces):
                surfaces[1].lods[0].places[3, 1] = value
            return change

        def triangle(surfaces):
            surfaces[1].lods[0].triangles[2, 0] = 5000

        def bone(surfaces):
            surfaces[1].lods[0].bones[4, 0] = 200
        for change, why in ((number(np.nan), 'no number'), (number(np.inf), 'no number'), (triangle, 'triangle'), (bone, 'bone')):
            with port_source.Files(self.folder, [self.damaged(change)]) as files:
                entry = next(e for e in port.find(files, 'broken'))
                self.assertFalse(entry['portable'], why)
                self.assertIn(why, entry['reason'])
                with self.assertRaisesRegex(FormatError, why):
                    port_source.Source(files, 'broken')

    def test_model_without_levels(self):
        for levels in (-3, 0):
            data = bytearray(self.source.data)
            data[144:148] = levels.to_bytes(4, 'little', signed=True)
            extra = pack(self.room(), 'z.pk3', {'models/players/broken/model.glm': bytes(data)})
            with port_source.Files(self.folder, [extra]) as files:
                self.assertIn('no level of detail', port.find(files, 'broken')[0]['reason'])
                with self.assertRaisesRegex(FormatError, 'no level of detail'):
                    port_source.Source(files, 'broken')

    def test_damaged_skeleton(self):
        names, parents, base = skeleton_of(JA_BODY)
        good = ghoul2.SkeletonFile.from_final('models/players/_humanoid/_humanoid', names, parents, base, still(len(names))).write()
        at = 100 + int.from_bytes(good[100 + 4 * 3:104 + 4 * 3], 'little')
        for value in (300, 5):                                                                    # no such bone; its own child
            data = bytearray(good)
            data[at + 68:at + 72] = value.to_bytes(4, 'little')
            extra = pack(self.room(), 'z.pk3', {'models/players/_humanoid/_humanoid.gla': bytes(data)})
            with port_source.Files(self.folder, [extra]) as files:
                entry = next(e for e in port.find(files, 'tester'))
                self.assertFalse(entry['portable'])
                self.assertIn('skeleton', entry['reason'])
                with self.assertRaises(FormatError):
                    port_source.Source(files, 'tester')

    def test_shader_files_as_in_the_engine(self):
        """The weakest pack wins, in one pack the last file, and a file with one broken entry does not count at all."""
        entry = lambda name, map_: '%s\n{\n\t{\n\t\tmap %s\n\t}\n}\n' % (name, map_)
        folder = self.room()
        pack(folder, 'a.pk3', {'shaders/a.shader': entry('x/one', 'a1'), 'shaders/b.shader': entry('x/one', 'a2'), 'shaders/c.shader': 'x/three\n{\n'})
        pack(folder, 'b.pk3', {'shaders/a0.shader': entry('x/one', 'b') + entry('x/two', 'b'), 'shaders/c.shader': entry('x/three', 'b') + 'x/four {\n',
                               'shaders/d.shader': entry('x/five', 'b')})
        pack(folder, 'c.pk3', {'shaders/d.shader': entry('x/five', 'c')})
        with port_source.Files(folder) as files:
            text = lambda name: (files.shader(name) or '').split()
            self.assertEqual(text('x/one'), ['{', 'map', 'a2', '}'])
            self.assertEqual(text('x/two'), ['{', 'map', 'b', '}'])
            self.assertEqual(text('x/three'), [], 'the file c.shader is broken')
            self.assertEqual(text('x/five'), ['{', 'map', 'c', '}'], 'one file name: the strongest pack')

    def test_list_is_kept(self):
        cache = self.room()
        first = port.find(self.files, cache=cache)
        self.assertEqual(os.listdir(cache), ['port_models.json'])
        self.assertEqual(port.find(self.files, cache=cache), first)

    def test_shaders(self):
        look = self.source.looks()['models/players/tester/face']
        self.assertEqual(look.pictures, ['models/players/tester/face.jpg', 'gfx/shared.jpg'])
        self.assertEqual((look.two_sided, look.blend, look.cut, look.missing), (True, False, False, []))
        self.assertEqual([name for name, _ in port_source.shader_texts('a/b { x } // c {\n # f {\n "d" { { y }\n } e{ {\n}')], ['a/b', 'd', 'e{'])
        self.assertEqual(port_source.shader_texts('a/b { x }\nc { { y }'), [], 'the engine leaves out a file with a broken entry')

    def test_class_by_size(self):
        self.assertEqual(port.suggest(self.source)[0], 'Serra')
        self.files.npc_scales = {'tester': 0.5}
        self.addCleanup(delattr, self.files, 'npc_scales')
        self.assertEqual(port.suggest(self.source)[0], 'Yoda')

    def test_unknown_model(self):
        with self.assertRaisesRegex(FormatError, 'no player model'):
            port_source.Source(self.files, 'nobody')
        with self.assertRaisesRegex(FormatError, 'no bone for the left upper arm'):
            port_convert.Ported(port_source.Source(self.files, 'thing'), self.target)


class Weights(unittest.TestCase):
    def test_gather(self):
        bones, weights, lost = port_fit.gather([[3, 5, 3, 7, 8, 9]], [[0.2, 0.3, 0.2, 0.15, 0.1, 0.05]])
        self.assertEqual(bones[0].tolist(), [3, 5, 7, 8])
        np.testing.assert_allclose(weights[0], np.array([0.4, 0.3, 0.15, 0.1]) / 0.95)
        self.assertAlmostEqual(float(lost[0]), 0.05)

    def test_same_points(self):
        groups = port_skin.same_points(np.array([[0, 0, 0], [0.0099, 0, 0], [0.0101, 0, 0], [1, 0, 0]]))
        self.assertEqual(groups[1], groups[2])
        self.assertNotEqual(groups[0], groups[3])

    def test_seams(self):
        """Similar weights on one point become equal, very different ones stay, a lid follows the surface it closes."""
        points, bones = np.zeros((4, 3)), np.array([[1, 2, 0, 0], [1, 2, 0, 0], [4, 0, 0, 0], [1, 2, 0, 0]])
        weights = np.array([[1, 0, 0, 0], [0.7, 0.3, 0, 0], [1, 0, 0, 0], [1, 0, 0, 0]], float)
        bones, weights, changed = port_skin.join_seams(points, bones, weights, 6, np.array([True, True, True, False]))
        for i in (0, 1, 3):
            self.assertEqual(bones[i][:2].tolist(), [1, 2])
            np.testing.assert_allclose(weights[i][:2], [0.85, 0.15], atol=1e-6)
        self.assertEqual((bones[2][0], weights[2][0], changed), (4, 1, 3))

    def test_robe_on_a_hand(self):
        """A stray bunch in a robe is found; a sleeve at the wrist, a large hand and a purse are left alone."""
        robe = np.array([[x, 0, z] for z in range(0, 40, 4) for x in range(4)], float)
        triangles = np.array([t for r in range(9) for x in range(3) for t in ([r * 4 + x, r * 4 + x + 1, r * 4 + x + 4], [r * 4 + x + 1, r * 4 + x + 5, r * 4 + x + 4])])
        on_hand = np.zeros(40)
        on_hand[[1, 5]] = 0.5
        found = port_skin.strays(robe, triangles, on_hand, np.array([0, 0, 14.0]), 58)
        self.assertEqual([v for v, _ in found], [1, 5])
        self.assertTrue(all(on_hand[near] == 0 for _, near in found))
        self.assertEqual(port_skin.strays(robe, triangles, on_hand, np.array([1, 0, 6.0]), 58), [], 'no further away than a hand reaches')
        on_hand[[1, 5, 9, 13]] = 0.5
        self.assertEqual(port_skin.strays(robe, triangles, on_hand, np.array([1, 0, 13.0]), 58), [], 'it begins at the wrist')
        self.assertEqual(port_skin.strays(robe, triangles, np.ones(40), np.array([0, 0, 50.0]), 58), [], 'all of it hangs on the hand')

    def test_squeezed_vertex_gets_one_bone(self):
        moves = np.zeros((2, 3, 4))
        moves[0, :, :3], moves[1, :, :3] = np.eye(3), port_fit._euler([0, 0, 179])
        moves[1, :, 3] = 1, 2, 3
        bones, weights = np.array([[0, 1, 0, 0]] * 2), np.array([[0.49, 0.51, 0, 0], [0.98, 0.02, 0, 0]])
        new, count = port_fit.steady(moves, bones, weights)
        self.assertEqual((count, new[0].tolist()), (1, [0, 1, 0, 0]))
        np.testing.assert_array_equal(new[1], weights[1])
        points = np.array([[1.0, 2, 3], [4, 5, 6]])
        rest, normals = port_fit.unbend(points, np.array([[0, 0, 1.0], [1, 0, 0]]), moves, bones, new)
        back, normals = port_fit.carry(rest, normals, moves, bones, new)
        np.testing.assert_allclose(back, points, atol=1e-9)


class Conversion(Made):
    def test_looks_like_the_original_in_its_pose(self):
        """The skeleton in the pose of the model shows the model: only shifted along with its joints, never torn."""
        posed = self.ported.posed
        for surface, original in zip(self.drawn(), self.ported.drawn):
            part = surface.lods[0]
            places, normals = port_fit.carry(part.places, part.normals, posed.moves, part.bones, part.weights)
            moved = places - self.ported.size * original.lods[0].places
            self.assertLess(np.linalg.norm(moved - moved.mean(0), axis=1).max(), 5, surface.name)
            self.assertGreater((normals * original.lods[0].normals).sum(1).min(), 0.75, surface.name)
            np.testing.assert_array_equal(part.triangles, original.lods[0].triangles)

    def test_joints_meet(self):
        """Middle of the ring at the elbow = elbow of the skeleton."""
        arm = next(s for s in self.drawn() if s.name == 'r_arm').lods[0]
        np.testing.assert_allclose(arm.places[4 * 8:5 * 8].mean(0), self.target.base[self.target.number['elbow_R_g']][:, 3], atol=0.6)

    def test_weights(self):
        for surface in self.ported.surfaces:
            for part in surface.lods:
                np.testing.assert_allclose(part.weights.sum(1), 1, atol=1e-6)
                self.assertLessEqual(part.weights.shape[1], 4)
        self.assertEqual(self.ported.facts['weights_by_neighbour'], 0)

    def test_no_gap_in_any_frame(self):
        """The first ring of a hand stays on the last ring of its arm."""
        by_name = {s.name: s.lods[0] for s in self.drawn()}
        for side in 'lr':
            arm, hand = by_name[side + '_arm'], by_name[side + '_hand']
            for final in self.target.skeleton.final():
                a, _ = port_fit.carry(arm.places, None, final, arm.bones, arm.weights)
                b, _ = port_fit.carry(hand.places, None, final, hand.bones, hand.weights)
                np.testing.assert_allclose(a[-8:], b[:8], atol=1e-3)

    def test_tag_moves_with_its_bone(self):
        tag = next(s for s in self.ported.surfaces if s.name == '*head_top')
        head = self.target.number['head_g']
        self.assertEqual(self.ported.surfaces[tag.parent].name, 'head')
        self.assertEqual(tag.lods[0].bones[2][0], head)
        matrix = ghoul2.bolt_matrix(tag.lods[0], still(len(self.target.names))[0])
        self.assertGreater(matrix[2, 3], self.target.base[head][2, 3] + 3)

    def test_settings(self):
        with self.assertRaises(FormatError):
            port_convert.settings(fit={'ears': 1})
        with self.assertRaises(FormatError):
            port_convert.settings(colour='red')
        chosen = port_convert.settings(size=1.5, fit={'arms': 0.0, 'legs': 0.0}, turns={'rhumerus': [0, 0, 20]})
        self.assertEqual(port_convert.SETTINGS['fit'], {}, 'the defaults stay as they are')
        other = port_convert.Ported(self.source, self.target, chosen)
        self.assertEqual(other.size, 1.5)
        self.assertGreater(np.abs(other.surfaces[3].lods[0].places - self.ported.surfaces[3].lods[0].places).max(), 1)

    def test_settings_that_make_no_sense(self):
        for wrong in (dict(size=-1), dict(size=0), dict(size=float('nan')), dict(size=float('inf')), dict(size=1e300), dict(size=1e-300), dict(size='big'), dict(size=True),
                      dict(turns={'rhand': [float('nan'), 0, 0]}), dict(turns={'rhand': [1, 2]}), dict(turns={'rhand': 5}), dict(turns={'quatsch': [10, 0, 0]}),
                      dict(turns=[1]), dict(fit={'arms': float('nan')}), dict(fit={'arms': 'x'}), dict(bones={'lhand': 3}), dict(bones='x'),
                      dict(cape=5), dict(textures='some')):
            with self.assertRaises(FormatError, msg=str(wrong)):
                port_convert.settings(**wrong)
        self.assertEqual(port_convert.settings(size='1.5', turns={'RHAND': (1, 2, '3')})['turns'], {'rhand': [1.0, 2.0, 3.0]})

    def test_cape_that_nobody_moves(self):
        """This class has no cape: a wish for one is answered, not swallowed."""
        with self.assertRaisesRegex(FormatError, 'cape'):
            port_convert.Ported(self.source, self.target, port_convert.settings(cape='torso'))
        port_convert.Ported(self.source, self.target, port_convert.settings(cape='off'))

    def test_shoulders_of_women(self):
        """The skeleton of Serra has narrow shoulders. A woman keeps half of her own width unless the user wants it otherwise."""
        target = MadeTarget('Serra')
        self.assertEqual(port_convert.Ported(self.source, target).settings['fit'], {'shoulders': 0.5})
        self.assertEqual(port_convert.Ported(self.source, target, port_convert.settings(fit={'shoulders': 1})).settings['fit'], {'shoulders': 1})
        self.assertEqual(self.ported.settings['fit'], {})
        line = next(l for l in port_check.check(port_convert.Ported(self.source, target), port_check.Trial(target, PLAN)).lines if l['what'] == 'limb')
        self.assertRegex(line['text'], '--fit (arms|legs|shoulders|hips|trunk)=0 to 1')

    def test_cape_names(self):
        for name, wanted in (('torso_cape', True), ('cloak2', True), ('hips_cape_tcw', True), ('escape', False), ('chest_capebaggy', False)):
            self.assertEqual(bool(port_convert.CAPE.search(name)), wanted, name)


class Checks(Made):
    def test_verdict(self):
        trial = port_check.Trial(self.target, PLAN)
        self.assertEqual(len(trial.frames), port_check.FRAMES)
        verdict = port_check.check(self.ported, trial)
        lines = {l['what']: l for l in verdict.lines}
        for what in ('stretch', 'spikes', 'floor', 'cut', 'neighbour', 'hand weapon_R', 'limits', 'joints', 'arms inside'):
            self.assertIn(what, lines)
        for what in ('spikes', 'cut', 'neighbour', 'joints', 'limits', 'arms inside'):
            self.assertEqual(lines[what]['level'], port_check.OK, lines[what]['text'])
        self.assertEqual(trial.picture_frames(), [('test', 4)])
        json.dumps(verdict.data())

    def test_numbers_that_are_none(self):
        """Nothing is greater than "no number", so it has to be asked for."""
        for value in (np.nan, np.inf):
            ported = port_convert.Ported(self.source, self.target)
            ported.surfaces[3].lods[0].places[5] = value
            verdict = port_check.check(ported, port_check.Trial(self.target, PLAN))
            self.assertEqual(verdict.level, port_check.BAD)
            json.dumps(verdict.data(), allow_nan=False)
        verdict = port_check.Verdict()
        verdict.measure('x', float('nan'), [1, 2], 'x')
        self.assertEqual(verdict.level, port_check.BAD)

    def test_inside_out_is_refused(self):
        """A model turned inside out can keep all its lengths."""
        ported = port_convert.Ported(self.source, self.target)
        for surface in ported.surfaces:
            surface.lods[0].normals = -surface.lods[0].normals
        self.assertEqual(port_check.check(ported, port_check.Trial(self.target, PLAN)).level, port_check.BAD)

    def test_stretch_against_the_real_model(self):
        """An arm twice as long as its author made it is stretched, also when it does not get longer in any clip."""
        ported = port_convert.Ported(self.source, self.target)
        before = port_check.check(ported, port_check.Trial(self.target, PLAN)).numbers['stretch_worst']
        ported.size /= 3
        self.assertGreater(port_check.check(ported, port_check.Trial(self.target, PLAN)).numbers['stretch_worst'], before + 5)

    def test_surrounded(self):
        corners = np.array([[0, 0, 0], [9, 0, 0], [0, 9, 0], [0, 0, 9]], float)[[[0, 2, 1], [0, 1, 3], [0, 3, 2], [1, 2, 3]]]
        np.testing.assert_allclose(port_check.surrounded(np.array([[1.0, 1, 1], [5, 5, 5], [-1, 2, 2]]), corners), [1, 0, 0], atol=1e-4)

    def test_arms_in_the_trunk(self):
        """The first skin does not show the right hand, so that one does not count."""
        trial, found = port_check.Trial(self.target, PLAN), []
        for moved in ((), ('r_hand',), ('l_arm', 'l_hand')):
            ported = port_convert.Ported(self.source, self.target)
            for surface in ported.surfaces:
                if surface.name in moved:
                    surface.lods[0].places[:] = 0, 0, 45
            verdict = port_check.check(ported, trial)
            found.append((verdict.numbers['arms inside'], next(l['level'] for l in verdict.lines if l['what'] == 'arms inside')))
        self.assertEqual(found[:2], [(0, port_check.OK)] * 2)
        self.assertGreater(found[2][0], 30)
        self.assertEqual(found[2][1], port_check.LOOK)

    def test_clips_of_the_face_alone(self):
        """They move nothing but the face; the body stands, and the face stays on its head."""
        turn = np.array([[0.0, -1, 0, 0], [1, 0, 0, 0], [0, 0, 1, 0]])
        moved = np.array([[1.0, 0, 0, 5], [0, 1, 0, 0], [0, 0, 1, 0]])
        far = np.array([[1.0, 0, 0, 0], [0, 1, 0, -60], [0, 0, 1, 0]])
        target = types.SimpleNamespace(names=['root', 'head_g', 'f_jaw_g', 'f_lip_g'], parents=[-1, 0, 1, 2])
        stance = np.stack([np.eye(3, 4), turn, turn, turn])[None]
        final = np.stack([far, far, ghoul2.multiply(far, moved), ghoul2.multiply(far, moved)])[None]
        out = port_check.on_top(target, 'a/x_meshanim_mouth', final, stance)
        np.testing.assert_allclose(out[0, :2], stance[0, :2])
        np.testing.assert_allclose(out[0, 2:], np.stack([ghoul2.multiply(turn, moved)] * 2))
        self.assertIs(port_check.on_top(target, 'a/x_nav_run', final, stance), final)

    def test_own_clips_of_every_class(self):
        """Vader's clips are called "vader_", those of Ben Kenobi "oldobi_". What was not tried is said."""
        plan = port_check.plan()
        entry = next(e for e in plan['clips'] if e['kind'] == 'attack')
        self.assertEqual(port_check.names_of(entry, 'darthvader', plan)[0], 'vader_atk_fe')
        self.assertEqual(port_check.names_of(entry, 'obiold', plan)[0], 'oldobi_atk_fe')
        self.assertEqual(port_check.names_of(entry, 'anakin', plan)[0], 'anakin_atk_fe')
        more = dict(PLAN, clips=PLAN['clips'] + [{'kind': 'saber lock', 'names': ['{who}_nothing']}])
        trial = port_check.Trial(self.target, more)
        self.assertEqual(trial.missing, ['saber lock'])
        line = next(l for l in port_check.check(self.ported, trial).lines if l['what'] == 'not tried')
        self.assertIn('saber lock', line['text'])

    def test_hilt_without_a_hand(self):
        ported = port_convert.Ported(self.source, self.target)
        for surface in ported.surfaces:
            if surface.name in ('l_hand', 'l_arm'):
                surface.lods[0].bones[:] = self.target.number['elbow_L_g']
        verdict = port_check.check(ported, port_check.Trial(self.target, PLAN))
        self.assertEqual([l['level'] for l in verdict.lines if l['what'] == 'hands'], [port_check.LOOK])
        self.assertNotIn('hand weapon_L', [l['what'] for l in verdict.lines])

    def test_spike_is_refused(self):
        ported = port_convert.Ported(self.source, self.target)
        arm = next(s for s in ported.surfaces if s.name == 'r_arm').lods[0]
        arm.bones[:] = np.where(np.arange(len(arm.bones))[:, None] % 2 == 0, self.target.number['ankle_L_g'], arm.bones)
        verdict = port_check.check(ported, port_check.Trial(self.target, PLAN))
        self.assertEqual(next(l['level'] for l in verdict.lines if l['what'] == 'spikes'), port_check.BAD)
        self.assertEqual(verdict.level, port_check.BAD)


class Packages(Made):
    def build(self, **chosen):
        name = chosen.pop('name', None)
        return port_build.build(port_convert.Ported(self.source, self.target, port_convert.settings(**chosen)), name)

    def test_files(self):
        package = self.build()
        home = 'models/players/tester_rots/'
        self.assertEqual({p[len(home):] for p in package.files if p.startswith(home)},
                         {'model.glm', 'model_default.skin', 'model_blue.skin', 'icon_default.jpg', 'sounds.cfg', 'behavior.beh', 'rots.cfg', 'port.json'})
        self.assertEqual(package.files[home + 'sounds.cfg'].split(), [b'tester', b'f'])
        self.assertIn(b'name "tester"', package.files[home + 'rots.cfg'])
        self.assertIn(b'standin kyle', package.files[home + 'rots.cfg'])
        self.assertIn('skins without a picture (the menu does not list them, as with the original): blue', package.notes)
        self.assertIn('textures and shaders stay in b_tester.pk3; the model needs that pack', package.notes)
        self.assertIn('not carried over: notes.txt', package.notes)

    def test_npc_and_bot(self):
        """Both are called like the model, hold the hilts of the class and speak with the voice of the original."""
        files = self.build().files
        npc, bot = files['ext_data/npcs/tester_rots.npc'].decode(), files['scripts/tester_rots.bot'].decode()
        hilt = native.hilt_name(native.BODIES[self.target.fighter.body].hilts[0][0]) + '_blue'
        self.assertEqual(re.findall(r'(?m)^(\w+)$', npc), ['tester_rots', 'tester_rots_ally'])
        for line in ('playerModel\ttester_rots', 'fullName\t"tester"', 'saber\t\t' + hilt, 'snd\t\ttester'):
            self.assertEqual(npc.count('\t%s\n' % line), 2, line)
        self.assertNotIn('customSkin', npc)
        for line in ('name\t\t"ROTS tester"', 'model\t\ttester_rots', 'saber1\t\t"%s"' % hilt, 'saber2\t\t"none"'):
            self.assertIn(line + '\n', bot)
        long = port_build.computer_files(self.source, self.target, 'x', 'The one; whose name has no end at all', 'kyle')
        self.assertIn(b'name\t\t"ROTS The one  whose name has no end"\n', long['scripts/x.bot'])

    def test_npc_of_a_model_in_three_parts(self):
        source = types.SimpleNamespace(skins={n + '.skin': [] for n in ('head_a1', 'head_b1', 'torso_a1', 'lower_c1')})
        source.first_skins = lambda: port_source.Source.first_skins(source)
        files = port_build.computer_files(source, self.target, 'x', 'X', 'x')
        self.assertIn(b'customSkin\t"head_a1|torso_a1|lower_c1"\n', files['ext_data/npcs/x.npc'])
        self.assertIn(b'model\t\tx/head_a1|torso_a1|lower_c1\n', files['scripts/x.bot'])

    def test_name_of_an_npc(self):
        extra = pack(self.room(), 'z.pk3', {'ext_data/npcs/z.npc': '// old_name {\nGuard\n{\n\tplayerModel x\n}\nChief_Ally {\n}\n'})
        with port_source.Files(self.folder, [extra]) as files:
            source = port_source.Source(files, 'tester')
            for name in ('guard', 'chief'):
                with self.assertRaisesRegex(FormatError, 'NPC'):
                    port_build.checked_name(source, name)
            self.assertEqual(port_build.checked_name(source, 'old_name'), 'old_name')

    def test_name_of_a_file(self):
        """The pack has files outside its own folder too. They replace none of the installation, unless an earlier result put them there."""
        extra = self.room()
        pack(extra, 'z.pk3', {'shaders/people.shader': 'x', 'ext_data/npcs/many.npc': 'guard\n{\n}\n'})
        os.makedirs(os.path.join(extra, 'scripts'))
        with open(os.path.join(extra, 'scripts', 'robot.bot'), 'w') as out:
            out.write('a loose one')
        with port_source.Files(self.folder, [extra]) as files:
            for name in ('people', 'many', 'robot'):
                with self.assertRaisesRegex(FormatError, 'would replace'):
                    port_build.checked_name(port_source.Source(files, 'tester'), name)
        for loose in (False, True):
            installed = self.room()
            port_build.save(self.build(textures='copy'), installed, loose)
            with port_source.Files(self.folder, [installed]) as files:
                self.assertTrue(files.has('shaders/tester_rots.shader') and files.has('scripts/tester_rots.bot'))
                self.assertEqual(port_build.checked_name(port_source.Source(files, 'tester')), 'tester_rots')

    def test_model(self):
        model = self.build().model
        self.assertEqual(model.skeleton, self.target.path)
        self.assertGreater(len(model.surfaces[0].lods), 1, 'levels of detail')
        names = {s.name: s for s in model.surfaces}
        for tag, bone in (('*r_hand', 'weapon_R'), ('*l_hand', 'weapon_L'), ('lower_lumbar', 'root_g'), ('*head_top', 'head_g')):
            self.assertTrue(names[tag].flags & ghoul2.BOLT)
            self.assertEqual(names[tag].lods[0].bones[2][0], self.target.number[bone])
        self.assertTrue(names['torso_cap_head'].flags & ghoul2.OFF)

    def test_record(self):
        record = self.build(size=1.1).record
        self.assertEqual(record['source']['sha256'], port_build.digest(self.source.data))
        self.assertEqual((record['class'], record['settings']['size']), ('Anakin', 1.1))
        self.assertEqual(record['mapping']['lhand'], {'part': 'lhand', 'to': 'wrist_L_g', 'confidence': 1.0, 'why': 'the same name as in the humanoid'})
        self.assertIn('models/players/tester_rots/port.json', record['files'])
        self.assertTrue(port_build.record_of(lambda: json.dumps(record).encode()))
        self.assertIsNone(port_build.record_of(lambda: b'{"version": 1, "tool": "another"}'))

    def test_textures_are_copied(self):
        package = self.build(textures='copy')
        home = 'models/players/tester_rots/'
        self.assertEqual(package.files[home + 'body.jpg'], b'body')
        self.assertEqual(package.files[home + 'face.jpg'], b'face')
        skin = dict(port_source.read_skin(package.files[home + 'model_default.skin'].decode()))
        self.assertEqual((skin['torso'], skin['head'], skin['r_hand']), (home + 'body', home + 'face', '*off'))
        script = package.files['shaders/tester_rots.shader'].decode()
        self.assertIn('map %sface\n' % home, script)
        self.assertIn('map gfx/shared\n', script, 'a file of the game itself stays where it is')
        self.assertFalse(any('gfx/' in p for p in package.files))

    def test_names(self):
        made = lambda name, skin: port_build.name_for(types.SimpleNamespace(name=name, skins={skin: []}, icons=[]))
        self.assertEqual(port_build.result_name('Kyle'), 'kyle_rots')
        self.assertEqual(made("C'baoth the 2nd", 'model_default.skin'), 'c_baoth_the_2nd_rots')
        short = made('somebody_with_a_long_name', 'model_hooded_beardless.skin')
        self.assertEqual((short[-5:], len('models/players/%s/model_hooded_beardless.skin' % short)), ('_rots', 63))
        for name in ('with space', '../up', 'a/b', 'x' * 45):
            with self.assertRaises(FormatError, msg=name):
                self.build(name=name)

    def test_names_of_others(self):
        """Not the name of a model that is there, nor one of the original characters and skeletons, nor that of a pack of the game."""
        for name in ('tester', 'thing', 'rots_anakin', 'rots_rig_human', '_humanoid', '_humanoid_x', 'assets0', 'b_tester'):
            with self.assertRaises(FormatError, msg=name):
                self.build(name=name)
        self.assertEqual(self.build(name='another').record['name'], 'another')

    def test_shortened_name_is_said(self):
        source = types.SimpleNamespace(name='somebody_with_a_long_name', skins={'model_hooded_beardless.skin': []}, icons=[], files=self.files)
        self.assertIn('somebody_with_a_long_name', port_build.short_note(source, port_build.name_for(source)))
        self.assertIsNone(port_build.short_note(self.source, 'tester_rots'))

    def test_two_models_with_one_name(self):
        """"old man" and "old_man" both become "old_man_rots": the second does not replace the first without a word."""
        for loose in (False, True):
            folder, package = self.room(), self.build()
            path = port_build.save(package, folder, loose)
            before = content(path if not loose else os.path.join(path, 'port.json'))
            package.record['source'] = dict(package.record['source'], model='te-ster')
            with self.assertRaisesRegex(FormatError, 'tester.*--name'):
                port_build.save(package, folder, loose)
            self.assertEqual(content(path if not loose else os.path.join(path, 'port.json')), before)

    def test_files_added_to_a_pack(self):
        folder, package = self.room(), self.build()
        path = port_build.save(package, folder)
        with zipfile.ZipFile(path, 'a') as out:
            out.writestr('sound/chars/tester_rots/taunt.wav', b'mine')
        before = content(path)
        with self.assertRaisesRegex(FormatError, 'taunt.wav'):
            port_build.save(package, folder)
        self.assertEqual(content(path), before)

    def test_letters_outside_latin1(self):
        """The fighter files hold Latin 1. Another title is refused with a sentence, a folder in other letters keeps its bytes."""
        with self.assertRaisesRegex(FormatError, '--title'):
            port_build.build(self.ported, title='\u0414\u0430\u0440\u0442')
        folder = '\u0434\u0430\u0440\u0442'
        old = {n: self.files.read(n) for n in self.files.names('models/players/tester/')}
        extra = pack(self.room(), 'z.pk3', {n.replace('/tester/', '/%s/' % folder): d for n, d in old.items()})
        with port_source.Files(self.folder, [extra]) as files:
            source = port_source.Source(files, folder)
            source.bones.name, source.bones.names = 'models/players/_humanoid/_humanoid', source.bones.names + ['x'] * (53 - len(source.bones.names))
            text = port_build.build(port_convert.Ported(port_source.Source(files, folder), self.target), 'dart_rots', 'Dart').files
            self.assertIn('models/players/dart_rots/model.glm', text)
            self.assertEqual(port_build._stand_in(source, 'standin mace').encode('latin1'), folder.encode('utf8'))
        self.assertIn('\nstandin "old man"\n', port_build._fighter_text('name x\nstandin y\n', 'x', 'old man'), 'the engine ends a word at a blank')
        self.assertNotIn('\nclass Vader', port_build._fighter_text('name x\nclass Anakin\nstandin y\n', 'x\nclass Vader', 'y'))

    def test_title_of_blanks(self):
        files = port_build.build(self.ported, title='  \t ').files
        self.assertIn(b'name "tester"\n', files['models/players/tester_rots/rots.cfg'])
        self.assertIn(b'name\t\t"ROTS tester"\n', files['scripts/tester_rots.bot'])
        self.assertIn(b'name\t\t"ROTS tester_rots"\n', port_build.build(self.ported, title=';%').files['scripts/tester_rots.bot'])

    def test_record_names_the_pack_of_the_skeleton(self):
        self.assertEqual(self.build().record['source']['skeleton_pack'], 'assets1.pk3')

    def test_any_order_of_surfaces(self):
        """Some models have their root somewhere in the middle, or two of them."""
        made = [types.SimpleNamespace(parent=p) for p in (2, 0, -1, 1, 2, -1)]
        self.assertEqual(port_build._parents_first(made), [2, 0, 1, 3, 4, 5])
        ported = port_convert.Ported(self.source, self.target)
        number = len(ported.surfaces)
        ported.surfaces = [ported.surfaces[-1]] + ported.surfaces[:-1]
        for surface in ported.surfaces:
            surface.parent = (surface.parent + 1) % number if surface.parent >= 0 else -1
        model = port_build.build(ported, with_levels=False).model
        parents = {s.name: model.surfaces[s.parent].name for s in model.surfaces[1:]}
        self.assertEqual((model.surfaces[0].name, parents['*head_top'], parents['l_hand']), ('hips', 'head', 'torso'))

    def test_stand_in(self):
        source = types.SimpleNamespace(name='kyle', path='models/players/kyle/model.glm', files=types.SimpleNamespace(spelled=lambda path: path),
                                       bones=types.SimpleNamespace(names=[''] * 53, name='models/players/_humanoid/_humanoid'))
        self.assertEqual(port_build._stand_in(source, 'standin mace'), 'kyle')
        source.bones.names.append('')
        self.assertEqual(port_build._stand_in(source, 'class x\nstandin mace\n'), 'mace')

    def test_foreign_pack_stays(self):
        folder, package = self.room(), self.build()
        path = pack(folder, 'tester_rots.pk3', {'models/players/tester_rots/model.glm': 'of somebody else'})
        before = content(path)
        with self.assertRaisesRegex(FormatError, 'not made by this tool'):
            port_build.save(package, folder)
        self.assertEqual(content(path), before)

    def test_own_pack_is_replaced(self):
        folder, package = self.room(), self.build()
        path = port_build.save(package, folder)
        first = content(path)
        self.assertEqual(port_build.save(package, folder), path)
        self.assertEqual(content(path), first, 'the same input gives the same pack')
        self.assertEqual(os.listdir(folder), ['tester_rots.pk3'])

    def test_loose_files(self):
        folder, package = self.room(), self.build(textures='copy')
        home = port_build.save(package, folder, loose=True)
        with open(os.path.join(home, 'mine.txt'), 'w') as out:
            out.write('mine')
        port_build.save(self.build(), folder, loose=True)
        self.assertTrue(os.path.exists(os.path.join(home, 'mine.txt')))
        self.assertFalse(os.path.exists(os.path.join(home, 'body.jpg')), 'an old file of the tool goes')
        self.assertFalse(os.path.exists(os.path.join(folder, 'shaders', 'tester_rots.shader')))

    def test_loose_foreign_files_stay(self):
        folder, package = self.room(), self.build(textures='copy')
        os.makedirs(os.path.join(folder, 'shaders'))
        with open(os.path.join(folder, 'shaders', 'tester_rots.shader'), 'w') as out:
            out.write('of somebody else')
        with self.assertRaisesRegex(FormatError, 'not made by this tool'):
            port_build.save(package, folder, loose=True)
        self.assertFalse(os.path.exists(os.path.join(folder, 'models')))

    def test_output_folder(self):
        for folder in (os.path.join(self.folder, 'x'), self.folder, os.path.dirname(os.path.abspath(__file__))):
            with self.assertRaises(FormatError):
                port.output_folder(folder, self.folder)
        self.assertFalse(os.path.exists(os.path.join(self.folder, 'x')))
        for folder in (os.path.join(self.place.name, 'nicjk'), self.place.name):
            with self.assertRaises(FormatError, msg='beside "base"'):
                port.output_folder(folder, self.folder)
        self.assertEqual(os.listdir(self.place.name), ['base'])
        drive = os.path.abspath(os.sep)
        self.assertEqual(port._whole_game(os.path.join(drive, 'base')), os.path.join(drive, 'base'), 'a whole drive is no game')
        wanted = os.path.join(self.room(), 'new')
        self.assertEqual(port.allowed_folder(wanted, self.folder), wanted)
        self.assertFalse(os.path.exists(wanted))
        self.assertEqual(port.output_folder(wanted, self.folder), wanted)
        self.assertTrue(os.path.isdir(wanted))


class ManyVertices(Made):
    def test_cut(self):
        """A surface over the limits of the engine falls into pieces, and a second export gives the same as the first."""
        bone = self.target.number['spine3_g']
        self.ported.surfaces[1].lods = [tube(np.linspace([0, 0, 46], [0, 0, 58], 150), 5, [bone] * 150)]
        self.assertFalse(port_build.fits(self.ported.surfaces[1]))
        for _ in range(2):
            package = port_build.build(self.ported, with_levels=False)
            model = package.model
            pieces = [s for s in model.surfaces if s.name.startswith('torso') and not s.flags]
            self.assertGreater(len(pieces), 1)
            self.assertTrue(all(port_build.fits(s) for s in model.surfaces))
            self.assertEqual(sum(len(s.lods[0].triangles) for s in pieces), len(self.ported.surfaces[1].lods[0].triangles))
            skin = dict(port_source.read_skin(package.files['models/players/tester_rots/model_default.skin'].decode()))
            self.assertTrue(all(s.name in skin for s in pieces))
            parents = {s.name: model.surfaces[s.parent].name for s in model.surfaces[1:]}
            self.assertEqual((parents['l_hand'], parents['head'], parents['l_leg']), ('torso', 'torso', 'hips'))


class Pictures(unittest.TestCase):
    def test_nearest_surface_is_seen(self):
        square = np.array([[-5, 0, -5], [5, 0, -5], [5, 0, 5], [-5, 0, 5]], float)
        paint = lambda colour: np.full((2, 2, 4), colour + (255,), np.uint8)
        make = lambda shift, colour: port_view.Piece(square + [0, shift, 0], [[0, 0, 1]] * 4, np.zeros((4, 2)), [[0, 2, 1], [0, 3, 2]], paint(colour))
        front = port_view.Camera(0, centre=(0, 0, 0), height=20, size=(40, 40))
        for order in (1, -1):
            pieces = [make(-3, (255, 0, 0)), make(3, (0, 255, 0))][::order]
            pixel = np.asarray(port_view.draw(pieces, front))[20, 20]
            self.assertGreater(int(pixel[0]), 2 * int(pixel[1]))
        behind = port_view.Camera(180, centre=(0, 0, 0), height=20, size=(40, 40))
        np.testing.assert_array_equal(np.asarray(port_view.draw([make(0, (255, 0, 0))], behind))[20, 20], port_view.BACK.astype(np.uint8), 'one side only')


class Looking(Made):
    """What is shown before and beside a conversion."""

    def test_tree(self):
        self.assertEqual(port_look.tree([-1, 0, 0, 1]), [(0, 0), (1, 1), (3, 2), (2, 1)])
        self.assertEqual([port_look.region(p) for p in ('lower_lumbar', 'lhumerus', 'rtalus', 'leye', 'r_d1_j1', 'jaw', 'pelvis')],
                         ['trunk', 'left arm', 'right leg', 'head', 'right arm', 'head', 'trunk'])

    def test_model_facts(self):
        facts = port_look.model_facts(self.source)
        self.assertEqual((facts['pack'], facts['skeleton_pack']), ('b_tester.pk3', 'assets1.pk3'))
        self.assertEqual({b['name'] for b in facts['bones']}, set(self.source.bones.names))
        self.assertEqual({s['name']: s['kind'] for s in facts['surfaces']}['*r_hand'], 'bolt')
        self.assertIn('notes.txt', facts['others'])
        self.assertTrue(facts['shaders'])

    def test_match(self):
        self.assertEqual(port_look.match(self.source, 'rots_rig_human')['state'], 'ready')
        names = [n.replace('lradius', 'something') for n in self.source.bones.names]
        source = types.SimpleNamespace(bones=port_source.Bones('x', names, self.source.bones.parents, self.source.bones.base))
        found = port_look.match(source, 'rots_rig_human')
        self.assertEqual(found['state'], 'no')
        self.assertIn('left forearm', found['text'])
        folder = self.room()
        with open(os.path.join(folder, port_bones.profile_name(source.bones.identity(), 'rots_rig_human')), 'w') as out:
            json.dump(dict(version=1, bones={n: 'lradius' for n in names if n == 'something'}), out)
        self.assertEqual(port_look.match(source, 'rots_rig_human', profiles=[folder])['state'], 'ready')

    def test_pairs(self):
        """Bones that belong together, and joints that the skeleton carries as it carries the mesh."""
        pairs = port_look.Pairs(self.ported)
        mine, other = {b['name']: b for b in pairs.source}, {b['name']: b for b in pairs.target}
        self.assertEqual((mine['lhand']['partner'], mine['lhand']['region']), ('wrist_L_g', 'left arm'))
        self.assertIn('lhand', other['wrist_L_g']['partners'])
        self.assertEqual(other['wrist_L_g']['region'], 'left arm')
        for name, bone in other.items():
            self.assertEqual(bool(bone['partners']), not bone['why'], name)
        i = self.source.bones.names.index('lhand')
        wrist = self.target.base[self.target.number['wrist_L_g']][:, 3]
        self.assertLess(np.linalg.norm(pairs.rest[i] - wrist), 0.5, 'the hand of the model lies on the wrist of the skeleton')
        self.assertLess(pairs.gaps['lhand'], 0.5)
        wrong = port_look.Pairs(port_convert.Ported(self.source, self.target, port_convert.settings(fit={'arms': 0})))
        self.assertGreater(wrong.gaps['lhand'], pairs.gaps['lhand'])

    def test_bone_with_two_names(self):
        """Where two characters need different bones, the file calls those of the second otherwise. "head_g" is then not his head."""
        target = MadeTarget()
        i = target.number['head_g']
        target.names = target.names[:i] + ['head_g_made'] + target.names[i + 1:] + ['head_g']
        target.parents = target.parents + [target.parents[i]]
        target.base = np.concatenate([target.base, target.base[i:i + 1] + 9])
        for chosen in ({}, {'cranium': 'head_g'}, {'cranium': 'HEAD_G_made'}):
            ported = port_convert.Ported(self.source, target, port_convert.settings(bones=chosen))
            pairs = port_look.Pairs(ported)
            other = {b['name']: b for b in pairs.target}
            self.assertEqual({b['name']: b['partner'] for b in pairs.source}['cranium'], 'head_g_made', chosen)
            self.assertEqual((other['head_g_made']['region'], other['head_g']['region']), ('head', 'other'))
            self.assertNotIn('head_g', [b['name'] for b in pairs.loose()[1]])
            self.assertEqual(port_build.build(ported).record['mapping']['cranium']['to'], 'head_g_made')

    def test_folders_beside(self):
        folder = self.room()
        for name in ('base', 'mod', 'empty'):
            os.makedirs(os.path.join(folder, name))
        for name in ('base', 'mod'):
            pack(os.path.join(folder, name), 'a.pk3', {'models/a.txt': 'a'})
        with port_source.Files(os.path.join(folder, 'base')) as files:
            self.assertEqual([os.path.basename(p) for p in port.neighbours(files)], ['mod'])
        with port_source.Files(os.path.join(folder, 'base'), [os.path.join(folder, 'mod')]) as files:
            self.assertEqual(port.neighbours(files), [])

    def test_pictures_of_an_unconverted_model(self):
        self.assertEqual(port.original(self.source)[:4], b'\x89PNG')
        port.original(self.source, 'blue')
        with self.assertRaisesRegex(FormatError, 'model_blue.skin'):
            port.original(self.source, 'green')

    def test_blobs_of_the_window(self):
        """The original with its bones, the result with the bones that it had, and the original character."""
        def read(data):
            size = int.from_bytes(data[:4], 'little')
            return json.loads(data[4:4 + size])
        trial = port_check.Trial(self.target, PLAN)
        made = port.Port(types.SimpleNamespace(target=lambda *_: (self.target, trial)), self.files, 'tester', 'Anakin')
        head = read(scene.original_model(self.source)[0])
        self.assertEqual((head['bones'], len(head['tints'])), (list(self.source.bones.names), len(self.source.bones.names)))
        head = read(scene.ported_model(made, marks=True)[0])
        self.assertEqual((head['bones'], head['marks']['bones']), (list(self.target.names), list(self.source.bones.names)))
        self.assertEqual(head['arrays']['marks']['shape'], [len(self.source.bones.names), 3])
        self.assertNotIn('marks', read(scene.ported_model(made)[0]))
        self.assertEqual(read(scene.target_model(made, rest=True))['title'], 'Anakin Skywalker')
        self.assertEqual([c['name'] for c in scene.ported_clips(made)], ['made/anakin_test', 'made/another'])
        self.assertEqual(read(scene.ported_clip(made, 'made/another'))['frames'], 4, 'any clip of the class, not only those of the checks')
        with self.assertRaises(FormatError):
            scene.ported_clip(made, 'made/unknown')

    def test_all_clips(self):
        some, every = port_check.Trial(self.target, PLAN), port_check.Trial(self.target, PLAN, every=True)
        self.assertEqual((some.count, every.count, len(every.final) - len(some.final)), (1, 2, port_check.FEWER))
        line = next(l for l in port_check.check(self.ported, every).lines if l['what'] == 'tried')
        self.assertRegex(line['text'], '^2 clips .* all others')

    def report(self, **changes):
        """The acceptance list as {what: (state, text)} of an exported model."""
        trial = port_check.Trial(self.target, PLAN)
        shop = types.SimpleNamespace(target=lambda *_: (self.target, trial), all_clips=lambda *_: trial)
        made = port.Port(shop, self.files, 'tester', 'Anakin')
        path, package = made.export(self.room(), accept=True, loose=changes.get('loose', False))
        if 'after' in changes:
            changes['after'](path, package, made)
        entries = port_report.lines(made, package, path, made.originals)
        return {what: (state, text) for state, what, text in entries}, port_report.text(made, entries), port_report.verdict(entries)

    def test_report(self):
        for loose in (False, True):
            lines, text, _ = self.report(loose=loose)
            for what in ('original model', 'skeleton and class', 'original pack', 'export', 'attachments', 'NPC and bot'):
                self.assertEqual(lines[what][0], 'yes', (what, lines[what]))
            self.assertEqual(lines['in the game'][0], 'open', 'the tool cannot know that')
            self.assertIn('no skeleton and no animation', lines['original skeleton'][1])
            self.assertIn('npc spawn tester_rots (an enemy)', lines['NPC and bot'][1])
            self.assertIn('addbot "ROTS tester"', lines['NPC and bot'][1])
            self.assertIn(port_build.digest(self.source.data), text)
            self.assertIn(port_build.MARK.decode(), text[:200])

    def test_animations_of_the_report(self):
        """What is wrong with a picture says nothing about the animations."""
        trial = port_check.Trial(self.target, PLAN)
        made = port.Port(types.SimpleNamespace(target=lambda *_: (self.target, trial)), self.files, 'tester', 'Anakin')
        state = lambda: {what: state for state, what, _ in port_report.lines(made)}['original animations']
        line = lambda what, level: dict(what=what, level=level, text='')
        made.checks().lines[:] = [line('stretch', 'ok'), line('textures', 'look'), line('tried', 'ok')]
        self.assertEqual(state(), 'yes')
        made.checks().lines[:] = [line('stretch', 'ok'), line('spikes', 'bad'), line('floor', 'look'), line('tried', 'ok')]
        self.assertEqual(state(), 'NO')
        made.checks().lines[:] = [line('stretch', 'ok')]
        self.assertEqual(state(), 'NO', 'nothing was tried')

    def test_hilts_of_the_report(self):
        """The class file of the made-up fighter names the hilt "one"."""
        lines, _, _ = self.report()
        self.assertEqual(lines['hilts'][0], 'look')
        self.assertIn('one: not in this installation', lines['hilts'][1])
        with tempfile.TemporaryDirectory() as folder:
            os.makedirs(os.path.join(folder, 'ext_data', 'sabers'))
            with open(os.path.join(folder, 'ext_data', 'sabers', 'some.sab'), 'w') as out:
                out.write('// hilts\nOne\n{\n\tname "The one"\n}\n')
            with port_source.Files(self.folder, [folder]) as files:
                made = types.SimpleNamespace(source=types.SimpleNamespace(files=files))
                package = types.SimpleNamespace(record={'name': 'a'}, files={'models/players/a/rots.cfg': b'hilts one one\n'})
                self.assertEqual(port_report._hilts(made, package), ('yes', 'one: installed'))

    def test_report_sees_what_is_wrong(self):
        def cut(path, package, made):
            with open(path, 'r+b') as out:
                out.truncate(200)
        lines, _, verdict = self.report(after=cut)
        self.assertEqual(lines['export'][0], 'NO')
        self.assertIn('not ready', verdict)

        def older(path, package, made):
            made.originals.before = [(1, 1)] * len(made.originals.before)
        self.assertEqual(self.report(after=older)[0]['original pack'][0], 'NO')

        def skeleton(path, package, made):
            package.files['models/players/x/x.gla'] = b''
        self.assertEqual(self.report(after=skeleton)[0]['original skeleton'][0], 'NO')


class CommandLine(Made):
    def run_port(self, *words):
        parser = argparse.ArgumentParser()
        port_cli.add(parser.add_subparsers(dest='command'))
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            code = port_cli.run(parser.parse_args(['port'] + list(words)))
        return code, out.getvalue()

    def test_list_and_show(self):
        code, text = self.run_port('list', self.folder)
        self.assertEqual(code, 0)
        self.assertIn('2 models, 1 can be ported', text)
        self.assertNotIn('thing', self.run_port('list', self.folder, '--portable')[1])
        self.assertIn('proposed  Serra', self.run_port('show', self.folder, 'tester')[1])
        self.assertIn('cannot be ported', self.run_port('show', self.folder, 'thing')[1])
        self.assertIn('Grievous', self.run_port('targets')[1])

    def test_packs_that_cannot_be_read_are_named(self):
        broken, folder = os.path.join(self.room(), 'broken.pk3'), self.room()
        with open(broken, 'w') as out:
            out.write('no pack')
        for words in (['list', self.folder], ['show', self.folder, 'tester'], ['map', 'game', self.folder, 'tester'],
                      ['export', 'game', self.folder, 'tester', '--class', 'Anakin', '-o', folder, '--no-picture']):
            self.assertRegex(self.shop(*words, '--add', broken)[1], '(?m)^PROBLEM .*broken.pk3', words)

    def test_folder_of_mappings(self):
        """A folder that is not there is a slip of the user, and the model is not made without his mapping."""
        path = os.path.join(self.room(), 'a file')
        with open(path, 'w') as out:
            out.write('x')
        for wrong in (path, path + ' that is not there'):
            with self.assertRaisesRegex(FormatError, 'no such folder'):
                self.run_port('map', 'game', self.folder, 'tester', '--profile', wrong)

    def test_mapping_kept_for_another_fighter(self):
        """On one skeleton a fighter may lack a bone that another one has: the rest of the kept mapping still counts."""
        folder = self.room()
        with open(os.path.join(folder, port_bones.profile_name(self.source.bones.identity(), 'rots_rig_human')), 'w') as out:
            json.dump(dict(version=1, bones={'cranium': 'f_jaw_g', 'lhand': 'elbow_L_g'}), out)
        code, text = self.shop('map', 'game', self.folder, 'tester', '--class', 'Anakin', '--profile', folder)
        self.assertEqual(code, 0)
        self.assertRegex(text, r'(?m)^  lhand .* elbow_L_g .*set by hand')
        self.assertRegex(text, r'(?m)^  cranium .* head_g ')
        self.assertIn('has no bone f_jaw_g', text)

    def shop(self, *words, wrong=(), files=()):
        """run_port with the made-up target instead of the game. wrong: names at which the conversion breaks down."""
        target = MadeTarget()
        trial = port_check.Trial(target, PLAN)

        class Shop:
            def __init__(self, _):
                pass

            def target(self, name, progress=None):
                return target, trial
        real = port_convert.Ported

        def ported(source, *rest):
            if source.name in wrong:
                raise IndexError('index 5000 is out of bounds')
            return real(source, *rest)
        with mock.patch.object(port_cli, 'Game', lambda *_: contextlib.nullcontext(None)), mock.patch.object(port, 'Workshop', Shop), \
                mock.patch.object(port_convert, 'Ported', ported):
            return self.run_port(*words)

    def twins(self):
        """--add with two more persons"""
        old = {n: self.files.read(n) for n in self.files.names('models/players/tester/')}
        return pack(self.room(), 'z.pk3', {n.replace('/tester/', '/%s/' % name): d for name in ('one', 'two') for n, d in old.items()})

    def test_batch_goes_on(self):
        """Whatever is wrong with one model, the others are made."""
        folder = self.room()
        words = ['export', 'game', self.folder, 'one', 'tester', 'nobody', 'two', '--class', 'Anakin', '-o', folder, '--no-picture', '--add', self.twins()]
        code, text = self.shop(*words, wrong=['tester'])
        self.assertEqual(code, 1)
        self.assertEqual(sorted(n for n in os.listdir(folder) if n.endswith('.pk3')), ['one_rots.pk3', 'two_rots.pk3'])
        self.assertIn('tester: NOT DONE', text)
        self.assertIn('IndexError', text)

    def test_again_with_damaged_records(self):
        """One changed port.json or a broken profile does not take the others along."""
        folder, twins = self.room(), self.twins()
        self.shop('export', 'game', self.folder, 'one', 'two', '--class', 'Anakin', '-o', folder, '--no-picture', '--add', twins)
        record = json.loads(zipfile.ZipFile(os.path.join(folder, 'one_rots.pk3')).read('models/players/one_rots/port.json'))
        packs = []
        for name, change in (('size', dict(settings=dict(record['settings'], size='big'))), ('source', dict(source=None)), ('class', {'class': 7})):
            packs.append(os.path.join(folder, name + '.json'))
            with open(packs[-1], 'w') as out:
                json.dump(dict(record, **change), out)
        result = self.room()
        code, text = self.shop('again', 'game', self.folder, *packs, os.path.join(folder, 'two_rots.pk3'), '-o', result, '--no-picture', '--add', twins)
        self.assertEqual((code, text.count('NOT DONE')), (1, 3))
        self.assertEqual([n for n in os.listdir(result) if n.endswith('.pk3')], ['two_rots.pk3'])
        self.assertEqual(content(os.path.join(result, 'two_rots.pk3')), content(os.path.join(folder, 'two_rots.pk3')), 'the same settings, the same bytes')
        names, _, _ = skeleton_of(JA_BODY)
        profile = os.path.join(self.room(), port_bones.profile_name(self.source.bones.identity(), 'rots_rig_human'))
        for data in ('{ "version": 1, ', '{"version": 1, "bones": {"lhand": 5}}', '{"version": 1, "bones": {}, "settings": 3}', '[]'):
            with open(profile, 'w') as out:
                out.write(data)
            code, text = self.shop('preview', 'game', self.folder, 'tester', '--class', 'Anakin', '-o', result, '--profile', os.path.dirname(profile))
            self.assertIn('NOT DONE', text)
            self.assertIn('profile', text)

    def test_again_keeps_to_free_names(self):
        folder = self.room()
        self.shop('export', 'game', self.folder, 'tester', '--class', 'Anakin', '-o', folder, '--no-picture')
        for name in ('thing', 'rots_yoda'):
            code, text = self.shop('again', 'game', self.folder, os.path.join(folder, 'tester_rots.pk3'), '--name', name, '-o', folder, '--no-picture')
            self.assertEqual(code, 1, text)
        self.assertEqual([n for n in os.listdir(folder) if n.endswith('.pk3')], ['tester_rots.pk3'])

    def test_again_writes_a_name_once(self):
        """Two results with one name in one call: the second does not replace the first without a word."""
        packs, result = [], self.room()
        for _ in range(2):
            folder = self.room()
            self.shop('export', 'game', self.folder, 'tester', '--class', 'Anakin', '-o', folder, '--no-picture')
            packs.append(os.path.join(folder, 'tester_rots.pk3'))
        code, text = self.shop('again', 'game', self.folder, *packs, '-o', result, '--no-picture')
        self.assertEqual((code, text.count('  written: '), text.count('NOT DONE')), (1, 1, 1))
        self.assertIn('has written "tester_rots" already', text)

    def test_again_says_which_pack_is_missing(self):
        folder, twins = self.room(), self.twins()
        self.shop('export', 'game', self.folder, 'one', '--class', 'Anakin', '-o', folder, '--no-picture', '--add', twins)
        _, text = self.shop('again', 'game', self.folder, os.path.join(folder, 'one_rots.pk3'), '-o', folder, '--no-picture')
        self.assertRegex(text, 'z.pk3.*--add')

    def test_foreign_picture_stays(self):
        folder = self.room()
        path = os.path.join(folder, 'tester_rots_preview.png')
        with open(path, 'wb') as out:
            out.write(b'of somebody else')
        with mock.patch.object(port.Port, 'preview', lambda self: port_view.png(np.zeros((2, 2, 3), np.uint8))):
            for _ in range(2):
                self.shop('preview', 'game', self.folder, 'tester', '--class', 'Anakin', '-o', folder)
        self.assertEqual(content(path), b'of somebody else')
        self.assertEqual(sorted(n for n in os.listdir(folder) if n.endswith('.png')), ['tester_rots_preview.png', 'tester_rots_preview_2.png', 'tester_rots_skeletons.png'])

    def test_name_with_brackets(self):
        old = {n: self.files.read(n) for n in self.files.names('models/players/tester/')}
        extra = pack(self.room(), 'z.pk3', {n.replace('/tester/', '/[ja]rey/'): d for n, d in old.items()})
        self.assertIn('[ja]rey  from', self.run_port('show', self.folder, '[ja]rey', '--add', extra)[1])

    def test_words(self):
        """The window hands the settings of each model to the command line."""
        parser = argparse.ArgumentParser()
        port_cli.add(parser.add_subparsers(dest='command'))
        for chosen in ({}, dict(size=1.07, turns={'rhand': [1.5, -2, 0]}, fit={'arms': 0.25}, bones={'a': 'lhand'}, cape='x,y', face=False, textures='copy', sabers=['a_b'], blade='green')):
            settings = port_convert.settings(**chosen)
            options = parser.parse_args(['port', 'export', 'g', 'j', 'a', '-o', 'o'] + port_cli.words(settings))
            self.assertEqual(port_cli._settings(options), settings)

    def test_classes_of_a_batch(self):
        self.assertEqual(port_cli._named(['a=Yoda', 'b'], 'Mace'), (['a', 'b'], {'a': 'Yoda', 'b': 'Mace'}))
        for again in ('a=Mace', 'A=Mace'):
            with self.assertRaisesRegex(FormatError, 'twice'):
                port_cli._named(['a=Yoda', again], None)

    def test_show(self):
        folder = self.room()
        code, text = self.run_port('show', self.folder, 'tester', '-o', folder, '--skin', 'blue')
        self.assertEqual((code, os.listdir(folder)), (0, ['tester_original.png']))
        self.assertRegex(text, r'(?m)^ +lradius$')
        self.assertRegex(text, r'(?m)^ +\*r_hand +bolt')

    def test_size_nought(self):
        parser = argparse.ArgumentParser()
        port_cli.add(parser.add_subparsers(dest='command'))
        with self.assertRaises(FormatError):
            port_cli._settings(parser.parse_args(['port', 'export', 'g', 'j', 'a', '-o', 'o', '--size', '0']))

    def test_options(self):
        parser = argparse.ArgumentParser()
        port_cli.add(parser.add_subparsers(dest='command'))
        words = ['port', 'export', 'g', 'j', 'a', '-o', 'o', '--bone', 'x=rhand', '--turn', 'lhand=1,2,3', '--fit', 'arms=0.5', '--no-face', '--copy-textures']
        chosen = port_cli._settings(parser.parse_args(words), {'size': 1.2, 'fit': {'legs': 0.1}})
        self.assertEqual(chosen, {'size': 1.2, 'fit': {'legs': 0.1, 'arms': 0.5}, 'turns': {'lhand': [1, 2, 3]}, 'bones': {'x': 'rhand'},
                                  'face': False, 'cape': 'auto', 'textures': 'copy', 'sabers': [], 'blade': None})
        for bad in (['--turn', 'lhand=1,2'], ['--fit', 'arms=x'], ['--bone', 'x']):
            with self.assertRaises(FormatError):
                port_cli._settings(parser.parse_args(words + bad))


@unittest.skipUnless(GAME and JA, 'ROTS_GAME and ROTS_JA_BASE are not both set')
class RealModels(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.game, cls.files = Game(GAME, os.environ.get('ROTS_CACHE')), port_source.Files(JA)
        cls.shop = port.Workshop(cls.game)

    @classmethod
    def tearDownClass(cls):
        cls.files.close()
        cls.game.close()

    def test_list(self):
        found = {e['name']: e for e in port.find(self.files)}
        for name in ('kyle', 'jedi_hm', 'jedi_hf', 'luke', 'tavion_new', 'jawa', 'saber_droid'):
            self.assertTrue(found[name]['portable'], name)
        for name in ('r2d2', 'atst', 'howler'):
            self.assertFalse(found[name]['portable'], name)
            self.assertTrue(found[name]['reason'])

    def test_models_fit(self):
        """The models of the first list: they pass, the hilt lies in the hand, and seams stay closed in every frame looked at."""
        for name, fighter in (('kyle', 'Anakin'), ('jedi_hm', 'Anakin'), ('luke', 'Anakin'), ('tavion_new', 'Serra'), ('jedi_hf', 'Serra')):
            with self.subTest(name):
                made = port.Port(self.shop, self.files, name, fighter)
                verdict = made.checks()
                # which textures there are is a matter of the installation: a mod may point to one that is not there
                bad = [line for line in verdict.lines if line['level'] != port_check.OK and line['what'] != 'textures']
                self.assertEqual(bad, [], verdict.lines)
                self.assertLess(self._gap(made), 0.05)

    def test_kinds_that_a_class_lacks(self):
        """That a class has no clip of a kind is said only where it is so."""
        for fighter, lacking in (('OldObiwan', []), ('Vader', ['face']), ('Yoda', ['cinematic entry', 'cinematic victory', 'face', 'cloak'])):
            self.assertEqual(self.shop.target(fighter)[1].missing, lacking, fighter)

    def test_bones_of_dooku(self):
        """His head and his face have bones of their own on the skeleton that he shares."""
        made = port.Port(self.shop, self.files, 'kyle', 'Dooku', port_convert.settings(bones={'cranium': 'head_g'}))
        self.assertEqual(next(line['to'] for line in made.mapping() if line['bone'] == 'cranium'), 'head_g_dooku')
        alone = [b['name'] for b in made.pairs().loose()[1]]
        self.assertEqual([name for name in alone if name + '_dooku' in made.target.names], [])

    def _gap(self, made):
        """The widest gap between vertices that lay on one point and had similar weights."""
        shown = [s for s in made.result.surfaces if not port_convert.is_tag(s) and not port_convert.is_lid(s) and len(s.lods[0].places)]
        original = [s for s in made.source.model.surfaces if not port_convert.is_tag(s) and not port_convert.is_lid(s) and len(s.lods[0].places)]
        groups = port_skin.same_points(np.concatenate([s.lods[0].places for s in original]))
        part = port_check._join([s.lods[0] for s in shown])
        full = np.zeros((len(groups), len(made.target.names)))
        for k in range(4):
            full[np.arange(len(groups)), part.bones[:, k]] += part.weights[:, k]
        order = np.argsort(groups, kind='stable')
        pairs = [(a, b) for a, b in zip(order, order[1:]) if groups[a] == groups[b] and np.abs(full[a] - full[b]).sum() < 0.3]
        a, b = np.array(pairs).T
        worst = 0.0
        for final in made.trial.final:
            places, _ = port_fit.carry(part.places, None, final, part.bones, part.weights)
            worst = max(worst, float(np.linalg.norm(places[a] - places[b], axis=1).max()))
        return worst

    def test_what_does_not_fit_is_refused(self):
        with self.assertRaisesRegex(FormatError, 'no bone for'):
            port.Port(self.shop, self.files, 'r2d2', 'Yoda')
        with tempfile.TemporaryDirectory() as folder:
            with self.assertRaisesRegex(FormatError, 'does not fit'):
                port.Port(self.shop, self.files, 'rancor', 'Anakin').export(folder)
            self.assertEqual(os.listdir(folder), [])

    def test_export(self):
        original = self.files.pack('models/players/luke/model.glm')
        before = os.stat(original)
        with tempfile.TemporaryDirectory() as folder:
            path, package = port.Port(self.shop, self.files, 'luke', 'Anakin').export(folder, title='Luke')
            with zipfile.ZipFile(path) as made:
                self.assertIsNone(made.testzip())
                self.assertIn(b'standin luke', made.read('models/players/luke_rots/rots.cfg'))
                model = ghoul2.ModelFile(made.read('models/players/luke_rots/model.glm'))
        self.assertTrue(all(port_build.fits(s) for s in model.surfaces))
        self.assertEqual(len(model.surfaces[0].lods), 4)
        self.assertEqual({'*r_hand', '*l_hand', 'lower_lumbar'} - {s.name for s in model.surfaces}, set())
        after = os.stat(original)
        self.assertEqual((before.st_size, before.st_mtime_ns), (after.st_size, after.st_mtime_ns))


if __name__ == '__main__':
    unittest.main()
