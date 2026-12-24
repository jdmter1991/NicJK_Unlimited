"""Checks of the mapping between the bones of the game and of Jedi Academy's skeleton and of its page in the window, of the
record that says where files come from, and of the capes. Made up data; with ROTS_GAME and ROTS_JA_BASE the real skeletons too."""
import json
import os
import sys
import tempfile
import unittest

import numpy as np

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import test_serve                                                                           # noqa: E402
from rots_core import coords, ghoul2, ja, ja_cape, ja_files, ja_map, ja_rest, native, provenance, serve    # noqa: E402
from rots_core.common import FormatError                                                    # noqa: E402
from rots_core.game import Game                                                             # noqa: E402
from rots_core.skeleton import Skeleton                                                     # noqa: E402

# name, parent, place in Jedi Academy's space: a body in the pose of the game, without anything of the game
BODY = (('root_g', '', (0, 0, 38)), ('spine1_g', 'root_g', (0, 0, 41)), ('spine2_g', 'spine1_g', (0, 0, 44)), ('spine3_g', 'spine2_g', (0, 0, 47)),
        ('neck_g', 'spine3_g', (0, 0, 54)), ('head_g', 'neck_g', (0, 0, 57)), ('f_eye_L_g', 'head_g', (1, -4, 58)), ('f_jaw_g', 'head_g', (0, -2, 56)),
        ('root_pelvis_g', 'root_g', (0, 0, 38)), ('c_hipFL_02_g', 'root_pelvis_g', (3, -5, 32)), ('c_hipFL_03_g', 'c_hipFL_02_g', (3, -5, 28)),
        ('ec_cape_01_g', 'spine3_g', (0, 5, 45)), ('ec_cape_02_g', 'ec_cape_01_g', (0, 5, 30)), ('ec_cape_03_L_g', 'ec_cape_02_g', (9, 2, 20)))
SIDE = (('clav_L_g', 'spine3_g', (2, 0, 50)), ('shoulder_L_g', 'clav_L_g', (7, 0, 50)), ('elbow_L_g', 'shoulder_L_g', (18, 0, 50)),
        ('forearmTwist_L_g', 'elbow_L_g', (22, 0, 50)), ('wrist_L_g', 'elbow_L_g', (27.6, 0, 50)), ('thumb1_L_g', 'wrist_L_g', (29.3, -2, 49.5)),
        ('thumb2_L_g', 'thumb1_L_g', (30.3, -2.5, 49.3)), ('index1_L_g', 'wrist_L_g', (31, -1, 50)), ('index2_L_g', 'index1_L_g', (32.3, -1, 49.7)),
        ('middle1_L_g', 'wrist_L_g', (31.3, 0, 50)), ('middle2_L_g', 'middle1_L_g', (32.7, 0, 49.6)),
        ('hip_L_g', 'root_pelvis_g', (3.2, -1, 33)), ('knee_L_g', 'hip_L_g', (3.2, -1, 19)), ('ankle_L_g', 'knee_L_g', (3.2, 1, 5)), ('toe_L_g', 'ankle_L_g', (3.2, -4, 0)))


def body(rename=lambda name: name, more=(), without=()):
    lines = list(BODY)
    for name, parent, (x, y, z) in SIDE:
        lines += [(name, parent, (x, y, z)), (name.replace('_L_', '_R_'), parent.replace('_L_', '_R_'), (-x, y, z))]
    lines = [line for line in lines + list(more) if line[0] not in without]
    names, bind = [line[0] for line in lines], np.repeat(np.eye(4)[None], len(lines), 0)
    # coords.points takes places of the game to Jedi Academy; here the other way round
    axes = coords.points(np.eye(3)) - coords.points(np.zeros((1, 3)))
    bind[:, 3, :3] = (np.array([line[2] for line in lines], float) - coords.points(np.zeros((1, 3)))) @ np.linalg.inv(axes)
    return Skeleton.merged([rename(name) for name in names], [names.index(line[1]) if line[1] else -1 for line in lines], bind)


class Proposal(unittest.TestCase):
    def test_the_places_of_the_made_up_body(self):
        np.testing.assert_allclose(coords.points(body().bind[:, 3, :3])[0], [0, 0, 38], atol=1e-6)

    def test_like_the_table(self):
        self.assertEqual([(bone, said, guess.to) for bone, said, guess in ja_map.differences(body(), ja_map.Bones())], [])
        drives, follows = ja_map.propose(body())
        self.assertEqual(set(drives), set(ja_map.DRIVES))
        self.assertEqual({guess.confidence for bone, guess in drives.items() if bone[1:] in ('humerus', 'tibia')}, {1.0})
        self.assertEqual(follows['ec_cape_03_L_g'].to, 'swinging')

    def test_without_names(self):
        whole, names = body(), {}
        nameless = body(lambda name: names.setdefault(name, 'b%d' % len(names)))
        table, (drives, follows) = ja_map.Bones(), ja_map.propose(nameless)
        for bone, guess in drives.items():
            of = table.of(bone, whole)
            self.assertEqual(guess.to, [names[whole.names[i]] for i in (of if isinstance(of, tuple) else (of,))], bone)
            self.assertEqual(guess.confidence, ja_map.SHAPE)
        wrong = [name for name in whole.names if follows[names[name]].to != table.rule(name)[0]]
        self.assertEqual(wrong, ['f_jaw_g'])               # a jaw is known by its name only

    def test_other_names(self):
        new = {'shoulder_L_g': 'LeftUpperArm', 'elbow_L_g': 'LeftForearm', 'wrist_L_g': 'LeftHand', 'knee_R_g': 'r_calf', 'head_g': 'Skull', 'spine2_g': 'Back2'}
        drives, _ = ja_map.propose(body(lambda name: new.get(name, name)))
        self.assertEqual([drives[bone].to for bone in ('lhumerus', 'lradius', 'lhand', 'rtibia', 'cranium')], [['LeftUpperArm'], ['LeftForearm'], ['LeftHand'], ['r_calf'], ['Skull']])

    def test_names_against_places(self):
        swapped = {'knee_L_g': 'ankle_L_g', 'ankle_L_g': 'knee_L_g'}
        drives, _ = ja_map.propose(body(lambda name: swapped.get(name, name)))
        self.assertLess(drives['ltibia'].confidence, ja_map.SHAPE)
        self.assertIn('its place speaks for ankle_L_g', drives['ltibia'].why)
        self.assertEqual(drives['rtibia'].confidence, ja_map.SURE)

    def test_a_body_without_some_bones(self):
        drives, _ = ja_map.propose(body(without=('forearmTwist_L_g',)))
        self.assertEqual((drives['lradiusX'].to, drives['lradiusX'].confidence), (['elbow_L_g'], ja_map.FOLLOWS))
        self.assertEqual(drives['rradiusX'].to, ['forearmTwist_R_g'])

    def test_a_strange_bone_has_an_answer(self):
        strange = body(more=[('antenna_g', 'head_g', (0, 1, 62)), ('satchel_g', 'root_pelvis_g', (5, 3, 36))])
        with self.assertRaisesRegex(FormatError, 'antenna_g'):
            ja_map.Bones().rule('antenna_g')
        _, follows = ja_map.propose(strange)
        self.assertEqual(follows['antenna_g'].to, 'cranium')
        self.assertEqual(ja_map.Bones(None, None, {'antenna_g': 'cranium'}).rule('Antenna_g'), ('cranium', 'l'))


class Changes(unittest.TestCase):
    def test_what_a_user_says_counts(self):
        bones = ja_map.Bones(None, {'cranium': 'neck_g', 'lower_lumbar': ['root_g', 'spine2_g']}, {'c_hipFL_02_g': 'lfemurYZ', 'wrist_R_g': 'cranium'})
        skeleton = body()
        self.assertEqual(skeleton.names[bones.of('cranium', skeleton)], 'neck_g')
        self.assertEqual([skeleton.names[i] for i in bones.of('lower_lumbar', skeleton)], ['root_g', 'spine2_g'])
        self.assertEqual((bones.rule('c_hipFL_02_g')[0], bones.region('c_hipFL_02_g')), ('lfemurYZ', 'l_leg'))
        self.assertEqual((bones.rule('wrist_L_g')[0], bones.region('wrist_L_g'), bones.region('wrist_R_g')), ('lhand', 'l_hand', 'head'))

    def test_slips_are_told(self):
        for drives, follows in (({'nose': 'head_g'}, None), ({'lhand': ['wrist_L_g', 'head_g']}, None)):
            with self.assertRaises(FormatError):
                ja_map.Bones(None, drives, follows)
        for drives, follows in (({'cranium': 'nose_g'}, None), (None, {'nose_g': 'cranium'}), (None, {'head_g': 'hat'})):
            with self.assertRaises(FormatError):
                ja_map.Bones(None, drives, follows).check(body().names, ['cranium'])
        ja_map.Bones(None, {'cranium': 'Head_g'}, {'HEAD_g': 'cranium', 'neck_g': 'waist'}).check(body().names, ['cranium'])

    def test_kept_and_read_again(self):
        with tempfile.TemporaryDirectory() as folder:
            self.assertFalse(ja_map.load([folder], 'yoda').changed)
            path = ja_map.save(folder, 'yoda', ja_map.Bones(None, {'cranium': 'neck_g'}, {'Head_g': 'thoracic'}), ja_map.propose(body()))
            self.assertEqual(os.path.basename(path), 'ja_map_yoda.json')
            for place in folder, path:
                bones = ja_map.load([place], 'yoda')
                self.assertEqual((bones.names('cranium'), bones.rule('head_g')[0], bones.path), (['neck_g'], 'thoracic', path))
            self.assertFalse(ja_map.load([folder], 'mace').changed)
            self.assertFalse(ja_map.load([path], 'mace').changed)
            for text in ('{', '[]', '{"version": 9}', '{"version": 1, "drives": {"cranium": 4}}', '{"version": 1, "follows": {"head_g": ["a"]}}'):
                with open(path, 'w') as out:
                    out.write(text)
                with self.assertRaises(FormatError, msg=text):
                    ja_map.load([folder], 'yoda')
            with self.assertRaises(FormatError):
                ja_map.load([os.path.join(folder, 'nothing')], 'yoda')

    def test_never_into_the_tool(self):
        before = sorted(os.listdir(ja_map.PROFILES))
        for folder in ja_map.PROFILES, os.path.join(ja_map.PROFILES, 'x'), os.path.dirname(ja_map.PROFILES):
            with self.assertRaises(FormatError):
                ja_map.save(folder, 'yoda', ja_map.Bones())
        self.assertEqual(sorted(os.listdir(ja_map.PROFILES)), before)

    def test_regions(self):
        table = ja_map.Bones()
        for name in body().names:                              # what a rule says about the part of the body agrees with the table
            if not name.startswith('ec_cape'):
                self.assertEqual(ja_map.region_of(*table.rule(name)), table.region(name) if name != 'root_g' else 'hips', name)


class Files(unittest.TestCase):
    def test_names_of_their_own(self):
        bots, npcs = set(), set()
        for name in native.BODIES:
            for text in native.bot_file(name), ja_files.bot_file(name):
                bots.add(text.split('"')[1])
            for text in native.npc_file(name), ja_files.npc_file(name):
                heads = [line for line in text.split('\n') if line and line[0].isalpha()]
                self.assertEqual((len(heads), text.count('{'), text.count('}')), (2, 2, 2))
                npcs.update(heads)
            self.assertLess(len('JA ' + native.BODIES[name].title), 36)          # MAX_NETNAME
        self.assertEqual((len(bots), len(npcs)), (2 * len(native.BODIES), 4 * len(native.BODIES)))

    def test_what_they_say(self):
        text = ja_files.npc_file('serra')
        self.assertIn('playerModel\trots_serra_ja\n', text)
        self.assertIn('saber2\t', text)
        self.assertNotIn('saberStyle', text)
        self.assertIn('FP_LIGHTNING\t3', ja_files.npc_file('dooku'))
        self.assertIn('FP_LIGHTNING\t0', ja_files.npc_file('yoda'))
        self.assertIn('model\t\trots_yoda_ja', ja_files.bot_file('yoda'))


class FakeGame:
    program = None

    def read(self, name):
        return name.encode()

    def info(self, name):
        return name, 1, 'chars.pak', 0, 0, 0, 1

    def text(self, name):
        return self.read(name).decode()


class Provenance(unittest.TestCase):
    def test_the_record(self):
        game, written = FakeGame(), {}
        recorded = provenance.Recorder(game, written.__setitem__, 'ja', dict(no_lod=False, rate=30, map=[]))
        with recorded.common():
            game.read('Shared.dat')
        with recorded('models/a/', bones={}) as write:
            game.text('Meshes/a.msh')
            write('models/a/model.glm', b'x')
        with recorded('models/b/') as write:
            game.read('b.msh')
        self.assertNotIn('read', game.__dict__)                # the game is as before
        self.assertEqual(set(written), {'models/a/model.glm', 'models/a/' + provenance.RECORD, 'models/b/' + provenance.RECORD})
        record = json.loads(written['models/a/' + provenance.RECORD])
        self.assertEqual(record['sources']['meshes\\a.msh'], [provenance.digest(b'Meshes/a.msh'), 'chars.pak'])
        self.assertEqual(set(record['sources']), {'shared.dat', 'meshes\\a.msh'})
        self.assertEqual((record['made'], record['files']), ({'command': 'ja', 'rate': 30}, ['models/a/model.glm', 'models/a/' + provenance.RECORD]))
        self.assertTrue(record['tool'].startswith('rots '))

    def test_a_failure_leaves_the_game_as_it_was(self):
        game = FakeGame()
        with self.assertRaises(ValueError), provenance.follow(game):
            raise ValueError
        self.assertNotIn('read', game.__dict__)


class Capes(unittest.TestCase):
    def test_halves(self):
        left, right = ja_rest.halves(np.array([[20.0, 0, 0], [0, 0, 0], [-20, 0, 0]]))
        np.testing.assert_allclose([left, right], [[1, 0.5, 0], [0, 0.5, 1]])

    def test_a_rigid_move_is_found(self):
        random = np.random.default_rng(1)
        rest, turn = random.normal(size=(30, 3)) * 10, np.linalg.qr(random.normal(size=(3, 3)))[0]
        turn *= np.sign(np.linalg.det(turn))
        found = ja_cape.rigid(rest, np.ones(30), (rest @ turn.T + [1, 2, 3])[None])
        np.testing.assert_allclose(found[0, :, :3], turn, atol=1e-6)
        np.testing.assert_allclose(found[0, :, 3], [1, 2, 3], atol=1e-6)

    def test_angles_are_settled_over_the_whole_move(self):
        """A state that is a little worse for a moment is kept, one that stays bad is left."""
        turn = 5.0 * (1 - np.eye(2))
        cost = np.zeros((20, 2))
        cost[:, 1], cost[8, 0] = 1, 5
        self.assertEqual(set(ja_cape.settled(cost, turn)), {0})
        cost[8:, 0] = 5
        self.assertEqual(ja_cape.settled(cost, turn).tolist(), [0] * 8 + [1] * 12)

    def test_smooth_keeps_what_is_still(self):
        still = np.ones((20, 3))
        np.testing.assert_allclose(ja_cape.smooth(still, 2.0), still)


class FakeHumanoid:
    """scene.OnHumanoid without a game: one body, its mapping"""

    def __init__(self):
        self.bones = ja_map.Bones()

    def mapping(self, body):
        return dict(name=body, drives=self.bones.drives, follows=self.bones.follows)

    def try_bones(self, body, drives, follows):
        bones = ja_map.Bones(None, drives, follows)
        bones.check(globals()['body']().names, [])
        self.bones = bones

    def keep_bones(self, body, folder):
        return ja_map.save(folder, body, self.bones)


class Window(unittest.TestCase):
    """The pages of the window for all this. The server is that of test_serve"""
    ask, _finished, tearDown = test_serve.ServerTest.ask, test_serve.ServerTest._finished, test_serve.ServerTest.tearDown

    def setUp(self):
        test_serve.ServerTest.setUp(self)
        self.window._humanoid = FakeHumanoid()
        self.window.ja_folder = os.path.join(self.place.name, 'ja')
        self.results = os.path.join(self.place.name, 'results')

    def test_the_page(self):
        self.assertEqual(self.ask('/jamap.js', key=None)[0], 200)

    def test_a_mapping_is_tried_and_kept(self):
        self.assertEqual(json.loads(self.ask('/api/ja/bones?name=yoda')[1]), {'name': 'yoda', 'drives': {}, 'follows': {}})
        status, data = self.ask('/api/ja/bones', body={'name': 'yoda', 'drives': {'cranium': 'neck_g'}})
        self.assertEqual((status, json.loads(data)['drives']), (200, {'cranium': ['neck_g']}))
        self.assertFalse(os.path.exists(self.results))                                          # tried is not kept
        self.assertEqual(self.ask('/api/ja/bones', body={'name': 'yoda', 'drives': {'cranium': 'nose_g'}})[0], 400)
        self.assertEqual(self.window._humanoid.bones.names('cranium'), ['neck_g'])               # the old one stays
        for folder in self.disc, ja_map.PROFILES, 'relative':
            self.assertEqual(self.ask('/api/ja/bones/keep', body={'name': 'yoda', 'drives': {'cranium': 'neck_g'}, 'folder': folder})[0], 400, folder)
        self.assertEqual(self.ask('/api/ja/bones/keep', body={'name': 'yoda', 'drives': {'cranium': 'neck_g'}, 'folder': self.results})[0], 200)
        self.assertEqual(ja_map.load([self.results], 'yoda').names('cranium'), ['neck_g'])

    def test_an_export_uses_what_was_kept(self):
        asked = []
        self.window._run = lambda job, words: asked.append(words) or 0
        self.window.export = serve.Window.export.__get__(self.window)
        for _ in range(2):
            self.ask('/api/export', body={'folder': self.results, 'profiles': {'yoda': 'ja', 'mace': 'native'}})
            self.assertEqual(self._finished()['state'], 'done')
            ja_map.save(self.results, 'yoda', ja_map.Bones(None, {'cranium': 'neck_g'}))
        self.assertEqual([words[0] for words in asked], ['native', 'ja', 'native', 'ja'])
        self.assertEqual(['--map' in words for words in asked], [False, False, False, True])
        self.assertEqual(asked[3][asked[3].index('--map') + 1], self.results)

    def test_the_cache(self):
        self.assertEqual(json.loads(self.ask('/api/cache')[1]), {'folder': None, 'files': []})
        self.window.cache = os.path.join(self.place.name, 'cache')
        os.makedirs(self.window.cache)
        for name in 'rots_index.json', 'a.txt':
            with open(os.path.join(self.window.cache, name), 'w') as out:
                out.write('four')
        files = json.loads(self.ask('/api/cache')[1])['files']
        self.assertEqual([(file['name'], file['size']) for file in files], [('a.txt', 4), ('rots_index.json', 4)])
        self.assertIn('archives', files[1]['what'])


@unittest.skipUnless(os.environ.get('ROTS_GAME') and os.environ.get('ROTS_JA_BASE'), 'needs ROTS_GAME and ROTS_JA_BASE')
class RealSkeletons(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.game, cls.base = Game(os.environ['ROTS_GAME'], os.environ.get('ROTS_CACHE')), ja.JaBase(os.environ['ROTS_JA_BASE'])

    @classmethod
    def tearDownClass(cls):
        cls.game.close()
        cls.base.close()

    def test_the_proposal_is_the_table(self):
        for name in sorted(set(native.BODIES) - {'jdbrute_b'}):          # he has a finger more, and no version on JA's skeleton
            found = ja_map.differences(Skeleton(native.body_mesh(self.game, name).bones), ja_map.Bones())
            self.assertEqual([(bone, said, guess.to) for bone, said, guess in found], [], name)

    def test_the_cape_of_a_set(self):
        fighter = ja.Fighter(self.game, self.base, 'vader')
        tails = [fighter.humanoid.number[tail] for tail in ('ltail', 'rtail')]
        clip = fighter.convert(fighter.plan['moves']['BOTH_RUN1']['clip'])
        self.assertIsNotNone(clip.cape)
        swing = clip.final[:, tails, :, :3] - clip.final[:1, tails, :, :3]
        self.assertGreater(np.abs(swing).max(), 0.05)          # it moves
        self.assertLess(np.abs(np.linalg.det(clip.final[:, tails, :, :3]) - 1).max(), 0.01)
        line = ja.read_animations(self.base.text(ja.HUMANOID + 'animation.cfg'))['BOTH_RUN1']
        plain = fighter.stock(np.arange(line[0], line[0] + line[1]))
        dressed = fighter.cape.stock(plain.copy(), {'BOTH_RUN1': (0,) + line[1:]})
        others = [i for i in range(plain.shape[1]) if i not in tails]
        np.testing.assert_array_equal(dressed[:, others], plain[:, others])
        self.assertTrue((dressed[:, tails] != plain[:, tails]).any())
        # a clip without an animation of the cape: it swings against his way, not to the side
        walk = fighter.convert('vader_nav_walk')
        self.assertIsNone(walk.cape)
        down = np.median(-walk.final[:, tails, :, 2], axis=(0, 1))
        self.assertGreater(down[1], 0.08)
        self.assertLess(abs(down[0]), 0.05)


if __name__ == '__main__':
    unittest.main()
