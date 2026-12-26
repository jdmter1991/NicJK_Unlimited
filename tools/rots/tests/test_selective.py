"""Small invented clips and review choices, independent of all game assets."""
import sys
import unittest
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from rots_core import (audit_md, ghoul2, ja_arms, ja_library, ja_paths, ja_rank, ja_review, ja_select,
                       native, native_audit, native_ends, restore_specials)  # noqa: E402


def turn_clip(flags):
    # A two-bone hierarchy with a joint offset. Rotate 90 degrees about the elbow.
    base = np.tile(np.eye(3, 4), (2, 1, 1))
    base[1, 0, 3] = 4
    rows = np.tile(np.eye(3, 4), (4, 2, 1, 1))
    for k in (1, 3):
        rows[k, 1, :2, :2] = [[0, -1], [1, 0]]
        rows[k, 1, :2, 3] = [4, -4]
    return ghoul2.SkeletonFile.from_final("test", ["root", "elbow"], [-1, 0], base, rows, flags=[0, flags])


class Sampling(unittest.TestCase):
    def test_interpolation_is_local_to_appended_span(self):
        flag = ghoul2.joint_suffix(ghoul2.TURN_AT_JOINT | 1, 2)
        original = turn_clip(1)
        native_model = turn_clip(1 | ghoul2.TURN_AT_JOINT)
        extended = ghoul2.SkeletonFile.read(turn_clip(flag).write())
        self.assertEqual(extended.flags, [0, flag])
        all_frames = [0, .5, 1, 2, 2.5, 3]
        result = ghoul2.sampled_pose(extended, all_frames)
        np.testing.assert_array_equal(result[:3], ghoul2.sampled_pose(original, all_frames[:3]))
        np.testing.assert_array_equal(result[3:], ghoul2.sampled_pose(native_model, all_frames[3:]))
        self.assertAlmostEqual(np.linalg.det(result[1, 1, :, :3]), .5, places=3)
        self.assertAlmostEqual(np.linalg.det(result[4, 1, :, :3]), 1., places=3)
        np.testing.assert_allclose(ghoul2.multiply(result[4, 1], extended.base[1])[:, 3], [4, 0, 0], atol=.02)
        np.testing.assert_array_equal(ghoul2.sampled_pose(extended, all_frames, [1])[:, 0], result[:, 1])

    def test_bad_intervals(self):
        for first in (-1, 0, 65536):
            self.assertRaises(ValueError, ghoul2.joint_suffix, 0, first)
        self.assertRaises(ValueError, ghoul2.joint_suffix, 0x40, 12)
        for t in ([-.01], [3.001], [np.nan], [np.inf]):
            self.assertRaises(ValueError, ghoul2.sampled_pose, turn_clip(0), t)

    def test_short_final_interval(self):
        for ticks in range(1, 32):
            for step in (1, 2, 3, 5):
                old = native.sample_ticks(ticks, step)
                new = native.sample_ticks(ticks, step, True)
                np.testing.assert_array_equal(old, new[:len(old)])
                self.assertEqual(new[-1], ticks - 1)
                self.assertTrue(np.all(np.diff(new) > 0))
                self.assertLessEqual(len(new) - len(old), 1)
        self.assertRaises(ValueError, native.sample_ticks, 0, 2)
        self.assertRaises(ValueError, native.sample_ticks, 4, 0)
        step, clips = native_ends.read_clips(b"// note\nstep 2\ntest/run 33 4 6\n")
        np.testing.assert_allclose(native_audit.phase(clips[0], step, True), [33, 33.5, 34, 34.5, 35, 36])

    def test_binding_curves_retain_authored_heights_only(self):
        times = np.arange(6)
        self.assertFalse(native_ends.has_bends(6, times, times + 42))
        values = np.array([3., 6., 9., 7., 8., 10.])
        self.assertTrue(native_ends.has_bends(6, times, values))
        dense = np.arange(30).reshape(6, 5)
        sparse = dense[[0, 2, 4, 5]].copy()
        np.testing.assert_array_equal(native_ends.verify_full(sparse, dense, 6, 2), dense)
        self.assertRaises(ValueError, native_ends.verify_full, sparse, dense[:-1], 6, 2)
        sparse[1, 0] += 1
        self.assertRaises(ValueError, native_ends.verify_full, sparse, dense, 6, 2)
        full = native.Clip("launch", 700, 6, 6)
        np.testing.assert_array_equal(native_audit.phase(full, 2, True), np.arange(700, 706))

    def test_old_clip_ranges(self):
        np.testing.assert_array_equal(audit_md.frames((400, 4, -1, -30)), [403, 402, 401, 400])
        self.assertEqual(ja_rank.duration((400, 4, -1, -30)), 101)
        self.assertEqual(ja_rank.duration((400, 1, -1, 30)), 1)


class Arms(unittest.TestCase):
    def test_project_and_elbow_keep_both_lengths(self):
        shoulder = np.zeros((4, 3))
        hint = np.tile([0., 1., 0.], (4, 1))
        hint[2] = [1., 0., 0.]
        rest = np.tile([4., 0., 0.], (4, 1))
        goals = np.array([[14., 0, 0], [0, 0, 0], [3, 0, 0], [2, -1, 1]])
        wrist = ja_arms.project((shoulder, hint, rest, 4., 3.), goals)
        elbow = ja_arms.elbow_at(shoulder, wrist, hint, 4., 3.)
        self.assertTrue(np.all(np.isfinite(elbow)))
        np.testing.assert_allclose(ja_arms.length(shoulder - elbow), 4., atol=1e-6)
        np.testing.assert_allclose(ja_arms.length(wrist - elbow), 3., atol=1e-6)
        self.assertGreater(elbow[2, 1], 0.)

    def test_two_hands_and_release(self):
        palm = np.zeros((4, 3))
        support = np.array([[0, 0, -4.], [1.5, 0, -4.], [0, 0, 4.], [4, 0, -4.]])
        forward = np.tile([0., 0., 1.], (4, 1))
        w = ja_arms.support_weight(support, palm, forward, 4., 2.)
        np.testing.assert_allclose(w[:, 0], [1., .5, 0., 0.])

    def test_time_warp_stays_in_the_reviewed_cut(self):
        path = np.array([[0., 1, 3], [0, 1, 3], [8, 6, 2], [12, 0, 2], [13, 0, 2]])
        when = ja_select.timeline(path[::-1], path)
        np.testing.assert_allclose(when[[0, -1]], [0, 4])
        self.assertLessEqual(np.max(abs(np.diff(when) - 1)), .400001)

    def test_same_heading_is_not_same_reach(self):
        blade = np.array([[3., 2., 4., 1., 0., 0.], [4., 0., 4., 1., 0., 0.],
                          [3., -2., 4., 1., 0., 0.]])
        other = blade.copy()
        other[:, 0] += 5.
        q = ja_paths.metrics(blade, other)
        self.assertEqual(q['degrees_off'], 0.)
        self.assertEqual(q['front_rms'], 5.)
        self.assertEqual(q['reach_new'] - q['reach_ja'], 5.)

    def test_second_key_can_hide_a_late_turn(self):
        track = np.zeros((33, 6))
        track[:, 3] = 1.
        track[:, 1] = np.arange(33) / 4.
        other = track.copy()
        other[-9, 1] += .75
        # Both endpoints and the adjoining key are identical.
        m = ja_paths.phase_motion(track, other, 4)
        self.assertEqual(m["first_three_step_error"], 0.)
        self.assertEqual(m["last_three_step_error"], .75)
        self.assertEqual(m["key_change_frame"], 6)
        self.assertEqual(m["key_change_error"], 1.5)
        self.assertEqual(m["key_speed_ratio"], 1.75)

    def test_key_grid_requires_valid_moving_reference(self):
        track = np.zeros((9, 6))
        track[:, 3] = 1.
        with self.assertRaises(ValueError):
            ja_paths.phase_motion(track, track, 4)
        track[:, 0] = np.arange(9)
        for stride in (0, 3, 5, 1.5):
            with self.assertRaises(ValueError):
                ja_paths.phase_motion(track, track, stride)
        self.assertEqual(ja_paths.phase_motion(track, track, 4)["key_step_error"], 0.)

class UpperBody(unittest.TestCase):
    def test_palm_angle_ignores_rigid_world_turn(self):
        from rots_core import ja_joints
        rz = np.array([[0., -1, 0], [1., 0, 0], [0., 0, 1.]])
        hands = np.stack([np.eye(3), rz, rz])
        axes = np.array([[0., 1., 0.], [-1., 0., 0.], [1., 0., 0.]])
        local = ja_joints.palm_direction(hands, axes)
        np.testing.assert_allclose(local[0], local[1])
        np.testing.assert_allclose(local[0], -local[2])
        with self.assertRaises(ValueError):
            ja_joints.palm_direction(hands, np.zeros_like(axes))

    def test_palm_fix_follows_weapon_without_reorienting_it(self):
        from types import SimpleNamespace
        parts = ["rhang_tag_bone", "lradius", "rhand", "lhand"]
        parts += [s + "_d" + d + "_j" + j for s in "rl" for d in "124" for j in "12"]
        n = {name: i for i, name in enumerate(parts)}
        f = SimpleNamespace(humanoid=SimpleNamespace(number=n), hilts={"r": np.eye(3)})
        standard = np.tile(np.eye(3, 4), (5, len(n), 1, 1))
        turns = standard[..., :3].copy()
        turns[:, 0] = np.array([[0., 0., 1.], [0., 1., 0.], [-1., 0., 0.]])
        old = turns.copy()
        ja_select.grasp(f, turns, standard, np.array([0., .5, 1., .5, 0.]), np.zeros(5), True)
        np.testing.assert_array_equal(turns[:, 0], old[:, 0])
        np.testing.assert_allclose(turns[2, n["rhand"], :, 2], turns[2, 0, :, 2], atol=1e-6)
        np.testing.assert_allclose(turns[:, n["lhand"]], old[:, n["lhand"]])
        np.testing.assert_allclose(turns[:, n["r_d1_j1"]], turns[:, n["rhand"]])
        np.testing.assert_allclose(turns[[0, -1]], old[[0, -1]])

    def test_palm_fit_is_bound_to_the_review(self):
        record = dict(guide=(.5, .25), source="fixture", first=0, last=8, sha256="a"*64, spine="stance")
        a = ja_library.identity("BOTH_A3__R__L", record, True)
        b = ja_library.identity("BOTH_A3__R__L", dict(record, stock_grip=True), True)
        self.assertNotEqual(a, b)

    def test_blade_steering_leaves_a_free_hand_free(self):
        from types import SimpleNamespace
        n = {"rhang_tag_bone": 0, "rhand": 1, "lhand": 2}
        f = SimpleNamespace(humanoid=SimpleNamespace(number=n), hilts={"r": np.eye(3)})
        stock = np.tile(np.eye(3, 4), (5, 3, 1, 1))
        stock[:, 0, :, :3] = np.array([[0., 0, 1.], [0., 1., 0], [-1., 0, 0]])
        rotations = np.tile(np.eye(3), (5, 3, 1, 1))
        support = np.array([0., .5, 1., .5, 0.])
        initial = rotations.copy()
        ja_select.guide_weapon(f, rotations, stock, support, 0.)
        np.testing.assert_array_equal(initial, rotations)
        ja_select.guide_weapon(f, rotations, stock, support, .5)
        np.testing.assert_allclose(rotations[:, 0], rotations[:, 1], atol=1e-6)
        np.testing.assert_allclose(rotations[[0, -1], 2], initial[[0, -1], 2], atol=1e-6)
        np.testing.assert_allclose(rotations[2, 0], rotations[2, 2], atol=1e-6)
        np.testing.assert_allclose(rotations[:, 0, 0, 2], np.sqrt(.5), atol=1e-6)
        np.testing.assert_allclose(rotations[:, 2, 0, 2], np.sin(support * np.pi/4), atol=1e-6)
        np.testing.assert_allclose(np.linalg.det(rotations), np.ones((5, 3)), atol=1e-6)

    def test_steering_ignores_roll_about_blade(self):
        from types import SimpleNamespace
        n = {"rhang_tag_bone": 0, "rhand": 1, "lhand": 2}
        f = SimpleNamespace(humanoid=SimpleNamespace(number=n), hilts={"r": np.eye(3)})
        stock = np.tile(np.eye(3, 4), (5, 3, 1, 1))
        stock[:, 0, :, :3] = np.diag([-1., -1., 1.])
        rotations = np.tile(np.eye(3), (5, 3, 1, 1))
        initial = rotations.copy()
        ja_select.guide_weapon(f, rotations, stock, np.ones(5), .5)
        np.testing.assert_allclose(initial, rotations, atol=1e-6)

    def test_pelvis_turn_stays_with_ja_legs(self):
        names = ["pelvis", "lower_lumbar", "upper_lumbar", "thoracic", "cervical",
                 "cranium", "rclavical", "lclavical"]
        n = {name: i for i, name in enumerate(names)}
        base = np.tile(np.eye(3), (5, len(n), 1, 1))
        source = base.copy()
        rotation = np.array([[0., -1, 0], [1., 0, 0], [0., 0, 1.]])
        source[:] = rotation
        share = np.array([0., .5, 1., .5, 0.])
        parts = ja_select.mix_turns(base, source, share)
        ja_select.supported_spine(parts, source, base, n, share, "pelvis")
        # No twist relative to the source hips means no turn on the target.
        np.testing.assert_allclose(parts[:, 1:], base[:, 1:], atol=1e-6)
        np.testing.assert_equal(source[2, 0], rotation)
        self.assertRaises(ValueError, ja_select.supported_spine, parts, source, base, n, share, "unknown")

    def test_forearm_roll_keeps_both_endpoints(self):
        from types import SimpleNamespace
        at = np.array([[0., 0, 0], [2., 0, 0], [4., 0, 0]])
        f = SimpleNamespace(humanoid=SimpleNamespace(number={"rradius": 0, "rradiusX": 1, "rhand": 2}),
                            rest=SimpleNamespace(joints=at))
        stock = np.tile(np.eye(3, 4), (5, len(at), 1, 1))
        pose = stock.copy()
        pose[:, 2, :, :3] = np.array([[1., 0, 0], [0., 0, -1.], [0., 1., 0]])
        initial = pose.copy()
        ja_select.unwind(f, pose, stock, "r", np.array([0., .5, 1., .5, 0.]))
        for i, mark in enumerate(at):
            np.testing.assert_allclose(ja_arms.point(pose[:, i], mark),
                                       ja_arms.point(initial[:, i], mark), atol=1e-6)
        np.testing.assert_allclose(pose[:, 2], initial[:, 2], atol=1e-6)
        np.testing.assert_allclose(pose[2, 0], initial[2, 2], atol=1e-6)
        np.testing.assert_allclose(pose[[0, -1]], initial[[0, -1]], atol=1e-6)

    def test_moving_reference_does_not_add_a_frame_axis(self):
        first = np.tile(np.eye(3), (5, 1, 1))
        last = first.copy()
        last[:, :2, :2] = np.array([[0., -1.], [1., 0.]])
        got = ja_select.moving_turns(first, last, np.linspace(0, 1, 5))
        self.assertEqual(got.shape, first.shape)
        np.testing.assert_allclose(got[0], first[0], atol=1e-6)
        np.testing.assert_allclose(got[-1], last[-1], atol=1e-6)
        np.testing.assert_allclose(np.linalg.det(got), np.ones(5), atol=1e-6)


class MeshReview(unittest.TestCase):
    def setUp(self):
        self.slot = dict(id="BOTH_A2_T__B_", current=dict(library="anakin"),
                         recommendation=ja_review.PROPOSE, reason="Overhead.",
                         candidates=[dict(id="new", eligible=True, role=ja_review.PROPOSE),
                                     dict(id="other", eligible=True, role=ja_review.OPTION)])
        self.catalog = dict(slots=[self.slot])
        self.rows = [dict(slot=self.slot["id"], id=name, samples=33, model=model, hit_samples=0, surfaces="")
                     for name in ("ja/BOTH_A2_T__B_", "anakin/BOTH_A2_T__B_", "new", "other")
                     for model in ja_review.ja_mesh.MODELS]

    def test_existing_intersection_does_not_change_the_new_trial(self):
        self.rows[6].update(hit_samples=2, surfaces="torso")
        kept = ja_review.screen_geometry(self.catalog, self.rows)
        self.assertEqual(kept, {self.slot["id"]: "new"})
        self.assertEqual(self.slot["current"]["mesh"]["hits"]["kyle"]["count"], 2)

    def test_affected_study_is_viewable_but_never_exported(self):
        self.rows[14].update(hit_samples=1, surfaces="arm")
        kept = ja_review.screen_geometry(self.catalog, self.rows)
        self.assertEqual(kept, {})
        self.assertFalse(self.slot["candidates"][0]["eligible"])
        self.assertEqual(self.slot["candidates"][0]["role"], ja_review.REVISE)
        self.assertTrue(self.slot["candidates"][1]["eligible"])
        self.assertEqual(self.slot["recommendation"], ja_review.OPTION)

    def test_complete_unambiguous_coverage_required(self):
        for rows in [self.rows[1:], self.rows + self.rows[:1],
                     [dict(self.rows[0], hit_samples=34)] + self.rows[1:]]:
            self.assertRaises(ValueError, ja_review.screen_geometry, self.catalog, rows)


class Review(unittest.TestCase):
    def setUp(self):
        self.slot = "BOTH_A2_T__B_"
        self.catalog = dict(schema=ja_library.FORMAT, slots=[
            dict(id=self.slot, candidates=[dict(id="first", eligible=True), dict(id="second", eligible=False)])])
        self.vote = dict(action="pending", rejected=[], selection=None, note="")
        token = self.catalog["catalogId"] = ja_library.sha(ja_library.as_json(self.catalog).encode())
        self.choices = dict(schema=ja_library.FORMAT, catalogId=token, decisions={self.slot: self.vote})

    def test_explicit_decisions_only(self):
        for action, selection in (("pending", None), ("correct", None), ("keep", "first"),
                                  ("select", "second"), ("select", None), ("select", "unknown")):
            self.vote.update(action=action, selection=selection)
            self.assertRaises(ValueError, ja_library.validate_decisions, self.catalog, self.choices)
        self.vote.update(action="keep", selection=None)
        self.assertEqual(ja_library.validate_decisions(self.catalog, self.choices), {})
        self.vote.update(action="select", selection="first")
        self.assertEqual(ja_library.validate_decisions(self.catalog, self.choices)[self.slot]["id"], "first")
        self.vote.update(rejected=["first"])
        self.assertRaises(ValueError, ja_library.validate_decisions, self.catalog, self.choices)

    def test_stale_catalog(self):
        self.vote.update(action="select", selection="second")
        self.catalog["slots"][0]["candidates"][1]["eligible"] = True
        self.assertRaises(ValueError, ja_library.validate_decisions, self.catalog, self.choices)

    def test_original_events_and_nonoverlapping_names(self):
        one = "BOTH_A1_SPECIAL"
        other = one + "_YODA"
        now = f"UPPEREVENTS\n{{\n{one} old\n{other} unchanged\n}}\nLOWEREVENTS\n{{\n{one} bad\n}}\n"
        stock = f"UPPEREVENTS\n{{\n{one} right\n}}\nLOWEREVENTS\n{{\n{one} left\n}}\n"
        result = restore_specials.restore_events(now, stock, {one})
        self.assertEqual(restore_specials.events(result, {one}), restore_specials.events(stock, {one}))
        self.assertEqual(restore_specials.events(result, {other}), restore_specials.events(now, {other}))
        self.assertEqual(restore_specials.restore_events(result, stock, {one}), result)
        self.assertIn("BOTH_FORCELEAP2_T__B_", restore_specials.SPECIAL)
        self.assertIn("BOTH_LUNGE2_B__T_", restore_specials.SPECIAL)
        self.assertFalse(any(ja_library.SWING.fullmatch(s) for s in restore_specials.SPECIAL))


class SaberTimers(unittest.TestCase):
    def test_stance_switches_and_dual_moves(self):
        for style in (6, 7):
            self.assertEqual(audit_md.describe(f"BOTH_S1_S{style}")[1], "Stance change")
            self.assertEqual(audit_md.describe(f"BOTH_S{style}_S1")[1], "Stance change")
            path = ja_review.paths(style, "T__B_")["flow"]
            self.assertEqual(path[1], f"BOTH_S{style}_S{style}_T_")
            self.assertEqual(path[-2], f"BOTH_R{style}_B__S{style}")

    def test_motion_graph(self):
        for style in range(1, 8):
            paths = [ja_review.chain(style, a, b) for a in ja_review.DIRECTIONS for b in ja_review.DIRECTIONS]
            self.assertEqual(len([s for s in paths if len(s) == 6]), 6)
            self.assertEqual(len([s for s in paths if len(s) == 7]), 43)
            self.assertEqual(ja_review.chain(style, "T__B_", "BR_TL")[3], f"BOTH_T{style}_BL_BR")
            self.assertEqual(ja_review.chain(style, "T__B_", "_L__R")[3], f"BOTH_T{style}_BR__L")
            self.assertEqual(ja_review.chain(style, "TR_BL", "BL_TR")[3], f"BOTH_A{style}_BL_TR")

    def test_return_includes_the_last_frame(self):
        spec = (3000, 13, -1, 40)
        self.assertEqual(ja_review.timing(spec, "BOTH_A2__R__L", 2), 299)
        self.assertEqual(ja_review.timing(spec, "BOTH_R2__L_S1", 2), 325)
        self.assertEqual(ja_review.timing((0, 11, -1, -30), "BOTH_R5__L_S1", 5), 374)

    def test_strong_can_require_a_return_instead_of_a_second_attack(self):
        requests = []
        for direction in ja_review.DIRECTIONS:
            plan = ja_review.paths(3, direction)
            self.assertNotEqual(plan["combo"], plan["flow"])
            for follow, route in plan["choices"].items():
                requests.append(route != plan["flow"])
                self.assertEqual(route != plan["flow"], 135 <= plan["angles"][follow] <= 215)
        self.assertEqual(sum(requests), 19)
        self.assertEqual(ja_review.chain_angle("TR_BL", "_R__L"), 215)
        self.assertEqual(ja_review.chain_angle("TR_BL", "BR_TL"), 270)
        self.assertEqual(ja_review.chain_angle("T__B_", "BL_TR"), 45)
        for style in (1, 2, 4, 5):
            for direction in ja_review.DIRECTIONS:
                plan = ja_review.paths(style, direction)
                self.assertNotIn(plan["flow"], plan["choices"].values())

    def test_transition_speed_is_per_style(self):
        spec = (0, 11, -1, 40)
        for style, duration in [(1, 124), (2, 249), (3, 311), (4, 249), (5, 249)]:
            self.assertEqual(ja_review.timing(spec, f"BOTH_T{style}_BR_T_", style), duration)
        self.assertEqual(ja_review.timing((0, 1, -1, 30), "BOTH_S2_S1_T_", 2), 34)


if __name__ == "__main__":
    unittest.main()
