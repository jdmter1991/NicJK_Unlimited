from unittest import TestCase

from input_probe import OLD, NEW, audit, dash_pairs


def cmd(n, **kwargs):
    row = dict.fromkeys("FBLRDUfru", "0")
    row.update(cmd=str(n), dt="0", rots="1", buttons="0")
    row.update({k: str(v) for k, v in kwargs.items()})
    return row


def trial(pulse, entry="Yoda_ForceRun"):
    return dict(cls="Yoda", case="tap", x=1, y=0, pulses=pulse, moves=[(entry, 10, 5)])


class NativeInput(TestCase):
    def test_signed_diagonal_and_same_timestamp(self):
        r = audit([cmd(0, L=1, B=1), cmd(1, L=1, B=1, f=120, r=0)])
        self.assertEqual((r["held"], r["same_ms"], r["reversed"], r["dropped"]), (2, 2, 1, 1))

    def test_two_buttons_must_survive(self):
        r = audit([cmd(0, F=1, D=1, U=1, buttons=65536), cmd(1, F=1, D=1, U=1, f=3, u=1, buttons=65537)])
        self.assertEqual((r["held"], r["chords"], r["sent"]), (1, 2, 1))

    def test_never_connect_a_gap_or_a_different_controller(self):
        for pair in [[cmd(0, F=1), cmd(2, F=1)], [cmd(0, B=1, rots=0), cmd(1, B=1)],
                     [cmd(0, F=1), cmd(1, F=1, B=1)]]:
            self.assertRaises(ValueError, audit, pair)

    def test_class_specific_run_name(self):
        row, = dash_pairs([trial(OLD, "RunF"), trial(NEW)])
        self.assertEqual((row["old_tick"], row["new_tick"]), (None, 10))

    def test_no_partial_or_repeated_pair(self):
        for sequence in ([trial(OLD)], [trial(NEW), trial(NEW), trial(OLD)], []):
            with self.assertRaises(ValueError):
                list(dash_pairs(sequence))
