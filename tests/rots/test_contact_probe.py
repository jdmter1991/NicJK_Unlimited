"""Cross-check authored blade axes and the engine's active sweep brackets."""
import math
import unittest
from contact_probe import matching, segment_stats, track


def blade(offset, **overrides):
    record = dict(attack="11", fresh="0", radius="7", ax=str(offset), ay="0",
                  az="7", bx=str(offset), by="15", bz="7")
    record.update(overrides)
    return record


def bracket(x, y, end=117):
    return {"a": ([100, end], [x, y])}


class Geometry(unittest.TestCase):
    def test_capsule_geometry_separates_axial_and_lateral_error(self):
        d = segment_stats((0, 0, 0), (0, 10, 0), (0, -2, 0), (3, 14, 0), 4.5)
        self.assertEqual((d["tip_axial"], d["tip_lateral"], d["tip_outside"]), (4, 3, .5))
        self.assertEqual((d["base_axial"], d["base_lateral"], d["base_outside"]), (2, 0, 0))
        self.assertEqual(d["outside"], .5)

    def test_reversed_endpoints_have_the_same_capsule(self):
        d = segment_stats((2, 0, 0), (2, 10, 0), (2, 11, 0), (2, -2, 0), 1)
        self.assertEqual(d["angle"], 180)
        self.assertEqual((d["tip_axial"], d["base_axial"]), (2, 1))
        self.assertEqual(d["outside"], 1)

    def test_intermediate_chord_uses_next_radius(self):
        data = bracket(blade(0, fresh="1"), blade(17, radius="10"))
        self.assertEqual(matching(data, "a", 100), ((0, 0, 7), (0, 15, 7), 7, "exact"))
        self.assertEqual(matching(data, "a", 107), ((7, 0, 7), (7, 15, 7), 10, "bracket"))
        self.assertEqual(matching(data, "a", 117)[-1], "exact")

    def test_no_interpolation_outside_attack(self):
        a, b = blade(0), blade(17)
        for t in (98, 118):
            self.assertIsNone(matching(bracket(a, b), "a", t))
        for contact in (bracket(a, b, 134), bracket(a, blade(17, fresh="1")),
                        bracket(a, blade(17, attack="12"))):
            self.assertIsNone(matching(contact, "a", 115))

    def test_turn_scale_translation(self):
        a, b, radius = track(blade(5, x="11", y="15", z="4", yaw="90", units=".8"))
        self.assertAlmostEqual(math.dist(a, (11, 19, 9.6)), 0)
        self.assertAlmostEqual(math.dist(b, (-1, 19, 9.6)), 0)
        self.assertAlmostEqual(radius, 5.6)

    def test_different_reach_does_not_imply_a_side_miss(self):
        d = segment_stats((0, 0, 0), (0, 12, 0), (0, 0, 0), (0, 27, 0), 10)
        self.assertEqual(d["lateral"], 0)
        self.assertEqual(d["angle"], 0)
        self.assertEqual(d["outside"], 5)
        d = segment_stats((0, 0, 0), (0, 12, 0), (4, 0, 0), (4, 12, 0), 5)
        self.assertEqual(d["lateral"], 4)
        self.assertEqual(d["outside"], 0)
