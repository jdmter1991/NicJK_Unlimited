"""Synthetic command samples for the mixed-server flight report."""
import unittest

import duel_flight as df


def sample():
    base = dict(id=0, t=0, style=3, native=0, ground=df.NUM_WORLD, f=0, u=0, buttons=0,
                x=0, y=0, z=24, vx=0, vy=0, vz=0, mv=1, wt=0, hp=100, weap=3, legs=1, torso=1)
    first = dict(base, t=8, ground=df.NUM_NONE, f=127, u=127, buttons=1, vx=300, vz=280, mv=16, wt=24)
    return [base, first, dict(first, t=16, z=26, vz=274, wt=16),
            dict(first, t=24, ground=1, wt=8), dict(base, t=32)]


class Leap(unittest.TestCase):
    def test_entity_and_world(self):
        for ground, kind in [(1, 'entity'), (df.NUM_WORLD, 'world')]:
            data = sample()
            data[3]['ground'] = ground
            result, rows = df.flight(data, data + data)
            self.assertTrue(df.all_match(result))
            self.assertEqual(result['commands'], 3)
            self.assertEqual(result['landing'], kind)
            self.assertEqual(result['landing_ms'], 16)
            self.assertEqual(result['next_velocity'], [300, 0, 274])
            self.assertEqual([x['attempts'] for x in rows], [2, 2, 2])

    def test_later_correction(self):
        data = sample()
        predicted = [dict(data[2], x=4, ground=1)] + data
        result, rows = df.flight(data, predicted)
        self.assertFalse(df.all_match(result))
        self.assertEqual(result['first']['position'], 4)
        self.assertEqual(result['last']['position'], 0)
        self.assertEqual(rows[1]['first_fields'], 'ground')
        self.assertEqual(rows[1]['first_ground'], 1)
        self.assertEqual(result['first']['differences']['ground'], 1)
        self.assertEqual(result['last']['differences']['ground'], 0)

    def test_missing_data(self):
        data = sample()
        result, rows = df.flight(data, [data[1], dict(data[2], id=1), data[3]])
        self.assertEqual(result['joined'], 2)
        self.assertEqual(rows[1]['first_fields'], 'missing')
        self.assertFalse(df.all_match(result))
        with self.assertRaises(ValueError):
            df.flight(data, [])

    def test_bad_launch_or_clock(self):
        for edit in [dict(t=100), dict(native=1), dict(hp=0), dict(t=8)]:
            data = sample()
            data[2].update(edit)
            with self.assertRaises(ValueError):
                df.flight(data, data)
        for part in [sample()[1:], sample()[:-1]]:
            with self.assertRaises(ValueError):
                df.flight(part, part)
