"""Physical GLA frame numbers, reverse playback and overlapping tracks."""
import sys
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import patch

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from rots_core import ghoul2, ja, ja_gait, ja_step_overlay as overlay  # noqa: E402


class Support(unittest.TestCase):
    def setUp(self):
        self.low = np.array([[0, .1, 2, 4, 6, 4, 2, .1],
                             [6, 4, 2, .1, 0, .1, 2, 4]])

    def test_support_across_loop_seam(self):
        self.assertEqual(ja_gait.contacts(self.low), [(0, "l"), (4, "r")])
        for shift in range(8):
            actual = ja_gait.contacts(np.roll(self.low, shift, axis=1))
            self.assertEqual(sorted(((f - shift) % 8, s) for f, s in actual), [(0, "l"), (4, "r")])

    def test_two_cycles_and_idle(self):
        self.assertEqual(ja_gait.contacts(np.tile(self.low, 2)),
                         [(0, "l"), (4, "r"), (8, "l"), (12, "r")])
        for cycle in (np.zeros_like(self.low), self.low + 5.0):
            self.assertEqual(ja_gait.contacts(cycle), [])
        with self.assertRaises(ValueError):
            ja_gait.contacts(self.low * np.nan)

    def test_shuffle_independent_sole_bias(self):
        left = np.array([-.7, -.7, -.6, -.3, .2, .2, .1, -.2])
        right = np.array([2., 4., 5., 3., .8, .4, .4, .6])
        steps = ja_gait.contacts(np.stack((left, right)))
        self.assertEqual(len(steps), 2)
        self.assertEqual([s for n, s in steps], ["l", "r"])
        self.assertGreaterEqual(steps[1][0] - steps[0][0], 3)
        self.assertEqual(ja_gait.contacts(np.stack((left, right + 3))), [])
        self.assertEqual(ja_gait.contacts(np.stack((left, left + .7))), [])

    def test_small_clearance(self):
        left = np.array([0., .1, .2, .6, 1., .9, .7, .4])
        right = np.array([1., .8, .6, .3, 0., .1, .3, .7])
        cycle = np.stack((left, right))
        self.assertEqual(len(ja_gait.contacts(cycle)), 2)
        self.assertEqual(ja_gait.contacts(cycle * .1), [])

    def test_repeated_landings_are_not_alternating_steps(self):
        low = np.array([[1., 0., 11., 32., 19., 2., 2., 11., 27., 14., 2., 2.],
                        [0., 0., 7., 27., 14., 0., 0., 10., 23., 11., 0., 0.]])
        old = [(1, "footstep_l"), (5, "footstep_r"), (10, "footstep_r")]
        self.assertEqual(overlay.gait_cues(low, old, True), (old, "preserve landings"))
        for previous, physics in [(old, False), ([], True), ([(3, "footstep_l")], True)]:
            with self.assertRaises(ValueError):
                overlay.gait_cues(low, previous, physics)
        with self.assertRaises(ValueError):
            overlay.gait_cues(np.zeros_like(low), old, True)

    def test_high_both_foot_landing_keeps_its_original_cues(self):
        low = self.low.copy()
        low[:, 2] += 36.
        cues = [(0, "footstep_l"), (4, "footstep_r"), (5, "footstep_r")]
        self.assertEqual(overlay.gait_cues(low, cues, True), (cues, "preserve landings"))
        self.assertEqual(overlay.gait_cues(self.low, cues, True)[1], "plant")
        with self.assertRaises(ValueError):
            overlay.gait_cues(low, [(2, "footstep_r")], True)

    def test_aliases_are_read_by_frame_number(self):
        names = ("BOTH_WALK1", "BOTH_WALKBACK1")
        text = "LOWEREVENTS\n{\n" + "\n".join(
            f"{k} AEV_FOOTSTEP {at} footstep_{side} 0"
            for k, entries in zip(names, [[(0, "l"), (4, "r")], [(7, "l"), (3, "r")]])
            for at, side in entries) + "\nBOTH_STAND1 AEV_SOUND 0 still.wav 0 0 0\n}\n"
        cfg = dict(zip(names, ((120, 8, 0, 30), (120, 8, 0, -30))))
        self.assertEqual(len(overlay.events_in_range(text, cfg, 120, 8)), 4)
        pairs = [(frame, "footstep_" + side) for frame, side in ja_gait.contacts(self.low)]
        clean = overlay.annotate(text, {name: pairs for name in names})
        self.assertEqual(overlay.events_in_range(clean, cfg, 120, 8), pairs)
        self.assertIn("BOTH_STAND1 AEV_SOUND 0 still.wav", clean)
        self.assertEqual(overlay.annotate(clean, {name: pairs for name in names}), clean)
        rig = SimpleNamespace(own_joints=False, humanoid=SimpleNamespace(file=None))
        clip = SimpleNamespace(final=[None] * 8)
        chosen = {name: (dict(steps=True, loop=True, back=bool(i)), clip, 0, 7)
                  for i, name in enumerate(names)}
        with patch.object(ja_gait, "feet", return_value=self.low):
            out = ja.animation_events(text, rig, chosen, cfg)
        self.assertEqual(overlay.events_in_range(out, cfg, 120, 8), pairs)

    def test_no_contact_does_not_silently_remove_stock_cue(self):
        text = "LOWEREVENTS\n{\nBOTH_RUN1 AEV_FOOTSTEP 3 footstep_r 0\n}\n"
        rig = SimpleNamespace(own_joints=False, humanoid=SimpleNamespace(file=None))
        inputs = {"BOTH_RUN1": (dict(steps=True, loop=True), SimpleNamespace(final=[None]*8), 0, 7)}
        with patch.object(ja_gait, "feet", return_value=self.low + 6):
            out = ja.animation_events(text, rig, inputs, {"BOTH_RUN1": (110, 8, 0, 30)})
        self.assertEqual(list(overlay.event_rows(out)), [("BOTH_RUN1", 3, "footstep_r")])


class Overlay(unittest.TestCase):
    def test_shared_compressed_rows_and_later_extension(self):
        rig = ghoul2.SkeletonFile.from_final(
            "test", ["root"], [-1], np.eye(3, 4)[None], np.tile(np.eye(3, 4), (7, 1, 1, 1)),
            flags=[ghoul2.joint_suffix(ghoul2.TURN_AT_JOINT, 2)])
        raw = rig.write()
        fixed = rig.packed[2:4].copy()
        fixed[:, 0, 6] -= 96
        updated, after = overlay.replace_rows(raw, rig, {2: fixed})
        self.assertEqual(len(updated), len(raw) + 14)
        np.testing.assert_array_equal(rig.packed[:2], after.packed[:2])
        np.testing.assert_array_equal(rig.packed[4:], after.packed[4:])
        self.assertEqual(rig.flags, after.flags)
        self.assertEqual(after.final()[3, 0, 2, 3], -1.5)
        for changes in ({2: fixed, 3: fixed}, {6: fixed}, {-1: fixed}):
            with self.assertRaises(ValueError):
                overlay.replace_rows(raw, rig, changes)

    def test_track_records_keep_unrelated_sections(self):
        source = "// gait\nanim A 0.1 2 ground physics\none\ntwo\nanim B 1 1 ground\nkeep\n"
        replacement = {"A": ["anim A 0.1 1 ground physics", "new"]}
        self.assertEqual(overlay.sections(source, "anim", replacement),
                         "// gait\nanim A 0.1 1 ground physics\nnew\nanim B 1 1 ground\nkeep\n")
        with self.assertRaises(ValueError):
            overlay.sections(source, "anim", {"C": ["unknown"]})


if __name__ == "__main__":
    unittest.main()
