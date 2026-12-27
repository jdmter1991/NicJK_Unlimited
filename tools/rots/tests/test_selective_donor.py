"""Source-only controls for the optional gesture and partial donor settings."""
from pathlib import Path
import sys
import unittest

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from rots_core import ja_blend, ja_library, ja_select


class SelectiveDonor(unittest.TestCase):
    def test_partial_donor_identity(self):
        spec = dict(source="test", sha256="a" * 64, first=2, last=9, spine="gesture")
        get_id = lambda x: ja_library.identity("single", x, False)
        base = get_id(spec)
        self.assertEqual(get_id(dict(spec, donor=1)), base)
        self.assertEqual(get_id(dict(spec, donor=1.)), base)
        self.assertNotEqual(get_id(dict(spec, donor=.5)), base)
        self.assertNotEqual(get_id(dict(spec, donor=.5)), get_id(dict(spec, donor=.6)))
        for invalid in [True, False, 0, -.5, None, "1", 1.01, np.inf, np.nan]:
            with self.subTest(donor=invalid):
                with self.assertRaises(ValueError):
                    get_id(dict(spec, donor=invalid))

    def test_gesture_removes_head_bias(self):
        ids = {k: i for i, k in enumerate((
            "pelvis", "lower_lumbar", "upper_lumbar", "thoracic", "cervical", "cranium", "rclavical", "lclavical"))}
        base = np.tile(np.eye(3), (9, len(ids), 1, 1))
        source = base.copy()
        source[:, :4] = ja_blend.turns_of(np.array([0., 0., 1.2]))
        source[:, 6:] = source[:, 3:4]
        t = np.linspace(0., 1., len(source))
        pitch = .75 + .25 * t
        direction = np.array([1., 0., 0.])
        source[:, 4:6] = ja_blend.turns_of(pitch[:, None] * direction)[:, None]
        share = np.ones(len(source))

        def solve(rotations):
            out = base.copy()
            ja_select.supported_spine(out, rotations, base, ids, share, "gesture")
            return out

        result = solve(source)
        np.testing.assert_allclose(result, base, atol=1e-6)
        nod = .12 * np.sin(np.pi * t)
        source[:, 5] = ja_blend.turns_of((pitch + nod)[:, None] * direction)
        result = solve(source)
        np.testing.assert_allclose(result[:, :5], base[:, :5], atol=1e-6)
        np.testing.assert_allclose(result[[0, -1]], base[[0, -1]], atol=1e-6)
        self.assertGreater(ja_blend.logs(result[4, 5])[0], .09)
        np.testing.assert_allclose(np.linalg.det(result), 1., atol=1e-6)


if __name__ == "__main__":
    unittest.main()
