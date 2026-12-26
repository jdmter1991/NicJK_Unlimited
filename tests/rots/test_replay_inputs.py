"""Offline checks for raw replay fidelity, without game assets."""
import csv
import json
import math
from pathlib import Path
import struct
import tempfile
import unittest
from unittest.mock import patch

import replay

try:
    from compression import zstd
except ImportError:
    zstd = None


class Input(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.table = Path(directory.name) / "sample.csv"
        self.raw = self.table.with_suffix(".raw.zst")
        with self.table.open("w", newline="") as f:
            writer = csv.writer(f)
            writer.writerow("tick frame history yaw x1 y1 z1 dist".split())
            for i in range(2):
                writer.writerow([i, 7 + i, 50 + i, 45, 0, 0, 0, 40])

    def test_strict_input_never_silently_falls_back(self):
        self.assertRaisesRegex(ValueError, "missing exact input", replay.Recording,
                               self.table, input_mode="raw")
        with patch.object(replay, "exact", return_value={0: ([(.2, 0), (0, 0)], 90, [0]*4)}):
            a = replay.Recording(self.table)
            self.assertEqual(a.csv_ticks, 1)
            self.assertIn("CSV input 1/2", a.marks)
            self.assertEqual(a.rows[0]["yaw"], 90)
            self.assertEqual(float(a.rows[1]["yaw"]), 45)
            self.assertRaisesRegex(ValueError, "1 ticks", replay.Recording,
                                   self.table, input_mode="raw")

    def test_csv_and_facing_require_explicit_modes(self):
        with patch.object(replay, "exact", side_effect=AssertionError):
            a = replay.Recording(self.table, input_mode="csv")
            self.assertEqual(a.csv_ticks, 2)
            self.assertRaises(ValueError, replay.Recording, self.table, facing=True)
            self.assertRaises(ValueError, replay.Recording, self.table, input_mode="bad")

    def test_distinct_opposite_facing_survives_binary32(self):
        for sign in (-1, 1):
            heading = replay.facing_angle(-sign * 1.224e-16, -1.)
            value = struct.unpack("<f", struct.pack("<f", heading))[0]
            self.assertEqual(sign * value, 180. - 2**-16)
        self.assertEqual(abs(replay.facing_angle(0., -1.)), 180.)
        self.assertAlmostEqual(replay.facing_angle(-1., 0.), 90.)
        self.assertAlmostEqual(replay.facing_angle(1., 1.), -45.)

    @staticmethod
    def encoded():
        size = 7680
        # The second record is a post-tick update between two input reads.
        # Even unread post-tick records contribute to the XOR state.
        regions = [["context", 1, 84, 640, 0], ["instance", 1, 724, 256, 1],
                   ["instance", 2, 980, 256, 2], ["char", 1, 1236, 3000, 3],
                   ["char", 2, 4236, 3000, 4]]
        meta = dict(record_bytes=size, records=3, regions=regions, start=150)
        data = bytearray(json.dumps(meta).encode() + b"\n")
        last = bytearray(size)
        for t, side, move in [(150, 0, 1), (150, 1, 700), (151, 0, 1000)]:
            now = bytearray(size)
            struct.pack_into("<II", now, 4, side, t)
            struct.pack_into("<2h", now, 58, move, 32767)
            struct.pack_into("<2h", now, 76, 33, -32767)
            struct.pack_into("<3f", now, 84 + 0x260, 1, 2, 1)
            for i, offset in enumerate([724, 980]):
                struct.pack_into("<f", now, offset + replay.JUMP_SPEED, i + 2.5)
            for i, offset in enumerate([1236, 4236]):
                struct.pack_into("<f", now, offset + replay.RESISTANCE, i - 1.)
                struct.pack_into("<3f", now, offset + 0x170, (-1)**i * 1.224e-16, 0, -1)
            data.extend(a ^ b for a, b in zip(now, last))
            last = now
        return bytes(data)

    @unittest.skipIf(zstd is None, "compression.zstd unavailable")
    def test_raw_input_and_interleaved_updates(self):
        self.raw.write_bytes(zstd.compress(self.encoded()))
        a = replay.Recording(self.table, input_mode="raw", facing=True)
        self.assertEqual(a.csv_ticks, 0)
        self.assertEqual(a.jump, [2.5, 3.5])
        self.assertEqual(a.resist, [-1., 0.])
        self.assertEqual(a.rows[0]["sticks"][0], (1/32767, 1.))
        self.assertEqual(a.rows[1]["sticks"][0], (1000/32767, 1.))
        self.assertEqual(a.rows[1]["sticks"][1], (33/32767, -1.))
        self.assertTrue(math.isclose(a.rows[1]["yaw"], 45.))
        self.assertLess(a.initial_yaw["1"], 0.)
        self.assertGreater(a.initial_yaw["2"], 0.)

    @unittest.skipIf(zstd is None, "compression.zstd unavailable")
    def test_raw_truncation_and_offsets(self):
        raw = self.encoded()
        self.raw.write_bytes(zstd.compress(raw[:-1]))
        self.assertRaisesRegex(ValueError, "Incomplete", replay.exact, self.raw)
        head, body = raw.split(b"\n", 1)
        meta = json.loads(head)
        meta["regions"][0][2] = meta["record_bytes"] - 10
        self.raw.write_bytes(zstd.compress(json.dumps(meta).encode() + b"\n" + body))
        self.assertRaisesRegex(ValueError, "offsets", replay.exact, self.raw)


if __name__ == "__main__":
    unittest.main()
