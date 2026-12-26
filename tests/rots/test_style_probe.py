from unittest import TestCase

from style_probe import DIRECTIONS, FOLLOW, current, follow_input, move_name, second_cut


def sweep(x, step):
    return dict(baseX=x, baseY=5+step*8, baseZ=1, tipX=x+6, tipY=7+step*8, tipZ=1)


class BladeProbe(TestCase):
    def test_currents(self):
        for span in (1, 2, 4):
            rows = [sweep(1, 0)] + [sweep(1, i) for _ in range(span) for i in range(1, 6)]
            a, b, distance, good = current(rows)
            self.assertTrue(good)
            self.assertEqual((a, b, distance), ([7, 7, 1], [7, 47, 1], 40))

    def test_still(self):
        row = dict(baseX=12, baseY=4, baseZ=8, tipX=12, tipY=44, tipZ=8)
        self.assertEqual(current([row]), ([12, 4, 8], [12, 44, 8], 40, True))

    def test_clipped_and_partial(self):
        rows = [sweep(1, step) for step in range(6)]
        self.assertFalse(current(rows[:-1])[-1])
        rows[-1]['tipY'] = 35
        self.assertFalse(current(rows)[-1])

    def test_second_input_is_on_the_first_cut(self):
        rows = [dict(buttons=flag, wt=t, f=f, r=-127)
                for flag, t, f in ((1, 65, 127), (1, 333, 127), (0, 12, 127), (1, 45, 0))]
        self.assertEqual(follow_input(rows, 'TR_BL'), 1)
        self.assertEqual(follow_input(rows, '_R__L'), 1)
        self.assertEqual(follow_input(rows, 'TL_BR'), 0)

    def test_repeat_requires_two_attacks(self):
        first = ["LS_S_TL2BR", "LS_A_TL2BR"]
        self.assertFalse(second_cut(first + ["LS_R_TL2BR"], "TL_BR", "TL_BR"))
        self.assertTrue(second_cut(first + ["LS_T_BR_TL", "LS_A_TL2BR"], "TL_BR", "TL_BR"))
        self.assertFalse(second_cut(first, "TL_BR", None))

    def test_quadrants(self):
        self.assertEqual(sorted(FOLLOW), list(range(7)))
        self.assertEqual([move_name(k) for k in DIRECTIONS],
                         ['LS_A_T2B', 'LS_A_TR2BL', 'LS_A_R2L', 'LS_A_BR2TL',
                          'LS_A_BL2TR', 'LS_A_L2R', 'LS_A_TL2BR'])
