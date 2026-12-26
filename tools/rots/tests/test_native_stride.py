"""Bounded edits and foot contact metrics for a single development stride."""
import io
from pathlib import Path
import tempfile
from types import SimpleNamespace
import unittest
import zipfile

import numpy as np

from rots_core import ghoul2, native_stride as stride


def leg():
    base = np.repeat(np.eye(3, 4)[None], 5, axis=0)
    base[:, :, 3] = [[0, 0, 0], [0, 0, 12], [0, 2, 6], [0, 0, 0], [0, 3, 0]]
    return ghoul2.SkeletonFile.from_final(
        "test", ["root", "hip_L_g", "knee_L_g", "ankle_L_g", "toe_L_g"],
        [-1, 0, 1, 2, 3], base, np.broadcast_to(np.eye(3, 4), (5, 5, 3, 4)))


class WeightedFeet(unittest.TestCase):
    def test_roll_does_not_count_switching_toes_as_sliding(self):
        points = np.array([[[0., 0, 0], [10, 0, 3]], [[0., 0, 3], [10, 0, 0]]])
        h, common, speed = stride.analyze(points)
        np.testing.assert_array_equal(h, [0., 0.])
        self.assertEqual(common[0], 3.)
        self.assertEqual(speed[0], 0.)

    def test_low_toes_with_stationary_raised_heel(self):
        points = np.array([[[0., 0, 0], [2, 2, 3]], [[3, 4, .1], [2, 2, 3]]])
        h, common, speed = stride.analyze(points)
        self.assertAlmostEqual(common[0], .1)
        self.assertAlmostEqual(speed[0], 5.)
        for invalid in [points * np.nan, points[:, :0], points[..., :2], points[:, 0]]:
            with self.assertRaises(ValueError):
                stride.analyze(invalid)

    def test_lift_only_on_supported_swing(self):
        support = np.zeros((41, 1, 3))
        foot = support.copy()
        foot[:, 0, 0] = 4. * np.arange(len(foot))
        lift = stride.clearance(foot, support, 2.)
        self.assertEqual(len(lift), 21)
        self.assertTrue(np.all(lift[1:-1] > 0.))
        self.assertEqual(lift[0] + lift[-1], 0.)
        self.assertFalse(stride.clearance(support, foot, 2.).any())
        self.assertFalse(stride.clearance(foot, foot, 2.).any())
        self.assertFalse(stride.clearance(foot, support + [0, 0, .6], 2.).any())

    def test_vertical_leg_has_no_radial_shift(self):
        delta = stride.target_offset(np.array([[0., 0., 10.]]), np.array([[0., 0., 5.]]),
                                     np.zeros((1, 3)), np.array([.5]))
        np.testing.assert_allclose(delta, [[0., 0., .5]])


class StableLeg(unittest.TestCase):
    def test_two_link_solver_preserves_bone_lengths_to_codec_precision(self):
        model = leg()
        original = model.packed.copy()
        report = stride.move_leg(model, "L", np.array([0., 0., 1., 0., 0.]))
        self.assertEqual(report["ticks"], [4])
        self.assertLess(report["packed_error"], .03)
        np.testing.assert_array_equal(model.packed[[0, 1, 3, 4]], original[[0, 1, 3, 4]])
        np.testing.assert_array_equal(model.packed[:, [0, 4]], original[:, [0, 4]])
        mesh = ghoul2.sampled_pose(model, np.array([0, 2]))
        pose = ghoul2.multiply(mesh, model.base)
        pos = pose[:, 1:, :, 3]
        lengths = stride.distance(np.diff(pos, axis=1))
        np.testing.assert_allclose(lengths[0], lengths[1], atol=.03)
        np.testing.assert_allclose(pos[1, 2:] - pos[0, 2:], [[0., 0., 1.]] * 2, atol=.03)
        np.testing.assert_allclose(mesh[0, 3:, :, :3], mesh[1, 3:, :, :3], atol=.001)

    def test_identity_seams_and_impossible_lifts(self):
        model = leg()
        old = model.packed.copy()
        self.assertEqual(stride.move_leg(model, "L", np.zeros(5)), {})
        for up in ([0., 0.], [1., 0., 0., 0., 0.], [0., 0., 0., 0., 1.],
                   [0., np.inf, 0., 0., 0.], [0., 0., -1., 0., 0.], [0., 0., 30., 0., 0.]):
            with self.assertRaises(ValueError):
                stride.move_leg(model, "L", np.array(up))
        np.testing.assert_array_equal(old, model.packed)

    def test_mismatched_sparse_input_is_rejected(self):
        a, b = leg(), leg()
        a.packed = np.repeat(a.packed[[0]], 41, axis=0)
        b.packed = a.packed[::2].copy()
        b.packed[5, 1, 0] ^= 1
        with self.assertRaisesRegex(ValueError, "extracted"):
            stride.lifted(a, b, None, np.zeros((41, 4, 4)))

    def test_round_trip_only_the_programmed_interval(self):
        source, model = leg(), leg()
        stride.move_leg(model, "L", np.array([0., 0., 1., 0., 0.]))
        expected = model.packed.copy()
        model.packed = model.packed[2:3]
        with tempfile.TemporaryDirectory() as tmp, zipfile.ZipFile(io.BytesIO(), "w") as archive:
            for name in ("clips.txt", "animation.cfg"):
                archive.writestr(stride.ROOT + name, b"preserve")
            file = SimpleNamespace(first=2, count=1)
            report = stride.export(archive, source, file, model, Path(tmp))
            self.assertEqual(len(report["emitted"]), 3)
            pack, = Path(tmp).glob("*.pk3")
            with zipfile.ZipFile(pack) as check:
                self.assertEqual(check.read(stride.ROOT + "animation.cfg"), b"preserve")
                rebuilt = ghoul2.SkeletonFile.read(check.read(stride.GLA))
                np.testing.assert_array_equal(expected, rebuilt.packed)
            with self.assertRaises(FileExistsError):
                stride.export(archive, source, file, model, Path(tmp))
        np.testing.assert_array_equal(leg().packed, source.packed)


if __name__ == "__main__":
    unittest.main()
