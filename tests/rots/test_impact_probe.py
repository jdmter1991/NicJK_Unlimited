import unittest

import impact_probe as probe


def sample(record, ready=300):
    row = dict.fromkeys(('test', 'trial', 'style', 'dx', 'dy', 'guard', 'action', 'torso',
                         'legs', 'target_weapon', 'target_pressed_block', 'target_triggered',
                         'target_moves', 'setup_distance_error', 'vx', 'vz', 'max_height'), '0')
    return probe.summarise(row, [], record, ready)


class Impact(unittest.TestCase):
    def test_idle_only(self):
        r = sample([[300, 1, 3], [320, 1, 3]])
        self.assertEqual(r['hit_before_ready'], 0)
        self.assertEqual(r['all_damage'], 2)
        self.assertEqual(len(r['later']), 2)
        self.assertIsNone(r['first_ms'])

    def test_single_point_is_evidence(self):
        r = sample([[120, 1, 3], [264, 44, 3], [368, 1, 3]])
        self.assertEqual((r['first_ms'], r['last_ms']), (120, 264))
        self.assertEqual(r['damage_before_ready'], 45)
        self.assertEqual(r['all_damage'], 46)

    def test_loss_before_ready(self):
        before = sample([[40, 4, 3]])
        after = sample([[320, 1, 3]])
        x = list(probe.compare([before], [after]))[0]
        self.assertEqual(x['decision'], 'lost')
        self.assertIn('later', x['changed'])

    def test_wrong_setup(self):
        r = sample([])
        with self.assertRaises(ValueError):
            list(probe.compare([r], [dict(r, dx='15')]))

    def test_ambiguous(self):
        r = sample([], None)
        self.assertIsNone(r['hit_before_ready'])
        self.assertEqual(next(probe.compare([sample([])], [r]))['decision'], 'incomplete')

    def test_truncated_trace_is_rejected(self):
        r = dict(t=2000, trial='0', test='case', contacts='[[8,5],[8,6]]')
        with self.assertRaises(ValueError):
            probe.events(r, 'contacts', {2008: [(5,)]})
