"""Source keys, interpolated timing and unchanged even samples in native rigs."""
from pathlib import Path
import sys
import unittest
from types import SimpleNamespace
import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from rots_core import native, native_audit, native_ends  # noqa: E402


def sampling(joint_rotation=(), joint_position=(), root=(), ticks=8):
    def channel(turn, move):
        return SimpleNamespace(rot_t=np.asarray(turn), pos_t=np.asarray(move))
    anim = SimpleNamespace(ticks=ticks, tracks=(channel([], root), channel(joint_rotation, joint_position)))
    return native_ends.has_joint_keys(anim)


class SourceSampling(unittest.TestCase):
    def test_interior_rotation_and_translation(self):
        self.assertTrue(sampling([0, 1, 2, 4]))
        self.assertTrue(sampling([], [0, 5, 6, 7]))
        self.assertFalse(sampling([0, 2, 6, 7], [0, 4, 6, 7]))
        self.assertFalse(sampling([0, 1], ticks=2))
        self.assertTrue(sampling([0, 3], ticks=5))

    def test_handoff_uses_weapon_space(self):
        def detail(parent, keys, slot=native.RIGHT_HAND):
            bones = {0: "WRIST_r_G", 1: "wrist_L_g", 2: "root_g"}
            track = SimpleNamespace(parent=parent, rot_t=np.array(keys), pos_t=np.array([]))
            anim = SimpleNamespace(auxiliary={slot: track}, ticks=8,
                                   tracks=[SimpleNamespace(bone=i) for i in bones])
            return native_ends.weapon_detail(anim, bones)
        self.assertFalse(detail(0, [0, 4, 6, 7]))
        self.assertEqual(detail(1, [0, 4]), {native.RIGHT_HAND})
        self.assertEqual(detail(2, []), {native.RIGHT_HAND})
        self.assertEqual(detail(0, [0, 3]), {native.RIGHT_HAND})
        self.assertFalse(detail(1, [0, 6], native.LEFT_HAND))
        self.assertFalse(detail(2, [1, 3], 0))

    def test_origin_does_not_change_storage(self):
        self.assertFalse(sampling([0, 2, 6], [], [0, 1, 2, 3, 5, 6]))

    def test_endpoint_and_dense_sample_times(self):
        for count, values in ((4, [0, .5, 1, 1.5, 2, 2.5, 3, 3]),
                              (5, [0, .5, 1, 1.5, 2, 2.5, 3, 4]),
                              (8, np.arange(8))):
            a = native.Clip("test", 15, count, 8)
            np.testing.assert_array_equal(native_audit.phase(a, 2, True), 15 + np.array(values))

    def test_reject_changed_existing_pose(self):
        full = np.arange(8)
        sparse = np.array([0, 2, 4, 6, 7])
        self.assertIs(native_ends.verify_full(sparse, full, 8, 2), full)
        for i in range(len(sparse)):
            loose = sparse.copy()
            loose[i] += 1
            with self.assertRaises(ValueError):
                native_ends.verify_full(loose, full, 8, 2)

    def test_blade_measure_uses_axis_and_origin(self):
        target = np.tile(np.eye(3, 4), (3, 2, 1, 1))
        actual = target.copy()
        actual[1, 0, :, 3] = [3, 4, 0]
        self.assertAlmostEqual(native_audit.blade_error(target, actual)["marker40_worst"], 5.)
        actual[2, 1, :, 2] = [2, 0, 0]
        error = native_audit.blade_error(target, actual)
        self.assertAlmostEqual(error["angle_max_deg"], 90.)
        self.assertAlmostEqual(error["marker40_worst"], 40 * 2**.5)
        self.assertEqual(error["marker40_tick"], 2)
        actual[2, 1, :, 2] = 0
        with self.assertRaises(ValueError):
            native_audit.blade_error(target, actual)

    def test_vertical_binding_between_samples(self):
        self.assertFalse(native_ends.has_bends(8, [0, 1, 2], [0, 2, 4]))
        self.assertTrue(native_ends.has_bends(8, [0, 1, 2], [0, 3, 4]))
