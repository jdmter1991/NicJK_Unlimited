"""The live scene must cover the pair and the comparison horizon."""
from pathlib import Path
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import patch

import scenes


class SceneCase(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.opts = SimpleNamespace(home=tmp.name, mod="test", duel="duel", data="data")
        self.scene = dict(name="range", keys=["20 +strong, 60 -strong", "-"],
                          distance=51.48, classes=["Anakin", "Obiwan"], ticks=260)
        self.event = Path(scenes.tables(self.opts, self.scene)[1])
        self.event.parent.mkdir(parents=True)
        self.event.write_text("tick,attacker,victim,damage\n2,41,52,5\n")
        self.rows = [dict(tick=str(i), who=("41", "52")[side], fighter=side, target=("-1", "41")[side],
                          health="100.0") for i in range(1, 5) for side in (0, 1)]
        self.reference = {(i, side): () for i in range(1, 5) for side in (0, 1)}

    def problems(self):
        return " ".join(scenes.coverage(self.opts, self.scene, self.rows, self.reference, 4))

    def test_closed_pair(self):
        self.assertEqual(self.problems(), "")
        self.rows[0]["target"] = "0"
        self.assertIn("outside", self.problems())
        self.rows.append(dict(tick="1", who="0", fighter=2, target="41", health="100.0"))
        self.assertIn("expected a pair", self.problems())

    def test_third_party_or_missing_event_table(self):
        self.event.write_text("tick,attacker,victim,damage\n2,0,52,7\n")
        self.assertIn("outside", self.problems())
        self.event.unlink()
        self.assertIn("missing event", self.problems())

    def test_data_gap_is_not_a_terminal_death(self):
        self.rows.pop()
        self.assertIn("game ticks from 4", self.problems())
        self.rows[5]["health"] = "0.0"
        self.assertEqual(self.problems(), "")
        self.rows.pop(3)
        self.assertIn("game ticks from 2", self.problems())
        self.rows.append(self.rows[0])
        self.assertIn("duplicate", self.problems())

    def test_missing_reference_is_an_error(self):
        del self.reference[4, 0]
        self.assertIn("reference ticks from 4", self.problems())

    def test_comparison_extends_beyond_last_key(self):
        with patch.object(scenes.subprocess, "run") as call:
            call.return_value = SimpleNamespace(stdout="place 1260 1 Idle 1 0 0 0 180\n")
            _, places = scenes.of_the_program(self.opts, self.scene)
            self.assertIn("through=260", call.call_args.args[0])
            self.assertTrue(call.call_args.kwargs["check"])
            self.assertIn((260, 1), places)


if __name__ == "__main__":
    unittest.main()
