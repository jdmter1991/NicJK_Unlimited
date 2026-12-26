"""An arm or sleeve may touch the grip. A head or body crossing needs review."""
from pathlib import Path
import sys
import unittest

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from rots_core import ja_mesh, ja_review


class Grip(unittest.TestCase):
    def setUp(self):
        self.body = np.array([[[-3., -3., 0.], [3., -3., 0.], [0., 4., 0.]]])
        self.grip = np.array([[[0., -1., -1.], [0., -1., 1.], [0., .5, 1.]]])
        self.faces = np.arange(3)[None]
        self.pose = np.eye(3, 4)[None]

    def test_check_both_directions(self):
        self.assertTrue(ja_mesh.pierced(self.grip, self.body)[0])
        self.assertFalse(ja_mesh.pierced(self.body, self.grip)[0])
        self.assertEqual(ja_mesh.hilt_test(self.pose, self.body, self.faces, ["head"], self.grip),
                         [(0, "head")])
        self.assertEqual(ja_mesh.hilt_test(self.pose, self.grip, self.faces, ["torso"], self.body),
                         [(0, "torso")])

    def test_inverse_pose_and_hand_contact(self):
        self.assertEqual(ja_mesh.hilt_test(self.pose, self.body, self.faces, ["r_hand_wrist"], self.grip), [])
        self.pose[:, 2, 3] = 4.
        self.assertEqual(ja_mesh.hilt_test(self.pose, self.body, self.faces, ["hips"], self.grip), [])
        raised = self.body + [0., 0., 4.]
        self.assertEqual(ja_mesh.hilt_test(self.pose, raised, self.faces, ["hips"], self.grip), [(0, "hips")])

    def test_same_plane_and_overlapping_bounds(self):
        reflected = self.body.copy()
        reflected[:, 2, :] += [1., 1., 0.]
        self.assertEqual(ja_mesh.hilt_test(self.pose, self.body, self.faces, ["torso"], reflected), [])
        outside = self.grip + [2.95, 0., 0.]
        self.assertEqual(ja_mesh.hilt_test(self.pose, self.body, self.faces, ["torso"], outside), [])

    def evaluate_surfaces(self, surface):
        key = "BOTH_A2_BL_TR"
        option = dict(id="candidate", eligible=True, role=ja_review.OPTION)
        slot = dict(id=key, current=dict(library="old"), candidates=[option], reason="Control.")
        rows = [dict(slot=key, id=name, samples=4, model="kyle", hit_samples=0,
                     surfaces="", hilt_samples=0, hilt_surfaces="")
                for name in ("ja/" + key, "old/" + key, "candidate")]
        rows[-1].update(hilt_samples=1, hilt_surfaces=surface)
        kept = ja_review.screen_geometry(dict(slots=[slot], saber=True), rows, ("kyle",))
        return option, kept

    def test_arm_marked_and_other_surface_set_aside(self):
        for name in ("r_arm", "l_arma", "r_arm_pad"):
            option, kept = self.evaluate_surfaces(name)
            self.assertTrue(kept)
            self.assertEqual(option["mesh"]["grip"]["kyle"]["surfaces"], name)
        for name in ("head", "head_face", "torso_armor", "l_leg", "hips", "l_arm head"):
            option, kept = self.evaluate_surfaces(name)
            self.assertFalse(kept)
            self.assertFalse(option["eligible"])
            self.assertTrue(option["mesh"]["body"])
        with self.assertRaises(ValueError):
            self.evaluate_surfaces("")


if __name__ == "__main__":
    unittest.main()
