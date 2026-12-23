"""Runs the original code of a pass and the code list made from it side by side, on the same variables and with the same answers of
the engine, and compares what both do: every call with its arguments and every store, in their order.

The two sides share nothing but the dictionary. The original runs on known numbers in a copy of its memory (flat.py), where each
function of the dictionary is answered by us. The list is carried out here by its own small interpreter. The variables and answers
are random, but drawn mostly from the numbers that the list compares them with, so that all its ways are taken after a few runs."""
import collections
import math
import random
import struct

from . import script
from .classes import STATE_PARTS
from .flat import FlatMachine
from .known import FORMATS, HANDLE, SIZES
from .machine import ECX, ESP, STACK, Stuck
from .setup import give_services
from .values import bits_float, float_bits, known, signed

STATE_VARIABLE, FRAME = 0x10, 0x120
FIRST_BUTTON_NUMBER = 4                                 # 0 to 3 are the directions of the stick
IS_PLAYING, TARGET, ATTACHMENT, HASH_NAME, HASH_NAME_THIS = 0x1729B0, 0x172D20, 0x176B40, 0x222FA0, 0x222F10
MATHEMATICS = {7: math.sin, 8: math.cos, 9: math.sqrt}     # instructions of the processor, not functions of the game
RUNS_STATE = {0x14: 4, 0x18: 5, 0x1C: 6}
MOST_STEPS = 200000
NO_ANSWER = 0x7E577E57                                  # of functions that have none in the dictionary: code that uses it shows itself


class Different(Exception):
    """The two sides do not do the same."""


# --------------------------------------------------------------------------------------------------------- one run, both sides
class Chance:
    """Everything random of one run. The same question gets the same answer, whichever side asks."""

    def __init__(self, name, hints, names, partner, states, compared=()):
        self.name, self.hints, self.names, self.partner, self.states = name, hints, names, partner, states
        self.anywhere = {kind: sorted(one for one in compared if isinstance(one, kind)) for kind in (int, float)}
        self.running = self._from('running').choice(names)

        self._variables = {}

    def _from(self, *question):
        return random.Random('%s %r' % (self.name, question))

    def number(self, key, kind, *question):
        """A value of this kind. key: what the list compares it under."""
        return self._pick(self._from(key, *question), key, kind)

    def _pick(self, chance, key, kind):
        hints = self.hints.get(key, ())
        if kind == 'bool':
            return chance.random() < 0.5
        if kind == 'who':
            return chance.choice((-1, 0, 1))
        if kind == 'seq':
            return chance.choice([hint for hint in hints if isinstance(hint, str)] or self.names)
        numbers = [hint for hint in hints if not isinstance(hint, str)]
        if chance.random() < 0.2:
            numbers = self.anywhere[int if kind == 'int' else float] or numbers
        if numbers and chance.random() < 0.8:
            value = chance.choice(numbers)
            if kind == 'int':
                value += chance.choice((0, 0, 1, -1))
            else:                                       # 0.3 is not exactly the same number in both sides, 0.5 is
                value += chance.choice((0.0 if value * 1024 % 1 == 0 else 0.001, 0.5, -0.5, 20.0, -20.0))
        elif kind == 'int':
            value = chance.choice((0, 0, 1, 1, 2, 3, chance.randrange(80)))
        else:
            value = chance.choice((0.0, 1.0, chance.uniform(-180, 180), chance.uniform(0, 1500)))
        return signed(int(value) & 0xFFFFFFFF) if kind == 'int' else to_float32(value)

    def variables(self, lines, used, version):
        """[(who, offset, value)]: at the beginning (version 0) all, later those that a call into other scripts may have changed."""
        if version not in self._variables:
            chance = self._from('variables', version)
            self._variables[version] = [(who, offset, self._variable(chance, offset, lines[offset][0])) for who in ('own', 'partner')
                                        for offset in used if version == 0 or chance.random() < 0.3]
        return self._variables[version]

    def _variable(self, chance, offset, kind):
        if offset == STATE_VARIABLE:
            return chance.randrange(len(self.states) or 1)
        value = self._pick(chance, '%X' % offset, {'f32': 'float', 'who': 'who'}.get(kind, 'int'))
        if kind in ('u8', 'i8', 'u16', 'i16'):
            return struct.unpack('<' + FORMATS[kind], struct.pack('<i', value)[:SIZES[kind]])[0]
        return value

    def answer(self, address, kind, arguments, version, running):
        if address == 3:
            return None                                 # the side knows its state
        if address == IS_PLAYING:
            return arguments[0] == running
        if address == script.PARTNER_INSTANCE:
            return 0 if self.partner else -1
        return self.number('%X' % address, kind, [_rounded(value) for value in arguments], version)


def to_float32(value):
    try:
        return struct.unpack('<f', struct.pack('<f', value))[0]
    except OverflowError:
        return math.copysign(math.inf, value)


def _rounded(value):
    if isinstance(value, float):
        return float('%.4g' % value) + 0.0
    return [_rounded(part) for part in value] if isinstance(value, (list, tuple)) else value


class Side:
    """What both sides have in common: the record of what was done, and the answers."""

    def __init__(self, functions, variables, chance, used):
        self.functions, self.variables, self.chance, self.used = functions, variables, chance, used
        self.log, self.version, self.calls, self.running = [], 0, 0, chance.running

    def first_values(self):
        for who, offset, value in self.chance.variables(self.variables, self.used, 0):
            self.put(who, offset, value)

    def ask(self, address, arguments):
        """A pure function."""
        function = self.functions(address)
        if address == 3:
            return self.chance.states[self.get('own', STATE_VARIABLE)]
        return self.chance.answer(address, function.returns, arguments, self.version if function.effect == 'world' else 0,
                                  self.running)

    def act(self, address, arguments):
        """Any other one: into the record, then its consequences."""
        function = self.functions(address)
        self.log.append(('%X' % address, list(arguments)))
        self.calls += 1
        if function.effect in ('acts', 'runs'):
            self.version += 1
            for who, offset, value in self.chance.variables(self.variables, self.used, self.version):
                if who == 'partner' or function.effect == 'runs':
                    self.put(who, offset, value)
        if function.effect == 'runs':
            self.running = self.chance.number('running', 'seq', self.version)
        if function.value is not None:
            return function.value
        return self.chance.answer(address, function.returns, arguments, -self.calls, None) if function.returns else None

    def store(self, who, offset, value):
        self.log.append(('store', [who, '%X' % offset, value]))


# ----------------------------------------------------------------------------------------------------------------- the original
class CleanStack(FlatMachine):
    """Notes the constants that are compared with something: numbers worth trying.

    A few functions read local variables that they have not set on this way (all of them only when the computer plays). The real
    machine finds there whatever an earlier call has left; the list has 0, so we have it too."""

    def __init__(self, program, decode):
        super().__init__(program, decode)
        self.compared, self._noted = set(), set()

    def step(self, instruction):
        op, top = instruction.op, self.registers[ESP]
        if op in ('cmp', 'sse') and instruction.at not in self._noted:
            self._note(instruction)
        following = super().step(instruction)
        if op == 'sub' and instruction.x == ('r', ESP):
            now = self.registers[ESP]
            self.memory[now:top] = bytes(top - now)
        return following

    def _note(self, instruction):
        self._noted.add(instruction.at)
        if instruction.op == 'cmp':
            if instruction.y[0] == 'i':
                self.compared.add(signed(instruction.y[1]))
        elif instruction.z[0] == 'm' and instruction.z[1:3] == (None, None):
            self.compared.add(self.values(instruction.z[4], 'f')[0])


class Original(Side):
    """machine: a FlatMachine, or anything that can do the same."""

    def __init__(self, bench, machine, chance, used):
        super().__init__(bench.known.function, bench.known.variables, chance, used)
        self.bench, self.machine, self.places = bench, machine, bench.places
        self.vectors = {}
        machine.side = self

    def put(self, who, offset, value):
        at, _ = self.bench.place_of(offset)
        kind = self.variables[offset][0]
        raw = struct.pack('<' + FORMATS[kind], value + 1 if kind == 'who' else value)
        start = self.places[who] + at
        self.machine.memory[start:start + len(raw)] = raw

    def get(self, who, offset):
        at, _ = self.bench.place_of(offset)
        kind = self.variables[offset][0]
        value, = struct.unpack_from('<' + FORMATS[kind], self.machine.memory, self.places[who] + at)
        return value - 1 if kind == 'who' else value

    def written(self, who, at, size):
        offset = self.bench.known.own_offset(at, size)
        if offset not in self.variables or SIZES[self.variables[offset][0]] != size:
            raise Different('the original writes %d bytes to %X' % (size, at))
        self.store(who, offset, self.get(who, offset))

    # reading arguments and giving results as the program has them

    def argument(self, number, kind, pointer):
        machine, value = self.machine, self.machine.argument(number)
        if pointer == HANDLE:
            place = value - self.bench.places['own']
            return place if 0 <= place < script.INSTANCE_SIZE else 0
        if kind == 'dir':
            return self.vectors.get(value, signed(value))
        if kind in ('place', 'angles', 'vec'):
            return self._structure(value, kind)
        if pointer:
            value, = machine.values(value, 'I')
        if kind == 'float':
            return bits_float(value)
        if kind == 'bool':
            return bool(value & 0xFF)
        if kind == 'who':
            return self.chance_target() if value == 0xFFFFFFFF else signed(value) - 1
        if kind in ('text', 'attack', 'window'):
            if not value:
                return ''
            text = self.bench.known.text(value)         # or an object on the stack that has just got its name
            return self.bench.meanings.get(machine.values(value, 'I')[0]) if text is None else text
        if kind in ('seq', 'button', 'limb', 'bone'):
            return self.bench.meanings.get(value, '%s %X' % (kind, value))
        return signed(value)

    def chance_target(self):
        return self.ask(TARGET, ())

    def _structure(self, at, kind):
        if kind == 'angles':
            return list(self.machine.values(at + 0x10, '2f'))
        x, y, z = self.machine.values(at, '3f')
        if kind == 'vec':
            return [z, -x, y]
        bone, thing = self.machine.values(at + 0x18, 'I')[0], self.machine.values(at + 0x30, 'I')[0]
        return [self.bench.meanings.get(bone or thing), x, y, z]

    def give(self, kind, value):
        """A result of our kinds in the registers of the program."""
        machine = self.machine
        if kind is None:
            return NO_ANSWER
        if kind == 'float':
            machine.floats.append(value)
            return 0
        if kind == 'dir':
            at = machine.allocate(16)
            self.vectors[at] = value
            return at
        if kind == 'who':
            return value + 1
        if kind == 'seq':
            return self.bench.records[value]
        return int(value or 0) & 0xFFFFFFFF

    def called(self, function):
        arguments = [self.argument(number, argument[1], argument[2]) for number, argument in enumerate(function.arguments) if argument]
        if function.pure and function.value is not None:
            value = function.value
            if function.returns == 'who':
                value -= 1
        else:
            value = (self.ask if function.pure else self.act)(function.address, arguments)
        return self.give(function.returns, value), function.removed


class Bench:
    """The memory in which the original code of one class runs."""

    def __init__(self, program, decode, known_functions, declared, states, objects, sequence_facts, make=CleanStack):
        self.known, self.declared = known_functions, declared
        self.states = states                            # [(address of the object, priority)]
        self.sizes = {number: place for place, number in known_functions.sizes.items()}
        machine = self.machine = make(program, decode)
        machine.side, self.meanings, self.event = None, {0: None}, None
        machine.heap = max([address + 16 for address in objects] + [machine.heap]) + 31 & ~31
        give_services(machine)
        self.places = {who: self._round(script.INSTANCE_SIZE) for who in ('own', 'partner')}
        self.parameters = machine.allocate(script.PARAMETER_SIZE)
        self._sequences(sequence_facts)
        self._object(declared)
        self._globals()
        self._objects(objects)
        self._hooks()
        self._watch()
        self.clean = bytes(machine.memory[self.places['own']:self.places['own'] + script.INSTANCE_SIZE])

    def _round(self, size):
        """Memory at an address that ends with zeros like those of script.py: some functions use the place of an argument as a local
        variable and read the pointer's last byte if they have not set it."""
        self.machine.heap = (self.machine.heap + 0xFFFF) & ~0xFFFF
        return self.machine.allocate(size)

    def place_of(self, offset):
        """(offset in the instance, bytes) of a variable, also of one with a number of its own."""
        return self.sizes.get(offset, (offset, SIZES[self.known.variables[offset][0]]))

    def _sequences(self, facts):
        """A record for each sequence with the two fields that scripts read. facts: name -> (speed, frames)."""
        machine, self.records, self.by_handle = self.machine, {}, {}
        for name in [None] + [one.name for one in self.declared.sequences]:
            at = self.records[name] = machine.allocate(0x60)
            self.meanings[at] = name
            speed, frames = facts(name)
            machine.write(at + 8, 4, float_bits(speed))
            machine.write(at + 4, 2, frames)
        for handle, one in self.declared.by_handle.items():
            self.by_handle[handle] = self.records[one.name]

    def _object(self, declared):
        machine = self.machine
        self.object = self._round(script.OBJECT_SIZE)
        machine.memory[self.object:self.object + script.OBJECT_SIZE] = declared.memory
        for number, (place, bone) in enumerate(declared.limbs):
            machine.write(self.object + place, 4, 0x7E000000 + number)
            self.meanings[0x7E000000 + number] = bone

    def _globals(self):
        machine = self.machine
        for address, value in ((script.GLOBAL_INSTANCE, self.places['own']), (script.GLOBAL_CLASS, self.object)):
            machine.write(address, 4, value)
        for number, name in script.BUTTONS.items():
            machine.write(script.FIRST_BUTTON + 4 * number, 4, FIRST_BUTTON_NUMBER + number)
            self.meanings[FIRST_BUTTON_NUMBER + number] = name
        for number, address in enumerate(self.known.data['names']):
            machine.write(int(address, 16), 4, self._bone(self.known.text(int(address, 16))))
        for offset, name in self.known.sounds.items():
            machine.write(self.places['own'] + offset, 4, max(self.known.program.memory.find(name.encode('latin1') + b'\0'), 0))

    def _bone(self, name):
        number = 0x7D000000 + len(name) * 0x10000 + sum(map(ord, name))
        self.meanings[number] = name
        return number

    def _objects(self, objects):
        """The objects of the states as the class's Init has left them, and the list of them."""
        machine = self.machine
        for address, (size, value) in objects.items():
            machine.write(address, size, self._raw(value))
        table = machine.allocate(0x40)
        for offset in range(0, 0x40, 4):
            number = RUNS_STATE.get(offset)
            machine.write(table + offset, 4, machine.fake(lambda m, number=number: (m.side.act(number, ()) and 0 or 0, 4)))
        self.tables = {address: machine.values(address, 'I')[0] for address, _ in self.states}
        self.table_of_calls = table
        pointers, listing = machine.allocate(4 * len(self.states)), machine.allocate(16)
        for number, (address, _) in enumerate(self.states):
            machine.write(pointers + 4 * number, 4, address)
        machine.write(listing + 8, 4, pointers)
        machine.write(script.GLOBAL_STATES, 4, listing)

    def _raw(self, value):
        """A value from the trace of the Init in our memory."""
        if known(value):
            for made_up, size, place in ((script.INSTANCE, script.INSTANCE_SIZE, self.places['own']), (script.OBJECT, script.OBJECT_SIZE, self.object)):
                if made_up <= value < made_up + size:
                    return value - made_up + place
            return value
        if value.op == 'seq':
            return next((handle for handle, one in self.declared.by_handle.items() if one.name == value.args[0]), 0xFFFF)
        if value.op == 'record':
            return self.records[value.args[0].args[0]]
        if value.op == 'button':
            return FIRST_BUTTON_NUMBER + {name: number for number, name in script.BUTTONS.items()}[value.args[0]]
        if value.op == 'junk':
            return 0
        raise Stuck('a state object holds %r' % value)

    def _hooks(self):
        machine, hooks = self.machine, self.machine.hooks
        for address, event in script.EVENTS.items():
            hooks[address] = lambda m, event=event: (int(self.event == event), 0)
        hooks[0x1F5B20] = lambda m: (0, 20)
        hooks[0x1F6C00] = lambda m: (int(self.event == m.argument(1)), 8)
        hooks[0x1F5A80] = lambda m: (0, 16)
        hooks[0x2395C0] = lambda m: (int(self.event == 'handler'), 0)
        hooks[0x1728C0] = lambda m: (m.side.get('own', FRAME) & 0xFFFFFFFF, 0)
        hooks[0x1F53E0] = lambda m: (self.by_handle.get(m.argument(0) & 0xFFFF, self.records[None]), 0)
        for address in list(self.known.lines):
            function = self.known.function(address)
            hooks[address] = lambda m, function=function: m.side.called(function)
        special = {script.CURRENT_SEQUENCE: lambda m: (self.records[m.side.running], 0), script.WHOLE_NUMBER: None,
                   script.PARTNER_INSTANCE: lambda m: (self.places['partner'] if m.side.chance.partner else 0, 0),
                   script.ANY_FLAG: self._any_flag, HASH_NAME: self._hash_name, HASH_NAME_THIS: self._hash_name_this,
                   ATTACHMENT: lambda m: (self._bone(self.known.text(m.argument(0))), 0), script.GROUND_NORMAL: self._ground,
                   script.TAP_COUNT: self._tap_count, script.BLADE_COLOUR: self._colour}
        for address, hook in special.items():
            hooks.pop(address, None)
            if hook:
                hooks[address] = hook

    @staticmethod
    def _any_flag(m):
        first, second = m.values(m.argument(0), '2I')
        flags = [number for number in range(64) if (first, second)[number >> 5] >> (number & 31) & 1]
        return int(any(m.side.ask(script.STATE_FLAG, [number]) for number in flags)), 0

    def _hash_name(self, m):
        m.write(m.argument(0), 4, self._bone(m.text(m.argument(1))))
        return m.argument(0), 0

    def _hash_name_this(self, m):
        this = m.registers[ECX]
        m.write(this, 4, self._bone(m.text(m.argument(0))))
        return this, 4

    @staticmethod
    def _ground(m):
        at = m.allocate(16)
        m.write(at + 4, 4, float_bits(m.side.ask(script.GROUND_NORMAL, [])))
        return at, 0

    def _colour(self, m):
        at = m.argument(0)
        for part in range(3):
            m.write(at + 4 * part, 4, float_bits(self.known.function(script.BLADE_COLOUR).value))
        return at, 0

    def _tap_count(self, m):
        number = m.argument(0) < FIRST_BUTTON_NUMBER and script.STICK_TAP_COUNT or script.TAP_COUNT
        return m.side.called(self.known.function(number))

    def _watch(self):
        """Notes every write into one of the two instances."""
        machine, places = self.machine, self.places
        write = machine.write

        def watched(address, size, value):
            write(address, size, value)
            for who, start in places.items():
                if start <= address < start + script.INSTANCE_SIZE and machine.side is not None:
                    machine.side.written(who, address - start, size)
        machine.write = watched

    def run(self, function, event, chance, used, arguments, this, parameters):
        """-> (record, what the function returns)"""
        machine, self.event = self.machine, event
        machine.side = None
        for who, start in self.places.items():
            machine.memory[start:start + script.INSTANCE_SIZE] = self.clean
        machine.memory[STACK - 0x9000:STACK - 0x1000] = bytes(0x8000)
        for address, _ in self.states:
            machine.memory[address:address + 4] = struct.pack('<I', self.table_of_calls)
        for number, value in enumerate(parameters):
            machine.write(self.parameters + 4 * number, 4, value & 0xFFFFFFFF)
        machine.write(self.places['own'] + script.PARAMETER_POINTER, 4, self.parameters)
        for address, value in self.known.globals.items():
            machine.write(address, 4, value)
        machine.clear()
        heap = machine.heap
        side = Original(self, machine, chance, used)
        side.first_values()
        machine.most = MOST_STEPS
        result = machine.call(function, *[{script.INSTANCE: self.places['own'], script.OBJECT: self.object}.get(value, value) for value in arguments],
                              this={script.OBJECT: self.object}.get(this, this))
        machine.heap = heap
        return side.log, result


# ----------------------------------------------------------------------------------------------------------------- the list
class Listing(Side):
    """Carries out a code list as the engine's interpreter does. done: numbers of the items that some run has reached."""

    def __init__(self, bench, chance, used, parameters, done):
        super().__init__(bench.known.function, bench.known.variables, chance, used)
        self.facts, self.parameters, self.done = bench, parameters, done
        self.values = {}
        self.kept = {}

    def put(self, who, offset, value):
        self.values[who, offset] = value

    def get(self, who, offset):
        return self.values.get((who, offset), 0)

    def run(self, items):
        labels = {item['name']: number for number, item in enumerate(items) if item['do'] == 'label'}
        at = steps = 0
        while at < len(items):
            item, steps = items[at], steps + 1
            if steps > MOST_STEPS:
                raise Different('the list does not end')
            if 'if' not in item or self.truth(item['if']):
                self.done.add(at)
                if item['do'] == 'return':
                    return self.value(item['val']) if 'val' in item else None
                if item['do'] == 'jump':
                    at = labels[item['to']]
                    continue
                self._do(item)
            at += 1
        return None

    def _do(self, item):
        do = item['do']
        if do == 'let':
            self.kept[item['t']] = self.value(item['val'])
        elif do == 'store':
            _, who, offset = item['var']
            offset = int(offset, 16)
            kind = self.variables[offset][0]
            value = _fit(self.value(item['val']), kind)
            self.put(who, offset, value)
            self.store(who, offset, value)
        elif do != 'label':
            address = int(item['fn'], 16)
            function = self.functions(address)
            if do == 'call':
                arguments = item['args']
            else:
                arguments = [item[argument[0]] for argument in function.arguments if argument]
            result = self.act(address, self._arguments(function, arguments))
            if 't' in item:
                self.kept[item['t']] = result

    def _arguments(self, function, written):
        kinds = [argument[1] for argument in function.arguments if argument]
        if len(kinds) != len(written):
            raise Different('%s with %d arguments' % (function.name, len(written)))
        return [_as_kind(self.value(value), kind) for value, kind in zip(written, kinds)]

    def truth(self, e):
        return bool(self.value(e))

    def value(self, e):
        if not isinstance(e, list):
            return to_float32(e) if isinstance(e, float) else e
        head = e[0]
        if head == 'and':
            return all(self.truth(part) for part in e[1:])
        if head == 'or':
            return any(self.truth(part) for part in e[1:])
        if head == '?':
            return self.value(e[2] if self.truth(e[1]) else e[3])
        if head == 'var':
            return self.get(e[1], int(e[2], 16)) if e[1] == 'own' or self.chance.partner else 0
        if head == 't':
            return self.kept[e[1]]
        if head == 'param':
            return self.parameters[e[1]]
        if head == 'call':
            return self._pure(int(e[1], 16), e[2:])
        if head in ('vec', 'angles', 'place'):
            return [self.value(part) for part in e[1:]]
        if head in script.CONSTANT_KINDS:
            return e[1]
        return _operate(head, [self.value(part) for part in e[1:]])

    def _pure(self, address, written):
        function = self.functions(address)
        if not function.pure:
            raise Different('%s inside an expression' % function.name)
        if address in (script.SEQUENCE_SPEED, script.SEQUENCE_FRAMES):
            name = self.value(written[0]) or self.running
            return self.facts.machine.values(self.facts.records[name] + (8 if address == 1 else 4), 'f' if address == 1 else 'h')[0]
        arguments = self._arguments(function, written)
        return MATHEMATICS[address](*arguments) if address in MATHEMATICS else self.ask(address, arguments)


def _as_kind(value, kind):
    if kind == 'bool':
        return bool(value)
    if kind == 'float' and isinstance(value, int):
        return bits_float(value & 0xFFFFFFFF)               # a parameter of an event
    return value


def _fit(value, kind):
    if kind in ('f32', 'dir'):
        return to_float32(value)
    raw = struct.pack('<Q', int(value) & 0xFFFFFFFFFFFFFFFF)[:SIZES[kind]]
    return struct.unpack('<' + FORMATS[kind], raw)[0]


def _whole(value):
    return signed(int(value) & 0xFFFFFFFF)


_OPERATIONS = {
    'not': lambda a: not a, 'neg': lambda a: -a, 'abs': abs, '~': lambda a: ~a, 'float': float, 'int': int,
    '+': lambda a, b: a + b, '-': lambda a, b: a - b, '*': lambda a, b: a * b, '&': lambda a, b: a & b, '|': lambda a, b: a | b,
    '^': lambda a, b: a ^ b, '<<': lambda a, b: a << (b & 31), '>>': lambda a, b: a >> (b & 31), '>>>': lambda a, b: (a & 0xFFFFFFFF) >> (b & 31),
    '==': lambda a, b: a == b, '!=': lambda a, b: a != b, '<': lambda a, b: a < b, '<=': lambda a, b: a <= b, '>': lambda a, b: a > b,
    '>=': lambda a, b: a >= b}
_RELATIONS = ('==', '!=', '<', '<=', '>', '>=')


def _operate(head, values):
    if any(value is None for value in values) and head in ('==', '!='):
        return _OPERATIONS[head](*values)
    if head.endswith('u') and head[:-1] in _RELATIONS:
        return _OPERATIONS[head[:-1]](*[value & 0xFFFFFFFF for value in values])
    if any(isinstance(value, float) for value in values):
        if head == 'int':
            return _whole(math.trunc(values[0]))
        if head in _RELATIONS and any(isinstance(value, int) for value in values):
            values = [_as_kind(value, 'float') for value in values]
        if head == '/':
            return values[0] / values[1] if values[1] else math.copysign(math.inf, values[0])
        return _OPERATIONS[head](*values)
    if head in ('/', '%'):
        a, b = values
        if b == 0:
            raise Different('division by 0')
        whole = abs(a) // abs(b) * (1 if (a < 0) == (b < 0) else -1)
        return _whole(whole if head == '/' else a - whole * b)
    result = _OPERATIONS[head](*values)
    return result if isinstance(result, (bool, float)) else _whole(result)


# --------------------------------------------------------------------------------------------------------------- comparing
def same(a, b):
    if isinstance(a, (list, tuple)) and isinstance(b, (list, tuple)):
        return len(a) == len(b) and all(same(one, other) for one, other in zip(a, b))
    if isinstance(a, float) or isinstance(b, float):
        if not isinstance(a, (int, float)) or not isinstance(b, (int, float)):
            return False
        return a == b or abs(a - b) <= 1e-3 + 1e-4 * max(abs(a), abs(b)) or a != a and b != b
    return a == b


def hints_of(items):
    """What each variable and each function is compared with in a list: {"120": {14, ...}, "177B10": {250.0, ...}}."""
    found = collections.defaultdict(set)

    def sources(e):
        if isinstance(e, list):
            if e[0] == 'var':
                yield e[2]
            elif e[0] == 'call':
                yield e[1]
            for part in e[1:]:
                yield from sources(part)

    def look(e):
        if not isinstance(e, list) or not e:
            return
        if isinstance(e[0], str) and e[0] in _OPERATIONS and len(e) == 3:
            for one, other in ((e[1], e[2]), (e[2], e[1])):
                if isinstance(other, (int, float)) and not isinstance(other, bool):
                    for source in sources(one):
                        found[source].add(other)
                elif isinstance(other, list) and other[0] == 'seq' and other[1]:
                    for source in sources(one):
                        found[source].add(other[1])
        for part in e:
            look(part)
    for item in items:
        for value in item.values():
            look(value)
    return {key: sorted(values, key=repr) for key, values in found.items()}


def _leading_to(items, at):
    """The items whose conditions decide about this one: itself, those before it up to a label, and the jumps to that label."""
    found = [items[at]]
    while at > 0 and len(found) < 5:
        at -= 1
        found.append(items[at])
        if items[at]['do'] == 'label':
            return found + [item for item in items if item['do'] == 'jump' and item['to'] == items[at]['name']]
    return found


def parameters_of(items, functions):
    """What the parameters of an event are, told by their use: kind by number."""
    kinds = {}

    def look(e, kind):
        if not isinstance(e, list) or not e:
            return
        if e[0] == 'param':
            if kinds.get(e[1], 'int') == 'int':
                kinds[e[1]] = kind
            return
        wanted = [kind] * len(e)
        if e[0] == 'call':
            wanted = [None, None] + [argument[1] for argument in functions(int(e[1], 16)).arguments if argument]
        elif isinstance(e[0], str) and e[0] in _OPERATIONS:
            wanted = ['float' if any(isinstance(part, float) for part in e[1:]) else 'int'] * len(e)
        for part, one in zip(e, wanted):
            look(part, one)
    for item in items:
        for key, value in item.items():
            if key == 'args':
                look(['call', item['fn']] + value, None)
            else:
                look(value, 'int')
    return [kinds.get(number, 'int') for number in range(max(kinds) + 1)] if kinds else []


def variables_of(items):
    found = set()

    def look(e):
        if isinstance(e, list):
            if len(e) == 3 and e[0] == 'var':
                found.add(int(e[2], 16))
            for part in e:
                look(part)
    for item in items:
        for value in item.values():
            look(value)
    return found


def prove_class(work, result, name, runs, part=(0, 1)):
    """All lists that are entered under this class first: sequences, event handlers, states. work: the Reader that has made the
    result. part: (n, of) only every so-many-th sequence. -> Prover"""
    declared, (states, objects) = work.tables[name], work.code.states[name]
    prover = Prover(Bench(work.program, work.decode, work.known, declared, states, objects, lambda sequence: (1.0, 30)), runs)
    declared_by = {one.function: one for one in declared.sequences}
    mine = [entry for entry in result['sequences'] if entry['classes'][0] == name]
    for entry in mine[part[0]::part[1]]:
        function = int(entry['func'], 16)
        codes = [code for code, _ in declared_by[function].events if code >= 0]
        for on in ['start', 'leave', 'end', 'frames'] + list(range(len(codes))):
            items = [item for item in entry['events'] if item['on'] == on]
            prover.prove('%s, %s' % (entry['name'], on), items, function, codes[on] if isinstance(on, int) else on)
    one = result['classes'][name]
    for handler, items in one['handlers'].items():
        prover.prove('%s, %s' % (name, handler), items, declared.handlers[handler], 'handler',
                     parameter_kinds=parameters_of(items, work.known.function))
    for state in one['states']:
        address, = [address for address, priority in states if priority == state['priority']]
        for offset, part_name in STATE_PARTS.items():
            if part_name in state['code']:
                prover.prove('%s, state %s, %s' % (name, state['name'], part_name), state['code'][part_name],
                             work.program.u32(prover.bench.tables[address] + offset), 'state', arguments=(script.OBJECT,), this=address,
                             returns='bool' if part_name == 'canEnter' else None)
    return prover


class Prover:
    """prove( ... ) for one list; the sums stand in runs, items, reached and failures [(where, text)]."""

    def __init__(self, bench, runs=8):
        self.bench, self.times = bench, runs
        self.runs = self.items = self.reached = 0
        self.failures, self.missed = [], []

    def prove(self, where, items, function, event, arguments=(script.INSTANCE, script.OBJECT), this=script.OBJECT, returns=None,
              parameter_kinds=()):
        bench, done = self.bench, set()
        every, used = hints_of(items), variables_of(items)
        hints, bench.machine.compared, bench.machine._noted = every, set(), set()
        used |= {offset for offset, line in bench.known.variables.items() if not self._hidden(offset, used)}
        names = [one.name for one in bench.declared.sequences[:3]]
        most = self.times if any('if' in item for item in items) else 2
        for number in range(most * 8):
            missing = [at for at in range(len(items)) if at not in done]
            if number >= most:                          # the rest of the runs is for the items that nobody has reached yet
                if not missing:
                    break
                at = missing[number % len(missing)]
                hints = {**every, **hints_of(_leading_to(items, at))}
            partner = number % 4 != 3
            chance = Chance('%s %d' % (where, number), hints, names, partner, [priority for _, priority in bench.states],
                            bench.machine.compared)
            parameters = [self._parameter(chance, n, kind) for n, kind in enumerate(parameter_kinds)]
            listing = Listing(bench, chance, sorted(used), [value for _, value in parameters], done)
            listing.first_values()
            self.runs += 1
            try:
                returned = listing.run(items)
                log, result = bench.run(function, event, chance, sorted(used), arguments, this, [raw for raw, _ in parameters])
                self._compare(log, listing.log)
                if returns == 'bool' and bool(result & 0xFF) != bool(returned):
                    raise Different('the original returns %r, the list %r' % (result & 0xFF, returned))
            except (Different, Stuck, ZeroDivisionError, IndexError, KeyError, ValueError, TypeError) as error:
                self.failures.append((where, 'run %d: %s: %s' % (number, type(error).__name__, error)))
                break
        self.items += len(items)
        self.reached += len(done)
        self.missed += [(where, number) for number in range(len(items)) if number not in done]

    def _hidden(self, offset, used):
        """Two meanings of one place: only the one that the list uses gets a value."""
        at, size = self.bench.place_of(offset)
        return any(other != offset and self._overlap(at, size, *self.bench.place_of(other)) for other in used) or \
            offset not in used and offset in self.bench.sizes

    @staticmethod
    def _overlap(at, size, other, length):
        return at < other + length and other < at + size

    @staticmethod
    def _parameter(chance, number, kind):
        """(as the program has it, as the list has it)"""
        value = chance.number('param %d' % number, {'dir': 'int', 'any': 'int'}.get(kind, kind))
        if kind == 'float':
            return float_bits(value), value
        return (value + 1 if kind == 'who' else int(value)), value

    @staticmethod
    def _compare(original, listing):
        for number, (one, other) in enumerate(zip(original, listing)):
            if one[0] != other[0] or not same(one[1], other[1]):
                raise Different('no. %d: the original does %s%r, the list %s%r' % (number + 1, *one, *other))
        if len(original) != len(listing):
            longer = original if len(original) > len(listing) else listing
            raise Different('only %s does %s%r' % ('the original' if longer is original else 'the list', *longer[min(len(original), len(listing))]))
