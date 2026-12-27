"""Cross-clip checks with a synthetic JA rig."""
import csv
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import check_chains
from test_ja_motion import fixture


class Joins(unittest.TestCase):
    def setUp(self):
        self.sk = fixture()
        self.cfg = {"FIRST": (18, 19, -1, 60.), "TURN": (32, 5, -1, -30.),
                    "CUT": (29, 4, -1, -20.), "HOLD": (29, 1, -1, 20.)}

    def test_reverse_ranges_and_two_clocks(self):
        rows = check_chains.inspect(self.sk, self.cfg, [
            ("FIRST", "TURN", "CUT", "HOLD"), ("FIRST", "TURN")])
        self.assertEqual(len(rows), 3)
        self.assertEqual([r["last_key"] for r in rows], [36, 32, 29])
        self.assertEqual([r["outgoing_ms"] for r in rows], [17, 34, 50])
        self.assertEqual([r["incoming_ms"] for r in rows], [34, 50, 50])
        self.assertEqual(rows[0]["occurrences"], 2)
        self.assertTrue(all(r["exact"] and not r["wrist_gap"] and not r["arm_gap_deg"] for r in rows))
        self.assertGreater(rows[0]["arm_speed_change"], 140.)
        self.assertEqual(rows[0]["arm_change_bone"], "rhumerus")
        self.assertFalse(rows[0]["arm_gap_bone"])
        self.assertEqual(rows[-1]["leg_speed_change"], "")

    def test_gap_and_untouched_inputs(self):
        saved = self.sk.packed.copy()
        row, = check_chains.inspect(self.sk, self.cfg, [("FIRST", "CUT")])
        self.assertFalse(row["exact"])
        self.assertGreater(row["arm_gap_deg"], 135.)
        self.assertGreater(row["tag_gap"], 0.)
        self.assertGreater(row["foot_gap"], 0.)
        self.assertTrue((saved == self.sk.packed).all())

    def test_bad_path(self):
        for chain in [[], [("TURN",)], [("TURN", "MISSING")]]:
            with self.assertRaises(ValueError):
                check_chains.inspect(self.sk, self.cfg, chain)

    def test_direction_and_named_slot(self):
        route = {"Character": "test", "Style": "6", "First attack": "BR_TL", "Follow up": "TR_BL",
                 "Turn": "BOTH_T6_TL_TR"}
        directed = list(check_chains.routes([route], "test"))
        self.assertEqual(directed[0], ("BOTH_A6_BR_TL", "BOTH_T6_TL_TR", "BOTH_A6_TR_BL"))
        self.assertEqual(directed[1], ("BOTH_S6_S6_BR", "BOTH_A6_BR_TL", "BOTH_R6_TL_S6"))
        self.assertEqual(list(check_chains.routes([route], "test", phases=False)), directed[:1])
        route.update({"Style": "2", "First attack": "BOTH_AF2_LOW_CUT", "Turn": "BOTH_AF2_LOW_TO_TR"})
        directed = list(check_chains.routes([route], "test"))
        self.assertEqual(directed[0][0], "BOTH_AF2_LOW_CUT")
        self.assertEqual(directed[1][0], "BOTH_S2_S1_TR")
        for p in ({"Style": "0"}, {"Turn": ""}, {"First attack": "NORTH"}, {"Character": "other"}):
            with self.assertRaises(ValueError):
                list(check_chains.routes([dict(route, **p)], "test"))

    def test_export_before_strict_failure(self):
        with tempfile.TemporaryDirectory() as home:
            folder = Path(home)
            (folder / "_humanoid.gla").write_bytes(self.sk.write())
            (folder / "animation.cfg").write_text("FIRST 18 19 -1 60\nTURN 32 5 -1 -30\nCUT 29 4 -1 -20\n")
            out = folder / "result.csv"
            with self.assertRaises(SystemExit) as ex:
                check_chains.main([home, str(out), "--chain", "FIRST", "CUT", "--exact"])
            self.assertEqual(ex.exception.code, 1)
            with out.open(newline="") as stream:
                row, = csv.DictReader(stream)
            self.assertEqual(row["exact"], "0")
            check_chains.main([home, str(folder / "exact.csv"), "--chain", "FIRST", "TURN", "CUT", "--exact"])


if __name__ == "__main__":
    unittest.main()
