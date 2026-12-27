"""Direct skinning controls for the JA mesh audit. No game assets needed."""
from pathlib import Path
import sys
import unittest
import tempfile
import csv

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from rots_core import ghoul2, ja_skin
import check_skin
from test_ja_motion import fixture


class Skin(unittest.TestCase):
    def setUp(self):
        self.names = ["root", "rhumerus", "rhumerusX", "rradius", "rradiusX", "rhand"]
        p = ghoul2.Part([[0, 0, 0], [1, 0, 0], [0, 1, 0], [1, 1, 0]], [[0, 0, 1]]*4, [[0, 0]]*4,
                         [[3, 0, 0, 0], [5, 0, 0, 0], [4, 5, 0, 0], [3, 5, 0, 0]],
                         [[1, 0, 0, 0], [1, 0, 0, 0], [.5, .5, 0, 0], [.25, .75, 0, 0]],
                         [[0, 1, 2], [1, 3, 2]])
        surface = ghoul2.Surface("wrist", "arms", [p], parent=-1)
        raw = ghoul2.write_glm("test", "skeleton", len(self.names), [surface])
        self.model = ghoul2.ModelFile(raw)
        self.poses = np.tile(np.eye(4)[:3], (4, len(self.names), 1, 1))
        self.poses[:, :, 0, 3] = np.arange(4)[:, None] * 4
        self.poses[1, 5, 0, 3] += .2
        self.poses[2, 5, 0, 3] -= .9

    def group(self):
        return ja_skin.gather(self.model, self.names, "wrist", "r")

    def test_compare_with_direct_skinning(self):
        region = self.group()
        self.assertEqual(len(region.labels), 5)
        mesh = self.model.surfaces[0].lods[0]
        vertices = np.column_stack((mesh.places, np.ones(len(mesh.places))))
        direct = np.einsum("fvwik,vk,vw->fvi", self.poses[:, mesh.bones], vertices, mesh.weights)
        expected = []
        for s, a, b in region.labels:
            self.assertEqual(s, "wrist")
            length = np.linalg.norm(direct[:, a] - direct[:, b], axis=1)
            expected.append(length / np.linalg.norm(mesh.places[a] - mesh.places[b]))
        np.testing.assert_allclose(region.ratios(self.poses), np.stack(expected, axis=1), atol=1e-8)
        m1 = region.measure(self.poses, 17.)
        m2 = region.measure(self.poses, 34.)
        self.assertEqual(m1["low_frame"], 2)
        self.assertEqual(m1["change_frame"], 2)
        self.assertGreater(m1["compressed_pct"], 0.)
        self.assertAlmostEqual(m1["change95"], 2*m2["change95"])
        self.assertEqual(region.measure(self.poses[:1], 17.)["change95"], "")

    def test_global_motion_does_not_change_lengths(self):
        self.poses[..., 3] = self.poses[:, :1, :, 3]
        self.poses[2, :, :, :3] = np.diag([-1, -1, 1])
        np.testing.assert_allclose(self.group().ratios(self.poses), 1., atol=1e-7)

    def test_hidden_and_rigid_surfaces(self):
        s = self.model.surfaces[0]
        for flag in (ghoul2.OFF, ghoul2.BOLT):
            s.flags = flag
            self.assertIsNone(self.group())
        s.flags = 0
        s.lods[0].bones[:] = 3
        self.assertIsNone(self.group())

    def test_reverse_clip_maps_back_to_absolute_keys(self):
        sk = fixture()
        s = self.model.surfaces[0]
        part = s.lods[0]
        source = [sk.names.index(n) for n in self.names]
        part.bones = np.array(source)[part.bones]
        with tempfile.TemporaryDirectory() as name:
            folder = Path(name)
            (folder / "_humanoid.gla").write_bytes(sk.write())
            (folder / "animation.cfg").write_text("BACK 30 12 -1 -30\n")
            path = folder / "test.glm"
            path.write_bytes(ghoul2.write_glm("test", "skeleton", len(sk.names), [s]))
            output = folder / "report.csv"
            check_skin.main([name, str(path), str(output), "--only", "BACK"])
            with output.open(newline="") as stream:
                row, = [v for v in csv.DictReader(stream) if v["region"] == "r_wrist"]
            self.assertEqual(row["interval_ms"], "34")
            self.assertEqual(row["frame_count"], "12")
            self.assertIn(row["change_key"], ("36", "35"))

    def test_invalid_input(self):
        with self.assertRaises(ValueError):
            ja_skin.gather(self.model, self.names[:-1], "wrist", "r")
        with self.assertRaises(ValueError):
            self.group().measure(self.poses, 0.)
        self.poses[0, 3, 1, 1] = np.nan
        with self.assertRaises(ValueError):
            self.group().ratios(self.poses)
        self.model.surfaces[0].lods[0].weights[0, 0] = .2
        with self.assertRaises(ValueError):
            self.group()


if __name__ == "__main__":
    unittest.main()
