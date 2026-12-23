"""Checks of the program reader (rots_core/xbe) without any game file: small functions are assembled here byte by byte, read into code
lists, and carried out beside them. The last class reads the real program; it runs only when ROTS_GAME names the game's folder."""
import json
import os
import random
import struct
import sys
import tempfile
import types
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))

from rots_core.common import FormatError                                             # noqa: E402
from rots_core.xbe import classes, code, command, image, known, prove, reader, script  # noqa: E402
from rots_core.xbe import values as v                                                # noqa: E402
from rots_core.xbe.flow import Flow                                                  # noqa: E402
from rots_core.xbe.machine import Machine                                            # noqa: E402
from rots_core.xbe.x86 import Decoder                                                # noqa: E402

TEXT, DATA, WORDS = 0x12000, 0x600000, 0x5A0000             # where our program has its code, its variables and its constants
FRAME, COUNTER, SPEED, FLAG = 0x120, 0x200, 0x34, 0x77      # variables
PRESSED, HEALTH, RANDOM, DO, RUN, PLAIN, OFFER, EFFECT = range(0x18000, 0x18800, 0x100)      # functions

DICTIONARY = {
    'program': {'name': 'made up', 'md5': '', 'hash': 'none'},
    'functions': {
        '%X' % PRESSED: 'helper Pressed( ticks:int ) bool world V',
        '%X' % HEALTH: 'helper Health( ) float world V',
        '%X' % RANDOM: 'gameplay Random( most:int ) int asks V',
        '%X' % DO: 'gameplay Do( number:int speed:float ) - acts V',
        '%X' % RUN: 'gameplay Run( ) - runs V',
        '%X' % PLAIN: 'presentation Show( name:text ) - shows V',
        '%X' % OFFER: 'gameplay Offer( input:bool blend:int ) bool acts V',
        '%X' % EFFECT: 'presentation Effect( handle:handle name:text ) - shows V'},
    'values': {}, 'whole': {}, 'entered': {'ranges': [['12000', '17000']], 'except': []}, 'ignored': [],
    'variables': {'%X' % FRAME: 'i32 frame FRAME V', '%X' % COUNTER: 'i32 counter - V', '%X' % SPEED: 'f32 speed - V', '%X' % FLAG: 'u8 flag - U',
                  '10': 'i32 state STATE V'},
    'other sizes': {}, 'globals': {}, 'names': {}, 'facts': {}, 'playable': [], 'classes': {}}


# ------------------------------------------------------------------------------------------------------------------ assembler
class Code:
    """Instructions with labels, at an address."""

    def __init__(self, at=TEXT):
        self.at, self.data, self.labels, self.jumps = at, bytearray(), {}, []

    def __call__(self, text, *numbers):
        """text: bytes in hexadecimal; the numbers follow as 32 bits each."""
        self.data += bytes.fromhex(text) + b''.join(struct.pack('<I', number & 0xFFFFFFFF) for number in numbers)

    def label(self, name):
        self.labels[name] = len(self.data)

    def jump(self, text, name):
        """A jump with a distance of 32 bits."""
        self(text, 0)
        self.jumps.append((len(self.data), name))

    def call(self, target, *arguments):
        """arguments: whole numbers, floats, or the text 'eax'."""
        for value in reversed(arguments):
            if value == 'eax':
                self('50')
            else:
                self('68', struct.unpack('<I', struct.pack('<f', value))[0] if isinstance(value, float) else value)
        self('E8', target - (self.at + len(self.data) + 5))
        if arguments:
            self('83C4%02X' % (4 * len(arguments)))                 # add esp, ...

    def done(self):
        for end, name in self.jumps:
            struct.pack_into('<i', self.data, end - 4, self.labels[name] - end)
        return bytes(self.data)


def begin(code):
    code('56')                                                      # push esi
    code('8B742408')                                                # mov esi, [esp+8]     the instance


def end(code):
    code('5E33C0C3')                                                # pop esi; xor eax, eax; ret


JE, JNE, JL, JGE, JMP = '0F84', '0F85', '0F8C', '0F8D', 'E9'


def compare(code, offset, number):
    code('81BE', offset, number)                                    # cmp dword [esi+offset], number


# ------------------------------------------------------------------------------------------------------------- made-up program
def xbe(sections, title=b'title'):
    """A program file. sections: [(name, address, size, bytes)]"""
    names, base = b''.join(name.encode() + b'\0' for name, _, _, _ in sections), 0x10000
    table, strings = 0x200, 0x200 + 0x38 * len(sections)
    head = bytearray(strings + len(names))
    head[:4], head[0x180:0x180 + len(title)] = b'XBEH', title
    struct.pack_into('<2I', head, 0x104, base, len(head))
    struct.pack_into('<2I', head, 0x11C, len(sections), base + table)
    head[strings:] = names
    body, name_at = b'', 0
    for number, (name, address, size, content) in enumerate(sections):
        struct.pack_into('<6I', head, table + 0x38 * number, 6, address, size, len(head) + len(body), len(content), base + strings + name_at)
        body, name_at = body + content, name_at + len(name) + 1
    return bytes(head) + body


def program_of(functions, words=b''):
    """functions: {address: bytes}"""
    text = bytearray(b'\xCC' * 0x7000)
    for address, body in functions.items():
        text[address - TEXT:address - TEXT + len(body)] = body
    for address in (PRESSED, HEALTH, RANDOM, DO, RUN, PLAIN, OFFER, EFFECT):
        text[address - TEXT] = 0xC3                                 # never carried out: the dictionary answers
    return image.Program(xbe([('.text', TEXT, len(text), bytes(text)), ('.rdata', WORDS, 0x1000, words), ('.data', DATA, 0x250000, b'')]))


class Reading:
    """Reads functions of a made-up program."""

    def __init__(self, functions, words=b'', dictionary=DICTIONARY):
        self.program = program_of(functions, words)
        self.decode = Decoder(self.program.memory)
        self.known = known.Known(dictionary, self.program, self.decode)
        world = script.ScriptWorld(self.program, self.known, set(functions) | set(self.known.lines))
        self.declared = types.SimpleNamespace(
            name='Nobody', memory=bytes(script.OBJECT_SIZE), limbs=[], handlers={}, by_handle={},
            sequences=[types.SimpleNamespace(name=name, place=None, function=0, events=[]) for name in ('Stand', 'Walk')])
        world.layout = classes.Layout(self.declared)
        flow = Flow(Machine(self.decode, world), world)
        self.code = classes.CodeReader(flow, world, code.Writer(self.program, self.known))

    def read(self, address=TEXT, event='frames'):
        return self.code.read('test', address, event)

    def bench(self):
        return prove.Bench(self.program, self.decode, self.known, self.declared, [], {}, lambda name: (1.0, 30))

    def proof(self, items, runs=20, address=TEXT):
        prover = prove.Prover(self.bench(), runs)
        prover.prove('test', items, address, 'frames')
        return prover


def read(write, words=b''):
    """(Reading, items) of one function; write( code ) writes its body."""
    made = Code()
    begin(made)
    write(made)
    end(made)
    reading = Reading({TEXT: made.done()}, words)
    return reading, reading.read()


def plain(items):
    """Without the addresses."""
    return [{key: value for key, value in item.items() if key != 'at'} for item in items]


def var(offset):
    return ['var', 'own', '%X' % offset]


# ---------------------------------------------------------------------------------------------------------------------- tests
class TestProgram(unittest.TestCase):
    def test_sections_and_hash(self):
        first = image.Program(xbe([('.text', TEXT, 0x100, b'\xC3'), ('.data', DATA, 0x100, b'abc')]))
        self.assertEqual(first.memory[TEXT], 0xC3)
        self.assertEqual(first.memory[DATA:DATA + 4], b'abc\0')
        other_title = image.Program(xbe([('.text', TEXT, 0x100, b'\xC3'), ('.data', DATA, 0x100, b'abc')], b'other'))
        other_code = image.Program(xbe([('.text', TEXT, 0x100, b'\xCC'), ('.data', DATA, 0x100, b'abc')]))
        self.assertEqual(first.hash(), other_title.hash())
        self.assertNotEqual(first.hash(), other_code.hash())

    def test_damaged(self):
        good = xbe([('.text', TEXT, 0x100, b'\xC3')])
        for bad in (b'', b'MZ' + good[2:], good[:0x210], good[:0x11C] + struct.pack('<I', 5000) + good[0x120:]):
            with self.assertRaises(FormatError):
                image.Program(bad)

    def test_unknown_program_is_refused(self):
        with tempfile.TemporaryDirectory() as folder:
            path = os.path.join(folder, 'default.xbe')
            with open(path, 'wb') as file:
                file.write(xbe([('.text', TEXT, 0x100, b'\xC3'), ('.data', DATA, 0x100, b'')]))
            game = types.SimpleNamespace(program=path, names=lambda pattern: [])
            options = types.SimpleNamespace(classes=[], all_code=False, prove=0)
            with self.assertRaises(FormatError) as caught:
                command.run(game, options, folder)
            self.assertIn('is not a program I know', str(caught.exception))
            self.assertEqual(os.listdir(folder), ['default.xbe'])

    def test_dictionary_lines(self):
        for bad in ('gameplay Do( number:int ) - acts', 'strange Do( ) - acts V', 'gameplay Do( a:number ) - acts V', 'gameplay Do( ) - sleeps V'):
            with self.assertRaises(FormatError):
                known.Function(DO, bad, 0)
        line = known.Function(DO, 'gameplay Do( _ to:seq at:place* ) who acts I', 8)
        self.assertEqual(line.arguments, [None, ('to', 'seq', False), ('at', 'place', True)])
        self.assertEqual((line.returns, line.pure, line.removed), ('who', False, 8))


class TestValues(unittest.TestCase):
    def test_a_choice_of_numbers_is_no_yes_or_no(self):
        inner = v.phi(1, (0, 2))
        self.assertEqual((inner.kind, v.phi(2, (inner, 0)).kind), ('c', 'c'))
        self.assertNotIsInstance(v.compare('==', v.phi(2, (inner, 0)), 2), bool)
        self.assertEqual(v.phi(2, (v.phi(1, (0, 1)), 1)).kind, 'b')

    def test_calculating_with_a_choice(self):
        choice = v.phi(1, (90.0, 270.0))
        self.assertIs(v.float_op('-', choice, 100.0), v.phi(1, (-10.0, 170.0)))
        self.assertIs(v.compare('>f', choice, 300.0), False)
        self.assertEqual(v.compare('>f', choice, 100.0).args, (1, (False, True)))

    def test_a_condition_that_is_already_decided(self):
        question = v.node('call', PRESSED, (1,), 0, kind='b', bits=1)
        inner = v.choose(question, 3, 4)
        self.assertIs(v.choose(question, inner, 5), v.choose(question, 3, 5))
        self.assertIs(v.choose(v.opposite(question), inner, 5), v.choose(question, 5, 4))


class TestSteps(unittest.TestCase):
    def test_forms(self):
        self.assertEqual(reader.step('7'), {'text': '7', 'kind': 'range', 'first': 7, 'last': 7})
        self.assertEqual(reader.step('-1..last-3'), {'text': '-1..last-3', 'kind': 'range', 'first': 0, 'last': 'last-3'})
        self.assertEqual(reader.step('9..23 var')['kind'], 'var')
        self.assertEqual(reader.step('5 rep 12'), {'text': '5 rep 12', 'kind': 'repeat', 'first': 5, 'last': 5, 'ticks': 12})
        self.assertEqual(reader.step('5[4]9'), {'text': '5[4]9', 'kind': 'tween', 'first': 5, 'last': 9, 'ticks': 4})

    def test_unknown_form(self):
        for bad in ('', 'x', '1...3', '1..2 loop'):
            with self.assertRaises(FormatError):
                reader.step(bad)


class TestLists(unittest.TestCase):
    def test_a_condition_goes_to_the_call(self):
        def write(code):
            compare(code, FRAME, 12)
            code.jump(JNE, 'end')
            code.call(DO, 3, 1.5)
            code.label('end')
        reading, items = read(write)
        self.assertEqual(plain(items), [{'do': 'call', 'fn': '%X' % DO, 'args': [3, 1.5], 'if': ['==', var(FRAME), 12]}])
        self.assertEqual(reading.code.problems, [])

    def test_all_conditions_on_the_way_are_kept(self):
        def write(code):
            compare(code, FRAME, 12)
            code.jump(JL, 'end')
            code.call(PRESSED, 5)
            code('84C0')                                            # test al, al
            code.jump(JE, 'end')
            code.call(DO, 3, 1.5)
            code.label('end')
        _, items = read(write)
        self.assertEqual(plain(items)[0]['if'], ['and', ['>=', var(FRAME), 12], ['call', '%X' % PRESSED, 5]])

    def test_order_of_the_code(self):
        def write(code):
            code('C786', COUNTER, 1)                                # mov dword [esi+COUNTER], 1
            code.call(DO, 1, 0.5)
            code('C786', COUNTER, 2)
            code.call(DO, 2, 0.5)
        _, items = read(write)
        self.assertEqual([item['do'] for item in items], ['store', 'call', 'store', 'call'])
        self.assertEqual([item['at'] for item in items], sorted(item['at'] for item in items))

    def test_a_value_read_before_it_changes(self):
        def write(code):
            code('578BBE', FRAME)                                   # push edi; mov edi, [esi+FRAME]
            code.call(RUN)
            code('83FF07')                                          # cmp edi, 7
            code.jump(JNE, 'end')
            code.call(DO, 1, 0.5)
            code.label('end')
            code('5F')
        reading, items = read(write)
        self.assertEqual(plain(items)[0], {'do': 'let', 't': 0, 'val': var(FRAME)})
        self.assertEqual(plain(items)[2]['if'], ['==', ['t', 0], 7])
        self.assertEqual(reading.proof(items).failures, [])

    def test_an_answer_is_asked_once(self):
        def write(code):
            code.call(RANDOM, 9)
            code('83F803')                                          # cmp eax, 3
            code.jump(JNE, 'end')
            code.call(DO, 1, 0.5)
            code.label('end')
        _, items = read(write)
        self.assertEqual(plain(items), [{'do': 'call', 'fn': '%X' % RANDOM, 't': 0, 'args': [9]},
                                        {'do': 'call', 'fn': '%X' % DO, 'args': [1, 0.5], 'if': ['==', ['t', 0], 3]}])

    def test_the_answer_of_a_link(self):
        def write(code):
            code.call(PRESSED, 1)
            code('0FB6C0')                                          # movzx eax, al
            code.call(OFFER, 'eax', 4)
            code('84C0')
            code.jump(JE, 'end')
            code.call(DO, 1, 0.5)
            code.label('end')
        reading, items = read(write)
        self.assertEqual(plain(items), [{'do': 'offer', 'fn': '%X' % OFFER, 't': 0, 'input': ['call', '%X' % PRESSED, 1], 'blend': 4},
                                        {'do': 'call', 'fn': '%X' % DO, 'args': [1, 0.5], 'if': ['t', 0]}])
        self.assertEqual(reading.proof(items).failures, [])

    def test_an_answer_that_the_dictionary_does_not_have(self):
        def write(code):
            code.call(DO, 1, 0.5)
            code('84C0')
            code.jump(JE, 'end')
            code.call(DO, 2, 0.5)
            code.label('end')
        reading, items = read(write)
        self.assertIn('unknown', [item['do'] for item in items])
        self.assertIn('answer of Do', reading.code.problems[0][1])
        self.assertTrue(reading.proof(items[:1]).failures)          # the proof sees it as well

    def test_two_ways_with_two_values(self):
        def write(code):
            compare(code, FRAME, 5)
            code('B8', 10)                                          # mov eax, 10
            code.jump(JL, 'join')
            code('B8', 20)
            code.label('join')
            code('6800000040' + '50')                               # push 2.0; push eax
            code('E8', DO - (code.at + len(code.data) + 5))
            code('83C408')
        reading, items = read(write)
        self.assertEqual(plain(items)[0]['args'], [['?', ['<', var(FRAME), 5], 10, 20], 2.0])
        self.assertEqual(reading.proof(items).failures, [])

    def test_jump_table(self):
        table = WORDS + 0x100
        made = Code()
        begin(made)
        made('8B86', FRAME)                                         # mov eax, [esi+FRAME]
        made('83F802')                                              # cmp eax, 2
        made.jump('0F87', 'end')                                    # ja
        made('FF2485', table)                                       # jmp [eax*4+table]
        for number in range(3):
            made.label('case%d' % number)
            made.call(DO, 100 + number, 1.0)
            made.jump(JMP, 'end')
        made.label('end')
        end(made)
        body = made.done()
        words = bytes(0x100) + struct.pack('<3I', *(TEXT + made.labels['case%d' % number] for number in range(3)))
        reading = Reading({TEXT: body}, words)
        items = reading.read()
        calls = [item for item in items if item['do'] == 'call']
        self.assertEqual(sorted(item['args'][0] for item in calls), [100, 101, 102])
        proof = reading.proof(items, 40)
        self.assertEqual((proof.failures, proof.missed), ([], []))

    def test_a_function_called_by_the_script(self):
        inner, outer = Code(TEXT + 0x800), Code()
        begin(inner)
        compare(inner, COUNTER, 0)
        inner.jump(JE, 'end')
        inner.call(DO, 7, 1.0)
        inner.label('end')
        end(inner)
        begin(outer)
        outer('56')                                                 # push esi
        outer('E8', inner.at - (outer.at + len(outer.data) + 5))
        outer('83C404')
        end(outer)
        items = Reading({TEXT: outer.done(), inner.at: inner.done()}).read()
        self.assertEqual(plain(items)[0]['if'], ['!=', var(COUNTER), 0])
        self.assertEqual(len(items[0]['at']), 2)                    # the call in the outer function, then the one in the inner

    def test_texts_and_floats(self):
        def write(code):
            code('F30F1086', SPEED)                                 # movss xmm0, [esi+SPEED]
            code('F30F5805', WORDS)                                 # addss xmm0, [WORDS]
            code('F30F1186', SPEED)                                 # movss [esi+SPEED], xmm0
            code.call(PLAIN, WORDS + 0x10)
        _, items = read(write, struct.pack('<f', 0.25).ljust(16, b'\0') + b'a name\0')
        self.assertEqual(plain(items), [{'do': 'store', 'var': var(SPEED), 'val': ['+', var(SPEED), 0.25]},
                                        {'do': 'call', 'fn': '%X' % PLAIN, 'args': [['text', 'a name']]}])

    def test_effects_that_run_on(self):
        def write(code):
            code.call(EFFECT, 0x0, WORDS + 0x10)                    # kept by nobody
            code('68', WORDS + 0x10)                                # push the name
            code('8D86', COUNTER)                                   # lea eax, [esi+COUNTER]
            code('50')                                              # push eax: the variable that keeps the effect
            code('E8', EFFECT - (code.at + len(code.data) + 5))
            code('83C408')
        reading, items = read(write, bytes(16) + b'sparks\0')
        self.assertEqual([item['args'] for item in plain(items)], [[0, ['text', 'sparks']], [COUNTER, ['text', 'sparks']]])
        self.assertEqual(reading.proof(items).failures, [])
        self.assertTrue(reading.proof([items[0], {**items[1], 'args': [0, ['text', 'sparks']]}]).failures)

    def test_a_local_variable_that_nobody_set(self):
        def write(code):
            code('83EC08')                                          # sub esp, 8
            compare(code, FRAME, 5)
            code.jump(JL, 'join')
            code('C7042403000000')                                  # mov dword [esp], 3
            code.label('join')
            code('8B0424')                                          # mov eax, [esp]
            code('680000803F' + '50')
            code('E8', DO - (code.at + len(code.data) + 5))
            code('83C410')
        reading, items = read(write)
        self.assertEqual(plain(items)[0]['args'][0], ['?', ['<', var(FRAME), 5], 0, 3])
        self.assertEqual(reading.code.unset, ['test'])
        self.assertEqual(reading.proof(items).failures, [])

    def test_a_loop_that_counts_with_a_choice(self):
        def write(code):
            code('83EC04')                                          # sub esp, 4
            code('C70424', 0x42B40000)                              # mov dword [esp], 90.0
            compare(code, FRAME, 5)
            code.jump(JL, 'begin')
            code('C70424', 0x43870000)                              # mov dword [esp], 270.0
            code.label('begin')
            code('F30F100424')                                      # movss xmm0, [esp]
            code.label('loop')
            code('0F2F05', WORDS)                                   # comiss xmm0, [WORDS]
            code.jump('0F86', 'done')                               # jbe
            code('F30F5C05', WORDS)                                 # subss xmm0, [WORDS]
            code.jump(JMP, 'loop')
            code.label('done')
            code('F30F110424' + 'FF3424')                           # movss [esp], xmm0; push [esp]
            code('68', 1)
            code('E8', DO - (code.at + len(code.data) + 5))
            code('83C40C')
        reading, items = read(write, struct.pack('<f', 100))
        self.assertEqual(plain(items), [{'do': 'call', 'fn': '%X' % DO, 'args': [1, ['?', ['<', var(FRAME), 5], 90.0, 70.0]]}])
        self.assertEqual(reading.proof(items).failures, [])

    def test_a_local_variable_of_two_sizes(self):
        def write(code):
            code('83EC04')                                          # sub esp, 4
            compare(code, FRAME, 5)
            code.jump(JL, 'small')
            code('C70424', 3)                                       # mov dword [esp], 3
            code.jump(JMP, 'join')
            code.label('small')
            code('C6042404')                                        # mov byte [esp], 4
            code.label('join')
            code('0FB60424')                                        # movzx eax, byte [esp]
            code('680000803F' + '50')
            code('E8', DO - (code.at + len(code.data) + 5))
            code('83C40C')
        reading, items = read(write)
        self.assertEqual(plain(items)[0]['args'][0], ['?', ['<', var(FRAME), 5], 4, 3])
        self.assertEqual(reading.code.unset, [])
        self.assertEqual(reading.proof(items).failures, [])

    def test_leftovers_of_a_call_are_no_local_variable(self):
        def write(code):
            code.call(DO, 7, 1.0)
            code('83EC08')                                          # sub esp, 8: where the arguments were
            code('8B0424')                                          # mov eax, [esp]
            code('680000803F' + '50')
            code('E8', DO - (code.at + len(code.data) + 5))
            code('83C410')
        reading, items = read(write)
        self.assertEqual([item['do'] for item in items], ['call', 'unknown'])
        self.assertIn('never written', reading.code.problems[0][1])

    def test_what_cannot_be_read_is_said(self):
        made = Code()
        begin(made)
        made.call(0x13000 + 0x5000 - 0x800)                         # a function that is neither in the dictionary nor among the scripts
        end(made)
        reading = Reading({TEXT: made.done()})
        items = reading.read()
        self.assertEqual(items[-1]['do'], 'unknown')
        self.assertTrue(reading.code.problems)

    def test_temporaries_are_shared(self):
        items = [{'do': 'let', 't': 0, 'val': 1}, {'do': 'call', 'args': [['t', 0]]}, {'do': 'let', 't': 1, 'val': 2}, {'do': 'let', 't': 2, 'val': 2.0},
                 {'do': 'call', 'args': [['t', 1], ['t', 2]]}]
        shared = code._share_temporaries(items, {0: 'int', 1: 'int', 2: 'float'})
        self.assertEqual([item['t'] for item in shared if 't' in item], [0, 0, 1])
        self.assertEqual(shared[-1]['args'], [['t', 0], ['t', 1]])


class TestRandomPrograms(unittest.TestCase):
    """Functions that chance has put together: the list has to do the same as the code, whatever the variables are."""

    def _statement(self, code, chance, depth):
        kind = chance.randrange(12 if depth else 7)
        if kind == 0:
            code.call(DO, chance.randrange(100), float(chance.randrange(4)))
        elif kind == 1:
            code('C786', chance.choice((COUNTER, FRAME)), chance.randrange(4))
        elif kind == 2:
            code('8B86', FRAME)                                     # counter = frame + n
            code('05', chance.randrange(5))
            code('8986', COUNTER)
        elif kind == 3:
            code.call(RUN)
        elif kind == 4:
            code('8BBE', chance.choice((COUNTER, FRAME)))           # edi = a variable, for the comparison with edi below
        elif kind == 5:
            code('C74424%02X' % chance.choice((0, 4)), chance.randrange(3))                         # a local variable, 4 bytes
        elif kind == 6:
            code('C64424%02X%02X' % (chance.choice((0, 4)), chance.randrange(3)))                   # the same as 1 byte
        else:
            self._branch(code, chance, depth, kind)

    def _branch(self, code, chance, depth, kind):
        self.labels += 1
        other, after = 'else%d' % self.labels, 'after%d' % self.labels
        if kind == 7:
            compare(code, chance.choice((COUNTER, FRAME)), chance.randrange(4))
        elif kind == 8:
            code('83FF%02X' % chance.randrange(4))                  # cmp edi, n
        elif kind == 9:
            code('807C24%02X%02X' % (chance.choice((0, 4)), chance.randrange(3)))                   # cmp byte [esp+n], m
        elif kind == 10:
            code.call(PRESSED, chance.randrange(3))
            code('84C0')
        else:
            code.call(RANDOM, 3)
            code('83F801')
        code.jump(chance.choice((JE, JNE) if kind in (9, 10) else (JE, JNE, JL, JGE)), other)
        self._block(code, chance, depth - 1)
        if chance.random() < 0.15:
            code.jump(JMP, 'end')
        elif chance.random() < 0.5:
            code.jump(JMP, after)
        code.label(other)                                           # without the jump the first way runs into the second
        self._block(code, chance, depth - 1)
        code.label(after)

    def _block(self, code, chance, depth):
        for _ in range(chance.randrange(1, 4)):
            self._statement(code, chance, depth)

    def _function(self, seed):
        chance, made, self.labels = random.Random(seed), Code(), 0
        begin(made)
        made('57BF', 0)                                             # push edi; mov edi, 0
        made('83EC08')                                              # sub esp, 8: two local variables, the second is not always set
        made('C7042400000000')                                      # mov dword [esp], 0
        compare(made, FRAME, 1)
        made.jump(JE, 'unset')
        made('C644240402')                                          # mov byte [esp+4], 2
        made.label('unset')
        for _ in range(3):
            self._block(made, chance, 3)
        made.label('end')
        made('83C4085F')                                            # add esp, 8; pop edi
        end(made)
        return made.done()

    def test_the_list_does_the_same(self):
        for seed in range(60):
            with self.subTest(seed=seed):
                reading = Reading({TEXT: self._function(seed)})
                items = reading.read()
                self.assertEqual(reading.code.problems, [])
                proof = reading.proof(items, 12)
                self.assertEqual(proof.failures, [])
                self.assertGreater(proof.reached, 0)

    def test_a_wrong_list_is_found(self):
        def write(code):
            compare(code, FRAME, 2)
            code.jump(JNE, 'end')
            code.call(DO, 3, 1.5)
            code.label('end')
        reading, items = read(write)
        self.assertEqual(reading.proof(items).failures, [])
        for change in ({'if': ['!=', var(FRAME), 2]}, {'args': [4, 1.5]}, {'args': [3, 1.0]}):
            self.assertTrue(reading.proof([{**items[0], **change}]).failures)
        self.assertTrue(reading.proof([]).failures)


class TestResult(unittest.TestCase):
    RESULT = {'schema': 1, 'program': {'md5': '0', 'file': 'default.xbe'},
              'sequences': [{'name': 'Stand', 'classes': ['Nobody'], 'events': [
                  {'on': 'frames', 'do': 'offer', 'fn': '1', 'to': ['seq', 'Walk']}, {'on': 'frames', 'do': 'jump', 'to': 'L1'},
                  {'on': 0, 'do': 'store', 'var': var(COUNTER), 'val': 1}, {'on': 0, 'do': 'label', 'name': 'L1'}]}],
              'vars': {}, 'functions': {},
              'classes': {'Nobody': {'playable': True, 'slots': [[1, 'Stand', '0', 'clip']], 'states': [], 'subs': [], 'handlers': {}, 'walls': []}}}

    def test_text_and_counts(self):
        text = reader.text_of(self.RESULT)
        self.assertEqual(json.loads(text), self.RESULT)
        of_class, whole = reader.counts(self.RESULT)
        self.assertEqual((whole['sequences'], whole['links'], whole['events'], whole['control'], whole['incomplete']), (1, 1, 1, 2, 0))
        self.assertEqual((of_class['Nobody']['slots'], of_class['Nobody']['links']), (1, 1))
        self.assertTrue(command.report(self.RESULT, []))

    def test_items_and_nodes(self):
        self.assertEqual(len(list(reader.items(self.RESULT['sequences']))), 4)
        self.assertIn(var(COUNTER), list(reader.nodes(self.RESULT)))


@unittest.skipUnless(os.environ.get('ROTS_GAME'), 'ROTS_GAME is not set')
class TestRealProgram(unittest.TestCase):
    """One class of the real program: complete, nothing unknown, and every tenth sequence proved."""

    def test_one_class(self):
        from rots_core.game import Game
        with Game(os.environ['ROTS_GAME'], os.environ.get('ROTS_CACHE')) as game, open(game.program, 'rb') as file:
            work = reader.Reader(image.Program(file.read(), game.program), frames_of=command.clip_ticks(game))
            result = work.read(['Yoda'])
        self.assertEqual(work.problems, [])
        of_class, whole = reader.counts(result)
        self.assertEqual(set(of_class), {'Yoda'})
        self.assertEqual((of_class['Yoda']['slots'], of_class['Yoda']['handlers'], of_class['Yoda']['states']), (666, 19, 6))
        self.assertEqual((whole['incomplete'], whole['unknown']), (0, 0))
        proof = prove.prove_class(work, result, 'Yoda', 4, (0, 10))
        self.assertEqual(proof.failures, [])
        with self.assertRaises(FormatError):
            work.read(['Nobody'])


if __name__ == '__main__':
    unittest.main()
