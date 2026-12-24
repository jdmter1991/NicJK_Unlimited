"""default.xbe -> the contents of program.json: everything the program knows about the moves of the ten fighters.

The format is described in the contract (reports/11_moves_schema.md). One entry for each sequence function, not for each
class: a function that several classes share is read once, and the reader makes sure that it means the same in all of them."""
import collections
import hashlib
import json
import re
import struct

from ..common import FormatError
from . import classes, script, setup
from . import values as v
from .code import Writer, float32
from .flow import Flow
from .known import FORMATS, SIZES, load
from .machine import Machine
from .x86 import Decoder

SCHEMA = 2
PASSES = ('start', 'leave', 'end', 'frames')
VARIABLE_TYPES = {'who': 'i32', 'seq': 'i32', 'dir': 'f32'}
_FRAME = r'(-?\d+|last(?:-\d+)?)'
_STEPS = (('range', re.compile(_FRAME + r'(?: ?\.\. ?' + _FRAME + ')?$')), ('var', re.compile(_FRAME + r'\.\.' + _FRAME + r' var$')),
          ('repeat', re.compile(_FRAME + r' rep (\d+)$')), ('tween', re.compile(_FRAME + r'\[(\d+)\]' + _FRAME + '$')))


def step(text):
    """One text of the play list as a step."""
    for kind, form in _STEPS:
        found = form.match(text)
        if found:
            break
    else:
        raise FormatError('play list: "%s" is no step I know' % text)
    parts = found.groups()
    entry = {'text': text, 'kind': kind, 'first': _frame(parts[0])}
    if kind == 'repeat':
        return {**entry, 'last': entry['first'], 'ticks': int(parts[1])}
    entry['last'] = _frame(parts[-1] or parts[0])
    if kind == 'tween':
        entry['ticks'] = int(parts[1])
    return entry


def _frame(text):
    """Frames below 0 are the ticks of the blend in front of the clip; the text keeps them."""
    return text if text.startswith('last') else max(int(text), 0)


class Reader:
    """Reader(program).read() -> dict. say: gets one line for each piece of work. frames_of: name of a clip -> its ticks or None."""

    def __init__(self, program, all_code=False, frames_of=lambda clip: None, say=lambda text: None):
        decode = Decoder(program.memory)
        self.program, self.decode, self.frames_of, self.say = program, decode, frames_of, say
        self.known = load(program, decode, all_code)
        self.world = script.ScriptWorld(program, self.known, program.function_starts() | set(self.known.lines))
        self.flow = Flow(Machine(decode, self.world), self.world)
        self.code = classes.CodeReader(self.flow, self.world, Writer(program, self.known))
        self.problems = self.code.problems          # [(where, text)]: what became "unknown" or is not as expected

    def read(self, wanted=()):
        """wanted: classes to read, default all that can be played."""
        playable = self.known.data['playable']
        strange = [name for name in wanted if name not in playable]
        if strange:
            raise FormatError('no class %s that can be played; there are %s' % (', '.join(strange), ', '.join(playable)))
        names = [name for name in playable if not wanted or name in wanted]
        heads = self._class_heads()
        owners = [name for name in heads if name not in names and any(name in _above(heads, one) for one in names)]
        tables = self.tables = {name: self._declare(name) for name in owners + names}
        everybody = {}
        for name, declared in tables.items():
            for sequence in declared.sequences:
                everybody.setdefault(sequence.function, name)
        sequences = self._sequences(names, tables, everybody)
        for name in names:
            heads[name].update(self._playable(tables[name]))
        result = {'schema': SCHEMA, 'program': {'md5': self.known.data['program']['md5'], 'file': 'default.xbe'}, 'vars': {}, 'functions': {},
                  'helpers': {}, 'sequences': sequences, 'classes': heads, 'objects': classes.spawned_objects(self.program, self.decode)}
        result['vars'], result['functions'] = self._variables(result), self._functions(result)
        for name in names:
            used = _variables_in([heads[name]] + [one['events'] for one in sequences if name in one['classes']])
            heads[name]['init'] = self._first_values(tables[name], used) + heads[name]['init']
        return result

    # ------------------------------------------------------------------------------------------------------------- classes
    def _class_heads(self):
        heads = {}
        for number, (name, where) in enumerate(self.known.data['classes'].items()):
            found, parent = setup.name_and_parent(self.program, self.decode, where)
            if found != name:
                self.problems.append((name, 'the program calls this class %s' % found))
            heads[name] = {'parent': parent, 'index': number}
        return heads

    def _declare(self, name):
        declared = setup.declare(self.program, self.decode, self.known.data['classes'][name])
        self.say('%-10s %d sequences, %d handlers' % (name, len(declared.sequences), len(declared.handlers)))
        return declared

    def _playable(self, declared):
        entry = {'playable': True, 'slots': [[one.slot, one.name, '%X' % one.function, one.clip] for one in declared.sequences],
                 'capes': {str(one.slot): one.cape for one in declared.sequences if one.cape}}
        entry.update(classes.read_class(self.code, declared, classes.Layout(declared), self.known.data['facts']))
        v.forget_nodes()
        self.say('%-10s values, states, handlers, wall rules' % declared.name)
        return entry

    def _first_values(self, declared, used):
        """What a new fighter has in these variables before the Init runs, as stores; 0 is left out."""
        stores = []
        for offset in sorted(used):
            kind = self.known.variables[offset][0]
            place = self.known.place_of(offset)
            if place + SIZES[kind] > len(declared.instance):
                continue                            # code for one variant of a class that another one shares
            value, = struct.unpack_from('<' + FORMATS[kind], declared.instance, place)
            value = value - 1 if kind == 'who' else float32(value) if kind == 'f32' else value
            if value:
                stores.append({'do': 'store', 'at': ['%X' % declared.first_instance], 'var': ['var', 'own', '%X' % offset], 'val': value})
        return stores

    # ----------------------------------------------------------------------------------------------------------- sequences
    def _sequences(self, names, tables, owners):
        users = collections.OrderedDict()
        for name in names:
            for sequence in tables[name].sequences:
                users.setdefault(sequence.function, []).append((name, sequence))
        layouts = {name: classes.Layout(tables[name]) for name in names}
        entries = []
        for number, (function, used) in enumerate(users.items()):
            self._same_everywhere(used)
            while used:                         # nearly always one round: the function means the same in all classes
                entry, used = self._sequence(function, used, layouts, owners[function])
                entries.append(entry)
            v.forget_nodes()
            if number % 500 == 499:
                self.say('%d of %d sequences' % (number + 1, len(users)))
        order = list(self.known.data['classes'])
        return sorted(entries, key=lambda entry: (order.index(entry['owner']), entry['slot'], entry['func']))

    def _sequence(self, function, used, layouts, owner):
        """(entry, those of "used" that the entry is not right for: the code finds other sequences or bones in their class object)"""
        name, first = used[0]
        layout = self.world.layout = layouts[name]
        layout.asked = {}
        where, events = 'sequence %s (%X)' % (first.name, function), []
        steps = [text for code, text in first.events if code >= 0]
        codes = [code for code, _ in first.events if code >= 0]
        passes = [(on, on) for on in PASSES] + list(enumerate(codes))
        for on, code in passes if not first.name.startswith(self.known.unreachable) else ():
            events += [{'on': on, **item} for item in self.code.read('%s, %s' % (where, on), function, code)]
        others = [pair for pair in used if not self._same_object(layout, layouts[pair[0]])]
        used = [pair for pair in used if pair not in others]
        entry = {'name': first.name, 'owner': owner, 'func': '%X' % function, 'classes': [one for one, _ in used], 'slot': first.slot,
                 **self._clip(first), 'anim_overrides': {one: self._clip(other) for one, other in used if other.clip != first.clip},
                 'speed': float32(first.speed), 'flags': first.flags, 'category': first.category, 'tag': first.tag,
                 'next': self._next(first), 'steps': [step(text) for text in steps], 'events': events}
        return entry, others

    def _clip(self, sequence):
        frames = self.frames_of(sequence.clip)
        return {'anim': sequence.clip, **({} if frames is None else {'frames': frames})}

    def _next(self, sequence):
        if sequence.next is None:
            return None
        name, blend, start = sequence.next
        return {'to': self.program.text(name), 'blend': blend, 'start': start}

    def _same_everywhere(self, used):
        """All but the clip has to be the same in every class that uses the function."""
        first = used[0][1]
        for name, other in used[1:]:
            for field in ('name', 'slot', 'speed', 'flags', 'category', 'tag', 'events', 'next'):
                if getattr(other, field) != getattr(first, field):
                    self.problems.append(('sequence %s' % first.name, '%s differs in %s: %r, %r' % (
                        field, name, getattr(first, field), getattr(other, field))))

    @staticmethod
    def _same_object(layout, other):
        """Does the other class have the same in all fields that the code has read from the class object?"""
        return all(other.at(offset, size) == value for (offset, size), value in list(layout.asked.items()))

    # --------------------------------------------------------------------------------------------------------- dictionaries
    def _variables(self, result):
        """Those the code uses, and those that the engine reads or writes itself."""
        used = _variables_in(result)
        entries = {}
        for offset, (kind, name, role, mark) in sorted(self.known.variables.items()):
            if offset in used or role != '-':
                entry = {'type': VARIABLE_TYPES.get(kind, kind), 'name': name, 'mark': mark}
                if role != '-':
                    entry['role'] = role
                entries['%X' % offset] = entry
        return entries

    def _functions(self, result):
        used = {node[1] for node in nodes(result) if node[0] == 'call'} | {item['fn'] for item in items(result) if 'fn' in item}
        return {address: self.known.function(int(address, 16)).entry() for address in sorted(used, key=lambda text: int(text, 16))}


def _above(heads, name):
    """The classes a class comes from."""
    found = []
    while name in heads and name not in found:
        found.append(name)
        name = heads[name]['parent']
    return found[1:]


# ------------------------------------------------------------------------------------------------------------ walking the result
def items(value):
    """All items of all code lists in a value."""
    if isinstance(value, dict):
        if 'do' in value:
            yield value
        else:
            for part in value.values():
                yield from items(part)
    elif isinstance(value, list):
        for part in value:
            if isinstance(part, (dict, list)):
                yield from items(part)


def nodes(value):
    """All expressions in a value: lists that begin with a text."""
    if isinstance(value, dict):
        for part in value.values():
            if isinstance(part, (dict, list)):
                yield from nodes(part)
    elif isinstance(value, list):
        if value and isinstance(value[0], str):
            yield value
        for part in value:
            if isinstance(part, (dict, list)):
                yield from nodes(part)


def _variables_in(value):
    return {int(node[2], 16) for node in nodes(value) if node[0] == 'var'}


def text_of(result):
    """The file: one line for each entry, so that two versions can be compared."""
    def lines(value):
        if isinstance(value, dict):
            return '{\n%s\n}' % ',\n'.join(' %s: %s' % (json.dumps(key), _line(part)) for key, part in value.items()) if value else '{}'
        return '[\n%s\n]' % ',\n'.join(' ' + _line(part) for part in value) if value else '[]'
    parts = ['"%s": %s' % (key, _line(value) if key in ('schema', 'program') else lines(value)) for key, value in result.items()]
    return '{\n' + ',\n'.join(parts) + '\n}\n'


def _line(value):
    return json.dumps(value, ensure_ascii=True, allow_nan=False, separators=(',', ':'))


def digest(text):
    return hashlib.md5(text.encode('ascii')).hexdigest()


# -------------------------------------------------------------------------------------------------------------------- counts
def counts(result):
    """{name of the class: {what: how many}} for the classes that can be played, and {what: how many} of the whole. events: calls and
    stores; control: what only steers the list."""
    whole = collections.Counter(sequences=len(result['sequences']), variables=len(result['vars']), functions=len(result['functions']))
    of_class = {name: collections.Counter(slots=len(one['slots']), states=len(one['states']), substitutions=len(one['subs']),
                                          handlers=len(one['handlers']), walls=len(one['walls']))
                for name, one in result['classes'].items() if one.get('playable')}
    for one in result['sequences']:
        kinds = collections.Counter(item['do'] for item in one['events'])
        found = {'links': kinds['offer'] + kinds['branch'] + kinds['to_state'], 'events': kinds['call'] + kinds['help'] + kinds['store'],
                 'control': kinds['let'] + kinds['jump'] + kinds['label'] + kinds['return'], 'incomplete': int(kinds['unknown'] > 0)}
        whole.update(found)
        for name in one['classes']:
            of_class[name].update(found)
    whole['handlers'] = sum(one['handlers'] for one in of_class.values())
    whole['unknown'] = sum(item['do'] == 'unknown' for item in items(result))
    return of_class, whole
