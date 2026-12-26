"""Use synthetic attachment triangles to exercise the MP bolt convention."""
from pathlib import Path
import os
import sys
import unittest

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from rots_core import ghoul2, ja, ja_emitter as emitter, ja_mesh, ja_paths, ja_review


class Pose(unittest.TestCase):
    def test_surface_matches_ghoul2_on_interpolated_bone(self):
        points = np.array([[.2, 1., 1.], [1., 4., 3.], [.7, 1., 3.]])
        p = ghoul2.Part(points, np.zeros((3, 3)), np.zeros((3, 2)), [[0] * 4] * 3,
                         [[1, 0, 0, 0]] * 3, [[0, 1, 2]])
        frames = np.array([np.eye(3, 4), [[0, -.8, .03, 1.], [.7, .12, 0, -2.], [0, 0, 1.1, 3.]]])
        actual = emitter.surface(frames, points)
        expected = np.stack([ghoul2.bolt_matrix(p, m[None]) for m in frames])
        np.testing.assert_allclose(actual, expected, atol=1e-10)
        np.testing.assert_allclose(np.linalg.det(actual[..., :3]), 1., atol=1e-10)

    def test_mp_negative_y_reads_previous_negative_x(self):
        hand = np.eye(3, 4)[None]
        hand[0, :2] = [[0., -1., 0., 4.], [1., 0., 0., 7.]]
        tag = np.eye(3, 4)
        tag[:, 3] = [1., 2., 4.5]
        matrix = emitter.blade_matrix(hand, tag)
        np.testing.assert_allclose(matrix[0, :, 3], [2., 8., 4.5])
        np.testing.assert_allclose(matrix[0, :, 2], [0., -1., 0.])
        self.assertAlmostEqual(np.linalg.det(matrix[0, :, :3]), 1.)

    def test_degenerate_triangles_rejected(self):
        for v in (np.zeros((3, 3)), np.arange(9).reshape(3, 3), np.ones((4, 3))):
            with self.assertRaises(ValueError):
                emitter.surface(np.eye(3, 4), v)

    def test_full_visible_segment_from_emitter(self):
        position = np.array([[0., 0., 0.]])
        direction = np.array([[0., 0., 1.]])
        triangles = np.array([[0, 1, 2]])
        points = np.array([[[-1., -1., .25], [1., -1., .25], [0., 1., .25]]])
        self.assertEqual(len(ja_mesh.intersect(position, direction, points, triangles)[0]), 0)
        self.assertEqual(len(ja_mesh.intersect(position, direction, points, triangles, near=0)[0]), 1)
        self.assertEqual(len(ja_mesh.intersect(position, direction, points + [0, 0, 40], triangles, near=0)[0]), 0)

    @unittest.skipUnless(os.environ.get("ROTS_JA_BASE"), "Needs a local JA base folder")
    def test_stock_hilt_and_stroke(self):
        base = ja.JaBase(os.environ["ROTS_JA_BASE"])
        try:
            body = base.humanoid()
            item = emitter.Single(base, body)
            self.assertAlmostEqual(item.info["offset"][2], 4.5064, places=3)
            self.assertGreater(item.info["axis"][2], .999)
            self.assertTrue(item.parts)
            self.assertTrue(all(np.all(p.bones == len(body.names)) for *_, p in item.parts))
            name = "BOTH_A2_BL_TR"
            first, count, _, _ = ja.read_animations(base.text(ja.HUMANOID + "animation.cfg"))[name]
            frames = ghoul2.sampled_pose(body.file, np.linspace(first, first + count - 1, 4 * count - 3))
            clip = ja_mesh.decode(ja_review.motion(name, body, {}, frames, 299, saber=item))
            hand, tip = item.pose(frames)
            np.testing.assert_allclose(clip["weapon"], hand, atol=1e-5)
            np.testing.assert_allclose(clip["emitter"], tip, atol=1e-5)
            np.testing.assert_allclose(np.linalg.norm(ja_paths.path(tip)[:, 3:], axis=-1), 1., atol=1e-6)
            self.assertEqual(clip["matrices"].shape, frames.shape)
        finally:
            base.close()


if __name__ == "__main__":
    unittest.main()
