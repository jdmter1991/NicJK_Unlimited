"""Motion fitting respects both input poses, the blade offset and stock seams."""
from pathlib import Path
from types import SimpleNamespace
import sys
import unittest

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from rots_core import ja_arms, ja_library, ja_select


class Bend(unittest.TestCase):
    def test_limit_is_local_to_each_hand_and_sample(self):
        names = {name: i for i, name in enumerate(("rhumerus", "rhand", "lhumerus", "lhand"))}
        f = SimpleNamespace(humanoid=SimpleNamespace(number=names),
                            rest=SimpleNamespace(joints=np.zeros((4, 3))))
        a = np.zeros((2, 4, 3, 4))
        b = a.copy()
        a[:, 1, 0, 3], b[:, 1, 1, 3] = [3., 1.], [1., 5.]
        a[:, 3, 1, 3], b[:, 3, 2, 3] = [1., 2.], [2., 4.]
        limits = ja_select.extension_limits(f, a, b)
        np.testing.assert_array_equal(limits["r"], [[3.], [5.]])
        np.testing.assert_array_equal(limits["l"], [[2.], [4.]])

    def test_limit_controls_bend_and_preserves_links(self):
        shoulder = np.zeros((3, 3))
        hint = np.tile([1., 2., 0.], (3, 1))
        goal = np.tile([8., 0., 0.], (3, 1))
        a, b = 4., 3.
        arm = (shoulder, hint, hint, a, b)
        r = ja_arms.project(arm, goal, np.array([[4.], [2.], [10.]]))
        np.testing.assert_allclose(r[:, 0], [4., 2., 7.], atol=2.e-6)
        elbow = ja_arms.elbow_at(shoulder, r, hint, a, b)
        np.testing.assert_allclose(ja_arms.length(shoulder - elbow), a, atol=1e-6)
        np.testing.assert_allclose(ja_arms.length(elbow - r), b, atol=1e-6)
        np.testing.assert_allclose(ja_arms.project(arm, goal)[:, 0], 7., atol=2e-6)
        for bad in (np.ones(3), np.array([[1.], [np.nan], [1.]])):
            with self.assertRaises(ValueError):
                ja_arms.project(arm, goal, bad)

    def test_match_tip_keeps_offset_and_separate_axis(self):
        original = np.tile(np.eye(3, 4), (3, 1, 1))
        original[:, 1, 3] = -20., -10., 4.
        local = np.array([.01, 0., 44.5])
        rw = np.tile([[1., 0., 0.], [0., 0., -1.], [0., 1., 0.]], (3, 1, 1))
        offset = np.tile([2., 3., 1.], (3, 1))
        wrist, weight = ja_select.tip_target(original, rw, local, offset, .75)
        np.testing.assert_allclose(wrist + offset + rw @ local,
                                   original[..., 3] + original[..., :3] @ local)
        np.testing.assert_allclose(weight[:, 0], [.75, .375, 0.])
        original[:, 1, 3] = 4.
        _, rear = ja_select.tip_target(original, rw, local, offset, 1.)
        np.testing.assert_array_equal(rear, np.zeros((3, 1)))
        for ratio in (-1., 1.01, np.nan):
            with self.assertRaises(ValueError):
                ja_select.tip_target(original, rw, local, offset, ratio)

    def test_precise_edges_have_interior_motion(self):
        for count in range(6, 48):
            for anchor in (False, True):
                if anchor and count < 10:
                    with self.assertRaises(ValueError):
                        ja_select.edge_influence(count, True)
                    continue
                q = ja_select.edge_influence(count, anchor)
                self.assertEqual(len(q), count)
                np.testing.assert_allclose(q, q[::-1], atol=1e-9)
                self.assertTrue(np.all((q >= 0.) & (q <= 1.)))
                self.assertGreater(q.max(), .6)
                np.testing.assert_allclose(q[:(2 if anchor else 1)], 0., atol=1e-10)

    def test_motion_id_includes_all_constraints(self):
        ref = dict(source="take", first=3, last=18, sha256="d"*64, spine="stance")
        params = ({}, {"guide": (.5, .25)}, {"forward": .5}, {"anchor": True},
                  {"limit_bend": True}, {"spine": "pelvis"})
        ids = {ja_library.identity("BOTH_A2_BL_TR", {**ref, **p}, True) for p in params}
        self.assertEqual(len(ids), len(params))


if __name__ == "__main__":
    unittest.main()
