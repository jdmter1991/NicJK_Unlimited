from collections import Counter
import unittest

from step_probe import steps, summary


def sample(t, index, **kwargs):
    return dict(dict(id=0, spawn=2, tick=index, t=t, tickms=17, partner=-1, leads=0, blocked=0,
                     air=0, walk=1, blend=0, scale=1, slot=2, clip='sample', phase=index, rootx=3, rooty=4,
                     stepx=3, stepy=4, vx=0, vy=0, x=3, y=4, ox=20, oy=30), **kwargs)


class Travel(unittest.TestCase):
    def test_correct_doubled_and_absent(self):
        for scale, field in ((1, 'travel_error'), (0, 'missing_error'), (2, 'twice_error')):
            with self.subTest(scale=scale):
                r = list(steps([sample(0, 0), sample(17, 1, ox=20 + 3*scale, oy=30 + 4*scale)], Counter()))[0]
                self.assertEqual(r[field], 0)
                self.assertEqual(r['travel_error'], abs(1-scale)*5)

    def test_speed_is_not_a_heading(self):
        r = list(steps([sample(0, 0), sample(17, 1, ox=17, oy=26)], Counter()))[0]
        self.assertEqual(r['travel_error'], 10)
        self.assertEqual(r['actual'], r['intended'])

    def test_separate_velocity(self):
        rows = [sample(0, 0, vx=60, vy=-120, x=4, y=2), sample(17, 1, ox=24, oy=32, blocked=1)]
        r = list(steps(rows, Counter()))[0]
        self.assertEqual((r['mode'], r['state']), ('combined', 'blocked'))
        self.assertEqual(r['arithmetic_error'] + r['travel_error'], 0)

    def test_separate_actors_and_resets(self):
        bad = Counter()
        rows = [sample(0, 0), sample(0, 0, id=1), sample(17, 1, spawn=3),
                sample(17, 1, id=1, ox=23, oy=34), sample(33, 2, spawn=3)]
        good = list(steps(rows, bad))
        self.assertEqual(len(good), 1)
        self.assertEqual(good[0]['id'], 1)
        self.assertEqual(bad, {'new_spawn': 1, 'clock_jump': 1})

    def test_clock_averages_durations(self):
        rows = [sample(0, 0), sample(17, 1, tickms=16, ox=23, oy=34), sample(33, 2, ox=26, oy=38)]
        stats = summary(list(steps(rows, Counter())))
        self.assertEqual(stats['tick_durations'], {17: 1, 16: 1})
        self.assertAlmostEqual(stats['actual_speed'], 10000/33)
