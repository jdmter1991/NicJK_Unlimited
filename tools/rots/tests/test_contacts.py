"""Bind only matching, complete single-saber captures to a review pane."""
from pathlib import Path
import tempfile
from types import SimpleNamespace
import sys
import unittest

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from rots_core import ja_contacts as contacts, ja_library


def sample(t=0, **updates):
    record = dict(cut_ms=str(t), ms=str(256 + t), complete="True",
                  origin_x=10, origin_y=12, origin_z=24, base_x=13, base_y=11, base_z=27,
                  tip_x=53, tip_y=11, tip_z=27)
    return dict(record, **updates)


def stroke(**changes):
    row = dict(kind="contact", slot="BOTH_A2_BL_TR", follow="", received_second="False",
               native="False", has_jump="False", ready_ms="1136", complete_blades="2",
               actual='["BOTH_S2_S1_BL","BOTH_A2_BL_TR","BOTH_R2_TR_S1"]',
               route='["LS_S_BL2TR","LS_A_BL2TR","LS_R_BL2TR"]',
               timers="[251,299,575]", ms="[0,256,560]",
               first_hit_ms="440", damage="24", hits="[[440,9,3],[464,15,3]]")
    return dict(row, **changes)


class Trace(unittest.TestCase):
    def test_relative_axes_and_two_clocks(self):
        points = [sample(160), sample(175, complete="False"), sample(184)]
        take = contacts.capture(stroke(), points, 299)
        self.assertEqual(take["points"][1], [184, [-1., -3., 27.], [-1., -43., 27.]])
        self.assertEqual(take["fired"] + take["points"][1][0], take["first"])
        self.assertEqual(take["damage"], 24)
        self.assertEqual(take["recovery"], 1136)

    def test_wrong_moves_not_overlaid(self):
        for name, value in (("native", "True"), ("has_jump", "True"), ("received_second", "True"),
                            ("kind", "follow"), ("follow", "T__B_"), ("slot", "BOTH_A2_TL_BR"),
                            ("timers", "[251,298,575]")):
            with self.subTest(field=name):
                self.assertIsNone(contacts.capture(stroke(**{name: value}), [sample(), sample(24)], 299))
        self.assertIsNone(contacts.capture(stroke(complete_blades="1"), [sample()], 299))

    def test_invalid_times_or_partial_blade(self):
        for bad in ([sample(24), sample()], [sample(), sample()], [sample(-2)], [sample(300)],
                    [sample(tip_x=52)], [sample(origin_z="nan")]):
            with self.assertRaises(ValueError):
                contacts.samples(bad, 299)

    def test_incomplete_or_changed_capture(self):
        for r in (stroke(complete_blades="5"), stroke(first_hit_ms=""),
                  stroke(damage="25"), stroke(ms="[0,254,560]")):
            with self.assertRaises(ValueError):
                contacts.capture(r, [sample(), sample(24)], 299)
        no_hit = contacts.capture(stroke(damage="0", hits="[]", first_hit_ms=""), [sample(), sample(24)], 299)
        self.assertIsNone(no_hit["first"])

    def test_idle_contacts_do_not_count_as_attacks(self):
        times = [0, 256, 560]
        route = ["start", "stroke", "return"]
        self.assertEqual(contacts.outcomes(times, route, [[1136, 1, 3]], 1136),
                         dict(beforeReady=0, afterReady=1, firstMove=None))
        self.assertEqual(contacts.outcomes(times, route, [[560, 4, 3], [560, 2, 3], [1400, 1, 3]], 1136),
                         dict(beforeReady=6, afterReady=1, firstMove="return"))
        self.assertEqual(contacts.outcomes(times, route, [[256, 24, 3]], 1136)["firstMove"], "stroke")
        self.assertIsNone(contacts.outcomes(times, route, [], None)["beforeReady"])
        for t, hits in (([0, 256, 200], []), (times, [[200, 3, 3], [120, 1, 3]]),
                        (times, [[-2, 1, 3]]), (times, [[400, 0, 3]]), ([0, 256], [])):
            with self.assertRaises(ValueError):
                contacts.outcomes(t, route, hits, 1136)

    def test_receipt_comparisons_have_equal_coverage(self):
        def hit(ms, amount):
            return contacts.capture(stroke(damage=str(amount), first_hit_ms=str(ms),
                                           hits=f"[[{ms},{amount},3]]"), [sample(), sample(24)], 299)
        item = dict(id="cut", candidates=[dict(source=name, packedSha256=name) for name in ("a", "b", "c")])
        case = dict(trial=36, control="JA", forward=56, left=-11, guard=0, target=3,
                    paths={"ja": hit(440, 24), "a": hit(1150, 1), "b": hit(464, 6)})
        rows = list(contacts.receipt_rows(dict(slots=[item]), {"cut": [case]}))
        self.assertEqual([r["source"] for r in rows], ["cut", "a", "b"])
        self.assertEqual([r["hit_or_miss_change"] for r in rows], ["", "lost", "unchanged"])
        self.assertIsNone(rows[1]["first_before_ready_ms"])
        self.assertEqual(rows[1]["after_ready"], 1)
        self.assertEqual(rows[2]["first_move"], "LS_A_BL2TR")

    def test_only_exact_candidate_pose_and_clock(self):
        model = SimpleNamespace(packed=np.arange(63, dtype=np.uint16).reshape(3, 3, 7))
        digest = ja_library.sha(model.packed[1:].astype("<u2").tobytes())
        slot = dict(id="cut", stock=[0, 2, -1, 50], candidates=[dict(packedSha256=digest)])
        def test(first=1, rate=50):
            return contacts.match(slot, (model, {"cut": [first, 2, -1, rate]}, "capture"))
        self.assertEqual(contacts.match(slot, (None, None, "control")), "ja")
        self.assertEqual(test(), digest)
        self.assertIsNone(test(rate=60))
        self.assertIsNone(test(0))
        with self.assertRaises(ValueError):
            test(2)
        model.packed[-1, 0, 0] += 1
        self.assertIsNone(test())

    def test_binding_whitelist(self):
        with tempfile.TemporaryDirectory() as name:
            folder = Path(name)
            (folder / "nicjk").mkdir()
            cfg = folder / "nicjk" / "per-model-anims-config.cfg"
            cfg.write_text("// No remaps\n", encoding="utf-8")
            self.assertEqual(contacts.binding(folder, "original"), (None, None, "original"))
            cfg.write_text("skeleton kyle models/players/_other/_humanoid", encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "binding"):
                contacts.binding(folder, "original")
            cfg.write_text("skeleton kyle " + ja_library.LIBRARY + "_humanoid", encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "one isolated"):
                contacts.binding(folder, "original")


if __name__ == "__main__":
    unittest.main()
