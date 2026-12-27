"""Motion checks on a synthetic humanoid. No game data is needed."""
from pathlib import Path
import sys
import tempfile
import unittest

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import check_motion
from rots_core import ghoul2, ja_blend, ja_motion as motion
from rots_core.ja_rest import moved


def spin(deg, axis=(1., 0., 0.)):
    return ja_blend.turns_of(np.radians(deg)[..., None] * np.array(axis))


def fixture():
    # Deliberately unequal limb lengths and a nonzero world origin.
    names, parents, points = [], [], []

    def add(name, parent, point):
        parents.append(-1 if not parent else names.index(parent))
        names.append(name)
        points.append(point)

    add("root", None, (5, -4, 1))
    add("pelvis", "root", (0, 0, 32))
    add("thoracic", "pelvis", (0, 0, 47))
    for s, sign in zip("rl", (-1, 1)):
        add(s + "femurYZ", "pelvis", (sign * 4, 0, 32))
        add(s + "femurX", s + "femurYZ", (sign * 4, 0, 24))
        add(s + "tibia", s + "femurYZ", (sign * 4, 0, 17))
        add(s + "talus", s + "tibia", (sign * 4, 0, 5))
        add(s + "humerus", "thoracic", (sign * 5, 0, 47))
        add(s + "humerusX", s + "humerus", (sign * 10, 0, 47))
        add(s + "radius", s + "humerus", (sign * 18, 0, 47))
        add(s + "radiusX", s + "radius", (sign * 22, 0, 47))
        add(s + "hand", s + "radius", (sign * 29, 0, 47))
        add(s + "hang_tag_bone", s + ("radius" if s == "r" else "hand"), (sign * 31, 0, 47))
    count = len(names)
    base = np.tile(np.eye(4)[:3], (count, 1, 1))
    base[..., 3] = points
    local = np.tile(np.eye(4)[:3], (65, count, 1, 1))
    local[:, 0, 1, 3] = np.arange(65) * .5
    for name, angle in (("rhumerus", 140.), ("rradiusX", 164.), ("rradius", -113.), ("rhand", -27.)):
        index = names.index(name)
        local[36, index] = moved(spin(angle), points[index], points[index])
    index = names.index("ltibia")
    local[24:42, index] = moved(spin(111.) @ spin(135., (0., 0., 1.)), points[index], points[index])
    return ghoul2.SkeletonFile("models/fixture", names, parents, base, ghoul2.pack(local),
                               flags=[ghoul2.joint_suffix(0, 4)] * count)


class PhysicalMotion(unittest.TestCase):
    def setUp(self):
        self.sk = fixture()
        self.rig = motion.Rig(self.sk)
        self.clip = self.sk.packed[6:10].copy()

    def turn(self, name, degrees):
        index = self.rig.n[name]
        point = self.rig.points[index]
        self.clip[:, index] = ghoul2.pack(moved(spin(np.array(degrees), (0., 0., 1.)), point, point))

    def test_fold_between_frames_at_variable_speed(self):
        self.turn("rradius", [0., 152., 208., 285.])
        measurements = self.rig.measure(self.clip, [11., 20., 12.])
        radius = measurements["rradius"]
        self.assertAlmostEqual(radius["bend"], 180., delta=.2)
        self.assertEqual(radius["bend_ms"], 21.)
        self.assertLess(radius["length_error"], .05)
        self.assertLess(measurements["rhand"]["bend"], .3)
        self.assertLess(measurements["rhand"]["tag_step"], .02)

    def test_tag_parentage_and_wrist_motion(self):
        for s in "rl":
            self.turn(s + "hand", [0., 12., 39., 54.])
        r = self.rig.measure(self.clip, 17.)
        self.assertAlmostEqual(r["rhand"]["tag_step"], 27., delta=.12)
        self.assertAlmostEqual(r["rhand"]["bend"], 54., delta=.25)
        self.assertGreater(r["rhand"]["tag_shift"], .5)
        self.assertLess(r["lhand"]["tag_step"], .02)
        self.assertLess(r["lhand"]["tag_shift"], .02)

    def test_reverse_slot_tracks_time_from_entry(self):
        self.turn("lhand", [0., 19., 58., 26.])
        before = self.clip.copy()
        result = self.rig.measure(self.clip[::-1], 19.)
        self.assertAlmostEqual(result["lhand"]["bend"], 58., delta=.25)
        self.assertEqual(result["lhand"]["bend_ms"], 19.)
        np.testing.assert_array_equal(before, self.clip)


class Clock(unittest.TestCase):
    def test_constant_speed_past_half_turn(self):
        rotation = spin(np.arange(115., 248., 7.))
        fitted = motion.condition(rotation, 17., 12., 3.)
        np.testing.assert_array_equal(fitted, rotation)
        v, change = motion.motion(fitted, 17.)
        np.testing.assert_allclose(v, 7.)
        np.testing.assert_allclose(change, 0., atol=1e-8)

    def test_nonuniform_clock_and_real_reversal(self):
        r = spin(np.array([0., 10., 30., 20., 0.]))
        dt = [17., 34., 17., 34.]
        v, a = motion.motion(r, dt)
        np.testing.assert_allclose(v, 10.)
        self.assertAlmostEqual(a.max(), 20. * 2 / 3)
        for t in (0., np.nan, -17., [1., 2.]):
            with self.assertRaises(ValueError):
                motion.condition(r, t, 14., 3.)

    def test_packed_roll_spike(self):
        r = spin(np.r_[np.zeros(13), 157., np.zeros(13)])
        fit = motion.condition(r, 17., 20., 7.)
        np.testing.assert_array_equal(fit[[0, -1]], r[[0, -1]])
        np.testing.assert_allclose(np.linalg.det(fit), 1., atol=1e-8)
        self.assertLess(motion.motion(fit, 17.)[0].max(), 21.)


class Suffix(unittest.TestCase):
    def setUp(self):
        self.sk = fixture()
        self.rig = motion.Rig(self.sk)
        self.cfg = {"BASE": (0, 4, -1, 24.), "AIR": (4, 57, -1, 60.), "LAST": (61, 4, -1, -30.)}

    def test_read_only_and_reverse(self):
        before = self.sk.packed.copy()
        rows, data = check_motion.inspect(self.sk, self.cfg)
        self.assertIsNone(data)
        self.assertEqual(len(rows), 36)
        self.assertEqual(rows[-1]["first"], 64)
        self.assertEqual(rows[-1]["interval_ms"], 34)
        np.testing.assert_array_equal(before, self.sk.packed)

    def test_legs_preserve_hands_base_and_other_clips(self):
        rows, data = check_motion.inspect(self.sk, self.cfg, jumps=["AIR"])
        updated = ghoul2.SkeletonFile.read(data)
        before, after = [r for r in rows if r["slot"] == "AIR" and r["bone"] == "ltibia"]
        self.assertGreater(before["twist"], 120.)
        self.assertLess(after["twist"], 9.)
        np.testing.assert_array_equal(updated.packed[:5], self.sk.packed[:5])
        np.testing.assert_array_equal(updated.packed[60:], self.sk.packed[60:])
        ids = self.rig.ids(motion.ARMS + ("hang_tag_bone",))
        np.testing.assert_array_equal(updated.packed[:, ids], self.sk.packed[:, ids])
        np.testing.assert_array_equal(updated.packed[:, :3], self.sk.packed[:, :3])
        self.assertEqual(updated.flags, self.sk.flags)
        self.assertEqual(updated.scale, self.sk.scale)

    def test_arms_preserve_world_palm_and_tag(self):
        rows, data = check_motion.inspect(self.sk, self.cfg, arms=["AIR"])
        updated = ghoul2.SkeletonFile.read(data)
        hold = self.rig.ids(("hand", "hang_tag_bone"))
        np.testing.assert_allclose(updated.world()[:, hold], self.sk.world()[:, hold], atol=.046)
        ids = self.rig.ids(motion.LEGS + ("femurX",))
        np.testing.assert_array_equal(updated.packed[:, ids], self.sk.packed[:, ids])
        for bone in ("rhumerus", "rradius", "rradiusX"):
            before, after = [r for r in rows if r["slot"] == "AIR" and r["bone"] == bone]
            self.assertLess(after["step"], before["step"] * .3)

    def test_short_clips(self):
        for count in (1, 2, 3):
            clip = self.sk.packed[-count:]
            result = self.rig.improve(clip, 25., arms=True, airborne=True)
            np.testing.assert_array_equal(clip, result)
            self.assertEqual(len(self.rig.measure(clip, 25.)), 18)

    def test_refuse_vanilla_or_ambiguous_ranges(self):
        for key in ("BASE", "MISSING"):
            with self.assertRaises(ValueError):
                check_motion.inspect(self.sk, self.cfg, jumps=[key])
        for spec in ((3, 10, 0, 60.), (4, 3, 0, 24.), (65, 1, 0, 0.), (62, 12, 0, 30.)):
            with self.assertRaises(ValueError):
                check_motion.inspect(self.sk, dict(self.cfg, EXTRA=spec))
        self.sk.flags[0] = 0
        with self.assertRaises(ValueError):
            check_motion.inspect(self.sk, self.cfg)

    def test_cli_writes_new_files(self):
        with tempfile.TemporaryDirectory() as root:
            p = Path(root)
            (p / "animation.cfg").write_text("BASE 0 4 -1 24\nAIR 4 57 -1 60\nLAST 61 4 -1 -30\n")
            raw = self.sk.write()
            (p / "_humanoid.gla").write_bytes(raw)
            check_motion.main([root, str(p / "peaks.csv"), "--candidate", str(p / "fixed.gla"),
                               "--only", "AIR", "--air", "AIR"])
            self.assertEqual((p / "_humanoid.gla").read_bytes(), raw)
            self.assertEqual(len((p / "peaks.csv").read_text().splitlines()), 37)
            self.assertNotEqual((p / "fixed.gla").read_bytes(), raw)


if __name__ == "__main__":
    unittest.main()
