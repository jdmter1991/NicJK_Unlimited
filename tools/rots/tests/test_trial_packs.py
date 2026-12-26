"""An alternate development export and its comparison do not make a vote."""
import copy
from pathlib import Path
import sys
import unittest

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from rots_core import ja_contacts, ja_review  # noqa: E402


class TrialChoices(unittest.TestCase):
    def setUp(self):
        self.cache = {"second": np.arange(14, dtype="<u2").reshape(2, 1, 7)}
        spec = dict(id="second", eligible=True,
                    packedSha256=ja_review.sha(self.cache["second"].tobytes()))
        self.slot = dict(id="BOTH_A2_BL_TR", candidates=[dict(id="first", eligible=False), spec])
        self.catalog = dict(slots=[self.slot])

    def test_isolated_second_choice(self):
        before = copy.deepcopy(self.catalog)
        result = ja_review.alternative_trials(self.catalog, self.cache)
        self.assertEqual(list(result), ["BOTH_A2_BL_TR"])
        name, packed = result[self.slot["id"]]
        self.assertEqual(name, "second")
        self.assertIs(packed, self.cache["second"])
        self.assertEqual(before, self.catalog)

    def test_omitted_cases_stay_stock(self):
        self.slot["candidates"][1]["eligible"] = False
        for _ in range(3):
            self.assertEqual(ja_review.alternative_trials(self.catalog, {}), {})
            self.slot["candidates"] = self.slot["candidates"][:max(0, len(self.slot["candidates"]) - 1)]

    def test_stale_duplicate_or_unrelated_selection(self):
        with self.assertRaises(ValueError):
            ja_review.alternative_trials(dict(slots=[self.slot] * 2), self.cache)
        self.slot["id"] = "BOTH_FORCELEAP2_T__B_"
        with self.assertRaises(ValueError):
            ja_review.alternative_trials(self.catalog, self.cache)
        self.slot["id"] = "BOTH_A2_BL_TR"
        self.cache["second"][1] += 1
        with self.assertRaises(ValueError):
            ja_review.alternative_trials(self.catalog, self.cache)


class MatchedTrials(unittest.TestCase):
    def setUp(self):
        self.control = dict(trial=36, forward=56, left=-11, guard=0, target=3, control="stock",
                            paths={"ja": {"first": 440, "points": [[0, 1, 2]]}})
        self.a, self.b = (copy.deepcopy(self.control) for _ in range(2))
        self.a["paths"]["one"] = {"first": None}
        self.b["paths"]["two"] = {"first": 448}

    def test_both_trials_share_one_control(self):
        records = []
        for test in (self.control, self.a, self.b, self.a):
            ja_contacts.group_capture(records, copy.deepcopy(test))
        self.assertEqual(len(records), 1)
        self.assertEqual(set(records[0]["paths"]), {"ja", "one", "two"})

    def test_different_setups_stay_separate(self):
        records = [self.a]
        for field in ("trial", "forward", "left", "target", "guard", "control"):
            other = dict(self.b, **{field: 10})
            ja_contacts.group_capture(records, other)
        self.assertEqual(len(records), 7)

    def test_even_a_single_point_change_invalidates_comparison(self):
        self.b["paths"]["ja"]["points"][0][-1] += 1
        with self.assertRaises(ValueError):
            ja_contacts.group_capture([self.a], self.b)
        other = copy.deepcopy(self.a)
        other["paths"]["one"]["first"] = 440
        with self.assertRaises(ValueError):
            ja_contacts.group_capture([self.a], other)


if __name__ == "__main__":
    unittest.main()
