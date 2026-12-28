"""Checks of the Jedi Academy characters (rots.py ja).

Most of them work on a small body, a small humanoid and clips that are made up here. The class RealData needs both games:

  set ROTS_GAME=<folder with default.xbe and pak>
  set ROTS_JA_BASE=<Jedi Academy's base folder with assets0-3.pk3>
  python -m unittest discover -s tools/rots/tests"""
import os
import re
import sys
import unittest
from unittest import mock

import numpy as np

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))

import rots                                                                                 # noqa: E402
from rots_core import coords, ghoul2, ja, ja_body, ja_clips, ja_files, ja_match, ja_rest, ja_root, native       # noqa: E402
from rots_core.common import FormatError                                                    # noqa: E402
from rots_core.game import Game                                                             # noqa: E402
from rots_core.skeleton import Skeleton                                                     # noqa: E402
from rots_core.xbe.variants import EXTRAS                                                    # noqa: E402

ANIMATION_TABLE = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'codemp', 'cgame', 'animtable.h')


def turn(axis, degrees):
    """[3, 3] for column vectors"""
    axis, angle = ja_rest.unit(axis), np.radians(degrees)
    skew = np.array([[0, -axis[2], axis[1]], [axis[2], 0, -axis[0]], [-axis[1], axis[0], 0]])
    return np.eye(3) + np.sin(angle) * skew + (1 - np.cos(angle)) * skew @ skew


# --------------------------------------------------------------------------------- a humanoid and a body, both made up
def humanoid():
    middle = {'model_root': (0, 0, 0), 'pelvis': (0, 0, 40), 'Motion': (0, 0, 40), 'lower_lumbar': (0, 0, 43), 'upper_lumbar': (0, 0, 47),
              'thoracic': (0, 0, 51), 'cervical': (0, 0, 60), 'cranium': (0, 0, 64)}
    middle.update({name: (0, -3, 66) for name in ja_rest.HEAD_BONES})
    left = {'clavical': (2, 0, 58), 'humerus': (8, 0, 57), 'humerusX': (8, 0, 57), 'radius': (13, 1, 48), 'radiusX': (13, 1, 48),
            'hand': (17, -2, 40), 'hang_tag_bone': (18, -3, 38), '_d1_j1': (16, -4, 39), '_d1_j2': (16, -5, 38), '_d2_j1': (18, -4, 37),
            '_d2_j2': (18, -5, 35), '_d4_j1': (18, -1, 37), '_d4_j2': (18, -1, 35), 'femurYZ': (4, 0, 38), 'femurX': (4, 0, 38),
            'tibia': (4, -1, 21), 'talus': (4, 1, 4), 'tail': (3, 3, 36)}
    places = dict(middle)
    for side, sign in ('l', 1), ('r', -1):
        places.update({side + name: (sign * x, y, z) for name, (x, y, z) in left.items()})
    names = list(places)
    base = np.repeat(np.eye(3, 4)[None], len(names), 0)
    base[:, :, 3] = [places[name] for name in names]
    still = ghoul2.pack_frames([-1] + [0] * (len(names) - 1), np.repeat(np.eye(3, 4)[None], len(names), 0)[None])
    return ja_rest.Humanoid(ghoul2.SkeletonFile('made up', names, [-1] + [0] * (len(names) - 1), base, still))


GAME_BONES = {                                         # parent and place, in units and axes of Jedi Academy
    'root_g': (None, (0, 0, 44)), 'root_pelvis_g': ('root_g', (0, 0, 44)), 'spine1_g': ('root_g', (0, 0, 45)), 'spine2_g': ('spine1_g', (0, 0, 49)),
    'spine3_g': ('spine2_g', (0, 0, 53)), 'neck_g': ('spine3_g', (0, 0, 62)), 'head_g': ('neck_g', (0, 0, 66)),
    'clav_L_g': ('spine3_g', (2, 0, 60)), 'shoulder_L_g': ('clav_L_g', (9, 0, 60)), 'elbow_L_g': ('shoulder_L_g', (20, 1, 60)),
    'forearmTwist_L_g': ('elbow_L_g', (24, 0, 60)), 'wrist_L_g': ('elbow_L_g', (30, 0, 60)), 'thumb1_L_g': ('wrist_L_g', (31, -2, 59)),
    'thumb2_L_g': ('thumb1_L_g', (33, -3, 59)), 'index1_L_g': ('wrist_L_g', (34, -1, 60)), 'index2_L_g': ('index1_L_g', (36, -1, 60)),
    'middle1_L_g': ('wrist_L_g', (34, 1, 60)), 'middle2_L_g': ('middle1_L_g', (36, 1, 60)),
    'hip_L_g': ('root_pelvis_g', (4, 0, 41)), 'knee_L_g': ('hip_L_g', (4.5, -1, 23)), 'ankle_L_g': ('knee_L_g', (5, 1, 5)),
    'toe_L_g': ('ankle_L_g', (5, -5, 1)), 'c_hipB_g': ('root_pelvis_g', (0, 4, 38)), 'EC_cape1_g': ('spine3_g', (0, 5, 50))}


def body():
    bones = dict(GAME_BONES)
    bones.update({name.replace('_L_', '_R_'): (parent.replace('_L_', '_R_'), (-x, y, z)) for name, (parent, (x, y, z)) in GAME_BONES.items()
                  if '_L_' in name})
    names = list(bones)
    bind = np.repeat(np.eye(4)[None], len(names), 0)
    bind[:, 3, :3] = np.array([bones[name][1] for name in names]) / coords.SCALE @ np.linalg.inv(coords.AXES)
    return Skeleton.merged(names, [-1 if bones[n][0] is None else names.index(bones[n][0]) for n in names], bind)


def made_up_moves(skeleton, ticks=12):
    """[ticks, bones, 3, 4]: the whole body bends and turns, every joint a little, all of it still connected."""
    random, places = np.random.default_rng(7), coords.points(skeleton.bind[:, 3, :3])
    speed = np.linspace(0, 1, ticks)
    out = np.zeros((ticks, len(skeleton), 3, 4))
    for i, parent in enumerate(skeleton.parents):
        axis, most = random.normal(size=3), 35 if i else 10
        for t in range(ticks):
            here = np.eye(3, 4) if parent < 0 else out[t, parent]
            mine = here[:, :3] @ turn(axis, most * speed[t])
            out[t, i] = ja_rest.moved(mine, places[i], here[:, :3] @ places[i] + here[:, 3])
    return out


class Retarget(unittest.TestCase):
    def setUp(self):
        self.humanoid, self.skeleton = humanoid(), body()
        self.rest = ja_rest.Rest(self.skeleton, self.humanoid)

    def test_turns_go_the_shortest_way(self):
        random = np.random.default_rng(1)
        a, b = random.normal(size=(50, 3)), random.normal(size=(50, 3))
        a[0], b[0] = [0, 0, 1], [0, 0, -1]                             # straight back: any way round
        turns = ja_rest.shortest_turn(a, b)
        np.testing.assert_allclose((turns @ ja_rest.unit(a)[..., None])[..., 0], ja_rest.unit(b), atol=1e-9)
        np.testing.assert_allclose(turns @ np.swapaxes(turns, 1, 2), np.repeat(np.eye(3)[None], 50, 0), atol=1e-9)
        angles = np.arccos(np.clip((np.trace(turns, axis1=1, axis2=2) - 1) / 2, -1, 1))
        np.testing.assert_allclose(angles, np.arccos((ja_rest.unit(a) * ja_rest.unit(b)).sum(1)), atol=1e-6)

    def test_the_resting_body_gets_the_joints_of_the_humanoid(self):
        """Elbow, wrist, knee: the vertex at a joint of the game's body lands on the joint of Jedi Academy's skeleton."""
        for bone, joint, lower in ('lhumerus', 'elbow_L_g', 'lradius'), ('rradius', 'wrist_R_g', 'rhand'), ('lfemurYZ', 'knee_L_g', 'ltibia'):
            place = self.rest.at(joint)[None]
            np.testing.assert_allclose(self.rest.carry[bone].places(place)[0], self.humanoid.joint(lower), atol=1e-9)

    def test_weights(self):
        places = coords.points(self.skeleton.bind[:, 3, :3])
        for name in self.skeleton.names:
            number = self.skeleton.index(name)
            bones, weights = self.rest.skin(places[number][None] - [0, 0, 1], np.array([[number, 0, 0, 0]]), np.array([[1.0, 0, 0, 0]]))
            self.assertAlmostEqual(weights.sum(), 1)
            sides = {self.humanoid.names[b][0] for b, w in zip(bones[0], weights[0]) if w > 0}
            if '_L_' in name:
                self.assertNotIn('r', sides, name)

    def test_a_cape_changes_its_weights_smoothly(self):
        """No weight jumps between points that lie close together, so no edge can tear. The joints of this spine are 3 units
        apart, over which a weight goes from 0 to 1."""
        for bone in ('c_hipB_g', 'EC_cape1_g'):
            number = self.skeleton.index(bone)
            line = np.linspace([-15, 5, 8], [15, 5, 58], 4000)
            step = np.linalg.norm(line[1] - line[0])
            all_weights = self.rest._rule(number, line)
            np.testing.assert_allclose(all_weights.sum(1), 1)
            self.assertLess(np.abs(np.diff(all_weights, axis=0)).max() / step, 1 / 3 + 0.01)

    def test_an_unknown_bone_is_an_error(self):
        self.skeleton.names[0] = 'tentacle_g'
        with self.assertRaisesRegex(FormatError, 'tentacle_g'):
            self.rest._rule(0, np.zeros((1, 3)))

    def test_blade_and_feet_stay(self):
        """The hilt keeps its direction and its place in front of the chest, standing feet keep their place."""
        hilts = {side: np.concatenate([turn([0, 0, 1], 90 if side == 'r' else -90), self.humanoid.joint(side + 'hang_tag_bone')[:, None]], 1)
                 for side in 'rl'}
        grip = np.concatenate([turn([1, 1, 0], 70), self.rest.at('wrist_R_g')[:, None] + [[-3], [-1], [-2]]], 1)
        mover = ja_clips.Mover(self.rest, hilts, {'r': grip})
        moves = made_up_moves(self.skeleton)
        weapon = ghoul2.multiply(moves[:, self.skeleton.index('wrist_R_g')], grip[None])
        final = mover.final(moves, {'r': weapon})
        joints = self.rest.joints
        errors = mover.compare(moves, {'r': weapon}, final)
        self.assertLess(errors['blade'], 0.01)
        self.assertLess(errors['held'] - mover.given.get('arm', 0), 0.05)
        turns = final[..., :3]
        np.testing.assert_allclose(turns @ np.swapaxes(turns, -1, -2), np.broadcast_to(np.eye(3), turns.shape), atol=1e-6)
        at = lambda bone, joint: ja_clips._apply(final[:, self.humanoid.number[bone]], joints[self.humanoid.number[joint]])
        for upper, joint in ('rhumerusX', 'rradius'), ('rradiusX', 'rhand'), ('lfemurX', 'ltibia'), ('ltibia', 'ltalus'), ('thoracic', 'cervical'):
            np.testing.assert_allclose(at(upper, joint), at(joint, joint), atol=1e-5, err_msg='%s comes off %s' % (joint, upper))

    def test_an_elbow_keeps_the_lengths_of_the_arm(self):
        start, end = np.zeros((1, 3)), np.array([[9.0, 3, -4]])
        elbow = ja_clips.bend(start, end, 7.0, 6.0, np.array([[4.0, 9, 0]]))
        self.assertAlmostEqual(np.linalg.norm(elbow), 7)
        self.assertAlmostEqual(np.linalg.norm(end - elbow), 6)
        self.assertGreater(elbow[0, 1], 0)


# --------------------------------------------------------------------------------------------------- ways and tables
def track(forward=0, left=0, up=0, yaw=0, ticks=31):
    return np.stack([np.broadcast_to(np.asarray(v, float), ticks) if np.ndim(v) else np.linspace(0, v, ticks) for v in (forward, left, up, yaw)], 1)


def way_of(lines):
    """{name: (seconds, words, keys)} of a rootmotion.cfg, read as bg_rootmotion.c does"""
    out, name = {}, None
    for line in lines.split('// complete')[0].splitlines():
        words = line.split('//')[0].split()
        if words[:1] == ['anim']:
            name, count = words[1], int(words[3])
            out[name] = float(words[2]), words[4:], []
        elif name and words:
            out[name][2].append([float(w) for w in words])
    return out


class Ways(unittest.TestCase):
    def test_classes(self):
        bow, still = np.sin(np.linspace(0, np.pi, 31)), np.zeros(31)
        self.assertEqual(ja_root.classify(track(2), still), 'place')
        self.assertEqual(ja_root.classify(track(15 * bow), still), 'bones')
        self.assertEqual(ja_root.classify(track(40 * bow), still), 'controller')          # comes back, but from too far away
        self.assertEqual(ja_root.classify(track(60), still), 'controller')
        self.assertEqual(ja_root.classify(track(yaw=90), still), 'controller')
        self.assertEqual(ja_root.classify(track(60), 30 * bow), 'hybrid')

    def test_a_flight_is_a_parabola_and_crouching_is_none(self):
        t = np.linspace(0, 1, 21)
        height, lowest = np.full(41, 40.0), np.zeros(41)
        height[10:31] += 4 * 30 * t * (1 - t)
        lowest[10:31] = 4 * 30 * t * (1 - t)
        air = ja_root.flight(height, lowest)
        self.assertAlmostEqual(air.max(), 30, delta=1.5)
        self.assertEqual(air[:9].max(), 0)
        self.assertEqual(ja_root.flight(height - 60, np.zeros(41)).max(), 0)

    def test_a_flight_may_end_with_the_clip(self):
        t = np.linspace(0, 1, 31)
        climb = np.concatenate([np.zeros(10), 200 * t - 60 * t * t])
        for heights in climb, climb[::-1]:                              # up and away, and down from the sky
            air = ja_root.flight(40 + heights, heights)
            np.testing.assert_allclose(air, np.where(heights > ja_root.AIRBORNE, heights, 0), atol=2.5)

    def test_a_piece_is_measured_from_its_own_start(self):
        whole = track(forward=[0, 0, 0, 10, 20], left=[0, 5, 10, 10, 10], yaw=[0, 45, 90, 0, 0], ticks=5)
        piece = ja_root.from_start(whole[2:])
        np.testing.assert_allclose(piece[0], 0)
        np.testing.assert_allclose(piece[-1], [0, -20, 0, -90], atol=1e-9)                # they looked left, so that was to the right

    def test_the_table_draws_the_way(self):
        t = np.linspace(0, 1, 61)
        curve = track(80 * t ** 2, 10 * np.sin(3 * t), 60 * t * (1 - t), 90 * t, 61)
        text = ja_root.table([('BOTH_ROLL_F', curve, ja_root.parts_of(curve), False, 'probe'), ('BOTH_RUN1', track(50), ['ground'], True, 'run')])
        read = way_of(text)
        seconds, words, keys = read['BOTH_ROLL_F']
        self.assertEqual((seconds, words), (2.0, ['ground', 'up', 'yaw', 'reach', str(ja_root.REACH['BOTH_ROLL_F'])]))
        keys = np.array(keys)
        self.assertLess(len(keys), 40)
        drawn = np.stack([np.interp(t, keys[:, 0], keys[:, i]) for i in range(1, 5)], 1)
        self.assertLess(np.abs(drawn - curve)[:, :3].max(), 0.3)
        self.assertLess(np.abs(drawn - curve)[:, 3].max(), 1.1)
        self.assertEqual(read['BOTH_RUN1'][1:], (['ground', 'physics'], [[0, 0, 0, 0, 0], [1, 50, 0, 0, 0]]))

    def test_a_foot_that_goes_with_the_way_does_not_slide(self):
        lunge = track(50, 10)
        feet = np.zeros((31, 2, 3, 3))                                  # both stand on the floor, wherever the body is
        feet[..., 0], feet[..., 1] = -lunge[:, 1, None, None], lunge[:, 0, None, None]
        self.assertAlmostEqual(ja_root.slip(feet, lunge), 0, places=6)
        self.assertAlmostEqual(ja_root.slip(feet), np.hypot(50, 10), places=6)
        feet[..., 2] = 5                                                # nobody slides through the air
        self.assertEqual(ja_root.slip(feet), 0)

    def test_a_body_that_was_hit_comes_home(self):
        back = ja_root.homeward(track(-38, 6, yaw=20))
        np.testing.assert_allclose(back[[0, -1]], 0, atol=1e-9)
        self.assertLess(back[:, 0].min(), -15)                                                     # but it did give way
        whole = track(20 * np.sin(np.linspace(0, np.pi, 31)))
        np.testing.assert_allclose(ja_root.homeward(whole), whole, atol=1e-9)

    def test_bones_carry_a_body_along_its_way(self):
        body = np.zeros((31, 2, 3, 4))
        body[:, :, range(3), range(3)] = 1
        body[:, 1, 1, 3] = -10                                                                     # ten units before him
        out = ja_root.carried(body, track(50, 7, yaw=90))
        np.testing.assert_allclose(out[0], body[0], atol=1e-9)
        np.testing.assert_allclose(out[-1, 0, :, 3], [7, -50, 0], atol=1e-9)
        np.testing.assert_allclose(out[-1, 1, :, 3], [17, -50, 0], atol=1e-9)                      # he looks left now

    def test_a_way_in_the_bones_is_the_same_way(self):
        ways = track(30, 12, 5, 60)
        moved = np.array([0, 0, 0, 1.0]) @ ja_root.matrices(ways)
        np.testing.assert_allclose(coords.points(moved[:, :3]) @ [[0, 1, 0], [-1, 0, 0], [0, 0, 1]], ways[:, :3], atol=1e-9)


# ------------------------------------------------------------------------------------------------------ the text files
def clip(frames=30, kind='place', way=None):
    out = ja.Clip()
    out.frames, out.name, out.kind, out.ticks, out.low = np.zeros((frames, 1, 7), np.uint16), 'probe', kind, 2 * frames, False
    out.ground, out.air = track(100, ticks=frames) if way is None else way, np.zeros(frames)
    return out


class Hips(unittest.TestCase):
    def test_where_the_hips_look(self):
        a = np.radians([0, 90, -30])
        turns = np.array([[[np.cos(x), -np.sin(x), 0], [np.sin(x), np.cos(x), 0], [0, 0, 1]] for x in a])
        self.assertEqual(ja_root.hips(turns), 'hips 1 3\n0 90 -30\n')

    def test_a_spin_is_named(self):
        self.assertTrue(ja_root.spun(np.array([10, 90, 150, -170])))
        self.assertFalse(ja_root.spun(np.array([10, 90, -100])))
        self.assertIn('\nwhole BOTH_A2__L__R\n', ja_root.table([], spins=['BOTH_A2__L__R']) + '\n')

    def test_a_set_of_leaps_says_so(self):
        self.assertIn('\nwhole\n', ja_root.table([], True))
        self.assertNotIn('\nwhole\n', ja_root.table([]))


class Files(unittest.TestCase):
    def test_animation_cfg(self):
        found = ja.read_animations('// x\nBOTH_A 0 10 -1 20\nBOTH_A 5 5 -1 5\n\nBOTH_B\t7\t3\t0\t-30.5 // back\nname first count\n')
        self.assertEqual(found, {'BOTH_A': (0, 10, -1, 20.0), 'BOTH_B': (7, 3, 0, -30.5)})

    def test_a_move_lasts_as_long_as_in_jedi_academy(self):
        line = ja.animation_line('BOTH_A', {'clip': 'probe', 'from': 10, 'to': 40}, clip(), 1000, (0, 10, -1, 20.0)).split()
        self.assertEqual(line[1:4], ['1005', '16', '-1'])
        self.assertAlmostEqual(16 / float(line[4]), 10 / 20, places=3)
        back = ja.animation_line('BOTH_A', {'clip': 'probe', 'back': True}, clip(), 1000, (0, 10, -1, 20.0)).split()
        self.assertAlmostEqual(float(back[4]), -60)

    def test_a_loop_leaves_out_its_last_picture(self):
        line = ja.animation_line('BOTH_RUN1', {'clip': 'probe', 'loop': True}, clip(), 0, (0, 10, 0, 20.0)).split()
        self.assertEqual(line[1:4], ['0', '29', '0'])
        self.assertAlmostEqual(float(line[4]), ja.RATE, places=2)

    def test_pieces_outside_a_clip_are_refused(self):
        with self.assertRaises(FormatError):
            ja.piece({'from': 70, 'to': 80}, clip())

    def test_nothing_is_moved_twice(self):
        """What the bones do themselves is not in the table."""
        entry = {'clip': 'probe', 'from': 0, 'to': 58}
        self.assertEqual(ja.root_entry('BOTH_A', entry, clip(kind='bones'), 0, 29), [])
        (name, way, parts, physics, _), = ja.root_entry('BOTH_A', dict(entry, physics=True), clip(kind='controller'), 0, 29)
        self.assertEqual((name, parts, physics), ('BOTH_A', ['ground'], True))
        self.assertAlmostEqual(way[-1, 0], 100)
        high = clip(kind='hybrid')
        high.air = np.full(30, 20.0) * np.sin(np.linspace(0, np.pi, 30))
        self.assertNotIn('up', ja.root_entry('BOTH_A', entry, high, 0, 29)[0][2])                  # the bones fly
        high.low = True
        self.assertIn('up', ja.root_entry('BOTH_A', entry, high, 0, 29)[0][2])                     # the controller lifts

    def test_the_hurt_stay_where_they_are(self):
        fallen, stands = clip(kind='controller'), np.zeros((30, 1, 3, 4))
        fallen.final = stands
        self.assertIsNone(ja.in_the_bones({'clip': 'probe'}, fallen, 0, 29))
        entry = {'clip': 'probe', 'way': 'home'}
        self.assertIsNone(ja.in_the_bones(entry, clip(kind='bones'), 0, 29))
        self.assertEqual(ja.root_entry('BOTH_PAIN1', entry, fallen, 0, 29), [])
        self.assertAlmostEqual(ja.in_the_bones(entry, fallen, 0, 29)[-1, 0, 1, 3], 0)

    def test_the_way_of_the_dead(self):
        """The code makes it over the ground, the bones turn him, and he lies then as he fell."""
        fallen, entry = clip(kind='controller', way=track(50, yaw=40, ticks=30)), {'clip': 'probe', 'way': 'turn'}
        fallen.final = np.repeat(np.eye(3, 4)[None, None], 30, 0)
        (_, way, parts, physics, _), = ja.root_entry('BOTH_DEATH1', entry, fallen, 0, 29)
        self.assertEqual((parts, physics), (['ground'], False))
        self.assertAlmostEqual(np.linalg.norm(way[-1, :2]), np.linalg.norm(fallen.ground[-1, :2]))
        falls, lies = ja.in_the_bones(entry, fallen, 0, 29), ja.in_the_bones(entry, fallen, 29, 29)
        np.testing.assert_allclose(lies[0], falls[-1])
        self.assertAlmostEqual(np.degrees(np.arctan2(lies[0, 0, 1, 0], lies[0, 0, 0, 0])), 40)
        self.assertEqual(np.abs(lies[0, 0, :, 3]).max(), 0)
        self.assertEqual(ja.root_entry('BOTH_DEAD1', entry, fallen, 29, 29), [])

    def test_a_box_of_his_own_is_in_the_file_for_npcs(self):
        self.assertNotIn('height', ja_files.npc_file('obi'))
        for body, stand, duck in ('yoda', 32, 24), ('grievous', 74, 46):
            text = ja_files.npc_file(body, ja.MOVES['sets'][body]['box'])
            self.assertEqual((text.count('\theight\t\t%d\n' % stand), text.count('\tcrouchheight\t%d\n' % duck)), (2, 2))

    def test_no_move_turns_a_living_player(self):
        (_, way, parts, _, _), = ja.root_entry('BOTH_A', {'clip': 'probe'}, clip(kind='controller', way=track(50, yaw=40, ticks=30)), 0, 29)
        self.assertEqual((parts, np.abs(way[:, 3]).max()), (['ground'], 0))


class Size(unittest.TestCase):
    def pose(self, mode):
        """One bone with a foot below it that walks and sways."""
        out = mock.Mock()
        out.animation.root_mode = mode
        out.origin = np.repeat(np.eye(4)[None], 5, 0)
        out.origin[:, 3, 2] = np.arange(5) * 10
        out.world = np.repeat(np.eye(4)[None, None], 5, 0).repeat(2, 1)
        out.world[:, 0, 3, :3] = [[0, 40 + i, i * 10] for i in range(5)]
        out.world[:, 1, 3, :3] = [[0, 4 + i, i * 10] for i in range(5)]
        out.standing = lambda: out.world @ np.linalg.inv(out.origin)[:, None]
        return out

    def test_hips_and_way_shrink_with_the_legs(self):
        pose = self.pose(10)
        ja.resize(pose, 0.5)
        np.testing.assert_allclose(pose.world[:, 0, 3, 1], [20, 20.5, 21, 21.5, 22])
        np.testing.assert_allclose(pose.origin[:, 3, 2], [0, 5, 10, 15, 20])
        np.testing.assert_allclose(pose.world[:, 0, 3, 2], [0, 5, 10, 15, 20])

    def test_a_clip_locked_to_the_ground_stays_there(self):
        pose = self.pose(ja.LOCK_TO_GROUND)
        ja.resize(pose, 0.5)
        self.assertAlmostEqual(pose.world[:, :, 3, 1].min(), 4)
        np.testing.assert_allclose(np.diff(pose.world[:, 0, 3, 1]), 0.5)


class Matching(unittest.TestCase):
    def swing(self, degrees, frames=10):
        """A blade that is swung over the front, seen from behind in this direction."""
        t = np.linspace(-1, 1, frames)
        side, up = np.cos(np.radians(degrees)) * t, np.sin(np.radians(degrees)) * t
        blade = ja_rest.unit(np.stack([np.full(frames, 0.8), side, up], 1))
        return np.concatenate([np.tile([10.0, 0, 50], (frames, 1)), blade] * 2, 1)

    def test_a_swing_is_found_inside_a_clip(self):
        stand = np.repeat(self.swing(0)[:1], 15, 0)
        clips = {'wrong': np.concatenate([stand, self.swing(180), stand]), 'right': np.concatenate([stand, self.swing(-90), stand])}
        found = ja_match.search(self.swing(-90), 9 / 30, clips, slowest=1.7, quickest=0.5)
        self.assertEqual(found[0].clip, 'right')
        self.assertLessEqual(abs(found[0].first - 15), 1)
        self.assertLess(found[0].away, 3)
        self.assertNotIn('wrong', [f.clip for f in found])                                        # another direction never strikes here


class Profiles(unittest.TestCase):
    KEYS = {'clip', 'from', 'to', 'loop', 'back', 'free', 'speed', 'lifted', 'physics', 'way', 'steps', 'why'}

    def test_ja_run_defaults_leave_the_source_library_and_other_slots_intact(self):
        exceptions = {'yoda', 'yoda_people', 'serra', 'serra_people', 'grievous'}
        self.assertLessEqual(exceptions, set(ja.MOVES['sets']))
        for profile, plan in ja.MOVES['sets'].items():
            with self.subTest(profile=profile):
                before = dict(plan['moves'])
                chosen = ja.default_moves(profile, plan['moves'])
                runs = {k for k in before if k.startswith('BOTH_RUN')}
                guarded = {'BOTH_SABERDESANN_STANCE', 'BOTH_SABERTAVION_STANCE', 'BOTH_SABERSTAFF_STANCE'}
                if profile not in ('serra', 'serra_people', 'grievous'):
                    guarded.add('BOTH_SABERDUAL_STANCE')
                if profile in exceptions:
                    self.assertIn('BOTH_RUN2', runs)
                else:
                    guarded.update(runs)
                self.assertEqual(chosen, {k: v for k, v in before.items() if k not in guarded})
                self.assertEqual(plan['moves'], before)

    def test_keep_stock_guards_without_losing_attacks_or_jumps(self):
        protected = ('BOTH_SABERDESANN_STANCE', 'BOTH_SABERTAVION_STANCE', 'BOTH_SABERSTAFF_STANCE')
        dual = 'BOTH_SABERDUAL_STANCE'
        other = ('BOTH_SABERFAST_STANCE', 'BOTH_A4_T__B_', 'BOTH_A5_TR_BL', 'BOTH_JUMP1',
                 'BOTH_FLIP_L', 'BOTH_FLIP_BACK1', 'BOTH_FORCELANDBACK1', 'BOTH_SABERSTAFF_SPIN')
        example = {slot: object() for slot in protected + (dual,) + other}
        for profile in ('vader', 'padawan', 'serra', 'grievous_k', 'yoda'):
            with self.subTest(profile=profile):
                selected = ja.default_moves(profile, example)
                self.assertFalse(set(protected).intersection(selected))
                self.assertEqual(dual in selected, profile in ('serra', 'grievous_k'))
                self.assertTrue(all(selected[k] is example[k] for k in other))
                self.assertEqual(len(example), len(other) + 4)

    def test_a_borrowed_run_does_not_change_the_profile(self):
        samples = dict(BOTH_RUN1='serra_nav_run', BOTH_RUN_DUAL='serra_nav_run',
                       BOTH_RUNBACK2='yoda_nav_stalkb', BOTH_WALK2='walk', BOTH_WALL_RUN_LEFT='wall')
        self.assertEqual(ja.default_moves('padawan', samples),
                         dict(BOTH_WALK2='walk', BOTH_WALL_RUN_LEFT='wall'))

    def test_every_choice_is_complete(self):
        for name, plan in ja.MOVES['sets'].items():
            for move, entry in plan['moves'].items():
                where = '%s %s' % (name, move)
                self.assertRegex(move, r'^BOTH_[A-Za-z0-9_]+$')
                self.assertLessEqual(set(entry), self.KEYS, where)
                self.assertTrue(entry['clip'] and entry['why'], where)
                self.assertLessEqual(entry.get('from', 0), entry.get('to', 1 << 20), where)

    def test_the_chancellor_has_his_own_strokes_only(self):
        plan = ja.MOVES['sets']['chancellor']
        strokes = {move: entry['clip'] for move, entry in plan['moves'].items() if re.match(r'BOTH_([ABDT][1-5]_[TBLR_]+$|S[1-5]_S1_|R[1-5]_.._S1)', move)}
        self.assertEqual(set(strokes.values()) - set(plan['strokes']), set())
        self.assertEqual(set(plan['strong']) - {entry['clip'] for entry in plan['moves'].values()}, set())
        self.assertEqual({strokes[move] for move in plan['fixed']}, set(plan['fixed'].values()))
        self.assertEqual(len([move for move in strokes if move.startswith('BOTH_A')]), 35)

    def test_the_jedi_of_the_computer_strike_their_own_way(self):
        for name, own in (('knight', ('jedik',)), ('sentinel', ('jedis', 'jedik')), ('padawan', ('jedik',)), ('brute', ('jedib',))):
            strokes = [entry['clip'] for move, entry in ja.MOVES['sets'][name]['moves'].items() if re.match(r'BOTH_A[1-5]_[TBLR_]+$', move)]
            self.assertEqual(len(strokes), 35, name)
            self.assertGreaterEqual(sum(clip.split('_')[0] in own for clip in strokes), 20, name)

    def test_no_ordinary_stroke_is_a_somersault(self):
        for name, one in ja.MOVES['sets'].items():
            for move, entry in one.get('moves', {}).items():
                if entry and re.match(r'BOTH_[ASRT][1-7]_', move):
                    self.assertNotIn('jumpslash', entry['clip'], (name, move))

    def test_the_words_of_the_dead(self):
        for name, plan in ja.MOVES['sets'].items():
            for move, entry in plan['moves'].items():
                if re.match('BOTH_DEA(D|TH)[0-9]', move):
                    self.assertIn(entry.get('way'), (None, 'turn'), (name, move))

    def test_every_body_belongs_to_one_set(self):
        bodies = [b for plan in ja.MOVES['sets'].values() for b in plan['bodies']]
        # the fighters whom only the computer plays in the original exist on their own skeletons alone
        without = {name for name, body in native.BODIES.items() if body.rules in EXTRAS}
        self.assertEqual(len(without), 6)
        self.assertEqual(sorted(bodies), sorted(set(native.BODIES) - without))

    @unittest.skipUnless(os.path.exists(ANIMATION_TABLE), 'the engine is not here')
    def test_the_engine_knows_every_name(self):
        with open(ANIMATION_TABLE, encoding='latin-1') as file:
            known = set(re.findall(r'ENUM2STRING\(\s*(\w+)\s*\)', file.read()))
        self.assertGreater(len(known), 1000)
        for name, plan in ja.MOVES['sets'].items():
            self.assertEqual(sorted(set(plan['moves']) - known), [], name)


# ------------------------------------------------------------------------------------------------------------ real data
@unittest.skipUnless(os.environ.get('ROTS_GAME') and os.environ.get('ROTS_JA_BASE'), 'ROTS_GAME and ROTS_JA_BASE are not both set')
class RealData(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.game = Game(os.environ['ROTS_GAME'], os.environ.get('ROTS_CACHE'))
        cls.base = ja.JaBase(os.environ['ROTS_JA_BASE'])
        cls.humanoid = cls.base.humanoid()
        cls.fighters = {name: ja.Fighter(cls.game, cls.base, name, cls.humanoid) for name in ('mace', 'yoda')}

    @classmethod
    def tearDownClass(cls):
        cls.base.close()
        cls.game.close()

    def some(self, name):
        """A swing, a loop, a flight of a fighter."""
        moves = self.fighters[name].moves()
        return sorted({(moves[m]['clip'], bool(moves[m].get('lifted'))) for m in ('BOTH_A2_T__B_', 'BOTH_RUN2', 'BOTH_FLIP_F', 'BOTH_DEATH1', 'BOTH_WALK2')})

    def test_blade_and_feet(self):
        for name, fighter in self.fighters.items():
            for key in self.some(name):
                made = fighter.convert(*key)
                self.assertLess(made.errors['blade'], 0.1, key)
                self.assertLess(made.errors['held'], 0.1, key)
                self.assertLess(made.errors['slide'], 0.5, key)
                self.assertLess(made.errors['roll'], 3.5, key)
                self.assertLess(made.errors['floor'], 0.1, key)

    def test_a_body_stretches_no_more_than_jedi_academys_own(self):
        """99 of 100 edges, over every 60th stock frame, against the model jedi_hm."""
        frames = slice(0, len(self.humanoid.file.packed), 60)
        own = ghoul2.ModelFile(self.base.read('models/players/jedi_hm/model.glm'))
        most = {'jedi_hm': np.percentile(ja_body.stretch(own, self.humanoid.file.final(frames))[0], 99)}
        for name, fighter in self.fighters.items():
            out = {}
            ja.build_model(fighter, name, out.__setitem__)
            model = ghoul2.ModelFile(out['models/players/rots_%s_ja/model.glm' % name])
            most[name] = np.percentile(ja_body.stretch(model, fighter.unpacked(fighter.stock(frames)))[0], 99)
            tags = {s.name for s in model.surfaces if s.flags}
            self.assertLessEqual({'*r_hand', '*l_hand', '*back', '*hip_l', '*hip_r', '*head_top', '*chestg'}, tags)
        self.assertLess(most['mace'], 1.3 * most['jedi_hm'])
        self.assertLess(most['yoda'], 1.3 * most['jedi_hm'])

    def test_both_games_are_only_read(self):
        for folder in os.environ['ROTS_GAME'], os.environ['ROTS_JA_BASE']:
            command = ['ja', os.environ['ROTS_GAME'], os.environ['ROTS_JA_BASE'], '--body', 'yoda', '-o', os.path.join(folder, 'new')]
            with mock.patch('sys.stderr'):
                self.assertNotEqual(rots.main(command), 0)
            self.assertFalse(os.path.exists(os.path.join(folder, 'new')))

    def test_no_way_for_what_the_engine_holds(self):
        """It sets the timers of these poses anew in every frame, so it cannot know how far they are."""
        for name, fighter in self.fighters.items():
            for move, entry in fighter.moves().items():
                if re.match('BOTH_(FORCE_GETUP|VICTORY|SHOWOFF|ENGAGETAUNT)', move):
                    clip = fighter.convert(*ja.clip_key(entry))
                    for way in ja.root_entry(move, entry, clip, *ja.piece(entry, clip)):
                        self.assertTrue(way[3], (name, move))

    def test_everyone_stands_on_the_floor(self):
        """Clips of people on the short legs of Yoda, too: the lowest point of the mesh in the guard, in strokes, in the run."""
        for name, fighter in self.fighters.items():
            out = {}
            ja.build_model(fighter, name, out.__setitem__)
            places, bones, weights, _ = ja_body.edges_of(ghoul2.ModelFile(out['models/players/rots_%s_ja/model.glm' % name]))
            for move in 'BOTH_STAND2', 'BOTH_FORCEGRIP_HOLD', 'BOTH_FORCE_2HANDEDLIGHTNING_HOLD', 'BOTH_P1_S1_TL', 'BOTH_RUN2':
                made = fighter.convert(fighter.moves()[move]['clip'])
                lowest = ja_body.skinned(places, bones, weights, made.final)[..., 2].min() + ja_match.FLOOR
                self.assertLess(abs(lowest), 4, '%s %s' % (name, move))

    def test_people_keep_the_stock_frames_bit_for_bit(self):
        self.assertIs(self.fighters['mace'].stock(), self.humanoid.file.packed)

    def test_yoda_leaps_the_whole_way(self):
        """The way of his leap out of rootmotion.cfg, turned back into the bones, is the original."""
        yoda = self.fighters['yoda']
        entry = yoda.moves()['BOTH_FORCELEAP2_T__B_']
        made = yoda.convert(entry['clip'], True)
        first, end = ja.piece(entry, made)
        (_, way, parts, physics, _), = ja.root_entry('BOTH_FORCELEAP2_T__B_', entry, made, first, end)
        self.assertFalse(physics)
        self.assertLessEqual({'ground', 'up'}, set(parts))
        pose = yoda.pose(entry['clip'])
        back = np.linalg.inv(pose.origin[first])
        hips = [(pose.world[first:end + 1, pose.skeleton.index(name), 3] @ back)[:, :3] for name in ('hip_L_g', 'hip_R_g')]
        theirs = coords.points((hips[0] + hips[1]) / 2)
        number = yoda.humanoid.number['pelvis']
        ours = made.final[first:end + 1, number] @ np.append(yoda.rest.joints[number], 1) + [0, 0, ja_match.FLOOR]
        angle = np.radians(way[:, 3])
        ahead, aside = -ours[:, 1], ours[:, 0]
        walked = np.stack([way[:, 1] + np.sin(angle) * ahead + np.cos(angle) * aside,
                           -(way[:, 0] + np.cos(angle) * ahead - np.sin(angle) * aside), way[:, 2] + ours[:, 2]], 1)
        np.testing.assert_allclose(walked, theirs, atol=0.1)
        self.assertGreater(np.linalg.norm(way[-1, :2]), 40)

    def test_every_wanted_clip_exists(self):
        for name, plan in ja.MOVES['sets'].items():
            fighter = self.fighters.get(name) or ja.Fighter(self.game, self.base, name, self.humanoid)
            missing = {entry['clip'] for entry in plan['moves'].values()} - set(fighter.paths)
            self.assertEqual(missing, set(), name)


if __name__ == '__main__':
    unittest.main()
