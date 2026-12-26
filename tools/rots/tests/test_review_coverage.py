from collections import Counter
import copy
import json
from pathlib import Path
import sys
import unittest
from unittest.mock import patch

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from rots_core import ja_review as review, ja_review_notes as notes  # noqa: E402


class StockContact(unittest.TestCase):
    def setUp(self):
        def hit(name):
            return dict(slot="BOTH_A2_T__B_", id=name, samples=41, model="reborn",
                        hit_samples=0, surfaces="", hilt_samples=1, hilt_surfaces="hips_flaps",
                        hilt_crossings='[[36,"hips_flaps"]]')
        self.rows = [hit("ja/BOTH_A2_T__B_"), hit("old/BOTH_A2_T__B_"), hit("take")]
        self.slot = dict(id="BOTH_A2_T__B_", current=dict(library="old"), reason="JA overhead.",
                         recommendation=review.PROPOSE,
                         candidates=[dict(id="take", role=review.PROPOSE, eligible=True)])
        self.data = {name: np.ones((41, 3, 4), dtype="<f4") for name in ("weapon", "matrices", "emitter")}
        self.take = copy.deepcopy(self.data)

    def evaluate(self):
        catalog = dict(slots=[self.slot], saber=True)
        clips = {"ja/BOTH_A2_T__B_": self.data, "take": self.take}
        with patch.object(review.ja_mesh, "decode", side_effect=lambda a: a):
            return review.screen_geometry(catalog, self.rows, models=("reborn",), clips=clips)

    def test_exact_stock_key_keeps_and_reports_clothing_contact(self):
        self.assertEqual(self.evaluate(), {self.slot["id"]: "take"})
        mesh = self.slot["candidates"][0]["mesh"]
        self.assertFalse(mesh["body"])
        self.assertEqual(mesh["stock_flap"], {"reborn": [36]})
        self.assertEqual(mesh["grip"]["reborn"]["count"], 1)

    def test_any_phase_or_pose_difference_is_new(self):
        for key in ("matrices", "weapon", "emitter"):
            with self.subTest(key=key):
                self.setUp()
                self.take[key][36, 0, 0] += .00001
                self.assertEqual(self.evaluate(), {})
        self.setUp()
        self.rows[-1]["hilt_crossings"] = '[[32,"hips_flaps"]]'
        self.assertEqual(self.evaluate(), {})

    def test_no_exception_for_interpolated_pose_or_another_surface(self):
        for index, name in ((37, "hips_flaps"), (36, "hips"), (36, "torso")):
            with self.subTest(index=index, surface=name):
                self.setUp()
                for r in self.rows:
                    r.update(hilt_crossings=json.dumps([[index, name]]), hilt_surfaces=name)
                self.assertEqual(self.evaluate(), {})

    def test_a_second_contact_or_a_blade_blocks_export(self):
        self.rows[-1].update(hilt_samples=2, hilt_crossings='[[36,"hips_flaps"],[37,"hips_flaps"]]')
        self.assertEqual(self.evaluate(), {})
        self.setUp()
        self.rows[-1].update(hit_samples=1, surfaces="hips_flaps")
        self.assertEqual(self.evaluate(), {})

    def test_incomplete_measurement_is_rejected(self):
        self.rows[-1].update(hilt_samples=2)
        with self.assertRaisesRegex(ValueError, "contact list"):
            self.evaluate()


class ReportPaths(unittest.TestCase):
    def setUp(self):
        self.slots = []
        for style in review.STYLES:
            for direction in review.DIRECTIONS:
                plan = review.paths(style, direction)
                self.slots.append(dict(id=plan["cut"][0], code=review.STYLES[style][1], style=style,
                                       plan=plan, times={k: 100 for p in plan["choices"].values() for k in p}))

    def test_245_requests_include_returns(self):
        rows = notes.checked_routes(self.slots)
        self.assertEqual(len(rows), 245)
        links = Counter(r["bridge"] for r in rows)
        self.assertEqual(links["Direct"], 24)
        self.assertEqual(links["Return to ready"], 30)
        self.assertEqual(sum(r["bridge"].startswith("BOTH_T") for r in rows), 191)
        self.assertTrue(all(r["style"] == "SS_STRONG" for r in rows if not r["next"]))

    def test_repeated_and_absent_requests_are_different_errors(self):
        with self.assertRaisesRegex(ValueError, "Missing"):
            notes.checked_routes(self.slots[1:])
        with self.assertRaisesRegex(ValueError, "repeated"):
            notes.checked_routes(self.slots[1:] + self.slots[-1:])

    def test_fake_early_return_must_not_pass(self):
        p = self.slots[0]["plan"]
        p["choices"]["T__B_"] = p["flow"]
        with self.assertRaisesRegex(ValueError, "plan"):
            notes.checked_routes(self.slots)


if __name__ == "__main__":
    unittest.main()
