"""The graph of a function (flow.py) -> a code list of program.json.

An expression in the list counts at its place. So each value is written there as the program would work it out again, and
only if something it reads has changed since then, the list keeps it in a temporary: a "let" where the program has read it.
A value that depends on the way (phi) becomes a condition ? a : b if that says the same, else a temporary set on each way."""
import struct

from . import values as v
from .machine import STACK
from .script import HEAP, PARTNER_INSTANCE
from .values import Node, known

MOST_REPEATED = 12                  # a condition of this size may be repeated on several items instead of a jump
MOST_ITEMS = 4
MOST_WAYS = 60
MOST_TEMPORARIES = 64               # so many has a run of the byte code

STATE_PRIORITY, IS_PLAYING, TARGET = '3', '1729B0', '172D20'
LINKS = {'Offer': 'offer', 'OfferNoWhiff': 'offer', 'OfferEx': 'offer', 'Branch': 'branch', 'ToState': 'to_state'}
CONSTANTS = ('seq', 'limb', 'button', 'object', 'attack', 'window', 'text')
OPPOSITE = {'==': '!=', '!=': '==', '<': '>=', '>=': '<', '>': '<=', '<=': '>', '<u': '>=u', '>=u': '<u', '>u': '<=u', '<=u': '>u'}


class Unwritable(Exception):
    """A value for which the list has no expression."""


def float32(value):
    """The shortest number that is the same 32-bit float."""
    if value != value or value in (float('inf'), float('-inf')):
        raise Unwritable('a float without a value')
    bits = struct.pack('<f', value)
    for digits in range(1, 10):
        short = float('%.*g' % (digits, value))
        if struct.pack('<f', short) == bits:
            return short
    return struct.unpack('<f', bits)[0]


# ------------------------------------------------------------------------------------------------- conditions as lists

def j_not(e):
    if isinstance(e, bool):
        return not e
    if e[0] == 'not':
        return e[1]
    if e[0] in OPPOSITE:
        return [OPPOSITE[e[0]]] + e[1:]
    if e[0] in ('and', 'or'):
        return ['or' if e[0] == 'and' else 'and'] + [j_not(part) for part in e[1:]]
    return ['not', e]


def _j_join(head, a, b):
    decides = head == 'or'
    if isinstance(a, bool):
        return a if a == decides else b
    if isinstance(b, bool):
        return b if b == decides else a
    parts = (a[1:] if a[0] == head else [a]) + (b[1:] if b[0] == head else [b])
    different = []
    for part in parts:
        if part not in different:
            different.append(part)
    return different[0] if len(different) == 1 else [head] + different


def j_and(a, b):
    return _j_join('and', a, b)


def j_or(a, b):
    return _j_join('or', a, b)


def size(e):
    return sum(size(part) for part in e[1:]) + 1 if isinstance(e, list) else 1


class Part:
    """A block of the list. items: [(item, needs)], condition: (expression, needs). needs = nodes the expression rests on;
    it may be repeated further down as long as all of them are still valid there."""
    __slots__ = ('items', 'condition', 'ways', 'value', 'before', 'start', 'end')

    def __init__(self, start=None):
        self.before, self.start, self.end = 0, start, None
        self.empty()

    def empty(self):
        """Also for a part whose contents have moved into another one: nothing may still be done with it."""
        self.items, self.condition, self.ways, self.value = [], None, [], None


class Line:
    """One item with the state of the program in front of it and the condition it has so far."""
    __slots__ = ('item', 'place', 'condition', 'needs', 'sets')

    def __init__(self, item, place, sets=()):
        self.item, self.place, self.condition, self.needs, self.sets = item, place, True, (), sets


class Writer:
    """write( blocks, returns ) -> list of items. problems: texts of what became "unknown"."""

    def __init__(self, program, known_functions):
        self.program, self.known = program, known_functions
        self.unset = False                          # does the last list use a value that some way has not set
        self.priorities = {}                        # address of a state object -> its priority

    def write(self, blocks, returns=None):
        self.blocks, self.returns, self.problems, self.unset = blocks, returns, [], False
        self.kept, self.kinds, self.phis, self.valid_memo = {}, {}, {}, {}
        self._dominators()
        while True:                                 # writing finds values to keep; keeping them may need more
            before = len(self.kept), dict(self.kinds)
            parts = self._parts()
            if (len(self.kept), self.kinds) == before:
                break
        self.ways = self._simplify(parts)
        return self._lines(self.ways)

    # -------------------------------------------------------------------------------------------------- what still counts

    def _version(self, place, key):
        return place.versions.get(key, 0)

    def valid(self, value, place):
        """Would this expression, worked out at this place, still give the value it had when the program read it?"""
        if known(value):
            return True
        key = value, id(place)
        found = self.valid_memo.get(key)
        if found is None:
            found = self.valid_memo[key] = self._valid(value, place)
        return found

    def _valid(self, value, place):
        op, args = value.op, value.args
        if op == 'var':
            return args[3] == (self._version(place, (args[0], args[1])), self._version(place, args[0]))
        if op == 'call':
            function = self.known.function(args[0])
            depends = function is not None and function.effect == 'world'
            return (not depends or args[2] == self._version(place, 'world')) and all(self.valid(part, place) for part in args[1])
        if op == 'partner':
            return args[0] == self._version(place, 'world')
        if op == 'running':
            return args[0] == self._version(place, 'own')
        if op in ('result', 'param', 'arg'):
            return True
        if op == 'phi':
            expression = self.phi_expression(value)
            return expression is None or self.valid(expression, place)      # without one it lies in a temporary
        return all(self.valid(part, place) for part in args if part.__class__ is Node)

    # ------------------------------------------------------------------------------------------------------ choices of ways

    def _dominators(self):
        """dominator[n]: the last block that lies on every way to block n."""
        self.dominator, depth = {0: None}, {0: 0}
        for block in self.blocks[1:]:
            meet = None
            for edge in block.incoming:
                other = edge.source.number
                while meet is not None and meet != other:
                    if depth[meet] >= depth[other]:
                        meet = self.dominator[meet]
                    else:
                        other = self.dominator[other]
                meet = other
            self.dominator[block.number], depth[block.number] = meet, depth[meet] + 1

    def dominates(self, first, second):
        while second is not None and second != first:
            second = self.dominator[second]
        return second is not None

    def phi_expression(self, phi):
        """The value as an expression that counts at the start of its block, or None."""
        if phi not in self.phis:
            self.phis[phi] = None
            self.phis[phi] = self._phi_expression(phi)
        return self.phis[phi]

    def _phi_expression(self, phi):
        number, values = phi.args
        block, top = self.blocks[number], self.dominator[number]
        self.steps = 0

        def along(edge):
            self.steps += 1
            if self.steps > MOST_WAYS:
                raise Unwritable('too many ways')
            return spelled(values[edge.order]) if edge.target is block else behind(edge.target)

        def spelled(value):
            expression = self.phi_expression(value) if value.__class__ is Node and value.op == 'phi' else None
            return value if expression is None else expression

        def behind(b):
            if b.end == 'goto':
                return along(b.edges[0])
            if b.end != 'choice':
                raise Unwritable('a way that ends')
            return v.choose(spelled(b.condition), along(b.edges[0]), along(b.edges[1]))
        try:
            expression = behind(self.blocks[top])
        except Unwritable:
            return None
        if not self.valid(expression, block.start) or not self._set_before(expression, number):
            return None
        return expression

    def _set_before(self, value, number, seen=None):
        """Do all results of calls in this expression come from blocks that every way to block "number" passes?"""
        if value.__class__ is not Node:
            return True
        if value.op in ('result', 'phi'):
            if value.op == 'phi' and self.phi_expression(value) is not None:
                return self._set_before(self.phi_expression(value), number)
            return self.dominates(self._home(value), number)
        parts = value.args[1] if value.op == 'call' else value.args
        return all(self._set_before(part, number) for part in parts)

    def _home(self, value):
        if value.op == 'phi':
            return value.args[0]
        if not hasattr(self, 'homes') or self.homes[0] is not self.blocks:
            self.homes = self.blocks, {item.data[2]: block.number for block in self.blocks for item in block.items if item.kind == 'call'}
        return self.homes[1][value]

    # ------------------------------------------------------------------------------------------------------------ expressions

    def temporary(self, value, kind=None):
        """The value from a temporary. The next round writes the "let" that sets it, as the kind that is wanted here: the address of a
        text is only a number until somebody wants a text."""
        if value not in self.kept:
            self.kept[value] = len(self.kept)
        kind = _KIND.get(kind, kind)
        if self.kinds.get(value) in (None, 'int'):
            self.kinds[value] = kind if kind and kind != 'bool' else _KIND.get(value.kind)
        return ['t', self.kept[value]]

    def expression(self, value, place, kind=None, needs=None):
        """value as an expression at this place. kind: what is wanted there. needs: collects what the expression rests on."""
        if value.__class__ is not Node:
            return self._constant(value, kind)
        if not self.valid(value, place):
            for (who, offset), (version, stored) in place.stored.items():
                if stored is value and version == (self._version(place, (who, offset)), self._version(place, who)) and \
                        not (value.kind == 'f') ^ (self.known.variables[offset][0] == 'f32'):
                    return ['var', who, '%X' % offset]
            if value.op in ('var', 'call', 'partner') or value.op == 'phi':
                return self.temporary(value, kind)
        elif needs is not None and value.op in ('var', 'call', 'partner', 'result', 'phi'):
            needs.add(value)
        method = getattr(self, '_e_' + _METHODS.get(value.op, value.op), None)
        if method is None:
            raise Unwritable(_short(value))
        return method(value, place, kind, needs)

    def _constant(self, value, kind):
        if kind in ('float', 'f', 'dir'):
            return float32(value if isinstance(value, float) else v.bits_float(value))
        if isinstance(value, float):
            raise Unwritable('float %g where %s is wanted' % (value, kind))
        if kind in ('bool', 'b'):
            return bool(value)
        value = v.signed(value)
        if kind in ('attack', 'window', 'text'):
            text = self.known.text(value) if value else ''
            if text is None:
                raise Unwritable('no text at %X' % value)
            return [kind, text]
        if kind == 'object':
            return ['object', value]
        if kind == 'seq':
            if value in (0, -1, 0xFFFF):
                return ['seq', None]
            raise Unwritable('sequence %d' % value)
        if kind == 'who':
            if value == 0:
                return -1
            if value == -1:                         # "the one I have as a target", see 1733B0
                return ['call', TARGET]
            raise Unwritable('entity %d' % value)
        if kind in ('limb', 'button', 'bone', 'pointer'):
            raise Unwritable('%s %X' % (kind, value & v.MASK))
        return value

    def _e_var(self, value, place, kind, needs):
        real = value.kind == 'f'
        if kind in ('float', 'f') and not real or kind == 'int' and real:
            raise Unwritable('variable %X as %s' % (value.args[1], kind))
        return ['var', value.args[0], '%X' % value.args[1]]

    def _e_low(self, value, place, kind, needs):
        """A register of which only one byte is set. As an answer yes or no that byte is all that counts."""
        if kind != 'bool':
            raise Unwritable(_short(value))
        return self.expression(v.truth(value.args[1]), place, kind, needs)

    def _e_partly(self, value, place, kind, needs):
        """A cell that some of the ways to this place have never written. The program finds there whatever lay in the memory; so 0 is
        as right as any other number. It happens with the buttons in the offers of the computer's fighters, which nobody asks."""
        self.unset = True
        return self.expression(self._without_junk(value), place, kind, needs)

    def _e_junk(self, value, place, kind, needs):
        """A part of a state's own object that nobody ever writes; the objects lie in memory that begins with 0. What an earlier call
        left on the stack is not that: it stays unreadable."""
        if value.args[0] != 'never written' or len(value.args) < 2 or not HEAP <= value.args[1] < STACK - 0x100000:
            raise Unwritable(_short(value))
        self.unset = True
        return self.expression(self._without_junk(value), place, kind, needs)

    def _without_junk(self, value):
        if value.__class__ is not Node or value.op not in ('partly', 'junk'):
            return value
        if value.op == 'partly':
            return v.phi(value.args[0], [self._without_junk(part) for part in value.args[1]])
        if value.args[0] != 'never written':
            raise Unwritable(_short(value))
        return 0

    def _e_call(self, value, place, kind, needs):
        address, arguments = value.args[:2]
        function = self.known.function(address)
        if kind == 'text' and function.returns == 'bone':
            return self.expression(arguments[0], place, kind, needs)            # the name of a bone where only its name is wanted
        return ['call', '%X' % address] + self._arguments(function, arguments, place, needs)

    def _arguments(self, function, arguments, place, needs):
        kinds = [argument[1] for argument in function.arguments if argument]
        return [self.expression(value, place, kind, needs) for value, kind in zip(arguments, kinds)]

    def _e_partner(self, value, place, kind, needs):
        return ['call', '%X' % PARTNER_INSTANCE]

    def _e_result(self, value, place, kind, needs):
        return self.temporary(value)

    def _e_param(self, value, place, kind, needs):
        return ['param', value.args[0]]

    def _e_bits(self, value, place, kind, needs):
        """A parameter that is used as a float; anything else would be a float variable that is listed as a whole number."""
        if value.args[0].op != 'param':
            raise Unwritable(_short(value))
        return self.expression(value.args[0], place, 'float', needs)

    def _e_phi(self, value, place, kind, needs):
        expression = self.phi_expression(value)
        return self.temporary(value, kind) if expression is None else self.expression(expression, place, kind or _KIND.get(value.kind), needs)

    def _e_constant(self, value, place, kind, needs):
        if kind not in (None, value.op, 'int'):
            raise Unwritable('%s where %s is wanted' % (value.op, kind))
        return [value.op, value.args[0]]

    def _e_running(self, value, place, kind, needs):
        """A sequence that is none stands for the running one where its length or speed is asked."""
        if not self.valid(value, place):
            raise Unwritable('the sequence that ran before')
        return ['seq', None]

    def _e_record(self, value, place, kind, needs):
        """A pointer to a sequence's record stands for the sequence."""
        return self.expression(value.args[0], place, 'seq', needs)

    def _e_vec(self, value, place, kind, needs):
        """Axes of the program (right, up, forward) -> forward, left, up."""
        x, y, z = (self.expression(part, place, 'float', needs) for part in value.args)
        return ['vec', z, -x if isinstance(x, float) else ['neg', x], y]

    def _e_angles(self, value, place, kind, needs):
        return ['angles'] + [self.expression(part, place, 'float', needs) for part in value.args]

    def _e_place(self, value, place, kind, needs):
        bone = value.args[0]
        if bone.__class__ is Node and bone.op == 'field' and bone.args[1:] == (0, 4):
            bone = bone.args[0]                     # the name lies in a small object and is read out of it
        if bone.__class__ is not Node or bone.kind != 'bone':
            raise Unwritable('a place without a bone')
        return ['place', self.known.text(bone.args[1][0])] + [self.expression(part, place, 'float', needs) for part in value.args[1:]]

    def _e_flags(self, value, place, kind, needs):
        if not known(*value.args):
            raise Unwritable('flags that depend on something')
        return [i for i in range(64) if value.args[i >> 5] >> (i & 31) & 1]

    def _e_choice(self, value, place, kind, needs):
        condition, a, b = value.args
        kind = kind or _KIND.get(value.kind)
        return ['?', self.expression(condition, place, 'bool', needs), self.expression(a, place, kind, needs), self.expression(b, place, kind, needs)]

    def _e_not(self, value, place, kind, needs):
        return j_not(self.expression(value.args[0], place, 'bool', needs))

    def _e_and(self, value, place, kind, needs):
        result = True
        for part in value.args:
            result = j_and(result, self.expression(part, place, 'bool', needs))
        return result

    def _e_or(self, value, place, kind, needs):
        result = False
        for part in value.args:
            result = j_or(result, self.expression(part, place, 'bool', needs))
        return result

    def _e_int(self, value, place, kind, needs):
        """Whole number operators."""
        return [value.op] + [self.expression(part, place, 'int', needs) for part in value.args]

    def _e_real(self, value, place, kind, needs):
        """Operators of floats: '+f' ..."""
        return [value.op[:-1]] + [self.expression(part, place, 'float', needs) for part in value.args]

    def _e_function(self, value, place, kind, needs):
        return ['call', _FUNCTIONS[value.op], self.expression(value.args[0], place, 'float', needs)]

    def _e_abs(self, value, place, kind, needs):
        return ['abs', self.expression(value.args[0], place, 'float', needs)]

    def _e_float(self, value, place, kind, needs):
        return ['float', self.expression(value.args[0], place, 'int', needs)]

    def _e_cut(self, value, place, kind, needs):
        return ['int', self.expression(value.args[0], place, 'float', needs)]

    def _e_compare(self, value, place, kind, needs):
        a, b = value.args
        if value.op.endswith('f'):
            return [value.op[:-1], self.expression(a, place, 'float', needs), self.expression(b, place, 'float', needs)]
        for one, other in ((a, b), (b, a)):
            if one.__class__ is Node and one.op == 'state':
                return [value.op, ['call', STATE_PRIORITY], self._priority(other)]
            if _is_running(one):
                asked = self._playing(one, other, place, needs)
                return asked if value.op == '==' else j_not(asked)
        kinds = {part.kind for part in (a, b) if part.__class__ is Node} - {'c', 'b'}
        if 'who' in kinds:
            return self._compare_who(value.op, a, b, place, needs)
        kind = _KIND.get(kinds.pop() if len(kinds) == 1 else 'i')
        if kind != 'int' and value.op not in ('==', '!='):
            raise Unwritable(_short(value))
        return [value.op, self.expression(a, place, kind, needs), self.expression(b, place, kind, needs)]

    def _playing(self, running, other, place, needs):
        """Is this other sequence the running one?"""
        if other.__class__ is not Node:
            return False                                # a pointer to nothing
        if _is_running(other):
            return True
        if other.op == 'phi' and any(_is_running(way) for way in other.args[1]):
            block, ways = other.args
            return self.expression(v.node('phi', block, tuple(_same_sequence(running, way) for way in ways), kind='b'), place, 'bool', needs)
        if other.op == '?':
            condition, yes, no = other.args
            return self.expression(v.choose(condition, _same_sequence(running, yes), _same_sequence(running, no)), place, 'bool', needs)
        return ['call', IS_PLAYING, self.expression(other, place, 'seq', needs)]

    def _priority(self, state):
        """Which state is the running one? Their priorities are all different, so these are compared."""
        if state not in self.priorities:
            raise Unwritable('a state that the class does not have')
        return self.priorities[state]

    def _compare_who(self, relation, a, b, place, needs):
        """The program has 0 for nobody and counts from 1, the engine has -1 and counts from 0."""
        relation = {'>': '!=', '<=': '=='}.get(relation, relation) if known(b) and b == 0 else relation
        if relation not in ('==', '!='):
            raise Unwritable('comparison %s of entities' % relation)
        return [relation, self.expression(a, place, 'who', needs), self.expression(b, place, 'who', needs)]

    # -------------------------------------------------------------------------------------------------------------- blocks

    def _parts(self):
        parts = [Part(block.start) for block in self.blocks]
        self.homes = self.blocks, {item.data[2]: block.number for block in self.blocks for item in block.items if item.kind == 'call'}
        lets = self._lets()
        for block, part in zip(self.blocks, parts):
            waiting = lets.get(block.number, [])
            for index, item in enumerate(block.items):
                part.items += [self._let(value, item.place, block) for at, value in waiting if at == index]
                part.items.append(Line(*self._item(item)))
            part.items += [self._let(value, block.place, block) for at, value in waiting if at >= len(block.items)]
            self._end(block, part, parts)
        return parts

    def _lets(self):
        """{block: [(items before it, value)]} for all values to keep that are no results of calls."""
        lets = {}
        for value in list(self.kept):
            if value.op == 'result':
                continue
            if value.op == 'phi':
                if self.phi_expression(value) is not None:
                    lets.setdefault(value.args[0], []).append((0, value))
                continue
            for block in self.blocks:
                at = block.seen.get(value)
                if at is not None and not any(other is not block and value in other.seen and self.dominates(other.number, block.number)
                                              for other in self.blocks[:block.number]):
                    lets.setdefault(block.number, []).append((at, value))
        return lets

    def _let(self, value, place, block):
        number = self.kept[value]
        source = self.phi_expression(value) if value.op == 'phi' else value
        return Line(self._try({'do': 'let', 'at': ['%X' % block.at], 't': number},
                              lambda item: item.update(val=self.expression(source, place, self.kinds[value]))), place, (number,))

    def _try(self, item, fill):
        try:
            fill(item)
            return item
        except Unwritable as why:
            self.problems.append(str(why))
            return {'do': 'unknown', 'at': item['at'], 'why': str(why)}

    def _item(self, item):
        at = ['%X' % address for address in item.at]
        if item.kind == 'unknown':
            self.problems.append(item.data)
            return {'do': 'unknown', 'at': at, 'why': item.data}, item.place
        if item.kind == 'store':
            return self._try({'do': 'store', 'at': at}, lambda made: self._store(made, item)), item.place
        function, arguments, result = item.data
        made = {'do': LINKS.get(function.name, 'call'), 'at': at, 'fn': '%X' % function.address}
        sets = ()
        if result in self.kept:
            made['t'], sets = self.kept[result], (self.kept[result],)

        def fill(made):
            written = self._arguments(function, arguments, item.place, None)
            if function.name in LINKS:
                made.update(zip([argument[0] for argument in function.arguments if argument], written))
            else:
                made['args'] = written
        return self._try(made, fill), item.place, sets

    def _store(self, made, item):
        who, offset, _, value = item.data
        kind = self.known.variables[offset][0]
        made['var'] = ['var', who, '%X' % offset]
        made['val'] = self.expression(value, item.place, {'f32': 'float', 'who': 'who', 'seq': 'seq', 'dir': 'dir'}.get(kind, 'int'))

    def _end(self, block, part, parts):
        """The way out, with what has to be set on it for the phis of the next block."""
        part.end = block.place
        if block.end == 'stuck':
            self.problems.append(block.value)
            part.items.append(Line({'do': 'unknown', 'at': ['%X' % block.at], 'why': block.value}, block.place))
        elif block.end == 'return':
            if self.returns:
                def fill(item):
                    value = v.low(block.value, 8) if self.returns == 'bool' else block.value
                    item['val'] = self.expression(value, block.place, self.returns)
                part.value = self._try({'do': 'return', 'at': ['%X' % block.at]}, fill)
        else:
            if block.end == 'choice':
                needs = set()
                try:
                    part.condition = self.expression(block.condition, block.place, 'bool', needs), tuple(needs)
                except Unwritable as why:
                    self.problems.append(str(why))
                    part.items.append(Line({'do': 'unknown', 'at': ['%X' % block.at], 'why': 'condition: ' + str(why)}, block.place))
                    part.condition = True, ()
            part.ways = [self._way(edge, parts) for edge in block.edges]

    def _way(self, edge, parts):
        target = edge.target
        lets = []
        for value in list(self.kept):
            if value.op == 'phi' and value.args[0] == target.number and self.phi_expression(value) is None:
                source, number = value.args[1][edge.order], self.kept[value]
                item = self._try({'do': 'let', 'at': ['%X' % target.at], 't': number},
                                 lambda made: made.update(val=self.expression(source, edge.place, self.kinds[value])))
                lets.append(Line(item, edge.place, (number,)))
        if not lets:
            return parts[target.number]
        between = Part(edge.place)
        between.items, between.ways, between.end = lets, [parts[target.number]], edge.place
        return between

    # ------------------------------------------------------------------------------------------------------- simpler graph

    def _simplify(self, parts):
        first = parts[0]
        changed = True
        while changed:
            changed = False
            order = _order(first)
            for part in order:
                changed |= self._simpler(part)
        return first

    def _simpler(self, part):
        """One step on this part; True if something has changed. "before" may stay too high until the next round, never too low."""
        for i, way in enumerate(part.ways):
            if not way.items and len(way.ways) == 1 and way.condition is None:
                part.ways[i] = way.ways[0]
                if way.before == 1:
                    way.empty()
                else:
                    way.before, part.ways[i].before = way.before - 1, part.ways[i].before + 1
                return True
        if len(part.ways) == 2:
            yes, no = part.ways
            if isinstance(part.condition[0], bool) or yes is no:
                part.ways, part.condition = [yes if part.condition[0] is not False else no], None
                return True
            if self._short_circuit(part, yes, no):
                return True
            for way, other, condition in ((yes, no, part.condition), (no, yes, (j_not(part.condition[0]), part.condition[1]))):
                if self._fits_in(part, way, condition) and way.ways[0] in (other, *(other.ways if self._can_follow(part, way, other) else ())):
                    self._take_in(part, way, condition)
                    part.end = way.ways[0].start        # there everything has a new version that one of the ways has changed
                    part.ways[part.ways.index(way)] = way.ways[0]
                    way.empty()
                    return True
        elif len(part.ways) == 1 and part.ways[0].before == 1:
            following = part.ways[0]
            part.items += following.items
            part.condition, part.ways, part.value, part.end = following.condition, following.ways, following.value, following.end
            following.empty()
            return True
        return False

    @staticmethod
    def _short_circuit(part, yes, no):
        condition, needs = part.condition
        for way, other, first in ((yes, no, True), (no, yes, False)):
            if way.items or way.condition is None or way.before != 1 or other not in way.ways:
                continue
            second, more = way.condition
            third = way.ways[1] if way.ways[0] is other else way.ways[0]
            to_other = second if way.ways[0] is other else j_not(second)
            to_other = j_or(j_not(condition) if first else condition, to_other)
            part.condition, part.ways = (to_other, tuple(set(needs) | set(more))), [other, third]
            way.empty()
            return True
        return False

    def _can_follow(self, part, way, other):
        """if a / else b: both go on at the same place, and the condition still counts behind a."""
        return other.before == 1 and len(other.ways) == 1 and self._fits_in(part, other, part.condition) and \
            self._still(part.condition, [line.place for line in other.items] + [way.end])

    def _still(self, condition, places):
        return all(self.valid(node, place) for node in condition[1] for place in places)

    def _fits_in(self, part, way, condition):
        """May the items of this way stand in the part, each with the condition?"""
        if way.before != 1 or len(way.ways) != 1 or not way.items or len(way.items) > MOST_ITEMS:
            return False
        if len(way.items) > 1 and size(condition[0]) > MOST_REPEATED or any(line.sets for line in way.items):
            return False
        return self._still(condition, [line.place for line in way.items])

    @staticmethod
    def _take_in(part, way, condition):
        for line in way.items:
            line.condition = j_and(condition[0], line.condition)
            line.needs = tuple(set(line.needs) | set(condition[1]))
            part.items.append(line)

    # ------------------------------------------------------------------------------------------------------------------ list

    def _lines(self, first):
        order = _order(first)
        lines, wanted = [], {}
        for i, part in enumerate(order):
            following = order[i + 1] if i + 1 < len(order) else None
            lines.append(('label', part))
            for line in part.items:
                item = dict(line.item)
                if line.condition is not True:
                    item['if'] = line.condition
                lines.append(('item', item))
            if part.value:
                lines.append(('item', part.value))
            elif not part.ways:
                if following is not None:
                    lines.append(('item', {'do': 'return'}))
            elif len(part.ways) == 1:
                if part.ways[0] is not following:
                    lines.append(('jump', part.ways[0], True))
            else:
                (condition, _), (yes, no) = part.condition, part.ways
                if yes is following:
                    lines.append(('jump', no, j_not(condition)))
                else:
                    lines.append(('jump', yes, condition))
                    if no is not following:
                        lines.append(('jump', no, True))
        for line in lines:
            if line[0] == 'jump':
                wanted.setdefault(id(line[1]), None)
        return self._numbered(lines, wanted)

    def _numbered(self, lines, wanted):
        """Labels and temporaries get numbers in the order of the list."""
        items, temporaries = [], {}
        for line in lines:
            if line[0] == 'label' and id(line[1]) in wanted:
                wanted[id(line[1])] = 'L%d' % (1 + sum(name is not None for name in wanted.values()))
        for line in lines:
            if line[0] == 'label':
                if id(line[1]) in wanted:
                    items.append({'do': 'label', 'name': wanted[id(line[1])]})
            elif line[0] == 'jump':
                item = {'do': 'jump', 'to': wanted[id(line[1])]}
                if line[2] is not True:
                    item['if'] = _renumber(line[2], temporaries)
                items.append(item)
            else:
                items.append({key: _renumber(value, temporaries, key) for key, value in line[1].items()})
        if len(temporaries) > MOST_TEMPORARIES:
            kinds = {temporaries[number]: self.kinds[value] for value, number in self.kept.items() if number in temporaries}
            items = _share_temporaries(items, kinds)
        return items


def _share_temporaries(items, kinds):
    """Gives two temporaries of one kind the same number if the first is done with before the second begins. In a list whose jumps go
    forward "before" is the order of the list; whatever is alive in a loop lives as long as the loop."""
    lives, labels, loops = {}, {}, []
    for at, item in enumerate(items):
        if item['do'] == 'label':
            labels[item['name']] = at
        elif item['do'] == 'jump' and item['to'] in labels:
            loops.append((labels[item['to']], at))
        for number in _temporaries_of(item):
            lives[number] = lives.get(number, (at, at))[0], at
    for first, last in loops:
        for number, (begin, end) in lives.items():
            if begin <= last and end >= first:
                lives[number] = min(begin, first), max(end, last)
    shared, free, waiting, count = {}, {}, [], 0
    for number, (begin, end) in sorted(lives.items(), key=lambda pair: pair[1]):
        for other in [other for other in waiting if lives[other][1] < begin]:
            waiting.remove(other)
            free.setdefault(kinds[other], []).append(shared[other])
        if free.get(kinds[number]):
            shared[number] = free[kinds[number]].pop()
        else:
            shared[number], count = count, count + 1
        waiting.append(number)
    return [{key: _renumber(value, shared, key) for key, value in item.items()} for item in items]


def _temporaries_of(value, key=None):
    if key == 't':
        yield value
    elif isinstance(value, dict):
        for name, part in value.items():
            yield from _temporaries_of(part, name)
    elif isinstance(value, list):
        if len(value) == 2 and value[0] == 't':
            yield value[1]
        for part in value:
            yield from _temporaries_of(part)


def _renumber(e, numbers, key=None):
    if key == 't':
        return numbers.setdefault(e, len(numbers))
    if isinstance(e, list):
        if len(e) == 2 and e[0] == 't':
            return ['t', numbers.setdefault(e[1], len(numbers))]
        return [_renumber(part, numbers) for part in e]
    return e


def _order(first):
    """All parts that can be reached, each behind everything that leads to it; the second way directly behind if possible.
    Counts how many ways lead to each part."""
    parts, waiting = {id(first): first}, [first]
    first.before = 0
    while waiting:
        for way in waiting.pop().ways:
            if id(way) not in parts:
                parts[id(way)] = way
                way.before = 0
                waiting.append(way)
            way.before += 1
    left, order, ready = {key: part.before for key, part in parts.items()}, [], [first]
    while ready:
        part = ready.pop()
        order.append(part)
        for way in part.ways:
            left[id(way)] -= 1
            if left[id(way)] == 0:
                ready.append(way)
    return order


def _is_running(value):
    return value.__class__ is Node and value.op == 'record' and value.args[0].__class__ is Node and value.args[0].op == 'running'


def _same_sequence(running, other):
    return False if known(other) else v.compare('==', running, other)


def _short(value):
    text = repr(value)
    return text if len(text) < 160 else text[:157] + '...'


_KIND = {'i': 'int', 'f': 'float', 'b': 'bool', 'c': 'int', 'pointer': 'seq'}
_KIND.update({kind: kind for kind in CONSTANTS + ('who', 'dir', 'bone')})
_METHODS = {'?': 'choice', 'neg': 'int', '~': 'int', 'negf': 'real', 'int': 'cut'}
_METHODS.update({op: 'int' for op in ('+', '-', '*', '/', '%', '&', '|', '^', '<<', '>>', '>>>')})
_METHODS.update({op + 'f': 'real' for op in '+-*/'})
_METHODS.update({op: 'compare' for op in v.OPPOSITE})
_METHODS.update({op: 'constant' for op in CONSTANTS})
_FUNCTIONS = {'sin': '7', 'cos': '8', 'sqrt': '9'}
_METHODS.update({op: 'function' for op in _FUNCTIONS})
