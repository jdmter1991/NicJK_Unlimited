"""Lets the program build the tables of one script class.

Each class is a C++ object with a table of functions, one for each sequence and event. Called in "set-up mode" such a
function declares its name, clip, speed, flags and steps instead of playing. We run the constructor of the object and the
game's own driver for the set-up on known values and note every record it builds."""
import struct

from .flat import FlatMachine
from .machine import EBP, ECX

SETUP = 0x6965D8                    # the object that collects the record of the function being asked
MAKE_NAME, MAKE_LIMB = 0x222FA0, 0x1F5C30
SEQUENCE_FLAGS, EVENT_FLAGS = 0x696530, 0x6966B4
OBJECT_SIZE = 0x4000
LEVEL_NONE = 0
NAMES = 0xC, 0x10                   # in the object: the class, its parent
FIRST_INSTANCE = 4                  # in its table: gives the instance that every new fighter is a copy of


class Sequence:
    """One declared sequence. steps: [(event code, text)], the play list in its order; next: (sequence, blend, start) or None."""

    def __init__(self, **fields):
        self.__dict__.update(fields)


class Declared:
    """What a class declares: sequences by slot, handlers {name: function}, limbs [(place in the object, bone)], the finished object
    and the instance that new fighters are copied from."""

    def __init__(self, name, parent, address, memory, first_instance, instance, sequences, handlers, limbs):
        self.name, self.parent, self.address, self.memory = name, parent, address, memory
        self.first_instance, self.instance = first_instance, instance
        self.sequences, self.handlers, self.limbs = sequences, handlers, limbs
        self.by_handle = {sequence.handle: sequence for sequence in sequences}


def give_services(machine):
    """The game's engine as far as the set-up needs it: memory, text, "which level"."""
    def nothing(m):
        return 0, 0

    def allocate(m):
        return m.allocate(m.argument(0)), 0

    def format_text(m):
        m.write(m.argument(0), 4, m.allocate(32))
        return m.argument(0), 0
    table = machine.allocate(256)
    for i in range(64):
        machine.write(table + 4 * i, 4, machine.fake(allocate if i == 0x50 // 4 else nothing))
    machine.write(0x645F7C, 4, table)
    level, methods = machine.allocate(16), machine.allocate(256)
    machine.write(0x692DF4, 4, level)
    machine.write(level, 4, methods)
    for i in range(64):
        machine.write(methods + 4 * i, 4, machine.fake(lambda m: (LEVEL_NONE, 4)))
    machine.hooks[0x225250] = format_text
    machine.hooks[0x225230] = nothing
    machine.hooks[0x1F5F40] = lambda m: (1, 8)              # is the group of clips loaded: always


def build_object(machine, where):
    """Runs the constructor. where: 'vtable', 'constructor', 'object' of the known class. Gives the address of the object."""
    if where.get('object'):
        address = int(where['object'], 16)
        machine.call(int(where['constructor'], 16))
    else:
        address = machine.allocate(OBJECT_SIZE)
        machine.call(int(where['constructor'], 16), this=address)
    return address


def _note_limbs(machine):
    """Constructors fill in one record for each bone with a capsule. The scripts name a limb by the second word of the record."""
    bones, limbs = {}, []

    def make_name(m):
        bones[m.argument(0)] = m.text(m.argument(1))

    def make_limb(m):
        limbs.append((m.registers[ECX] + 4, bones.get(m.argument(1))))
    machine.hooks.update({MAKE_NAME: make_name, MAKE_LIMB: make_limb})
    return limbs


def name_and_parent(program, decode, where):
    """Of a class: ("Anakin", "Jedi")."""
    machine = FlatMachine(program, decode)
    give_services(machine)
    address = build_object(machine, where)
    return tuple(machine.text(machine.read(address + at, 4)) for at in NAMES)


def declare(program, decode, where):
    """Everything a class declares, as Declared."""
    machine = FlatMachine(program, decode)
    give_services(machine)
    limbs = _note_limbs(machine)
    address = build_object(machine, where)
    name, parent = (machine.text(machine.read(address + at, 4)) for at in NAMES)
    sequences, handlers, handle_place = [], {}, {}

    def current_function(m):
        """The driver keeps the byte offset of the slot in a local variable."""
        slot = m.read(m.registers[EBP] - 0x18, 4) // 4
        return slot, m.read(m.read(address, 4) + 4 * slot, 4)

    def add_sequence(m):
        sequences.append(_sequence(m, m.argument(0), *current_function(m)))

    def add_handler(m):
        name = m.text(m.read(m.argument(0), 4))
        slot, function = current_function(m)
        handlers[name] = function

    def declare_handle(m):
        handle_place[m.read(m.registers[ECX] + 0x90, 4)] = m.argument(0) - address
    machine.hooks.update({0x1F63D0: add_sequence, 0x1F6210: add_handler, 0x1F5B20: declare_handle})
    lists = [machine.allocate(64) for _ in range(4)]
    machine.call(0x1F66A0, address, *lists, 0, this=SETUP)
    for sequence in sequences:
        sequence.place = handle_place.get(sequence.handle)
    first_instance = machine.read(machine.read(address, 4) + FIRST_INSTANCE, 4)
    instance = machine.call(first_instance, this=address)
    instance = bytes(machine.memory[instance:instance + machine.read(instance + 4, 4)])
    return Declared(name, parent, address, bytes(machine.memory[address:address + OBJECT_SIZE]), first_instance, instance, sequences, handlers,
                    [(place - address, bone) for place, bone in limbs])


def _sequence(m, record, slot, function):
    raw = bytes(m.memory[record:record + 0x5C])
    speed, name, clip, category, cape, stored = struct.unpack_from('<f5I', raw, 8)
    events = m.read(SETUP, 4)
    count, first = m.values(events + 4, '2I')
    steps = []
    for i in range(count):
        code, _, text = m.values(first + 12 * i, 'i2I')
        steps.append((code, m.text(text) if code >= 0 else None))
    tag = m.read(0x6964B8, 4)
    following, blend, start = struct.unpack_from('<i2h', raw, 0x50)
    return Sequence(
        slot=slot, function=function, stored=stored, handle=m.read(SETUP + 0x70, 4), name=m.text(name), clip=m.text(clip),
        speed=speed, category=m.text(category) or '', cape=m.text(cape), tag=m.text(tag),
        flags=[i for i in range(0x80) if m.memory[SEQUENCE_FLAGS + i]],
        event_flags=[i for i in range(64) if m.memory[EVENT_FLAGS + i // 8] >> (i % 8) & 1],
        events=steps, next=None if following < 0 else (following, blend, start))
