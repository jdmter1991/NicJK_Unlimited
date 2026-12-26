import unittest

from foot_probe import measurements


def walk(dx=0., dy=0., yaw=False):
    for i in range(20):
        d = i * .8
        yield dict(time=i*8, t=i*8, x=0 if yaw else d, y=d if yaw else 0, z=24,
                   velX=0 if yaw else 100, velY=100 if yaw else 0,
                   legkey=400 + .2*i, shown=11, lfoot=3, rfoot=4,
                   lx=d*dx, ly=d*dy, lz=4, rx=d, ry=0, rz=7)


def probe(samples, cues=()):
    return measurements(list(samples), cues, 0, 152, 'a', 'test')


class PlantedFoot(unittest.TestCase):
    def test_stationary(self):
        r, w, _ = probe(walk())
        self.assertAlmostEqual(r['keys_s'], 25.)
        self.assertEqual(len(w), 16)
        self.assertEqual(r['left'], 16)
        self.assertEqual(r['median_slide'], 0)
        self.assertEqual(r['pace_hint'], 1.)

    def test_partial(self):
        r, w, _ = probe(walk(.5, .15))
        self.assertAlmostEqual(r['pace_hint'], 2.)
        self.assertAlmostEqual(r['lateral'], 15.)
        self.assertAlmostEqual(r['forward'], 50.)

    def test_sideways(self):
        r, _, _ = probe(walk(.1, -.25, True))
        self.assertAlmostEqual(r['pace_hint'], .8)
        self.assertAlmostEqual(r['lateral'], -10.)
        self.assertAlmostEqual(r['forward'], -25.)

    def test_event_side(self):
        cues = [dict(t=i*8, time=i*8, type=i, frame=400) for i in range(4)]
        r, _, steps = probe(walk(), cues)
        self.assertEqual(r['pattern'], 'rlrl')
        self.assertEqual([e['relative'] for e in steps], [3, -3, 3, -3])

    def test_jump_and_reset(self):
        points = list(walk())
        for s in points[10:]:
            s['x'] += 500
        r, w, _ = probe(points)
        self.assertEqual(len(w), 12)
        self.assertEqual(r['median_slide'], 0)

    def test_missing_bolt(self):
        points = list(walk())
        points[4]['rfoot'] = -1
        with self.assertRaises(ValueError):
            probe(points)
