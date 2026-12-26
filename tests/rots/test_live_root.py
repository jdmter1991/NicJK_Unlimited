"""Short synthetic movement curves for live_root.py."""
from collections import Counter
import unittest

from live_root import RootLog, SCALE, metrics, point


class Travel(unittest.TestCase):
    @staticmethod
    def audit():
        a = RootLog.__new__(RootLog)
        a.curves = {"fighter/run": [(0., 0., 0.), (2., 0., 0.), (4., 0., 0.),
                                     (6., 0., 0.), (8., 0., 0.)]}
        return a

    @staticmethod
    def sample(i, **kwargs):
        row = dict(partner=-1, held_by=-1, tick=i, airborne=0, blend_left=0,
                   frame=i, x=0, y=i*SCALE*2, yaw=90., animation="Fighter/Run", blades=0)
        row.update(kwargs)
        return row

    def test_curves_and_endpoints(self):
        curve = self.audit().curves["fighter/run"]
        self.assertEqual(point(curve, -1), curve[0])
        self.assertEqual(point(curve, 99), curve[-1])
        self.assertEqual(point(curve, 1.25), (2.5, 0., 0.))

    def test_once_and_twice(self):
        a = self.audit()
        rows = [self.sample(i) for i in range(5)]
        n = Counter()
        out = metrics(list(a.sequence(rows, 1., n)))
        self.assertEqual(n, {"measured": 4})
        self.assertEqual(out["ratio"], 1.)
        self.assertEqual(out["max_error"], 0.)
        self.assertEqual(out["max_planar_error"], 0.)
        twice = metrics(list(a.sequence(rows, .5, Counter())))
        self.assertEqual(twice["ratio"], 2.)
        self.assertGreater(twice["max_error"], 0.)
        self.assertEqual(twice["doubled_motion_error"], 0.)

    def test_still_is_not_a_pass(self):
        a = self.audit()
        rows = [self.sample(i, y=0) for i in range(4)]
        out = metrics(list(a.sequence(rows, 1., Counter())))
        self.assertEqual(out["ratio"], 0.)
        self.assertGreater(out["per_tick_error"], 1.)

    def test_equal_distance_wrong_direction(self):
        a = self.audit()
        rows = [self.sample(i, yaw=-90.) for i in range(3)]
        out = metrics(list(a.sequence(rows, 1., Counter())))
        self.assertEqual(out["ratio"], 1.)
        self.assertGreater(out["heading_included"], 3.)

    def test_other_motion_sources_are_counted(self):
        a = self.audit()
        for why, other in [("gap", self.sample(3)), ("paired", self.sample(1, partner=3)),
                           ("paired", self.sample(1, held_by=4)), ("air", self.sample(1, airborne=1)),
                           ("blend", self.sample(1, blend_left=2)), ("held", self.sample(1, frame=0.)),
                           ("wrap_or_seek", self.sample(1, frame=4.))]:
            counts = Counter()
            self.assertFalse(list(a.sequence([self.sample(0), other], 1., counts)))
            self.assertEqual(counts, {why: 1})


if __name__ == "__main__":
    unittest.main()
