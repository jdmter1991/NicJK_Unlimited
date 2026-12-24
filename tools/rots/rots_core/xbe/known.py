"""What is known about one version of the program: the file known_<md5>.json beside this one.

  program     md5 of the file, hash of the sections
  functions   address -> "group Name( argument ... ) result effect mark"
  values      address -> the constant a function always answers in a match between two players
  whole       functions of the scripts that the engine has finished as a whole, so they are one call; read with "all code" they
              are entered like the others
  entered     address ranges of script functions that are read together with their callers; "except" lists what is not
  variables   offset in the instance -> "type name role mark". Classes have variables of their own behind the common ones, so an
              offset can mean two things; "other sizes" gives such a one, by "offset:bytes", a number of its own
  globals     address -> what a read there gives
  names       address of an object that holds a name -> the name. Those that the program itself fills from a text at its start
              are found without a line here
  sounds      offset in the instance -> name of the sound that the constructor has put there
  ignored     address ranges where the scripts write and that nothing of a match reads
  unreachable moves that nobody can reach in a match, by the beginning of their names; their events are left out
  classes     name -> places of the class's table and constructor
  facts       numbers of the classes that no script says: name of the value -> class -> number, "" = all others

A function's line, for example  "gameplay Offer( input:bool to:seq blend:int start:int flags:int speed:float ) bool acts V":

  group     gameplay, helper, presentation, level, bot: as in the contract
  argument  name:kind, with * if the program passes a pointer to it; _ is passed along but no argument. handle: a place where the
            program keeps an effect that runs on; as a number, its offset in the instance, or 0 for one that nobody keeps
  result    a kind, or - for nothing
  effect    tick   pure, the same answer during the whole tick        world  pure, but gameplay calls may change the answer
            asks   changes nothing, but answers differently each time  shows  changes nothing the scripts can see
            acts   changes the world                                   runs   runs other script code: all variables may change
  mark      V read in the listing, I inferred, U unknown meaning
"""
import json
import os
import re

from ..common import FormatError
from . import values as v
from .image import FIRST_CODE
from .machine import Stuck
from .values import Node, known

GROUPS = ('gameplay', 'helper', 'presentation', 'level', 'bot')
KINDS = ('int', 'float', 'bool', 'seq', 'attack', 'window', 'limb', 'button', 'object', 'text', 'who', 'dir', 'vec', 'angles', 'place',
         'flags', 'bone', 'any')
EFFECTS = ('tick', 'world', 'asks', 'shows', 'acts', 'runs')
NODE_KINDS = {'float': 'f', 'bool': 'b', 'int': 'i'}
FORMATS = {'i32': 'i', 'f32': 'f', 'u8': 'B', 'i8': 'b', 'u16': 'H', 'i16': 'h', 'who': 'i', 'seq': 'i', 'dir': 'f'}
SIZES = {'i32': 4, 'f32': 4, 'u8': 1, 'i8': 1, 'u16': 2, 'i16': 2, 'who': 4, 'seq': 4, 'dir': 4}

HANDLE = 'handle'                   # in Function.arguments, instead of the mark of a pointer
HASH_NAME = 0x222FA0                # object = name( object, text )
_NAMED = re.compile(rb'\x68(....)\x68(....)\xE8(....)\x83\xC4\x08\xC3', re.S)      # push text; push object; call; add esp, 8; ret

_LINE = re.compile(r'(\w+) (\w+)\((.*)\) ([\w-]+) (\w+) ([VIU])$')


class Function:
    """One function of the game. arguments: [(name, kind, passed as a pointer) or None for each value on the stack]."""

    entered = False

    def __init__(self, address, line, removed, value=None):
        found = _LINE.match(line)
        if not found:
            raise FormatError('dictionary, %X: "%s"' % (address, line))
        self.address, self.removed, self.value = address, removed, value
        self.group, self.name, arguments, returns, self.effect, self.mark = found.groups()
        self.returns = None if returns == '-' else returns
        self.arguments = []
        for text in arguments.split():
            name, _, kind = text.partition(':')
            if kind == 'handle':
                self.arguments.append((name, 'int', HANDLE))
            else:
                self.arguments.append(None if text == '_' else (name, kind.rstrip('*'), kind.endswith('*')))
        kinds = [argument[1] for argument in self.arguments if argument] + ([self.returns] if self.returns else [])
        if self.group not in GROUPS or self.effect not in EFFECTS or set(kinds) - set(KINDS):
            raise FormatError('dictionary, %X: "%s"' % (address, line))

    @property
    def pure(self):
        return self.effect in ('tick', 'world')

    def entry(self):
        """As the contract wants it in program.json."""
        entry = {'name': self.name, 'class': self.group, 'args': [list(argument[:2]) for argument in self.arguments if argument],
                 'ret': self.returns, 'pure': self.pure}
        if self.value is not None:
            entry['value'] = self.value
        entry['mark'] = self.mark
        return entry

    def call(self, world, machine):
        """Notes the call and gives its result."""
        arguments = tuple(self._read(world, machine, number, argument) for number, argument in enumerate(self.arguments) if argument)
        if self.value is not None and self.pure:
            return self._constant()
        if self.pure:
            return world.pure(self.address, arguments, NODE_KINDS.get(self.returns, self.returns), 'world' if self.effect == 'world' else None)
        return world.act(self, arguments)

    def _constant(self):
        return int(self.value) if isinstance(self.value, bool) else self.value

    def _read(self, world, machine, number, argument):
        name, kind, pointer = argument
        value = machine.argument(number)
        if pointer == HANDLE:
            return _handle(world, value)
        if pointer:
            return world.pointed(machine, value, kind)
        if kind == 'float':
            return v.as_float(value)
        if kind == 'bool':
            return v.truth(v.low(value, 8))
        return value


def _handle(world, value):
    if value.__class__ is Node and value.op == 'phi':
        return v.phi(value.args[0], [_handle(world, way) for way in value.args[1]])
    if not known(value):
        raise Stuck('an effect at a place that is not known: %r' % value)
    return world.own_place(value)


class Entered:
    entered = True


class Known:
    def __init__(self, data, program, decode, all_code=False):
        self.data, self.program, self.decode = data, program, decode
        lines = data['functions'] if all_code else {**data['functions'], **data['whole']}
        self.lines = {int(address, 16): line for address, line in lines.items()}
        self.values = {int(address, 16): value for address, value in data['values'].items()}
        self.ranges = _ranges(data['entered']['ranges'])
        self.never = {int(address, 16) for address in data['entered']['except']}
        self.globals = {int(address, 16): value for address, value in data['globals'].items()}
        self.ignored = _ranges(data['ignored'])
        self.unreachable = tuple(data.get('unreachable', ()))
        self.sounds = {int(offset, 16): name for offset, name in data.get('sounds', {}).items()}
        self.named = named_objects(program.memory)
        self.variables = {}
        for offset, line in data['variables'].items():
            kind, name, role, mark = line.split()
            self.variables[int(offset, 16)] = kind, name, role, mark
        self.sizes = {}
        for place, number in data['other sizes'].items():
            offset, size = place.split(':')
            self.sizes[int(offset, 16), int(size)] = int(number, 16)
        self.functions, self.used = {}, set()

    def function(self, address):
        """Function, Entered or None."""
        found = self.functions.get(address)
        if found is None:
            if address in self.lines:
                found = Function(address, self.lines[address], removed_arguments(self.decode, address), self.values.get(address))
            elif address not in self.never and any(first <= address < last for first, last in self.ranges):
                found = Entered
            self.functions[address] = found
        if found is not None and not found.entered:
            self.used.add(address)
        return found

    def own_offset(self, offset, size):
        return self.sizes.get((offset, size), offset)

    def place_of(self, offset):
        """Where the variable with this number really lies in the instance."""
        return next((place for (place, _), number in self.sizes.items() if number == offset), offset)

    def variable_kind(self, offset, size):
        """Kind of the nodes of a variable."""
        entry = self.variables.get(offset)
        if entry is None:
            raise Stuck('variable %X is not in the list' % offset)
        if SIZES[entry[0]] != size:
            raise Stuck('variable %X is read with %d bytes, not %d' % (offset, size, SIZES[entry[0]]))
        return {'f32': 'f', 'who': 'who', 'seq': 'seq', 'dir': 'dir'}.get(entry[0], 'i')

    def global_value(self, address):
        return self.globals.get(address)

    def text(self, address):
        """The text at an address, or in the object that lies there."""
        return self.data['names'].get('%X' % address) or self.program.text(self.named.get(address, address))

    def is_ignored(self, address):
        return any(first <= address < last for first, last in self.ignored)


def named_objects(memory):
    """Address of an object -> address of the text that the program puts into it when it starts."""
    found = {}
    for call in _NAMED.finditer(memory):
        text, thing, way = (int.from_bytes(part, 'little') for part in call.groups())
        if call.start() + 15 + way & 0xFFFFFFFF == HASH_NAME:
            found[thing] = text
    return found


def _ranges(texts):
    return [tuple(int(end, 16) for end in ends) for ends in texts]


def removed_arguments(decode, address):
    """Bytes of arguments a function takes off the stack itself (ret n)."""
    seen, waiting = set(), [address] if address >= FIRST_CODE else []
    while waiting and len(seen) < 3000:
        at = waiting.pop()
        while at not in seen:
            seen.add(at)
            i = decode(at)
            if i.op == 'ret':
                return i.x[1]
            if i.op == 'jcc':
                waiting.append(i.x[1])
            elif i.op == 'jmp':
                if i.x[0] != 'i':
                    return 0
                waiting.append(i.x[1])
                break
            elif i.op in ('int3', 'bad'):
                break
            at += i.length
    return 0


def load(program, decode, all_code=False):
    """The knowledge about this program, or a FormatError if it is another one."""
    folder = os.path.dirname(os.path.abspath(__file__))
    found = []
    for name in sorted(os.listdir(folder)):
        if re.fullmatch(r'known_\w+\.json', name):
            with open(os.path.join(folder, name), encoding='utf-8') as file:
                data = json.load(file)
            if data['program']['hash'] == program.hash():
                return Known(data, program, decode, all_code)
            found.append(data['program']['name'])
    raise FormatError('%s is not a program I know (hash of its sections %s). Known: %s. Another version has its functions at other places, '
                      'so nothing is read' % (program.what, program.hash(), '; '.join(found) or 'none'))
