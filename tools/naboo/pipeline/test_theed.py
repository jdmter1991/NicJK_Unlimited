"""Regression checks for the Theed cooker without Blender or map assets."""
import json
from pathlib import Path
import unittest

import numpy as np

import ground_fill
import ground_repair


class TheedTests(unittest.TestCase):
    def test_fill_boxes_stop_at_walls(self):
        config = json.loads(Path(__file__).with_name("naboo_config.json").read_text(encoding="utf-8"))
        repair = config["ground_repair"]
        self.assertEqual(len(repair["repair_regions"]), 68)
        self.assertEqual(len(repair["fill_boxes"]), 3)
        for box in repair["fill_boxes"]:
            a, b = np.array(box["a"]), np.array(box["b"])
            n = np.array(box["inward"])
            t = np.array([-n[1], n[0]])
            start, end = sorted((a @ t, b @ t))
            depth = box["depth"]
            params = (0, *a, *n, depth, start, end, True)
            mid = (a + b) / 2
            self.assertFalse(ground_fill._behind(mid + n * depth / 2, params))
            for outside in (mid - n, mid + n * (depth + 1), a + (a - b) + n):
                self.assertTrue(ground_fill._behind(outside, params))

    def test_prop_support_leaves_canal_bed_unchanged(self):
        y, x = np.indices((15, 15), dtype=float)
        grid = np.stack((x, y, np.full_like(x, 434.5)), axis=-1)
        grid[7, 7:9, 2] = [433.1, 432.9]
        bases = [np.array([[7., 7., 434.]])]
        control, _ = ground_repair.support_props(grid, bases)
        fixed, _ = ground_repair.support_props(grid, bases, dry_z=433.)
        self.assertGreater(control[7, 8, 2], grid[7, 8, 2])
        self.assertEqual(fixed[7, 8, 2], grid[7, 8, 2])
        self.assertGreater(fixed[7, 7, 2], grid[7, 7, 2])


if __name__ == "__main__":
    unittest.main()
