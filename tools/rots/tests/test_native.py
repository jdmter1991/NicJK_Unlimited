"""The text files that belong to a character. No game file is needed."""
import os
import re
import sys
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))

from rots_core import native  # noqa: E402

MAX_NETNAME = 36        # q_shared.h; the end of the text counts too


class Characters(unittest.TestCase):
    def test_every_body_is_a_bot(self):
        names = set()
        for body, info in native.BODIES.items():
            text = native.bot_file(body)
            keys = dict(re.findall(r'^(\w+)\t+"?([^"\n]+)"?$', text, re.M))
            self.assertEqual(text.count('{'), 1)
            self.assertEqual(text.rstrip()[-1], '}')
            self.assertEqual(keys['model'], 'rots_' + body)
            self.assertLess(len(keys['name']), MAX_NETNAME)
            self.assertIn(info.title, keys['name'])
            self.assertEqual(keys['saber2'] == 'none', len(info.hilts) == 1)
            self.assertIn(int(keys['color1']), range(6))
            names.add(keys['name'])
        self.assertEqual(len(names), len(native.BODIES))        # "addbot" finds a bot by its name

    def test_bot_and_npc_hold_the_same_sabers(self):
        for body in native.BODIES:
            bot, npc = native.bot_file(body), native.npc_file(body)
            self.assertEqual([name for name in re.findall(r'saber\d\t+"(\w+)"', bot) if name != 'none'],
                             re.findall(r'^\tsaber2?\t+(\w+)$', npc.split('_ally')[0], re.M))


if __name__ == '__main__':
    unittest.main()
