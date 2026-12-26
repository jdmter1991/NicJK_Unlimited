from unittest import TestCase

from run_probe import compare, UNIT


class OriginalPictures(TestCase):
    def setUp(self):
        self.src = [dict(tick=i, seq1="RunF", pad1="LS", frame=i//2, frame1=i, x1=i, z1=4) for i in range(12)]
        self.game = [dict(tick=i+7, sequence="RunF", frame=i, y=100+i*UNIT, x=2) for i in range(12)]

    def test_scale_and_prior_position(self):
        for row in self.game:
            row["y"] *= .85
        self.game[10]["y"] += 4  # picture at tick 10 presents the position from 9
        r, samples = compare(self.src, self.game, .85)
        self.assertEqual(len(samples), 4)
        self.assertAlmostEqual(r["actual_speed"], 60*UNIT*.85)
        self.assertAlmostEqual(r["travel_error"], 0)

    def test_wrong_move_matters(self):
        self.game[8]["sequence"] = "ForceRun"
        self.assertEqual(compare(self.src, self.game, 1)[0]["changes"], 1)

    def test_bad_windows(self):
        for game, scale in ((self.game, 0), (self.game[:7], 1), (self.game[0:4]+self.game[5:], 1)):
            self.assertRaises(ValueError, compare, self.src, game, scale)
