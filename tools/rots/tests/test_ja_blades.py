"""Saber contact tests using synthetic skeletons, hilts and triangles."""
import csv
from pathlib import Path
import sys
import tempfile
import unittest

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import check_blades
from rots_core import ghoul2, ja_blades
from test_ja_motion import fixture


def triangle(name, x, bone=0):
    p = ghoul2.Part([[x, -2, -2], [x, 2, -2], [x, 0, 2]], [[1, 0, 0]] * 3, [[0, 0]] * 3,
                     [[bone, 0, 0, 0]] * 3, [[1, 0, 0, 0]] * 3, [[0, 1, 2]])
    return ghoul2.Surface(name, "skin", [p], parent=-1)


def model(surfaces, count):
    return ghoul2.ModelFile(ghoul2.write_glm("test", "skeleton", count, surfaces))


class Blades(unittest.TestCase):
    def setUp(self):
        self.sk = fixture()
        self.right, self.left = [self.sk.names.index(side + "hang_tag_bone") for side in "rl"]
        ident = np.eye(3, 4)
        self.surfaces = [triangle("body", -7), triangle("cape", 6),
                         ghoul2.tag("*r_hand", ident, self.right, 1),
                         ghoul2.tag("*l_hand", ident, self.left, 1)]
        self.surfaces[1].parent = 0
        self.hilts = [triangle("hilt", 0), ghoul2.tag("*blade1", ident, 0, 1),
                      ghoul2.tag("*blade2", np.diag([-1., -1., 1.]) @ ident, 0, 1)]
        self.hilt = model(self.hilts, 1)
        self.names = self.sk.names
        self.player = model(self.surfaces, len(self.names))
        self.poses = np.tile(ident, (1, len(self.names), 1, 1))

    def hits(self, mode="single", **kwargs):
        body = ja_blades.Body(self.player, self.names)
        emitters = ja_blades.blades(self.player, self.hilt, mode, **kwargs)
        return list(body.contacts(self.poses, emitters))

    def test_staff_is_two_finite_opposite_segments(self):
        rows = self.hits("staff")
        self.assertEqual([(r[1], r[3]) for r in rows], [("rear", "cape"), ("right", "body")])
        np.testing.assert_allclose([r[2] for r in rows], [6., 7.])
        self.assertEqual(self.hits("staff", length=4.), [])
        self.assertEqual([r[1] for r in self.hits("staff", length=6.5)], ["rear"])

    def test_dual_tracks_independent_hand_attachments(self):
        self.poses[0, self.left, 0, 3] = 9.
        pairs = [(r[1], r[3]) for r in self.hits("dual")]
        self.assertEqual(pairs, [("left", "cape"), ("left", "body"), ("right", "body")])

    def test_blade_length_is_not_scaled_with_the_model(self):
        self.assertEqual(self.hits(length=4.), [])
        row, = self.hits(length=4., scale=.5)
        self.assertAlmostEqual(row[2], 3.5)
        self.assertEqual(self.hits(length=9., scale=2.), [])

    def test_skinning_preserves_duplicate_weights(self):
        p = self.player.surfaces[0].lods[0]
        p.weights[:] = [.2, .3, .5, 0.]
        p.bones[:] = [0, 0, 1, 0]
        self.poses[0, 1, 0, 3] = 6.
        row, = self.hits()
        self.assertAlmostEqual(row[2], 4.)
        self.poses[0, 1, 2, 3] = 12.
        self.assertEqual(self.hits(), [])

    def test_hidden_and_missing_attachments(self):
        self.player.surfaces[0].flags = ghoul2.OFF
        self.assertEqual(self.hits(), [])
        self.hilt = model(self.hilts[:2], 1)
        with self.assertRaises(ValueError):
            self.hits("staff")
        self.player.surfaces[2].lods[0].weights[0] = [.5, .5, 0., 0.]
        with self.assertRaises(ValueError):
            self.hits()

    def test_finite_validation_and_empty_batches(self):
        for size in (0., -1., np.nan, np.inf):
            with self.assertRaises(ValueError):
                self.hits(scale=size)
        self.poses = self.poses[:0]
        self.assertEqual(self.hits(), [])
        with self.assertRaises(ValueError):
            self.hits(mode="staff", offhand=self.hilt)

    def test_both_windings_and_clipped_parallel_rays(self):
        tri = np.array([[0, 1, 2], [2, 1, 0]])
        p = triangle("body", 2).lods[0].places
        vertices = np.tile(p, (5, 1, 1))
        a = np.array([[0., 0., 0.], [1., 0., 0.], [2., 0., 0.], [0., 0., 0.], [4., 0., 0.]])
        b = np.array([[5., 0., 0.], [2., 0., 0.], [2., 1., 0.], [1., 0., 0.], [0., 0., 0.]])
        i, j, t = ja_blades.intersections(vertices, tri, a, b)
        self.assertEqual(i.tolist(), [0, 0, 4, 4])
        self.assertEqual(j.tolist(), [0, 1, 0, 1])
        np.testing.assert_allclose(t, [.4, .4, .5, .5])

    def test_reverse_clip_cli_and_new_output(self):
        with tempfile.TemporaryDirectory() as name:
            folder = Path(name)
            (folder / "_humanoid.gla").write_bytes(self.sk.write())
            (folder / "animation.cfg").write_text("BACK 30 12 -1 -30\n")
            self.surfaces[0].lods[0].bones[:, 0] = self.right
            (folder / "test.glm").write_bytes(ghoul2.write_glm("test", "skeleton", len(self.names), self.surfaces))
            (folder / "hilt.glm").write_bytes(ghoul2.write_glm("test", "skeleton", 1, self.hilts))
            output = folder / "report.csv"
            args = [name, str(folder / "test.glm"), str(folder / "hilt.glm"), str(output),
                    "--mode", "single", "--only", "BACK"]
            check_blades.main(args)
            with output.open(newline="") as stream:
                rows = list(csv.DictReader(stream))
            self.assertEqual(len(rows), 23)
            self.assertEqual((float(rows[1]["gla_key"]), float(rows[1]["time_ms"])), (40.5, 17.))
            self.assertEqual(float(rows[-1]["gla_key"]), 30.)
            self.assertEqual(float(rows[-1]["time_ms"]), 374.)


if __name__ == "__main__":
    unittest.main()
