import unittest

from frame_probe import detail, engine_frames, frame_summary


class FrameCounters(unittest.TestCase):
    def test_percentiles_are_not_interpolated(self):
        rows = [dict(frame=i, all=i, sv_inclusive=i, game=i, cl_inclusive=0)
                for i in range(1, 101)]
        r = frame_summary(rows)
        self.assertEqual((r['all_p95'], r['all_p99'], r['all_mean']), (95, 99, 50.5))
        self.assertEqual(r['over25'], 75)

    def test_missing_frame(self):
        with self.assertRaises(ValueError):
            frame_summary([dict(frame=4), dict(frame=6)])

    def test_profile_summary_is_not_a_numbered_frame(self):
        text = """
SVPROF cm per frame: leaf visits 2085.0
frame:307 all: 9 sv: 2 ev: 1234 cl: -1 gm: 3 rf: 4 bk: 2
"""
        data, = engine_frames(text)
        self.assertEqual((data['frame'], data['sv_inclusive'], data['cl_inclusive']), (307, 5, 5))

    def test_truncated_or_duplicated_line(self):
        line = "frame:307 all: 9 sv: 2 ev: 1234 cl: -1 gm: 3 rf: 4 bk: 2"
        for text in (line[:-3], line + ' ' + line):
            with self.assertRaises(ValueError):
                list(engine_frames(text))

    def test_profile_windows(self):
        text = """
SVPROF part g2 bolts  ms/frame avg 8.00 p99 7.0 max 10.1  calls/frame 21.3
SVPROF window=5.0s frames=199 gameframes=199 bots=24 humans=0 over_budget=0
SVPROF ms/frame avg(max): total 6.102 (12.024)  botai 3.211 (5.223)  game 2.011 (8.331)  snap 0.006 (0.008)
SVPROF percentiles ms: total p50 5.0 p95 7.0 p99 8.0  botai p50 3.0 p95 5.0 p99 5.0
SVPROF percentiles ms: game p50 1.50 p99 2.80  snap p50 0.01 p99 0.09
SVPROF part g2 bolts       ms/frame avg 0.3121 p99 0.700 max 1.001  calls/frame 21.3
SVPROF g2skel anim state per frame: skeleton builds 9.0  bones posed 342.0 (same result as before 32.5)  reused 210.0  verts 243 (reused 110)
SVPROF window=5.0s frames=198 gameframes=198 bots=24 humans=0 over_budget=1
"""
        first, second = detail(text)
        self.assertEqual(first['game_p99'], 2.8)
        self.assertEqual(first['total_mean'], 6.102)
        self.assertEqual(first['g2_bolts_mean'], .3121)
        self.assertEqual(first['bones_anim_state_same'], 32.5)
        self.assertEqual(second['over_budget'], 1)
        self.assertNotIn('g2_bolts_mean', second)
