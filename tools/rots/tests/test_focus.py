"""Synthetic tests for the two-style review's contact checks."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from rots_core import ja_focus, ja_library


class Focus(unittest.TestCase):
    def setUp(self):
        c = dict(eligible=True, source="study", packedSha256="hash", blade=dict(tip_rms=1))
        slot = dict(id="BOTH_A2_T__B_", style=2, candidates=[c], reason="Test.")
        self.book = dict(slots=[slot, dict(style=1)])
        sha = ja_library.sha(ja_library.as_json(self.book).encode())
        self.book["catalogId"] = sha
        self.rows = []
        shots = []
        for i in range(10):
            paths = {}
            for run, take in (("stock", "ja"), ("test", "hash")):
                self.rows.append(dict(test=run, slot=slot["id"], trial=str(i), dx=str(i),
                    dy="0", guard="0", target_weapon="3", damage="2", ready_ms="10",
                    first_hit_ms="2", complete_blades="2"))
                paths[take] = dict(damage=2, recovery=10, points=[0, 1])
            shots.append(dict(trial=i, paths=paths, control="stock"))
        self.trace = dict(catalogId=sha, traces={slot["id"]: shots})
        self.shots = shots

    def review(self):
        return ja_focus.restrict(self.book, self.trace, self.rows, "stock", "test", "alternative")

    def test_isolated(self):
        book, records = self.review()
        self.assertEqual(len(book["slots"]), 1)
        self.assertEqual(len(records), 10)
        self.assertNotEqual(book["catalogId"], self.book["catalogId"])
        self.assertTrue(book["slots"][0]["candidates"][0]["eligible"])

    def test_early_interruption(self):
        self.rows[1].update(complete_blades="1", damage="0")
        self.shots[0]["paths"].pop("hash")
        book, records = self.review()
        self.assertFalse(records[0]["paired_blade"])
        self.assertTrue(records[0]["changed_contact"])
        self.assertFalse(book["slots"][0]["candidates"][0]["eligible"])
        self.assertTrue(self.book["slots"][0]["candidates"][0]["eligible"])

    def test_mismatch(self):
        self.rows[1]["damage"] = "0"
        with self.assertRaises(ValueError):
            self.review()

    def test_layout(self):
        self.rows[1]["dx"] = "1"
        with self.assertRaises(ValueError):
            self.review()

    def test_wrong_catalog(self):
        self.book["slots"][0]["reason"] = "Different"
        with self.assertRaises(ValueError):
            self.review()
