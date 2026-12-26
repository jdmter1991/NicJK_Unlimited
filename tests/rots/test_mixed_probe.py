"""Regression gates for the local asymmetric combat fixture."""
from unittest import TestCase
from mixed_probe import validate


def trials():
    base = dict(steps=131, ticks=196, attack=98, talk=0, native_guard=196,
                parries=1, paired=0, native_max_loss=0, block_key=0, ja_guard=0,
                reactions=0, costs=0)
    return [dict(base, scene='guardNPC'), dict(base, scene='guardHigh'),
            dict(base, scene='openNPC', native_guard=0, parries=0, native_max_loss=75)]


class GuardProbe(TestCase):
    def test_requires_both_sides(self):
        self.assertTrue(validate([]))
        self.assertFalse(validate(trials()))

    def test_guard_does_not_make_an_open_actor_immune(self):
        rows = trials()
        rows[-1]['native_max_loss'] = 0
        self.assertIn('openNPC no damage against exposed target', validate(rows))

    def test_late_damage_after_parry(self):
        rows = trials()
        rows[1]['native_max_loss'] = 1
        self.assertIn('guardHigh lost health', validate(rows))

    def test_input_gate(self):
        for key, value in (('attack', 0), ('talk', 1), ('parries', 0), ('paired', 1)):
            with self.subTest(key=key):
                rows = trials()
                rows[0][key] = value
                self.assertTrue(validate(rows))

    def test_manual_requires_a_charge(self):
        rows = trials()
        for name in ['driveJA', 'holdJA']:
            rows.append(dict(rows[0], scene=name, block_key=76, ja_guard=75, reactions=1))
        self.assertTrue(validate(rows, manual=True))
        for row in rows[-2:]:
            row['costs'] = 1
        self.assertFalse(validate(rows, manual=True))

    def test_release_and_facing_are_separate(self):
        rows = trials()
        self.assertTrue(validate(rows, controls=True))
        rows += [dict(rows[-1], scene='released', native_guard=39, parries=1),
                 dict(rows[-1], scene='facingAway', native_guard=196),
                 dict(rows[-1], scene='openHigh')]
        self.assertFalse(validate(rows, controls=True))
        rows[-3]['native_guard'] = 196
        self.assertTrue(validate(rows, controls=True))
