"""What the window shows of a rots.dat and of the logs of fights. Needs no game."""
import os
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import made_up                                                                           # noqa: E402
from rots_core import fights                                                             # noqa: E402
from rots_core.common import FormatError                                                 # noqa: E402

LOG = 'tick,who,class,sequence,animation,starts,why,frame,health\n'
EVENTS = 'tick,kind,attacker,victim,attack,damage,health_left,victim_plays\n'


class TestMoves(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.place = tempfile.TemporaryDirectory()
        cls.data, _, _ = made_up.compiled()
        cls.moves = fights.Moves(cls.write('rots.dat', cls.data))

    @classmethod
    def tearDownClass(cls):
        cls.place.cleanup()

    @classmethod
    def write(cls, name, data):
        path = os.path.join(cls.place.name, name)
        with open(path, 'wb') as file:
            file.write(data)
        return path

    def test_who_can_fight(self):
        found = self.moves.profiles()
        self.assertEqual(sorted(entry['name'] for entry in found), ['Tester', 'Twin'])          # not "Base", nobody plays it
        for entry in found:
            self.assertEqual([entry[key] for key in ('health', 'force', 'critical', 'radius', 'height', 'blades')], [1000, 500, 100, 20, 70, 1])

    def test_a_fighter(self):
        about = self.moves.profile('tester')
        moves = {move['name']: move for move in about['moves']}
        self.assertNotIn('Own', moves)                                                          # only the twin has it
        slash = moves['Slash']
        self.assertEqual((slash['clip'].lower(), slash['ticks'], slash['kinds']), ('t_slash', 30, ['attack']))
        self.assertEqual((slash['row']['damage'], slash['row']['power'], slash['row']['range']), (50, 1, [0, 100]))
        self.assertEqual((moves['Smash']['row']['force'], moves['Smash']['row']['recovery'], moves['Smash']['row']['flags']), (200, 12, ['nomercy']))
        self.assertEqual(moves['Smash']['next'], 'Idle')
        self.assertIsNone(moves['Idle']['row'])
        self.assertEqual(about['counters'], [dict(window='High', to='Slash', chance=0.25)])
        self.assertEqual(about['instead'], [dict(of='Run', to='AltRun', always=False)])
        self.assertEqual([state['priority'] for state in about['states']], [80, 70, 30, 10])

    def test_which_animation_moves_the_cape(self):
        capes = {move['name']: (move['cape'], move['cape_from_end']) for move in self.moves.profile('Tester')['moves']}
        self.assertEqual(capes['Slash'], ('T_Slash_CK', False))                                 # the name of the animation
        self.assertEqual(capes['Smash'], ('T_Idle_CK', False))                                  # the same animation, but it names another
        self.assertEqual(capes['AltRun'], ('rv_T_Run_CK', True))                                # "reverse"
        self.assertEqual((capes['Run'], capes['Queued']), (('', False), ('', False)))           # nothing on the disc

    def test_who_asks_for_the_other_arms_gets_one_of_two(self):
        program, call = made_up.program(), made_up.do('172920', ['text', 'SA'], 2)
        program['functions']['172920'] = {'name': 'CallLater', 'class': 'gameplay', 'ret': None, 'pure': False,
                                          'args': [['handler', 'text'], ['ticks', 'int']]}
        program['vars']['590'] = {'type': 'i32', 'name': 'arms'}
        next(made for made in program['sequences'] if made['name'] == 'Drop')['events'] = made_up.on('start', call)
        data, _, _ = made_up.dat.compile_moves(program, made_up.tables(), made_up.clips())
        for name, found in ((b'SetTwoArms', 1), (b'SetFourArms', 1), (b'SA', 0)):
            self.assertEqual(data.count(b'\0' + name + b'\0'), found, name)

    def test_nobody(self):
        with self.assertRaises(FormatError):
            self.moves.profile('Base')

    def test_a_damaged_file_is_refused(self):
        wrong = bytearray(self.data)
        wrong[-1] ^= 1
        older = self.data[:4] + (2).to_bytes(4, 'little') + self.data[8:]
        for number, data in enumerate((b'', b'ROTS', self.data[:-4], bytes(wrong), older, b'nothing' * 100)):
            with self.subTest(number), self.assertRaises(FormatError):
                fights.Moves(self.write('wrong%d.dat' % number, data))


class TestLogs(unittest.TestCase):
    def setUp(self):
        self.place = tempfile.TemporaryDirectory()
        self.addCleanup(self.place.cleanup)

    def write(self, name, text):
        with open(os.path.join(self.place.name, name), 'w', newline='') as file:
            file.write(text)

    def test_only_logs_are_listed(self):
        for name in ('one.csv', 'one_events.csv', 'two.csv', 'note.txt', 'a b.csv'):
            self.write(name, LOG)
        self.assertEqual(sorted(entry['name'] for entry in fights.logs(self.place.name)), ['one', 'two'])
        for name in ('../one', 'three', 'one_events', 'note.txt', ''):
            with self.subTest(name), self.assertRaises(FormatError):
                fights.log(self.place.name, name)

    def test_a_fight(self):
        self.write('one.csv', LOG + '0,1,Tester,Idle,T_Idle,1,offer,0,1000\n' '0,2,Twin,Idle,T_Idle,1,offer,0,1000\n' '1,1,Tester,Slash,T_Slash,2,offer,0,1000\n'
                   '1,2,Twin,Idle,T_Idle,1,offer,1,1000\n' '2,1,Tester,Slash,T_Slash,2,offer,1,1000\n' '3,1,Tester,Slash,T_Slash,3,offer,0,1000\n' '4,1,Tester,Sla')
        self.write('one_events.csv', EVENTS + '2,hit,1,2,Slash,50,950,Rolling\n' '3,hit,1')
        found = fights.log(self.place.name, 'one')
        self.assertEqual([(c['who'], c['sequence'], c['tick'], c['until']) for c in found['changes']],
                         [('1', 'Idle', 0, 0), ('2', 'Idle', 0, 1), ('1', 'Slash', 1, 2), ('1', 'Slash', 3, 3)])      # the same move again is a new one
        self.assertEqual([(f['who'], f['rules'], f['ticks']) for f in found['fighters']], [('1', 'Tester', 4), ('2', 'Twin', 2)])
        self.assertEqual([(e['tick'], e['attack']) for e in found['events']], [(2, 'Slash')])                          # a line that broke off is left out
        self.assertEqual((found['ticks'], found['left_out']), (3, 0))

    def test_another_table_is_no_fight(self):
        self.write('sums.csv', 'a,b\n1,2\n')
        with self.assertRaises(FormatError):
            fights.log(self.place.name, 'sums')


if __name__ == '__main__':
    unittest.main()
