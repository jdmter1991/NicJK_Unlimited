"""Checks of what the characters for Jedi Academy get beside the clips themselves: transitions, places on the floor, the moves
of NicJK, footsteps, levels of detail. All on made up data; the mapping of the bones and capes are in test_ja_map.py."""
import io
import os
import re
import struct
import sys
import tempfile
import unittest
import zipfile
from types import SimpleNamespace

import numpy as np

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import glm_lod                                                                              # noqa: E402
import test_ja                                                                              # noqa: E402
from rots_core import ghoul2, ja, ja_blend, ja_floor, ja_nicjk, ja_rest                              # noqa: E402
from rots_core.common import FormatError                                                    # noqa: E402

turn = test_ja.turn


ABOVE = {'pelvis': 'model_root', 'Motion': 'model_root', 'lower_lumbar': 'pelvis', 'upper_lumbar': 'lower_lumbar', 'thoracic': 'upper_lumbar',
         'cervical': 'thoracic', 'cranium': 'cervical', 'clavical': 'thoracic', 'humerus': '*clavical', 'humerusX': '*humerus', 'radius': '*humerus',
         'radiusX': '*radius', 'hand': '*radius', 'femurYZ': 'pelvis', 'femurX': '*femurYZ', 'tibia': '*femurYZ', 'talus': '*tibia', 'tail': '*femurYZ'}


def jointed():
    """The made up humanoid with the hierarchy of Jedi Academy's"""
    file = test_ja.humanoid().file
    parents = []
    for name in file.names:
        above = ABOVE.get(name) or ABOVE.get(name[1:]) or (None if name == 'model_root' else 'cranium' if name in test_ja.ja_rest.HEAD_BONES else '*radius')
        parents.append(file.names.index(above.replace('*', name[0])) if above else -1)
    still = ghoul2.pack_frames(parents, np.repeat(np.eye(3, 4)[None], len(parents), 0)[None])
    return test_ja.ja_rest.Humanoid(ghoul2.SkeletonFile('made up', file.names, parents, file.base, still))


def bent(humanoid, seed, most=25):
    """[bones, 3, 4]: a pose with every joint turned a little, all of it connected. The bones that only carry the twist of an
    arm or a leg stay with it."""
    random, joints = np.random.default_rng(seed), humanoid.joints
    parents = ja_blend.chain_parents(humanoid)
    out = np.repeat(np.eye(3, 4)[None], len(joints), 0)
    done = set()

    def place(bone):
        if bone in done:
            return
        done.add(bone)
        parent = parents[bone]
        above = np.eye(3)
        at = joints[bone]
        if parent >= 0:
            place(parent)
            above = out[parent, :, :3]
            at = above @ joints[bone] + out[parent, :, 3]
        still = humanoid.names[bone].endswith('X')
        out[bone, :, :3] = above if still else turn(random.normal(size=3), random.uniform(0, most)) @ above
        out[bone, :, 3] = at - out[bone, :, :3] @ joints[bone]
    for bone in range(len(joints)):
        place(bone)
    return out


class Transitions(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.humanoid = jointed()
        joints = cls.humanoid.joints
        base = np.repeat(np.eye(3, 4)[None], len(joints), 0)
        base[:, :, 3] = joints
        soles = {side: joints[cls.humanoid.number[side + 'talus']] + [[0, -3, -4], [0, 2, -4.0]] for side in 'lr'}
        cls.joiner = ja_blend.Joiner(cls.humanoid, joints, base, soles)

    def test_the_moves_beside_a_transition(self):
        self.assertEqual(ja_blend.neighbours('BOTH_T1_BR__L'), (('BOTH_A1_TL_BR', True), ('BOTH_A1__L__R', False)))
        self.assertEqual(ja_blend.neighbours('BOTH_S4_S1_T_'), (('BOTH_STAND2', False), ('BOTH_A4_T__B_', False)))
        self.assertEqual(ja_blend.neighbours('BOTH_R3_B__S1'), (('BOTH_A3_T__B_', True), ('BOTH_SABERSLOW_STANCE', False)))
        self.assertIsNone(ja_blend.neighbours('BOTH_RUN1'))

    def test_only_what_has_a_new_neighbour_is_made(self):
        stock = {name: (0, 13, -1, 20.0) for name in ('BOTH_T1_BR__L', 'BOTH_T1_BR_TR', 'BOTH_A1_TL_BR', 'BOTH_A1__L__R', 'BOTH_A1_TR_BL')}
        self.assertEqual(set(ja_blend.wanted(stock, {'BOTH_A1__L__R': None})), {'BOTH_T1_BR__L'})
        self.assertEqual(ja_blend.wanted(stock, {}), {})
        self.assertNotIn('BOTH_T1_BR__L', ja_blend.wanted(stock, {'BOTH_A1__L__R': None, 'BOTH_T1_BR__L': None}))

    def test_it_begins_and_ends_with_the_poses_beside_it(self):
        first, last = bent(self.humanoid, 1), bent(self.humanoid, 2)
        own = np.stack([bent(self.humanoid, 3, most) for most in np.linspace(5, 60, 9)])
        for most in 0.0, np.radians(40), np.pi:
            made = self.joiner.fit(own, first, last, most=most)
            for pose, wanted in (made[0], first), (made[-1], last):
                hand = self.humanoid.number['rhand']
                self.assertLess(np.abs(pose[:, :, :3] - wanted[:, :, :3]).max(), 0.02)
                self.assertLess(np.abs(pose[hand, :, 3] - wanted[hand, :, 3]).max(), 0.3)

    def test_limbs_stay_connected(self):
        own = np.stack([bent(self.humanoid, 3, most) for most in np.linspace(5, 60, 9)])
        made, joints, number = self.joiner.fit(own, bent(self.humanoid, 1), bent(self.humanoid, 2)), self.humanoid.joints, self.humanoid.number
        at = lambda bone, joint: made[:, number[bone], :, :3] @ joints[number[joint]] + made[:, number[bone], :, 3]
        for upper, lower in ('rhumerus', 'rradius'), ('rradius', 'rhand'), ('rfemurYZ', 'rtibia'), ('rtibia', 'rtalus'), ('thoracic', 'cervical'):
            self.assertLess(np.linalg.norm(at(upper, lower) - at(lower, lower), axis=1).max(), 0.35, (upper, lower))

    def test_what_fits_already_stays(self):
        own = np.stack([bent(self.humanoid, 3, most) for most in np.linspace(5, 40, 9)])
        made = self.joiner.fit(own, own[0], own[-1], most=np.pi)
        legs = np.array([re.match('.(femur|tibia|tail)', name) is not None for name in self.humanoid.names])
        self.assertLess(np.abs(made[:, ~legs, :, :3] - own[:, ~legs, :, :3]).max(), 0.02)
        self.assertLess(np.abs(made[:, legs, :, :3] - own[:, legs, :, :3]).max(), 0.1)            # a stretched leg has no knee to keep

    def test_knees_stay_over_the_feet(self):
        """From one pose to another that is turned by 150 degrees: the knee goes with the foot and never jumps to the other side."""
        number, joints = self.humanoid.number, self.humanoid.joints
        def crouching(yaw, bow):
            pose = np.repeat(np.eye(3, 4)[None], len(joints), 0)
            pose[:, 2, 3] -= 5
            for side in 'lr':
                hip, foot = joints[number[side + 'femurYZ']] - [0, 0, 5], joints[number[side + 'talus']]
                upper, lower = (np.linalg.norm(joints[number[side + a]] - joints[number[side + b]]) for a, b in (('tibia', 'femurYZ'), ('talus', 'tibia')))
                knee = ja_blend.bend(hip, foot, upper, lower, (hip + foot) / 2 + [bow, -10, 0])
                for bone, place, a, b, way in (('femurYZ', hip, 'femurYZ', 'tibia', knee - hip), ('tibia', knee, 'tibia', 'talus', foot - knee)):
                    lean = ja_rest.shortest_turn(joints[number[side + b]] - joints[number[side + a]], way)
                    pose[number[side + bone]] = ja_rest.moved(lean, joints[number[side + bone]], place)
                pose[number[side + 'femurX']] = pose[number[side + 'femurYZ']]
                pose[number[side + 'talus']] = np.eye(3, 4)
            about = np.concatenate([turn([0, 0, 1], yaw), np.zeros((3, 1))], 1)
            return ghoul2.multiply(np.repeat(about[None], len(pose), 0), pose)
        made = self.joiner.fit(np.repeat(crouching(0, 0)[None], 12, 0), crouching(0, 3), crouching(150, -3))
        for side in 'lr':
            hip, knee, ankle = (ja_blend._apply(made[:, number[side + bone]], joints[number[side + bone]]) for bone in ('femurYZ', 'tibia', 'talus'))
            out = knee - (hip + ankle) / 2
            toes = made[:, number[side + 'talus'], :, :3] @ ja_blend.FORWARD
            self.assertGreater(((out * toes).sum(1) / np.linalg.norm(out, axis=1)).min(), 0.4)
            self.assertLess(np.linalg.norm(np.diff(knee, axis=0), axis=1).max(), 8)

    def test_a_turn_is_limited(self):
        axis = np.array([0, 0, 1.0])
        turns = np.stack([turn(axis, angle) for angle in (0, 30, 80, 40, 0)])
        made = ja_blend.limited(turns, np.radians(40))
        angles = [np.degrees(np.linalg.norm(ja_blend.logs(one))) for one in made]
        np.testing.assert_allclose(angles, [0, 15, 40, 20, 0], atol=0.1)
        np.testing.assert_allclose(ja_blend.limited(turns, np.pi), turns, atol=1e-9)


class GettingUp(unittest.TestCase):
    def setUp(self):
        self.humanoid = jointed()
        self.joiner = ja_blend.Joiner(self.humanoid, self.humanoid.joints, self.humanoid.file.base)
        self.at = lambda poses, bone: ja_blend._apply(poses[..., self.humanoid.number[bone], :, :], self.humanoid.joints[self.humanoid.number[bone]])

    def test_lying_to_another_side_does_not_leave_the_floor(self):
        """The same pose, turned 150 degrees about the vertical and moved: every joint keeps its height all the time."""
        pose = bent(self.humanoid, 3)
        about = np.eye(3, 4)
        about[:, :3], about[:, 3] = turn([0, 0, 1], 150), [5, -3, 0]
        first = ghoul2.multiply(np.repeat(about[None], len(pose), 0), pose)
        made = self.joiner.from_the_floor(np.repeat(pose[None], 20, 0), first)
        np.testing.assert_allclose(made[0], first)
        np.testing.assert_allclose(made[-1], pose)
        for bone in 'cranium', 'rhand', 'ltalus':
            np.testing.assert_allclose(self.at(made, bone)[:, 2], self.at(pose, bone)[2], atol=1e-6)
        steps = np.linalg.norm(np.diff(self.at(made, 'cranium'), axis=0), axis=1)
        self.assertLess(steps.max(), 4 * steps.sum() / 20)

    def test_the_limbs_are_soon_as_in_the_move(self):
        final = np.repeat(bent(self.humanoid, 3)[None], 20, 0)
        made = self.joiner.from_the_floor(final, bent(self.humanoid, 4))
        turns = lambda poses: poses[:, self.humanoid.number['rhumerus'], :, :3].swapaxes(-1, -2) @ poses[:, self.humanoid.number['rradius'], :, :3]
        np.testing.assert_allclose(turns(made)[6:], turns(final)[6:], atol=1e-6)

    def test_all_kinds_of_joins(self):
        """A transition, a get-up and the end of Force drain on their way through between()"""
        names = ['BOTH_A1_TL_BR', 'BOTH_A1__L__R', 'BOTH_T1_BR__L', 'BOTH_SABERFAST_STANCE', 'BOTH_KNOCKDOWN1', 'BOTH_GETUP1', 'BOTH_FORCE_DRAIN_HOLD', 'BOTH_FORCE_DRAIN_RELEASE']
        stock = {name: (6 * i, 6, -1, 20) for i, name in enumerate(names)}
        joints, base = self.humanoid.joints, self.humanoid.file.base
        poses = np.concatenate([np.repeat(bent(self.humanoid, seed, 15)[None], 6, 0) for seed in range(len(names))])
        beside = ja_blend.Neighbours.__new__(ja_blend.Neighbours)
        unpacked = lambda frames: ghoul2.SkeletonFile('', self.humanoid.names, self.humanoid.parents, base, frames).final()
        beside.fighter = SimpleNamespace(humanoid=self.humanoid, unpacked=unpacked, cape=None, hilts={'r': np.eye(3, 4), 'l': np.eye(3, 4)},
                                         flesh=lambda: SimpleNamespace(lowest=lambda made, part=None: np.zeros(len(made))))
        clips = {name: ({}, SimpleNamespace(final=np.repeat(bent(self.humanoid, 20 + i, 15)[None], 6, 0))) for i, name in enumerate(names) if re.search('_A1|KNOCK|HOLD', name)}
        beside.stock, beside.moves, beside.piece = stock, clips, lambda entry, clip: (0, 5)
        beside.packed, beside.joiner = ghoul2.pack_frames(self.humanoid.parents, poses), ja_blend.Joiner(self.humanoid, joints, base)
        made = {name: unpacked(frames) for name, frames, _ in ja_blend.between(beside)}
        self.assertEqual(set(made), {'BOTH_T1_BR__L', 'BOTH_GETUP1', 'BOTH_FORCE_DRAIN_RELEASE'})
        for name, before in ('BOTH_T1_BR__L', 'BOTH_A1_TL_BR'), ('BOTH_GETUP1', 'BOTH_KNOCKDOWN1'), ('BOTH_FORCE_DRAIN_RELEASE', 'BOTH_FORCE_DRAIN_HOLD'):
            np.testing.assert_allclose(self.at(made[name], 'cranium')[0], self.at(clips[before][1].final, 'cranium')[-1], atol=0.05, err_msg=name)

    def test_a_way_takes_over_the_speed_beside_it(self):
        first, last = bent(self.humanoid, 5, 20), bent(self.humanoid, 6, 20)
        final = self.joiner.fit(np.repeat(first[None], 12, 0), first, last, most=0)     # comes to rest at both ends
        goes = self.joiner.going(first, last, 1 / 11)
        made = self.joiner.flowing(final, None, goes)
        np.testing.assert_array_equal(made[[0, -1]], final[[0, -1]])
        off = lambda some, a, b, wanted: np.linalg.norm(self.joiner.going(some[a], some[b], 1)[0] - wanted, axis=-1).sum()
        self.assertLess(off(made, -2, -1, goes[0]), 0.3 * off(final, -2, -1, goes[0]))
        self.assertLessEqual(off(made, 0, 1, 0), off(final, 0, 1, 0))                   # and he starts out of standing still

    def test_a_jolt_is_softened(self):
        calm, other = bent(self.humanoid, 5, 20), bent(self.humanoid, 6, 20)
        self.assertIsNone(self.joiner.soften(np.repeat(calm[None], 9, 0), 1 / 30))
        final = np.concatenate([np.repeat(calm[None], 5, 0), np.repeat(other[None], 5, 0)])
        made = self.joiner.soften(final, 1 / 30)
        np.testing.assert_array_equal(made[[0, -1]], final[[0, -1]])
        jolt = lambda some: max(np.linalg.norm(np.diff(self.at(some, bone), 2, 0), axis=-1).max() for bone in ('rhand', 'lhand', 'cranium', 'rtalus', 'ltalus'))
        self.assertLess(jolt(made), 0.7 * jolt(final))
        tag = self.joiner.number['rhang_tag_bone']                                      # the weapon points where it did
        np.testing.assert_allclose(made[:, tag, :, :3], final[:, tag, :, :3], atol=1e-6)
        apart = lambda some: np.linalg.norm(self.at(some, 'rhang_tag_bone') - self.at(some, 'rhand'), axis=-1)       # and stays in the hand
        np.testing.assert_allclose(apart(made), apart(final), atol=1e-3)

    def test_an_arm_is_raised_in_its_joints(self):
        final = np.repeat(bent(self.humanoid, 5, 20)[None], 3, 0)
        made, by = final.copy(), np.array([0, 1.0, 2.0])
        self.joiner.raise_arm(made, 'r', by)
        np.testing.assert_array_equal(made[0], final[0])
        length = lambda poses, a, b: np.linalg.norm(self.at(poses, a) - self.at(poses, b), axis=-1)
        for a, b in ('rhumerus', 'rradius'), ('rradius', 'rhand'):
            np.testing.assert_allclose(length(made, a, b), length(final, a, b), atol=1e-6)
        np.testing.assert_allclose(self.at(made, 'rhumerus'), self.at(final, 'rhumerus'), atol=1e-9)
        higher = (self.at(made, 'rhand') - self.at(final, 'rhand'))[:, 2]
        self.assertGreater(higher[2], higher[1])
        self.assertGreater(higher[1], 0.5)
        np.testing.assert_array_equal(made[:, self.humanoid.number['lhand']], final[:, self.humanoid.number['lhand']])

    def test_the_fall_before_it(self):
        lies = {'BOTH_GETUP1': 1, 'BOTH_GETUP5': 5, 'BOTH_FORCE_GETUP_B3': 1, 'BOTH_FORCE_GETUP_F2': 3, 'BOTH_GETUP_BROLL_L': 1, 'BOTH_GETUP_FROLL_B': 3,
                'BOTH_GETUP_CROUCH_F1': 3}
        for name, fall in lies.items():
            self.assertEqual(ja_blend.neighbours(name), (('BOTH_KNOCKDOWN%d' % fall, True), (name, True)), name)
        self.assertEqual(ja_blend.neighbours('BOTH_FORCE_DRAIN_RELEASE')[0], ('BOTH_FORCE_DRAIN_HOLD', True))
        for name in 'BOTH_KNOCKDOWN1', 'BOTH_FORCE_DRAIN_HOLD', 'BOTH_GETUP', 'BOTH_ROLL_F':
            self.assertIsNone(ja_blend.neighbours(name), name)

    def test_only_after_a_fall_that_changed(self):
        stock = {'BOTH_KNOCKDOWN1': (0, 20, -1, 20), 'BOTH_KNOCKDOWN3': (20, 20, -1, 20), 'BOTH_GETUP1': (40, 20, -1, 20), 'BOTH_GETUP3': (60, 20, -1, 20)}
        self.assertEqual(set(ja_blend.wanted(stock, {'BOTH_KNOCKDOWN1': None})), {'BOTH_GETUP1'})


class Feet(unittest.TestCase):
    """The sound of a landing: where the feet come down in the clip, and where Jedi Academy has it when they never leave the floor"""
    TEXT = 'UPPEREVENTS\n{\n}\nLOWEREVENTS\n{\n\tBOTH_LAND1\tAEV_FOOTSTEP 2 footstep_l 0\n\tBOTH_LAND1\tAEV_FOOTSTEP 3 footstep_r 0\n}\n'

    def heard(self, steps, entry=None):
        before, ja.footsteps = ja.footsteps, lambda *_: steps
        try:
            text = ja.animation_events(self.TEXT, None, {'BOTH_LAND1': (entry or {}, None, 10, 30)}, {'BOTH_LAND1': (0, 11, -1, 20)})
        finally:
            ja.footsteps = before
        return [line.split()[2:4] for line in text.splitlines() if 'FOOTSTEP' in line]

    def test_they_come_down(self):
        self.assertEqual(self.heard([(5, 'l'), (9, 'r')]), [['5', 'footstep_l'], ['9', 'footstep_r']])
        self.assertEqual(self.heard([(5, 'l')], {'back': True}), [['15', 'footstep_l']])

    def test_they_stand_all_the_time(self):
        self.assertEqual(self.heard([]), [['4', 'footstep_l'], ['6', 'footstep_r']])


class Floor(unittest.TestCase):
    def test_nothing_is_lifted_without_need(self):
        self.assertFalse(ja_floor.lift([0.0, -2.9, 5]).any())

    def test_what_lies_too_deep_is_lifted_without_a_jump(self):
        lowest = np.zeros(40)
        lowest[18:22] = -11
        by = ja_floor.lift(lowest)
        self.assertGreaterEqual((lowest + by).min(), -ja_floor.DEEP - 1e-9)
        self.assertLessEqual(np.abs(np.diff(by)).max(), ja_floor.SOFT + 1e-9)
        self.assertEqual(by[0], 0)
        self.assertEqual(by.max(), 8)

    def test_frames_of_jedi_academy(self):
        """A body that lies deeper in them than hers is lifted, in all moves that use a frame, and nothing else changes."""
        humanoid = jointed()
        final = np.repeat(np.eye(3, 4)[None, None], 40, 0).repeat(len(humanoid.names), 1)
        final[10:20, :, 2, 3] = -8.0
        packed = ghoul2.pack_frames(humanoid.parents, final)
        unpacked = lambda frames: ghoul2.SkeletonFile('', humanoid.names, humanoid.parents, humanoid.file.base, frames).final()
        fighter = SimpleNamespace(humanoid=humanoid, unpacked=unpacked, flesh=lambda: SimpleNamespace(lowest=lambda poses: poses[:, 0, 2, 3]))
        before = packed.copy()
        ja_floor.lift_stock(fighter, packed, {'BOTH_DEATH1': (5, 15, -1, 20), 'BOTH_DEAD1': (19, 1, -1, 20), 'BOTH_RUN1': (20, 20, 0, 20)})
        heights = unpacked(packed)[:, 0, 2, 3]
        self.assertGreater(heights[5:20].min(), -ja_floor.DEEP - 0.05)
        self.assertLess(np.abs(np.diff(heights[5:10])).max(), ja_floor.SOFT + 0.05)
        np.testing.assert_array_equal(packed[20:], before[20:])
        np.testing.assert_array_equal(packed[:5], before[:5])

    def test_between_two_strokes_nobody_hangs_or_sinks(self):
        low, stock = np.array([0, 4, 9, 9, 9, 4, 0.0]), np.zeros(7)
        by = ja_floor.between(low, stock, 4.0)
        self.assertEqual((by[0], by[-1]), (0, 0))
        self.assertLess((low + by).max(), 1.6)
        self.assertGreater((ja_floor.between(-low, stock, 4.0) - low).min(), -5.1)
        self.assertFalse(ja_floor.between(low, low, 4.0).any())                        # Jedi Academy leaps there too
        self.assertFalse(ja_floor.between(np.full(7, 20.0), stock, 4.0).any())         # from one leap into the next

    def test_a_pose_comes_down_with_its_lowest_part(self):
        fighter = SimpleNamespace(flesh=lambda: SimpleNamespace(lowest=lambda poses, part: poses[:, 0, 2, 3]))
        pose = np.repeat(np.eye(3, 4)[None, None], 2, 0)
        pose[:, 0, 2, 3] = 9
        self.assertEqual(ja_floor.standing(fighter, pose)[0, 0, 2, 3], 0)
        self.assertIsNone(ja_floor.standing(fighter, pose * 0))

    def test_which_moves(self):
        for name in 'BOTH_DEATH1', 'BOTH_DEAD13', 'BOTH_GETUP_BROLL_B', 'BOTH_FORCE_GETUP_F1', 'BOTH_KNOCKDOWN4':
            self.assertTrue(ja_floor.LYING.match(name))
        self.assertTrue(ja_floor.POSE.match('BOTH_B4_T____') and ja_floor.POSE.match('BOTH_D3_B____'))
        self.assertFalse(ja_floor.LYING.match('BOTH_RUN1') or ja_floor.POSE.match('BOTH_A4_T__B_'))


class NicJK(unittest.TestCase):
    """The pack of NicJK, made up"""

    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.folder = folder.name
        self.humanoid = test_ja.humanoid()
        for name in 'base', 'nicjk':
            os.mkdir(os.path.join(self.folder, name))

    def pack(self, moves, names=None):
        file = self.humanoid.file
        packed = np.repeat(file.packed, 80, 0)
        packed[:, 0, 0] = np.arange(80)
        path = os.path.join(self.folder, 'nicjk', ja_nicjk.PACK)
        with zipfile.ZipFile(path, 'w') as pack:
            pack.writestr(ja_nicjk.HUMANOID + '_humanoid.gla', ghoul2.SkeletonFile('x', names or file.names, file.parents, file.base, packed).write())
            pack.writestr(ja_nicjk.HUMANOID + 'animation.cfg', '\n'.join('%s %d %d %d %d' % ((name,) + line) for name, line in moves.items()))
        return path

    MOVES = {'BOTH_LEDGE_GRAB': (4, 10, -1, 20), 'BOTH_LEDGE_HOLD': (13, 1, -1, 20), 'BOTH_LEDGE_LEFT': (15, 10, -1, 20),
             'BOTH_LEDGE_RIGHT': (26, 10, -1, 20), 'BOTH_LEDGE_MERCPULL': (37, 40, -1, 40), 'BOTH_STAND1': (0, 2, 0, 20)}

    def test_it_is_found_beside_the_base_folder(self):
        base = os.path.join(self.folder, 'base')
        self.assertIsNone(ja_nicjk.find(base))
        path = self.pack(self.MOVES)
        self.assertEqual(os.path.normcase(ja_nicjk.find(base)), os.path.normcase(os.path.abspath(path)))
        self.assertEqual(os.path.normcase(ja_nicjk.find(base, os.path.dirname(path))), os.path.normcase(os.path.abspath(path)))
        with self.assertRaises(FormatError):
            ja_nicjk.find(base, base)

    def test_the_frames_of_the_ledges(self):
        ledges = ja_nicjk.read(self.pack(self.MOVES), self.humanoid.file, ja.read_animations)
        self.assertEqual(set(ledges.moves), set(ja_nicjk.LEDGES))
        for name, (first, count, loop, rate) in ledges.moves.items():
            np.testing.assert_array_equal(ledges.packed[first:first + count, 0, 0], np.arange(count) + self.MOVES[name][0])
            self.assertEqual((count, loop, rate), self.MOVES[name][1:])

    def test_a_pack_without_them_is_refused(self):
        with self.assertRaises(FormatError):
            ja_nicjk.read(self.pack({'BOTH_STAND1': (0, 2, 0, 20)}), self.humanoid.file, ja.read_animations)
        with self.assertRaises(FormatError):
            ja_nicjk.read(self.pack(dict(self.MOVES, BOTH_LEDGE_LEFT=(75, 10, -1, 20))), self.humanoid.file, ja.read_animations)

    def test_names_that_mean_a_move_of_jedi_academy(self):
        stock = {'BOTH_SABERFAST_STANCE': (13052, 2, -1, 60.0), 'BOTH_STAND2': (15068, 2, 0, 20.0), 'BOTH_P1_S1_T_': (10409, 2, -1, 20.0),
                 'BOTH_A1_SPECIAL': (30, 57, -1, 20.0)}
        lines = {line.split()[0]: line.split()[1:] for line in ja.nicjk_lines(stock, {'BOTH_STAND2': 'BOTH_STAND2 21400 45 0 30.40'})}
        self.assertEqual(lines['BOTH_SABERDESANN_STANCE'], ['21400', '45', '0', '30.40'])
        self.assertEqual(lines['BOTH_SABERTAVION_STANCE'][:2], ['13052', '2'])
        self.assertEqual(lines['BOTH_MANUALBLOCK_GUARD'][:2], ['10410', '1'])


def model(foot):
    """A coat (a wavy tube down to the ankles) with two feet under it, as glm_lod.parse gives it. foot: its length"""
    places, triangles, bones = [], [], []

    def tube(centre, top, bottom, radius, around, rings, wave, bone):
        start = len(places)
        for ring in range(rings):
            for step in range(around):
                a = 2 * np.pi * step / around
                r = radius * (1 + wave * np.sin(5 * a + ring))
                places.append((centre + r * np.cos(a), r * np.sin(a), top + (bottom - top) * ring / (rings - 1)))
                bones.append(bone)
        for ring in range(rings - 1):
            for step in range(around):
                a, b = start + ring * around + step, start + ring * around + (step + 1) % around
                triangles.extend([(a, b, a + around), (b, b + around, a + around)])
        for ring, turn_ in (0, 1), (rings - 1, -1):    # closed ends
            places.append((centre, 0, top if ring == 0 else bottom))
            bones.append(bone)
            for step in range(around):
                a, b = start + ring * around + step, start + ring * around + (step + 1) % around
                triangles.append((a, len(places) - 1, b)[::turn_])
    tube(0, 60, 8, 12, 40, 26, 0.12, 0)
    for side, bone in (-1, 1), (1, 2):
        tube(4 * side, 9, 9 - foot, 0.8, 5, 3, 0, bone)
    places = np.array(places, '<f4')
    vertices = np.zeros((len(places), 32), np.uint8)
    normals = places * [1, 1, 0] + [0, 0, 1e-3]
    vertices[:, :12] = (normals / np.linalg.norm(normals, axis=1, keepdims=True)).astype('<f4').view(np.uint8).reshape(-1, 12)
    vertices[:, 12:24] = places.view(np.uint8).reshape(-1, 12)
    vertices[:, 24:28] = np.array(bones, '<u4').view(np.uint8).reshape(-1, 4)
    surface = dict(ident=0, index=0, nv=len(places), tris=np.array(triangles, np.int32), verts=vertices.tobytes(),
                   tcs=np.zeros((len(places), 2), '<f4').tobytes(), brefs=[0, 1, 2])
    return dict(prefix=b'', numSurfaces=1, names=['body'], lods=[[surface]], ofsHier=0)


class LevelsOfDetail(unittest.TestCase):
    def reach(self, whole, level):
        return glm_lod.limb_ends(glm_lod.drawn(whole, level)[0])

    def test_a_level_keeps_the_feet(self):
        whole = model(9)
        plain = glm_lod.build_levels(whole, whole['lods'][0], [0.06, 0.02])
        self.assertTrue(glm_lod.lost_ends(whole, whole['lods'][0], plain))       # what happens without care
        lost = glm_lod.lost_ends(whole, whole['lods'][0], plain)
        held = glm_lod.build_levels(whole, whole['lods'][0], [0.06, 0.02], glm_lod.outline(whole, whole['lods'][0], lost))
        self.assertFalse([end for end in glm_lod.lost_ends(whole, whole['lods'][0], held) if end in lost])

    def test_a_leg_that_ends_in_a_spike_has_lost_its_foot(self):
        P = np.array([[side, y, z] for side in (-4.0, 4.0) for y, z in ((-8, 0), (3, 0), (0, 0.5), (0, 60))])
        spike = P[~((P[:, 0] > 0) & (P[:, 1] != 0))] - [0, 0, 0.5]
        self.assertEqual(glm_lod.soles(P, 0, 60), {-1: 11, 1: 11})
        self.assertEqual(glm_lod.soles(spike, 0, 60)[1], 0)

    def test_a_model_that_loses_nothing_is_made_as_before(self):
        whole = model(9)
        levels, _, shares, _ = glm_lod.build(whole)
        if not glm_lod.lost_ends(whole, whole['lods'][0], glm_lod.build_levels(whole, whole['lods'][0], shares)):
            for made, plain in zip(levels[1:], glm_lod.build_levels(whole, whole['lods'][0], shares)):
                np.testing.assert_array_equal(made[0]['tris'], plain[0]['tris'])
        whole_ends = self.reach(whole, whole['lods'][0])
        for level in levels[1:]:
            for end, reach in self.reach(whole, level).items():
                self.assertLess(whole_ends[end] - reach, 0.021 * 60)


if __name__ == '__main__':
    unittest.main()
