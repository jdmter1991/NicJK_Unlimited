import unittest

from prediction_probe import acknowledgements, describe, displayed, group, server_ticks, yaw_error


def frame(t, p=2, spawn=2):
    return dict(id="1", slot="7", tick=str(round(t*.06)), t=str(t), time=str(t),
                x=str(p), y="4", z="6", yaw="90", clip="move", spawn=str(spawn),
                phase="8", scale="1", psx="2", psy="4", psz="6")


def ack(t, result=0, **changes):
    words = {f"{side}{i}": 0 for side in "cs" for i in range(6)}
    words.update(changes)
    return dict(t=str(t), result=str(result), origin="0", velocity="0", slot="8", **words)


class PredictionTests(unittest.TestCase):
    def test_server_placement_order(self):
        rows = [frame(130), frame(140), frame(140, 27), frame(180, 27), frame(190, 27, 3)]
        states, resets = server_ticks(rows, "1")
        self.assertEqual(resets, [140, 190])
        self.assertEqual(states[140]["x"], "27")
        self.assertEqual(group(120, resets, 5), "warmup")
        self.assertEqual(group(192, resets, 5), "placement")
        self.assertEqual(group(201, resets, 5), "play")
        self.assertEqual(group(192, [], 5), "continuous")

    def test_signed_wire_and_preserve_first_result(self):
        a = list(acknowledgements([ack(50, 1, c3=65535, s3=1), ack(50), ack(60, c3=-1, s3=65535)]))
        self.assertEqual([x["words"] for x in a], ["3", "-"])
        self.assertAlmostEqual(a[0]["yaw"], 720/65536)
        self.assertAlmostEqual(yaw_error(-179, 179), 2)
        with self.assertRaises(ValueError):
            list(acknowledgements([ack(70, 1)]))

    def test_separate_interpolation_and_different_clip(self):
        s = {15: frame(15), 25: frame(25)}
        r = [dict(frame(15), scale=".75", z="0"), dict(frame(25), clip="hit"), frame(35)]
        a = list(displayed(r, s))
        self.assertEqual(len(a), 2)
        self.assertEqual(a[0]["drawn_offset"], 0)
        self.assertIsNone(a[1]["phase"])
        self.assertEqual(describe([None, 1, 0, 3])["median"], 1)
        with self.assertRaises(ValueError):
            describe([float("nan")])

    def test_reject_broken_capture(self):
        with self.assertRaises(ValueError):
            server_ticks([frame(200), frame(100)], "1")
        with self.assertRaises(ValueError):
            server_ticks([frame(200)], "2")


if __name__ == "__main__":
    unittest.main()
