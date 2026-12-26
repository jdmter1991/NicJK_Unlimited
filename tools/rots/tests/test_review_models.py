"""Cross-model preview invariants without distributing any game assets."""
import sys
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import patch

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from rots_core import ghoul2, ja_mesh, ja_review  # noqa: E402


class ReviewModelTests(unittest.TestCase):
    def setUp(self):
        points = np.eye(3)
        self.saber = SimpleNamespace(bone=36, points=points)
        self.grip = SimpleNamespace(bones=np.full((3, 1), 36), weights=np.ones((3, 1)), places=points.copy())
        part = SimpleNamespace(lods=[self.grip], name="*r_hand", flags=ghoul2.BOLT)
        self.glm = SimpleNamespace(skeleton="models/players/_humanoid/_humanoid", bone_count=53, surfaces=[part])

    def check(self):
        ja_review.verify_attachment(self.glm, self.saber)

    def test_exact_grip(self):
        self.check()
        self.grip.places[1, 0] += .01
        self.assertRaises(ValueError, self.check)

    def test_skeleton_identity(self):
        self.glm.bone_count = 52
        self.assertRaises(ValueError, self.check)
        self.glm.bone_count = 53
        self.glm.skeleton = "models/players/other/other"
        self.assertRaises(ValueError, self.check)

    def test_rigid_binding(self):
        self.grip.bones[0, 0] = 33
        self.assertRaises(ValueError, self.check)
        self.grip.bones[0, 0] = 36
        self.grip.weights[-1, 0] = .9
        self.assertRaises(ValueError, self.check)

    def test_shared_textures_and_all_checked_skins(self):
        def bodies(*args, character="kyle"):
            return character, {"hilt": "shared", character: "local"}
        with patch.object(ja_review, "stock_model", side_effect=bodies):
            first, pictures, others = ja_review.review_models(None, None, self.saber)
        self.assertEqual(first, "kyle")
        self.assertEqual(set(others) | {first}, set(ja_mesh.MODELS))
        self.assertEqual(pictures, dict.fromkeys(ja_mesh.MODELS, "local") | {"hilt": "shared"})

    def test_same_name_different_texture(self):
        with patch.object(ja_review, "stock_model", side_effect=[("a", {"hilt": 1}), ("b", {"hilt": 2})]):
            with self.assertRaisesRegex(ValueError, "hilt"):
                ja_review.review_models(None, None, self.saber)


if __name__ == "__main__":
    unittest.main()
