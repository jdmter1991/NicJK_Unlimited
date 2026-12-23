"""The game around a script function, as Flow sees it: where its variables lie, which functions it calls and what they mean.

A script function gets two pointers, the instance (variables of one fighter) and the class (sequence handles, bones). Both
and the partner's instance lie at made-up addresses here, so the arithmetic with them stays known and a read there becomes
a node of its own:

  var      (who, offset, bytes, version)          a variable; who = own or partner
  call     (function, arguments, version)         a pure function
  result   (function, number)                     what an item has returned
  param    (n)                                    a parameter of an event
  seq limb button text ...                        constants of the dictionary's kinds
"""
from . import values as v
from .flow import Item, Place
from .machine import EAX, ECX, EDX, ESP, STACK, Stuck
from .values import MASK, Node, known

INSTANCE, PARTNER, OBJECT, PARAMETERS = 0x03000000, 0x03010000, 0x03020000, 0x03030000
INSTANCE_SIZE, OBJECT_SIZE, PARAMETER_SIZE = 0x2000, 0x4000, 0x40
HEAP = 0x01000000                   # objects that the code creates; they end where the stack may begin

STATES = 0x03040000                 # the class's list of states: a count and a pointer
GLOBAL_INSTANCE, GLOBAL_CLASS, GLOBAL_STATES, GLOBAL_SERVICES = 0x6964C0, 0x69652C, 0x696528, 0x645F7C
ALLOCATE = 0x50                     # in the table of services
FIRST_BUTTON = 0x6964D8
PARAMETER_POINTER = 0x158           # in the instance: the parameters of the event that is being handled
BUTTONS = {0: 'FAST', 1: 'STRONG', 2: 'JUMP', 3: 'STALK', 4: 'GRASP', 5: 'CRITICAL', 6: 'CROUCH', 7: 'STUN', 10: 'THROW', 11: 'EXT2',
           15: 'L3', 16: 'R3'}
SEQUENCE_SPEED, SEQUENCE_FRAMES = 1, 2
RECORD = {(8, 4): (SEQUENCE_SPEED, 'f'), (4, 2): (SEQUENCE_FRAMES, 'i')}         # fields of a sequence that scripts read
PARTNER_INSTANCE, CURRENT_SEQUENCE, IS_PLAYING, WHOLE_NUMBER, COMPARE_TEXTS = 0x2BD700, 0x1729F0, 0x1729B0, 0x4E4C3C, 0x2233F0
ANY_FLAG, STATE_FLAG = 0x174200, 0x1741A0
SUBSTITUTED = 0x172A00
TAP_COUNT, STICK_TAP_COUNT = 0x1780F0, 10       # a plain number for the button: 0 forward, 1 back, 2 left, 3 right
GROUND_NORMAL = 0x17A920             # gives a pointer to a vector; the scripts read only its height
BLADE_COLOUR = 0x2BC360              # writes three numbers to a pointer
ADD_STATE = 0x13130
STATE_VARIABLE, STATE_PRIORITY = 0x10, 0x10
STATE_FUNCTIONS = {0x14: 4, 0x18: 5, 0x1C: 6}     # RunStateTick, RunStateTick2, RunStateLeave
RUNNING = 0x1F5B20, 0x1F6C00, 0x1F5A80, 0x2395C0, 0x1728C0, 0x1F53E0       # answered here, not in the dictionary
EVENTS = {0x1F62D0: 'end', 0x1F6310: 'start', 0x1F6350: 'leave', 0x1F6390: 'frames'}

CONSTANT_KINDS = frozenset(('seq', 'limb', 'button', 'text', 'attack', 'window', 'object', 'bone'))


def constant(kind, name):
    return v.lasting(v.node(kind, name, kind=kind))


NO_SEQUENCE = constant('seq', None)


class Table:
    """Bytes of the program that an expression with an index reads; equal tables are the same object."""
    _all = {}

    def __new__(cls, data):
        found = cls._all.get(id(data))
        if found is None:
            found = cls._all[id(data)] = super().__new__(cls)
            found.data = data
        return found


class ScriptWorld:
    """program, known (the dictionary), functions (addresses where functions begin), layout (what lies in the class object)."""

    def __init__(self, program, known_functions, functions):
        self.program, self.known, self.functions, self.flow = program, known_functions, functions, None
        self.event, self.layout, self.writable = None, None, program.section('.data')[:2]
        self.fixed = {}             # variables whose value is known here
        self.table = Table(program.memory)
        self.clear()

    def clear(self):
        self.versions, self.stored, self.count = {}, {}, 0
        self.states, self.made, self.heap = [], {}, HEAP

    def place(self):
        return Place(self.versions, self.stored)

    # ---------------------------------------------------------------------------------------------------- versions

    def change(self, keys):
        """Gives the named things a new version."""
        self.count += 1
        self.versions = dict(self.versions)
        for key in keys:
            self.versions[key] = self.count
        return tuple(keys)

    def version(self, key):
        return self.versions.get(key, 0)

    def variable_version(self, who, offset):
        """Of a variable: its own stores and everything that may have changed all variables."""
        return self.version((who, offset)), self.version(who)

    def _add(self, kind, data, place, changes):
        block = self.flow.block
        item = Item(kind, self.flow.at(self.flow.now), data, place, changes, len(block.items))
        block.items.append(item)
        return item

    # ----------------------------------------------------------------------------------------------------- reading

    def load(self, address, size):
        if INSTANCE <= address < INSTANCE + INSTANCE_SIZE:
            return self.variable('own', address - INSTANCE, size)
        if OBJECT <= address < OBJECT + OBJECT_SIZE:
            return self.layout.at(address - OBJECT, size)
        if PARAMETERS <= address < PARAMETERS + PARAMETER_SIZE:
            return v.node('param', (address - PARAMETERS) // 4, bits=8 * size)
        if address == STATES + 8:
            return v.node('states')
        if HEAP <= address < STACK:
            return v.node('junk', 'never written', address)
        first, last = self.writable
        if first <= address < last:
            return self._load_global(address, size)
        if address + size > len(self.program.memory):
            raise Stuck('read at %X' % address)
        return int.from_bytes(self.program.memory[address:address + size], 'little')

    def variable(self, who, offset, size):
        if who == 'own' and offset == PARAMETER_POINTER:
            return PARAMETERS
        offset = self.known.own_offset(offset, size)
        if who == 'own' and offset in self.fixed:
            return self.fixed[offset]
        if who == 'own' and offset in self.known.sounds:
            return constant('text', self.known.sounds[offset])
        version = self.variable_version(who, offset)
        stored = self.stored.get((who, offset))
        if stored is not None and stored[0] == version and known(stored[1]):
            return v.as_bits(stored[1]) if isinstance(stored[1], float) else stored[1]
        value = v.node('var', who, offset, size, version, kind=self.known.variable_kind(offset, size), bits=8 * size)
        self._seen(value)
        return value

    def _load_global(self, address, size):
        if address == GLOBAL_INSTANCE:
            return INSTANCE
        if address == GLOBAL_CLASS:
            return OBJECT
        if address == GLOBAL_STATES:
            return STATES
        number = (address - FIRST_BUTTON) // 4
        if number in BUTTONS and address % 4 == 0:
            return constant('button', BUTTONS[number])
        answer = self.known.global_value(address)
        if answer is not None:
            return answer
        return v.node('global', address, size, bits=8 * size)

    def load_at(self, address, size):
        base, offset = _split(address)
        if base.op == 'partner':
            return self.variable('partner', offset, size)
        if base.op == 'partly':
            raise Stuck('a pointer that only some ways have set')
        if base.op == 'record' and (offset, size) in RECORD:
            function, kind = RECORD[offset, size]
            self.known.function(function)
            return self.pure(function, base.args, kind, None)
        if base.op == 'ground normal' and offset == 4:
            self.known.function(GROUND_NORMAL)
            return self.pure(GROUND_NORMAL, (), 'f')
        if base.op == '+' and base.args[0].op == 'states' or base.op in ('state', 'state table'):
            return self._load_state(base, offset)
        if 0x11000 <= offset < len(self.program.memory) and base.kind != 'pointer':
            return v.node('table', offset, size, base, self.table, bits=8 * size)
        if base.op == 'phi':
            return self._through_choice(self.flow.machine, base, offset, size)
        return v.node('field', base, offset, size, bits=8 * size)

    def _load_state(self, base, offset):
        """states[inst.state] -> its table -> a function of it, or its priority"""
        if base.op == 'state table':
            return v.node('state function', offset)
        if base.op == 'state':
            return v.node('state table') if offset == 0 else self.pure(3, (), 'i') if offset == STATE_PRIORITY else v.node('field', base, offset)
        number = base.args[1]
        if number.op == '*' and number.args[0].op == 'var' and number.args[0].args[:2] == ('own', STATE_VARIABLE):
            return v.node('state')
        raise Stuck('a state other than the running one: %r' % base)

    def _through_choice(self, machine, pointer, offset, size):
        """A read through one of several pointers: the same choice between what lies behind each of them."""
        block, pointers = pointer.args
        found = []
        for way, address in enumerate(pointers):
            value = machine.read(v.add(address, offset), size)
            if value.__class__ is Node and value.op in ('partly', 'phi') and value.args[0] == block:
                value = value.args[1][way]
            found.append(value)
        return v.phi(block, found)

    @staticmethod
    def own_place(address):
        """Offset of an address in the instance, 0 = it lies elsewhere."""
        return address - INSTANCE if INSTANCE <= address < INSTANCE + INSTANCE_SIZE else 0

    def partner(self):
        """The pointer to the partner's instance; compared with 0 it says whether there is one."""
        value = v.node('partner', self.version('world'), kind='who')
        self._seen(value)
        return value

    def pointed(self, machine, pointer, kind):
        """What an argument points to, as one value of that kind."""
        if kind == 'dir' or pointer.__class__ is Node and pointer.kind == kind:
            return pointer
        def number(offset):
            return v.as_float(machine.read(v.add(pointer, offset), 4))
        if kind == 'place':
            bone = machine.read(v.add(pointer, 0x18), 4)            # a bone, or else an attachment point
            return v.node('place', bone or machine.read(v.add(pointer, 0x30), 4), number(0), number(4), number(8), kind='place')
        if kind == 'angles':
            return v.node('angles', number(0x10), number(0x14), kind='angles')
        if kind == 'vec':
            return v.node('vec', number(0), number(4), number(8), kind='vec')
        if kind in ('who', 'int'):
            return machine.read(pointer, 4)
        if kind == 'flags':
            return v.node('flags', machine.read(pointer, 4), machine.read(v.add(pointer, 4), 4), kind='flags')
        raise Stuck('pointer to %s' % kind)

    def pure(self, function, arguments, kind, changes='world'):
        """Asks something without an effect. changes: whose version the answer depends on, None = nothing's."""
        value = v.node('call', function, tuple(arguments), self.version(changes) if changes else 0, kind=kind,
                       bits=1 if kind == 'b' else 15 if function == SEQUENCE_FRAMES else 32)
        self._seen(value)
        return value

    def act(self, function, arguments):
        """A call that is an item of its own."""
        place, kind = self.place(), {'float': 'f', 'bool': 'b', 'int': 'i'}.get(function.returns, function.returns)
        changes = self.change({'acts': ('world', 'partner'), 'runs': ('world', 'partner', 'own')}.get(function.effect, ()))
        result = None
        if function.returns:
            self.count += 1
            result = v.node('result', function.address, self.count, kind=kind, bits=1 if kind == 'b' else 32)
        self._add('call', (function, arguments, result), place, changes)
        if function.value is not None:
            return int(function.value) if isinstance(function.value, bool) else function.value
        return v.node('junk', 'answer of %s, which has none in the dictionary' % function.name) if result is None else result

    def _seen(self, value):
        """This place has worked the value out: here code.py can keep it for later."""
        self.flow.seen(value)

    # ----------------------------------------------------------------------------------------------------- writing

    def store(self, address, size, value):
        if INSTANCE <= address < INSTANCE + INSTANCE_SIZE:
            self._store_variable('own', address - INSTANCE, size, value)
            return True
        if HEAP <= address < STACK + 0x1000:
            return False
        if not self.known.is_ignored(address):
            self._add('unknown', 'writes to %X' % address, self.place(), ())
        return True

    def store_at(self, address, size, value):
        base, offset = _split(address)
        if base.op == 'partner':
            self._store_variable('partner', offset, size, value)
            return
        self._add('unknown', 'writes through a pointer: %r' % address, self.place(), ())

    def _store_variable(self, who, offset, size, value):
        place, offset = self.place(), self.known.own_offset(offset, size)
        if self.known.variable_kind(offset, size) == 'f':
            value = v.as_float(value)
        changes = self.change([(who, offset)])
        self.stored = dict(self.stored)
        self.stored[who, offset] = self.variable_version(who, offset), value
        self._add('store', (who, offset, size, value), place, changes)

    # ----------------------------------------------------------------------------------------------------- calling

    def _answer(self, machine, result, removed):
        machine.registers[EAX] = result
        machine.registers[ECX] = machine.registers[EDX] = v.node('junk', 'register')
        machine.registers[ESP] = machine.registers[ESP] + 4 + removed
        return True

    def called(self, machine, target, back):
        if not known(target):
            return self._method(machine, target)
        if target in EVENTS:
            return self._answer(machine, int(self.event == EVENTS[target]), 0)
        if target in RUNNING:
            return self._answer(machine, *self._running(machine, target))
        if target == ADD_STATE:
            self.states.append(machine.read(machine.argument(0), 4))
            return self._answer(machine, 0, 4)
        if target == PARTNER_INSTANCE:
            self.known.function(target)
            return self._answer(machine, self.partner(), 0)
        if target == CURRENT_SEQUENCE:
            return self._answer(machine, self._running_sequence(), 0)
        if target == IS_PLAYING:
            self.known.function(target)
            asked = machine.argument(0)                         # a pointer to nothing is never the running sequence
            return self._answer(machine, 0 if known(asked) else v.compare('==', self._running_sequence(), asked), 0)
        if target == WHOLE_NUMBER:
            return self._answer(machine, v.to_int(machine.floats.pop()), 0)
        if target == COMPARE_TEXTS:
            return self._answer(machine, self._compare_texts(machine.argument(0), machine.argument(1)), 0)
        if target == ANY_FLAG:
            return self._answer(machine, self._any_flag(self.pointed(machine, machine.argument(0), 'flags')), 0)
        if target == SUBSTITUTED:
            self.known.function(target)
            return self._answer(machine, v.node('record', self.pure(target, (machine.argument(0),), 'seq'), kind='pointer'), 0)
        if target == TAP_COUNT and known(machine.argument(0)):
            target = STICK_TAP_COUNT
        if target == BLADE_COLOUR:
            return self._answer(machine, self._colour(machine, machine.argument(0)), self.known.function(target).removed)
        if target == GROUND_NORMAL:
            return self._answer(machine, v.node('ground normal'), 0)
        function = self.known.function(target)
        if function is None:
            raise Stuck('unknown function %X' % target)
        if function.entered:
            self.flow.enter(target, back)
            return False
        return self._call(machine, function)

    def jumped(self, machine, instruction, target):
        """A jump that may be a call at the end of a function."""
        if known(target) and target not in self.functions:
            return target
        back = machine.read(machine.registers[ESP], 4)
        if known(target) and target not in EVENTS and target not in RUNNING:
            function = self.known.function(target)
            if function is not None and function.entered:
                self.flow.replace(target)
                return target
        self.called(machine, target, back)
        return back

    def _running_sequence(self):
        return v.node('record', v.node('running', self.version('own'), kind='seq'), kind='pointer')

    def _running(self, machine, target):
        """What every sequence function asks about itself."""
        if target == 0x1F5B20:
            return 0, 20                                    # not in set-up mode
        if target == 0x1F6C00:
            return int(self.event == machine.argument(1)), 8
        if target == 0x1F5A80:
            return 0, 16
        if target == 0x2395C0:
            return int(self.event == 'handler'), 0
        if target == 0x1728C0:
            return self.variable('own', 0x120, 4), 0
        handle = machine.argument(0)
        if known(handle):
            handle = self.layout.sequence(handle & 0xFFFF)
        return v.node('record', handle, kind='pointer'), 0

    def _method(self, machine, target):
        """A call through a table of functions: the running state's or the services of the engine."""
        if target.op == 'state function' and target.args[0] in STATE_FUNCTIONS:
            self.act(self.known.function(STATE_FUNCTIONS[target.args[0]]), ())
            return self._answer(machine, v.node('junk', 'register'), 4)
        if target.op == 'field' and target.args[0].op == 'global' and target.args[0].args[0] == GLOBAL_SERVICES:
            made = self._allocate(machine.argument(0)) if target.args[1] == ALLOCATE else v.node('junk', 'answer of a service of the engine')
            return self._answer(machine, made, 0)
        raise Stuck('call through %r' % target)

    def _colour(self, machine, pointer):
        """Red, green and blue are written to the pointer. Nothing but the look of the blade depends on them."""
        for part in range(3):
            machine.write(v.add(pointer, 4 * part), 4, v.float_bits(self.known.function(BLADE_COLOUR).value))
        return pointer

    def _any_flag(self, flags):
        if not known(*flags.args):
            raise Stuck('asks for flags that are not known')
        self.known.function(STATE_FLAG)
        answer = False
        for number in range(64):
            if flags.args[number >> 5] >> (number & 31) & 1:
                answer = v.either(answer, self.pure(STATE_FLAG, (number,), 'b'))
        return answer

    def _compare_texts(self, first, second):
        """Capitals do not count; 0 = equal."""
        texts = [self.program.text(address) if known(address) else None for address in (first, second)]
        if None in texts:
            raise Stuck('compares texts that are not known')
        first, second = (text.lower() for text in texts)
        return (first > second) - (first < second) & MASK

    def _allocate(self, size):
        """The same place in the code gets the same memory, whichever way leads there."""
        place = tuple(self.flow.at(self.flow.now))
        if place not in self.made:
            self.made[place], self.heap = self.heap, self.heap + (size + 31 & ~31)
        return self.made[place]

    def _call(self, machine, function):
        result = function.call(self, machine)
        if function.returns == 'float':
            machine.floats.append(result)
            result = v.node('junk', 'register')
        return self._answer(machine, result, function.removed)


def _split(address):
    """(expression, known offset)"""
    if known(address):
        return address, 0
    if address.op == '+' and known(address.args[1]):
        return address.args[0], address.args[1]
    return address, 0
