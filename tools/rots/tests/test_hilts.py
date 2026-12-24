"""Finer hilts and the fighters that the game does not have. Needs no file of the game."""
import copy
import os
import tempfile
import unittest
import zipfile
from types import SimpleNamespace
from unittest import mock

from rots_core import hilts, native, port_build
from rots_core.common import FormatError
from rots_core.xbe import variants


class Hilts(unittest.TestCase):
    def setUp(self):
        room = tempfile.TemporaryDirectory()
        self.addCleanup(room.cleanup)
        self.pack = os.path.join(room.name, 'fine.pk3')
        with zipfile.ZipFile(self.pack, 'w') as z:
            z.writestr('models/a/saber_anakin.glm', b'')
            z.writestr('Ext_Data/Sabers/fine.sab', 'saber_anakin\n{\nname "A"\nsaberModel "models/a/saber_anakin.glm"\n}\nsaber_yoda // x\n{\nsaberModel "models/a/lost.glm"\n}\n')

    def test_models(self):
        self.assertEqual(hilts.models(self.pack), {'saber_anakin': 'models/a/saber_anakin.glm'})

    def test_entries(self):
        with mock.patch.object(native, 'Materials'), mock.patch.object(native, 'build_hilt', return_value=(b'', [37.3])):
            files, _ = hilts.entries(None, hilts.models(self.pack), {})
            text = files['ext_data/sabers/rots_anakin.sab']
            self.assertEqual(text.count('saberModel\t"models/a/saber_anakin.glm"'), 3)          # blue, red and the Padawan's green
            self.assertIn('saberLength\t37.3', text)
            self.assertIn('models/weapons2/rots_yoda/saber_w.glm', files['ext_data/sabers/rots_yoda.sab'])     # its model is not there
            for wrong in ({'rots_anakin': 'saber_none'}, {'rots_vader': 'saber_anakin'}):
                with self.assertRaises(FormatError):
                    hilts.entries(None, hilts.models(self.pack), wrong)

    def test_foreign_package(self):
        self.assertFalse(hilts._ours(self.pack))

    def test_own_sabers(self):
        files = {'a/rots.cfg': b'hilts rots_knight_green rots_knight_blue\n', 'x.npc': b'saber rots_knight_green\nplayerModel my_rots_knight_green\n', 'x.txt': b'rots_knight_green'}
        port_build._own_sabers(files, [('lsaberknight', 'green'), ('lsaberknight', 'blue')], ['one', 'two'])
        self.assertEqual(files, {'a/rots.cfg': b'hilts one two\n', 'x.npc': b'saber one\nplayerModel my_rots_knight_green\n', 'x.txt': b'rots_knight_green'})


class Variants(unittest.TestCase):
    """A small game with what the two fighters are made of."""

    def setUp(self):
        way = lambda to: {'do': 'branch', 'to': ['seq', to], 'blend': 4, 'start': 9}
        seq = lambda name, owner, slot, events=(): dict(name=name, owner=owner, classes=[owner], slot=slot, func=1, anim='clip', events=list(events))
        info = lambda index: dict(index=index, parent=None, init=[['set', variants._own('2DE'), 1]], slots=[], handlers={'StateManager': []})
        anakin = {**info(0), 'init': [['set', variants._own('2DE'), ['not', ['call', '2BC120']]], ['set', variants._own('2DD'), ['call', '2BC120']]]}
        anakin['slots'] = [[7, 'Idle', 1, 'clip']]
        strong = lambda on: {'on': on, 'do': 'offer', 'to': ['seq', variants._KNEELING], 'blend': 10, 'start': 19}
        cin, mace = {**info(1), 'slots': [[7, 'Idle', 1, 'c'], [13, 'StrafeI', 1, 'c'], [14, 'WalkF', 1, 'c'],
                                             [668, variants._KNEELING, 1, 'clip']]}, {**info(2), 'slots': [[13, 'StrafeI', 1, 'mace_guard']]}
        self.program = {'classes': {'Anakin': anakin, 'CinDrallig': cin, 'Mace': mace, 'Dooku': info(3)}, 'helpers': {}, 'sequences': [
            seq('FO_Cin', 'CinDrallig', 5, [way('ValorAtk1_Cin')]), seq('FO_Cin_GU', 'CinDrallig', 6, [way('ValorAtk1_Cin')]),
            seq(variants._LUNGE, 'Anakin', 718), seq(variants._KNEELING, 'CinDrallig', 668), seq(variants._SLASH, 'Dooku', 676),
            seq('SFL_Cin', 'CinDrallig', 9, [strong(1), strong(2)])]}
        # the strong strokes: Cin Drallig's and those of Anakin that the Chancellor gets instead
        press = lambda step, button, to: {'on': step, 'do': 'offer', 'input': ['call', '178070', ['button', button], 10], 'to': ['seq', to], 'blend': 4, 'start': 10}
        fury = {'on': 'frames', 'do': 'branch', 'to': ['seq', 'Fury_Attack_Whirlwind'], 'blend': 0, 'start': 0}
        after = {'SSO_Cin': 'SSL_Cin', 'SSO_Cin_GU': 'SSL_Cin', 'SSL_Cin': 'SSE_Cin', 'SSE_Cin': None}
        for number, (old, (owner, new)) in enumerate(variants._STRONG.items()):
            self.program['sequences'] += [
                seq(old, 'CinDrallig', 800 + number, [press(2, 'STRONG', after[old])] if after[old] else []),
                seq(new, owner, 900 + number, ([fury] if new.startswith('SSO') else []) + [press(0, 'FAST', 'Grab_Attempt')] +
                    ([press(2, 'FAST', 'other'), press(2, 'STRONG', 'other')] if after[old] else []) + [press(2, 'STUN', 'ForceLightning')] +
                    ([press(3, 'STRONG', 'other')] if after[old] else []))]
            cin['slots'].append([800 + number, old, 1, 'clip'])
        cin['subs'] = [{'from': 'SSO', 'to': 'SSO_Cin'}]
        cin['handlers']['StateManager'].append({'to': ['seq', 'SSO_Cin']})
        self.program['sequences'].append(seq('Cin_Dodge_Left', 'CinDrallig', 850, [press(1, 'STRONG', 'SSO_Cin')]))
        row = {'name': variants._LUNGE}
        self.tables = {'attack': {'anakin': {'rows': [row, {'name': 'x'}]}, 'cindrallig': {'rows': []}, 'dooku': {'rows': [{'name': variants._SLASH}]}},
                       'react': {'anakin': [{'moves': {variants._LUNGE: '3', 'x': '4'}, 'rules': [{'Move': '3,4'}, {'Move': '4'}, {'Move': '!'}]}],
                                 'dooku': [{'moves': {variants._SLASH: '6'}, 'rules': [{'Move': '6'}]}]}}
        for number, (owner, new) in enumerate(variants._STRONG.values()):
            self.tables['attack'][owner.lower()]['rows'].append({'name': new})
            if not new.endswith('_GU'):                                         # as in the game
                self.tables['react'][owner.lower()][0]['moves'][new] = str(20 + number)
        self.clips = {'clip': SimpleNamespace(hips={'Anakin': 1.0}), 'mace_guard': SimpleNamespace(hips={'Mace': 2.0})}

    def test_chancellor(self):
        before = copy.deepcopy(self.program)
        with mock.patch.object(variants, '_lightning', side_effect=lambda code: code):
            variants.add(self.program, self.tables, self.clips)
        self.assertEqual(self.program['classes'][variants.DARK_CIN]['index'], 4)
        self.assertEqual(self.program['classes'][variants.CHANCELLOR]['parent'], variants.DARK_CIN)
        ways = {c: [s['events'][0]['to'][1] for s in self.program['sequences'] if c in s['classes'] and s['events'] and s['name'].startswith(('FO_', 'SFL_'))]
                for c in self.program['classes']}
        self.assertEqual(ways[variants.CHANCELLOR], [variants._LUNGE] * 2 + [variants._SLASH])
        self.assertEqual(ways['CinDrallig'], ['ValorAtk1_Cin'] * 2 + [variants._KNEELING])          # nobody else changes
        self.assertEqual(ways[variants.DARK_CIN], ['ValorAtk1_Cin'] * 2 + [variants._KNEELING])
        his = [s for s in self.program['sequences'] if variants.CHANCELLOR in s['classes']]
        self.assertEqual([(e['to'][1], e['blend'], e['start']) for s in his if s['name'] == 'SFL_Cin' for e in s['events']], [(variants._SLASH, 3, 3)] * 2)
        self.assertNotIn(variants._KNEELING, [s['name'] for s in his] + [s[1] for s in self.program['classes'][variants.CHANCELLOR]['slots']])
        self.assertIn([668, variants._SLASH, 1, 'clip'], self.program['classes'][variants.CHANCELLOR]['slots'])
        self.assertEqual(self.program['classes']['CinDrallig'], before['classes']['CinDrallig'])
        self.assertEqual([s[3] for s in self.program['classes'][variants.CHANCELLOR]['slots'][:3]], ['clip', 'mace_guard', 'c'])       # stands, guards
        self.assertEqual([s[3] for s in self.program['classes'][variants.DARK_CIN]['slots']], ['c'] * 3 + ['clip'] * 5)
        self.assertEqual(self.clips['mace_guard'].hips[variants.CHANCELLOR], 2.0)
        self.assertEqual([len(s['rules']) for s in self.tables['react']['chancellor']], [2, 1, 1, 1, 0])
        self.assertEqual(self.tables['attack']['cindrallig']['rows'], [])

    def test_strong_strokes(self):
        before = copy.deepcopy([s['events'] for s in self.program['sequences'] if s['classes'][0] in ('Anakin', 'Dooku') and s['slot'] >= 900])
        with mock.patch.object(variants, '_lightning', side_effect=lambda code: code):
            variants.add(self.program, self.tables, self.clips)
        his = {s['name']: s for s in self.program['sequences'] if variants.CHANCELLOR in s['classes']}
        to = lambda name: [(e['on'], e['input'][2][1], e['to'][1]) for e in his[name]['events'] if e['do'] == 'offer']
        grab, stun = (0, 'FAST', 'Grab_Attempt'), (2, 'STUN', 'ForceLightning')
        first, guarded, second, third = (new for _, new in variants._STRONG.values())
        self.assertEqual(sorted(to(first)), sorted([grab, (2, 'STRONG', second), stun, (3, 'FAST', 'SFL_Cin'), (3, 'STRONG', second)]))
        self.assertEqual(sorted(to(guarded)), sorted([grab, (2, 'STRONG', second), stun, (3, 'STRONG', second)]))
        self.assertEqual(sorted(to(second)), sorted([grab, (1, 'STRONG', third), stun, (2, 'STRONG', third)]))
        self.assertEqual(sorted(to(third)), sorted([grab, stun]))
        for name in first, guarded, second, third:
            steps = [e['on'] for e in his[name]['events'] if isinstance(e['on'], int)]
            self.assertEqual(steps, sorted(steps))
        self.assertEqual([e['to'][1] for n in (first, guarded) for e in his[n]['events'] if e['do'] == 'branch'], ['ValorAtk2_Cin'] * 2)
        self.assertEqual(to('Cin_Dodge_Left'), [(1, 'STRONG', first)])
        self.assertEqual(self.program['classes'][variants.CHANCELLOR]['handlers']['StateManager'], [{'to': ['seq', first]}])
        self.assertFalse(set(variants._STRONG) & set(his))
        self.assertEqual([self.program['classes'][c]['subs'][0]['to'] for c in (variants.CHANCELLOR, 'CinDrallig')], [first, 'SSO_Cin'])
        self.assertEqual([s['events'] for s in self.program['sequences'] if s['classes'][0] in ('Anakin', 'Dooku') and s['slot'] >= 900], before)

    def test_dark_anakin(self):
        before = copy.deepcopy(self.program['classes']['Anakin'])
        with mock.patch.object(variants, '_lightning', side_effect=lambda code: code):
            variants.add(self.program, self.tables, self.clips)
        made = self.program['classes'][variants.DARK_ANAKIN]
        self.assertEqual((made['index'], made['parent']), (6, 'Anakin'))
        self.assertEqual(made['init'], [['set', variants._own('2DE'), 0], ['set', variants._own('2DD'), 1]])      # lightning, no stun
        self.assertEqual(self.program['classes']['Anakin'], before)
        self.assertIn(variants.DARK_ANAKIN, next(s for s in self.program['sequences'] if s['classes'][0] == 'Anakin')['classes'])

    def test_unread_parts_that_nobody_needs(self):
        from rots_core.xbe import dat
        self.assertEqual(dat.unread([('JDBrute, Dismemberment_Notify', 'x'), ('sequence FO_Cin', 'y')]), [('sequence FO_Cin', 'y')])

    def test_every_variant_has_a_fighter(self):
        from rots_core import port_target
        self.assertLessEqual({n.lower() for n in variants.VARIANTS}, set(port_target.fighters()))
