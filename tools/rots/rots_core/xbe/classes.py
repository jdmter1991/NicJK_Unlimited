"""What belongs to a class and not to one of its sequences: values, substitutions, wall rules, states, event handlers.

The class's Init function is followed like any other. Its calls with plain numbers become the values, the lists and the
code "init" of the class; the objects of the states that it creates stay in our memory and are read afterwards."""
from . import script
from .code import float32
from .flat import FlatMachine
from .setup import give_services
from .values import known

SKIPPED = ('Cache_Init', 'TypeCache_Init', 'InitFX', 'StartFX', 'InitSound', 'VaderBreath', 'LightningTestHack', 'Death_InitiateFade', 'SA',
           'CheckHealth')     # smoke from a damaged MagnaGuard
STATE_PARTS = {0x10: 'canEnter', 0x8: 'exit', 0xC: 'enter', 0x4: 'start', 0x14: 'tick', 0x18: 'tick2', 0x1C: 'leave'}
STATE_NAME, STATE_NUMBER, STATE_PRIORITY, STATE_MASK = 0x8, 0xC, 0x10, 0x14
VARIANT = 0x1D6                     # variable: the class plays one of its variants for the computer
VALUES = {0x177AC0: ('health',), 0x177AE0: ('force', 'forceMax'), 0x177A60: ('criticalLimit',), 0x2BBA40: ('forceClass',),
          0x2BB9C0: ('bodyRadius', 'bodyHeight'), 0x178FD0: ('scale',)}
SUBSTITUTE, WALL_RULE, COUNTER = 0x173AB0, 0x179E40, 0x1779D0
WALL_FIELDS = 'to', 'blend', 'start', 'low', 'high', 'angle', 'arc', 'flagsA', 'flagsB', 'minSpeed', 'stateMask', 'front', 'event'

OBJECTS, OBJECT_NAME = 0x2EA700, 0x225A10
SPAWNED = (14, 15) + tuple(range(29, 38)) + tuple(range(41, 49))
TICKS = 60.0


class Layout(dict):
    """The class object as the scripts read it: sequences and limbs by their place, all else from its memory."""

    def __init__(self, declared):
        super().__init__({s.place: script.constant('seq', s.name) for s in declared.sequences if s.place is not None})
        self.update({place: script.constant('limb', bone) for place, bone in declared.limbs})
        self.memory, self.asked = declared.memory, {}
        self.by_handle = {handle: script.constant('seq', one.name) for handle, one in declared.by_handle.items()}

    def sequence(self, handle):
        """A handle as a plain number: from a field of the object that this class has never set (0 = its first sequence)."""
        return self.by_handle.get(handle, script.NO_SEQUENCE)

    def at(self, offset, size):
        found = self.get(offset)
        if found is None:
            found = int.from_bytes(self.memory[offset:offset + size], 'little')
        self.asked[offset, size] = found
        return found


class CodeReader:
    """Follows one function and writes it as a code list. problems: [(where, text)]. states: class -> ([(address, priority)] of the
    objects of its states, the memory they lie in). unset: where the original reads a local variable that it has not set on some way"""

    def __init__(self, flow, world, writer):
        self.flow, self.world, self.writer, self.problems, self.states, self.unset = flow, world, writer, [], {}, []

    def blocks(self, function, event, arguments=(script.INSTANCE, script.OBJECT), this=script.OBJECT, cells=None):
        self.world.event = event
        return self.flow.explore(function, arguments, this, cells)

    def read(self, where, function, event, returns=None, **more):
        items = self.writer.write(self.blocks(function, event, **more), returns)
        self.problems += [(where, text) for text in dict.fromkeys(self.writer.problems)]
        if self.writer.unset:
            self.unset.append(where)
        return without_last_return(items)


def without_last_return(items):
    return items[:-1] if items and items[-1] == {'do': 'return'} else items


def read_class(reader, declared, layout, facts):
    """The entry of a class that can be played, without its slots."""
    world, name = reader.world, declared.name
    world.layout, world.fixed = layout, {VARIANT: 0}
    blocks = reader.blocks(declared.handlers['Init'], 'handler')
    world.fixed = {}
    objects = {address: cell for address, cell in reader.flow.machine.cells.items() if known(address) and script.HEAP <= address < script.STACK - 0x100000}
    states = world.states
    reader.states[name] = [(address, objects[address + STATE_PRIORITY][1]) for address in states], objects
    reader.writer.priorities = {address: objects[address + STATE_PRIORITY][1] for address in states}
    settings = _Settings(reader, name)
    init = settings.take(without_last_return(reader.writer.write(blocks)))
    reader.problems += [('%s, Init' % name, text) for text in dict.fromkeys(reader.writer.problems)]
    values = {'scale': 1.0, **{key: found.get(name, found.get('')) for key, found in facts.items()}, **settings.values}
    entry = {'values': values, 'subs': settings.subs, 'states': [_state(reader, name, address, objects) for address in states],
             'handlers': {}, 'walls': settings.walls, 'counters': settings.counters,
             'limbs': [{'bone': bone, 'offset': '%X' % (place - 4)} for place, bone in declared.limbs],
             'init': init, 'skipped': sorted(handler for handler in declared.handlers if handler in SKIPPED)}
    entry['states'].sort(key=lambda state: -state['priority'])
    for handler, function in declared.handlers.items():
        if handler != 'Init' and handler not in SKIPPED:
            entry['handlers'][handler] = reader.read('%s, %s' % (name, handler), function, 'handler')
    return entry


class _Settings:
    """Sorts the items of an Init into values, substitutions, wall rules, counters and the rest."""

    def __init__(self, reader, name):
        self.reader, self.name, self.values, self.subs, self.walls, self.counters = reader, name, {}, [], [], []

    def take(self, items):
        rest = []
        for item in items:
            function = int(item['fn'], 16) if 'fn' in item else None
            plain = 'if' not in item and not any(isinstance(value, list) and value and value[0] in ('var', 'call', 't', '?') for value in item.get('args', ()))
            if function in VALUES and plain:
                self.values.update(zip(VALUES[function], item['args']))
            elif function == SUBSTITUTE:
                self.subs.append({'from': item['args'][0][1], 'to': item['args'][1][1], 'at': item['at'], **({'if': item['if']} if 'if' in item else {})})
            elif function == COUNTER and 'if' not in item:
                window, to, chance = item['args']
                self.counters.append({'window': window[1], 'to': to[1], 'chance': chance})
            elif function == WALL_RULE and plain:
                self._wall(dict(zip(WALL_FIELDS, item['args'])))
            else:
                rest.append(item)
        return rest

    def _wall(self, rule):
        front = rule.pop('front')
        rule['to'] = rule['to'][1]
        rule['anyFlag'] = [rule.pop('flagsA'), rule.pop('flagsB')]
        rule['event'] = rule['event'][1] or None if isinstance(rule['event'], list) else None
        self.walls.insert(self.front if front else len(self.walls), rule)
        self.front += front

    front = 0                       # so many rules at the beginning want to stay in front


def _state(reader, class_name, address, objects):
    """One state object. Its functions read the sequences, variables and numbers that the constructor has put into it."""
    memory = reader.world.program

    def field(offset):
        return objects[address + offset][1]
    name, table = memory.text(field(STATE_NAME)), field(0)
    code = {}
    for offset, part in STATE_PARTS.items():
        function = memory.u32(table + offset)
        if not _is_function(reader.world, function):
            continue
        items = reader.read('%s, state %s, %s' % (class_name, name, part), function, 'state', 'bool' if part == 'canEnter' else None,
                            arguments=(script.OBJECT,), this=address, cells=objects)
        if items:
            code[part] = items
    return {'name': name, 'priority': field(STATE_PRIORITY), 'mask': field(STATE_MASK), 'code': code}


def _is_function(world, address):
    section = world.program.section('.text')
    return section[0] <= address < section[1]


def spawned_objects(program, decode):
    """The objects that SpawnAttack makes: runs the function that registers them all."""
    machine = FlatMachine(program, decode)
    give_services(machine)
    manager, table = machine.allocate(0x400), machine.allocate(0x100)
    found, names = [], {}

    def register(m):
        found.append(m.argument(1))
        return 0, 8

    def set_name(m):
        names[m.registers[1]] = m.text(m.argument(0))
        return 0, 4
    machine.write(manager, 4, table)
    machine.write(table + 8, 4, machine.fake(register))
    machine.hooks[OBJECT_NAME] = set_name
    machine.call(OBJECTS, this=manager)
    entries = [_object(machine, address, names.get(address + 8)) for address in found]
    return sorted((entry for entry in entries if entry['type'] in SPAWNED), key=lambda entry: entry['type'])


def _object(machine, address, name):
    """Fields: 10 life in ticks, 14 speed, 24 radius, 2C last radius, 3C ticks until then (0 = does not grow)."""
    number, = machine.values(address + 0xC, 'I')
    life, speed = machine.values(address + 0x10, '2f')
    radius, last, growing = (machine.values(address + offset, 'f')[0] for offset in (0x24, 0x2C, 0x3C))
    return {'type': number, 'name': name, 'kind': 'flies' if speed else 'grows', 'radius': radius, 'endRadius': last if growing else radius,
            'seconds': float32(life / TICKS), 'growSeconds': float32(growing / TICKS), 'speed': speed, 'attack': None}
