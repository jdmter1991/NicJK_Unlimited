"""Controls for the scale comparison. No game files are required."""
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent))
import scale_probe as probe


def ray(kind, **kwargs):
    r = dict(time=10, t=7, kind=kind, size=1.18, h=10, y=0, hit=1, x=10, index=2)
    return dict(r, **kwargs)


def bolt(kind, **kwargs):
    r = dict(kind=kind, t=7, clip="idle", gla=9, blend=0, name="toe", x=1, y=2, h=3, sz=1.18, z=4.32)
    return dict(r, **kwargs)


class Joined(unittest.TestCase):
    def test_silhouette_controls(self):
        rows = [ray(0), ray(1, hit=0), ray(2), ray(0, y=1, hit=0), ray(1, y=1), ray(2, y=1, hit=0)]
        result = probe.rays(rows)
        self.assertEqual(result["previous"]["missed"], 1)
        self.assertEqual(result["previous"]["extra"], 1)
        self.assertEqual(result["candidate"]["both"], 1)
        self.assertEqual(result["candidate"]["axial_error"]["maximum"], 0)

    def test_surface_and_axial_controls(self):
        result = probe.rays([ray(0), ray(1, x=14, index=9), ray(2)])
        self.assertEqual(result["previous"]["changed_surface"], 1)
        self.assertEqual(result["previous"]["axial_error"]["maximum"], 4)

    def test_reject_broken_data(self):
        for rows in ([ray(0), ray(2)], [ray(0), ray(0), ray(2)], [ray(0), ray(1), ray(2, x="nan")]):
            with self.assertRaises(ValueError):
                probe.rays(rows)

    def test_motion_requires_matching_time_and_frame(self):
        result = probe.bolts([bolt(1, h=-1), bolt(2)], [
            bolt(3), bolt(3), bolt(3, gla=9.5), bolt(3, t=8), bolt(3, clip="other"), bolt(3, blend=.1)])
        self.assertEqual(result["errors"]["toe"]["previous"]["maximum"], 4)
        self.assertEqual(result["errors"]["all"]["candidate"]["count"], 1)
        self.assertEqual(result["errors"]["all"]["candidate"]["maximum"], 0)
        self.assertEqual(result["display_samples"], 4)

    def test_blends_match_by_pose_and_do_not_dilute_steady_statistics(self):
        host = [bolt(1, h=-1), bolt(2), bolt(2, t=9, blend=1, x=9),
                bolt(2, t=9, blend=.7, x=4), bolt(2, t=11, blend=1)]
        client = [bolt(3), bolt(3, t=9, blend=.8), bolt(3, t=10, blend=2)]
        steady = probe.bolts(host, client)
        result = probe.transition_bolts(host, client)
        self.assertEqual(steady["errors"]["all"]["candidate"]["count"], 1)
        self.assertEqual(result["errors"]["all"]["count"], 1)
        self.assertEqual(result["errors"]["toe"]["maximum"], 3)
        self.assertEqual((result["host_only"], result["display_only"], result["one_sided"]), (1, 1, 0))

    def test_blend_boundary_requires_matching_tag_and_source(self):
        host = [bolt(2, blend=2), bolt(2, t=8), bolt(2, name="wrist", blend=1)]
        client = [bolt(3), bolt(3, t=8, blend=1, y=4), bolt(3, name="wrist", blend=1, gla=9.01)]
        result = probe.transition_bolts(host, client)
        self.assertEqual(result["errors"]["all"]["count"], 2)
        self.assertEqual(result["errors"]["all"]["maximum"], 2)
        self.assertEqual(result["one_sided"], 2)
        self.assertNotIn("wrist", result["errors"])

    def test_invalid_transition_measurements(self):
        for bad in [bolt(3, x="nan"), bolt(3, blend="inf"), bolt(3, sz=.85)]:
            with self.assertRaises(ValueError):
                probe.transition_bolts([bolt(2, blend=.01)], [bad])

    def test_differing_sizes(self):
        with self.assertRaises(ValueError):
            probe.bolts([bolt(1), bolt(2)], [bolt(3, sz=.85)])


if __name__ == "__main__":
    unittest.main()
