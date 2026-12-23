"""Expressions and code lists of program.json -> byte code of rots.dat.

The language is that of the contract (reports/11_moves_schema.md, sections 2.3, 3 and 5); the op codes are those of
codemp/game/bg_rots.h. Every value has a kind that is known here, so an instruction never looks at one. What does not
fit is an error with its place, never a guess.
"""
import struct

NONE = 0xFFFF
MAX_STACK, MAX_TEMPS, MAX_CELLS = 64, 64, 16

OPS = ('END INT WORD VAR SET_VAR TEMP SET_TEMP ARG PARAM POP JUMP JUMP_ZERO JUMP_SET CALL HELPER '
       'ADD SUB MUL DIV MOD NEG AND OR XOR SHL SHR SHR_U BIT_NOT NOT '
       'EQ NE LT LE GT GE LT_U LE_U GT_U GE_U '
       'ADD_F SUB_F MUL_F DIV_F NEG_F ABS_F EQ_F NE_F LT_F LE_F GT_F GE_F TO_FLOAT TO_INT').split()
NUMBER = {name: number for number, name in enumerate(OPS)}

CELLS = {'int': 1, 'float': 1, 'bool': 1, 'seq': 1, 'attack': 1, 'window': 1, 'limb': 1, 'button': 1, 'object': 1, 'text': 1,
         'who': 1, 'dir': 1, 'vec': 3, 'angles': 2, 'place': 4}
BUTTONS = 'FAST STRONG JUMP STALK GRASP CRITICAL CROUCH STUN THROW EXT2 L3 R3'.split()
FLOATS = {'float', 'dir'}
NUMBERS = {'int', 'bool'}
MAY_BE_MISSING = {'presentation', 'level', 'bot'}
LINKS = ('offer', 'branch', 'to_state')

_BOTH = {'+': 'ADD', '-': 'SUB', '*': 'MUL', '/': 'DIV'}
_INT = {'%': 'MOD', '&': 'AND', '|': 'OR', '^': 'XOR', '<<': 'SHL', '>>': 'SHR', '>>>': 'SHR_U'}
_COMPARE = {'==': 'EQ', '!=': 'NE', '<': 'LT', '<=': 'LE', '>': 'GT', '>=': 'GE'}
_UNSIGNED = {'<u': 'LT_U', '<=u': 'LE_U', '>u': 'GT_U', '>=u': 'GE_U'}
_CONSTANTS = {'seq', 'attack', 'window', 'limb', 'button', 'object', 'text'}

_FIELDS = {'offer': None, 'branch': None, 'to_state': None, 'call': {'fn', 'args', 't'}, 'help': {'fn', 'args', 't'},
           'store': {'var', 'val'}, 'let': {'t', 'val'}, 'jump': {'to'}, 'label': {'name'}, 'return': {'val'}, 'unknown': {'why'}}


class CodeError(ValueError):
    """The code says something that rots.dat cannot hold."""


def fits(kind, wanted):
    """May a value of this kind stand where another is wanted?"""
    if kind == wanted or 'any' in (kind, wanted):
        return True
    if kind in NUMBERS and wanted in NUMBERS:
        return True
    return {kind, wanted} in ({'who', 'int'}, {'dir', 'float'})      # a variable keeps an entity as an int, a direction as a float


def _f32(value):
    return struct.unpack('<f', struct.pack('<f', value))[0]


class Block:
    """Finished code: words, deepest stack, temporaries, cells of the result."""
    __slots__ = ('words', 'stack', 'temps', 'ret')

    def __init__(self, words, stack, temps, ret):
        self.words, self.stack, self.temps, self.ret = tuple(words), stack, temps, ret


class Coder:
    """Translates one code list.

    names       answers for the names of the program: seq, attack, window, limb, object, text, place, var, word, function, helper
    arguments   [(name, kind)] of a helper
    parameters  kinds of the parameters of an event
    ret         kind of the result or None"""

    def __init__(self, names, arguments=(), parameters=(), ret=None):
        self.names, self.arguments, self.parameters, self.ret = names, list(arguments), list(parameters), ret
        self.code, self.labels = [], {}
        self.depth, self.deepest, self.live = 0, 0, True
        self.temps = {}                       # number in the program -> (our number, kind)
        self.at = None

    # ---------------------------------------------------------------------------------------------------- instructions
    def emit(self, op, a=0, b=0, change=0):
        self.code.append([op, a, b])
        self.depth += change
        self.deepest = max(self.deepest, self.depth)

    def label(self):
        return object()

    def jump(self, op, target):
        self.emit(op, 0, target, 0 if op == 'JUMP' else -1)
        if op == 'JUMP':
            self.live = False

    def place(self, target):
        if target in self.labels:
            raise CodeError('label %s stands there twice' % target)
        self.labels[target] = len(self.code)
        self.live = True

    def number(self, value):
        if -32768 <= value <= 32767:
            self.emit('INT', 0, value & 0xFFFF, 1)
        else:
            self.emit('WORD', 0, self.names.word(value & 0xFFFFFFFF), 1)

    def real(self, value):
        self.emit('WORD', 0, self.names.word(struct.unpack('<I', struct.pack('<f', value))[0]), 1)

    # ----------------------------------------------------------------------------------------------------- expressions
    def value(self, e, wanted=None):
        """Puts a value on the stack and returns its kind."""
        kind = self._value(e, wanted)
        if wanted and not fits(kind, wanted):
            raise CodeError('%s where %s is wanted: %s' % (kind, wanted, _short(e)))
        return kind

    def _value(self, e, wanted):
        if isinstance(e, bool):
            self.number(int(e))
            return 'bool'
        if isinstance(e, int):
            self.number(e)
            return 'int'
        if isinstance(e, float):
            self.real(e)
            return 'float'
        if not isinstance(e, list) or not e or not isinstance(e[0], str):
            raise CodeError('no expression: %s' % _short(e))
        head = e[0]
        if head in _CONSTANTS:
            self._size(e, 2)
            self.number(getattr(self.names, head)(e[1]))
            return head
        if head in ('and', 'or', 'not'):
            return self._truth(e)
        if head in _BOTH or head in _COMPARE or head in _INT or head in _UNSIGNED:
            return self._pair(e)
        handler = getattr(self, '_' + _NODES[head], None) if head in _NODES else None
        if not handler:
            raise CodeError('unknown expression %s' % _short(e))
        return handler(e, wanted)

    @staticmethod
    def _size(e, size):
        if len(e) != size:
            raise CodeError('%s has %d parts, not %d' % (_short(e), len(e), size))

    def _vec(self, e, wanted):
        self._size(e, 4)
        for part in e[1:]:
            self.value(part, 'float')
        return 'vec'

    def _angles(self, e, wanted):
        self._size(e, 3)
        for part in e[1:]:
            self.value(part, 'float')
        return 'angles'

    def _place(self, e, wanted):
        self._size(e, 5)
        self.number(self.names.place(e[1]))
        for part in e[2:]:
            self.value(part, 'float')
        return 'place'

    def _var(self, e, wanted):
        self._size(e, 3)
        whose, number, kind = self._variable(e)
        self.emit('VAR', whose, number, 1)
        return kind

    def _variable(self, e):
        if not isinstance(e, list) or len(e) != 3 or e[0] != 'var' or e[1] not in ('own', 'partner'):
            raise CodeError('no variable: %s' % _short(e))
        number, kind = self.names.var(e[2])
        return int(e[1] == 'partner'), number, kind

    def _temp(self, e, wanted):
        self._size(e, 2)
        if e[1] not in self.temps:
            raise CodeError('temporary %s is read before it is set' % e[1])
        number, kind = self.temps[e[1]]
        self.emit('TEMP', 0, number, 1)
        return kind

    def _arg(self, e, wanted):
        self._size(e, 2)
        if not isinstance(e[1], int) or not 0 <= e[1] < len(self.arguments):
            raise CodeError('argument %s of %d' % (e[1], len(self.arguments)))
        first = sum(CELLS[kind] for _, kind in self.arguments[:e[1]])
        kind = self.arguments[e[1]][1]
        for cell in range(CELLS[kind]):
            self.emit('ARG', 0, first + cell, 1)
        return kind

    def _param(self, e, wanted):
        self._size(e, 2)
        if not isinstance(e[1], int) or not 0 <= e[1] < len(self.parameters):
            raise CodeError('parameter %s of an event with %d' % (e[1], len(self.parameters)))
        self.emit('PARAM', 0, e[1], 1)
        kind = self.parameters[e[1]]
        return (wanted or 'int') if kind == 'any' else kind

    def _call(self, e, wanted):
        if len(e) < 2:
            raise CodeError('call without a function')
        function = self.names.function(e[1])
        if not function['pure']:
            raise CodeError('%s changes something and may not stand in an expression' % function['name'])
        return self._run(function, e[2:], True)

    def _help(self, e, wanted):
        if len(e) < 2:
            raise CodeError('call without a helper')
        return self._run(self.names.helper(e[1]), e[2:], True)

    def _run(self, function, args, used):
        """A call; leaves its result on the stack. used: somebody wants the result."""
        kinds = [kind for _, kind in function['args']]
        if len(args) != len(kinds):
            raise CodeError('%s takes %d arguments, not %d' % (function['name'], len(kinds), len(args)))
        if used and function['ret'] is None:
            raise CodeError('%s has no result' % function['name'])
        if used and function.get('class') in MAY_BE_MISSING:
            raise CodeError('%s may be missing in the engine, but its result is used and the dictionary gives no value' % function['name'])
        for value, kind in zip(args, kinds):
            self.value(value, kind)
        cells = sum(CELLS[kind] for kind in kinds)
        if cells > MAX_CELLS:
            raise CodeError('%s takes %d cells' % (function['name'], cells))
        result = CELLS[function['ret']] if function['ret'] else 0
        self.emit('HELPER' if function['helper'] else 'CALL', cells, function['number'], result - cells)
        return function['ret']

    def _choice(self, e, wanted):
        self._size(e, 4)
        other, end = self.label(), self.label()
        self.test(e[1], other, False)
        kind = self.value(e[2], wanted)
        self.jump('JUMP', end)
        self.depth -= CELLS[kind]
        self.place(other)
        second = self.value(e[3], wanted)
        if not fits(second, kind) or CELLS[kind] != CELLS[second]:
            raise CodeError('%s or %s: %s' % (kind, second, _short(e)))
        self.place(end)
        return kind

    def _truth(self, e):
        """and, or, not as a value of 0 or 1."""
        if e[0] == 'not':
            self._size(e, 2)
            if self.value(e[1]) in FLOATS:
                raise CodeError('"not" of a float: %s' % _short(e))
            self.emit('NOT')
            return 'bool'
        no, end = self.label(), self.label()
        self.test(e, no, False)
        self.number(1)
        self.jump('JUMP', end)
        self.depth -= 1
        self.place(no)
        self.number(0)
        self.place(end)
        return 'bool'

    def test(self, e, target, when):
        """Jumps to target if the truth of e is when; else goes on."""
        head = e[0] if isinstance(e, list) and e else None
        if head == 'not' and len(e) == 2:
            return self.test(e[1], target, not when)
        if head in ('and', 'or'):
            if len(e) < 2:
                raise CodeError('empty "%s"' % head)
            if when == (head == 'or'):                  # the first part that decides jumps
                for part in e[1:]:
                    self.test(part, target, when)
                return None
            skip = self.label()
            for part in e[1:-1]:
                self.test(part, skip, not when)
            self.test(e[-1], target, when)
            self.place(skip)
            return None
        kind = self.value(e)
        if kind not in NUMBERS:
            raise CodeError('%s as a condition: %s' % (kind, _short(e)))
        self.jump('JUMP_SET' if when else 'JUMP_ZERO', target)
        return None

    def _pair(self, e):
        self._size(e, 3)
        head, a, b = e
        first = self._any_parameter(a, b) or self.value(a)
        second = self.value(b, first if _is_parameter(b) else None)
        if CELLS[first] != 1 or CELLS[second] != 1:
            raise CodeError('%s and %s: %s' % (first, second, _short(e)))
        real = first in FLOATS and second in FLOATS
        if not real and not fits(first, second):
            raise CodeError('%s and %s: %s' % (first, second, _short(e)))
        if head in _COMPARE:
            if head not in ('==', '!=') and not real and not self._counts(first, second):
                raise CodeError('%s cannot be ordered: %s' % (first, _short(e)))
            self.emit(_COMPARE[head] + ('_F' if real else ''), 0, 0, -1)
            return 'bool'
        if head in _BOTH and real:
            self.emit(_BOTH[head] + '_F', 0, 0, -1)
            return 'float'
        if real or not self._counts(first, second):
            raise CodeError('no arithmetic with %s and %s: %s' % (first, second, _short(e)))
        self.emit(_UNSIGNED.get(head) or _BOTH.get(head) or _INT[head], 0, 0, -1)
        return 'bool' if head in _UNSIGNED else 'int'

    def _any_parameter(self, a, b):
        """A parameter without a kind takes that of the number beside it."""
        if _is_parameter(a) and isinstance(b, float):
            return self.value(a, 'float')
        return None

    @staticmethod
    def _counts(*kinds):
        return all(kind in NUMBERS or kind == 'who' for kind in kinds)

    def _negative(self, e, wanted):
        self._size(e, 2)
        kind = self.value(e[1])
        if kind not in NUMBERS and kind not in FLOATS:
            raise CodeError('minus %s' % kind)
        self.emit('NEG_F' if kind in FLOATS else 'NEG')
        return 'float' if kind in FLOATS else 'int'

    def _absolute(self, e, wanted):
        self._size(e, 2)
        self.value(e[1], 'float')
        self.emit('ABS_F')
        return 'float'

    def _bits(self, e, wanted):
        self._size(e, 2)
        self.value(e[1], 'int')
        self.emit('BIT_NOT')
        return 'int'

    def _to_float(self, e, wanted):
        self._size(e, 2)
        self.value(e[1], 'int')
        self.emit('TO_FLOAT')
        return 'float'

    def _to_int(self, e, wanted):
        self._size(e, 2)
        self.value(e[1], 'float')
        self.emit('TO_INT')
        return 'int'

    # ----------------------------------------------------------------------------------------------------------- items
    def item(self, item):
        do = item.get('do')
        self.at = item.get('at')
        if do not in _FIELDS:
            raise CodeError('unknown item %r' % do)
        if do == 'unknown':
            raise CodeError('the reader could not express this: %s' % item.get('why'))
        condition = self.names.fold(item.get('if', True))
        if do == 'label':
            if 'if' in item:
                raise CodeError('a label with a condition')
            self._known(item, _FIELDS[do])
            self.place(item['name'])
            return
        if not self.live or (_is_constant(condition) and not condition):
            return                                           # nothing gets here, or never carried out
        if do == 'jump':
            self._known(item, _FIELDS[do])
            if _is_constant(condition):
                self.jump('JUMP', item['to'])
            else:
                self.test(condition, item['to'], True)
            return
        behind = self.label()
        if not _is_constant(condition):
            self.test(condition, behind, False)
        self._do(do, item)
        if not _is_constant(condition):
            self.place(behind)

    def _do(self, do, item):
        if do in LINKS:
            self._link(item)
            return
        self._known(item, _FIELDS[do])
        if do == 'store':
            whose, number, kind = self._variable(item['var'])
            given = self._value(self.names.fold(item['val']), kind)
            if (given in FLOATS) != (kind == 'float') or CELLS[given] != 1:        # an index may lie in an int variable
                raise CodeError('%s into a variable of kind %s' % (given, kind))
            self.emit('SET_VAR', whose, number, -1)
        elif do == 'let':
            self._keep(item['t'], self.value(self.names.fold(item['val'])))
        elif do in ('call', 'help'):
            self._call_item(do, item)
        elif do == 'return':
            self._return(item)

    def _call_item(self, do, item):
        function = self.names.helper(item['fn']) if do == 'help' else self.names.function(item['fn'])
        kept = 't' in item
        kind = self._run(function, [self.names.fold(value) for value in item.get('args', [])], kept)
        if kept:
            self._keep(item['t'], kind)
        elif kind:
            self.emit('POP', 0, CELLS[kind], -CELLS[kind])

    def _link(self, item):
        function = self.names.function(item['fn'])
        names = [name for name, _ in function['args']]
        self._known(item, set(names) | {'fn', 't'})
        missing = [name for name in names if name not in item]
        if missing:
            raise CodeError('%s without %s' % (item['do'], ', '.join(missing)))
        kind = self._run(function, [self.names.fold(item[name]) for name in names], 't' in item)
        if 't' in item:                                     # whether an offer was taken
            self._keep(item['t'], kind)
        elif kind:
            self.emit('POP', 0, CELLS[kind], -CELLS[kind])

    def _keep(self, numbers, kind):
        numbers = numbers if isinstance(numbers, list) else [numbers]
        if len(numbers) != CELLS[kind]:
            raise CodeError('%d temporaries for a value of %d cells' % (len(numbers), CELLS[kind]))
        part = kind if CELLS[kind] == 1 else 'float'
        for number in reversed(numbers):
            mine, known = self.temps.setdefault(number, (len(self.temps), part))
            if not fits(known, part):
                raise CodeError('temporary %s is %s and %s' % (number, known, part))
            self.emit('SET_TEMP', 0, mine, -1)

    def _return(self, item):
        if (self.ret is None) != ('val' not in item):
            raise CodeError('return %s a value' % ('with' if self.ret is None else 'without'))
        if self.ret:
            self.value(self.names.fold(item['val']), self.ret)
        self.jump('JUMP', None)                             # None = the end
        if self.ret:
            self.depth -= 1

    @staticmethod
    def _known(item, fields):
        strange = set(item) - {'do', 'at', 'on', 'if'} - fields
        if strange:
            raise CodeError('unknown field %s' % ', '.join(sorted(strange)))

    # ---------------------------------------------------------------------------------------------------------- finish
    def finish(self):
        """The block. All paths are followed once: stack, temporaries, result."""
        if self.ret and self.live:
            raise CodeError('the end is reached without a result')
        self.labels[None] = len(self.code)
        self.emit('END')
        for i, entry in enumerate(self.code):
            if entry[0].startswith('JUMP'):
                if entry[2] not in self.labels:
                    raise CodeError('no label %s here' % entry[2])
                entry[2] = self.labels[entry[2]] - (i + 1)
                if not -32768 <= entry[2] <= 32767:
                    raise CodeError('a jump over %d instructions' % entry[2])
        self._follow()
        if self.deepest > MAX_STACK or len(self.temps) > MAX_TEMPS or len(self.code) > 65535:
            raise CodeError('%d cells, %d temporaries, %d instructions' % (self.deepest, len(self.temps), len(self.code)))
        words = [NUMBER[op] | a << 8 | (b & 0xFFFF) << 16 for op, a, b in self.code]
        return Block(words, self.deepest, len(self.temps), 1 if self.ret else 0)

    def _follow(self):
        """No temporary is read on a path that has not set it."""
        waiting, seen = [(0, frozenset())], {}
        while waiting:
            i, given = waiting.pop()
            while True:
                if i in seen:
                    if seen[i] <= given:
                        break
                    given = seen[i] = seen[i] & given
                else:
                    seen[i] = given
                op, _, b = self.code[i]
                if op == 'TEMP' and b not in given:
                    raise CodeError('a temporary is read on a way that has not set it')
                if op == 'SET_TEMP':
                    given = given | {b}
                if op == 'END':
                    break
                if op.startswith('JUMP'):
                    if op != 'JUMP':
                        waiting.append((i + 1, given))
                    i += b
                i += 1


_NODES = {'vec': 'vec', 'angles': 'angles', 'place': 'place', 'var': 'var', 't': 'temp', 'arg': 'arg', 'param': 'param',
          'call': 'call', 'help': 'help', '?': 'choice', 'neg': 'negative', 'abs': 'absolute', '~': 'bits',
          'float': 'to_float', 'int': 'to_int'}


def _short(e):
    text = str(e)
    return text if len(text) < 90 else text[:87] + '...'


def _is_parameter(e):
    return isinstance(e, list) and len(e) == 2 and e[0] == 'param'


def _is_constant(e):
    return isinstance(e, (bool, int, float))


def _wrap(value):
    return (value + 0x80000000 & 0xFFFFFFFF) - 0x80000000


def fold(e, constant_call):
    """Works out what is known before the game runs. constant_call( address ) gives the value of a function whose answer the
    dictionary fixes, or None. Only truth, comparisons and signs: that decides which code is left."""
    if not isinstance(e, list) or not e:
        return e
    if e[0] in _CONSTANTS:
        return e
    if e[0] == 'call':
        value = constant_call(e[1]) if len(e) > 1 else None
        if value is not None:
            return value
        return e[:2] + [fold(part, constant_call) for part in e[2:]]
    if e[0] == 'help':
        return e[:2] + [fold(part, constant_call) for part in e[2:]]
    e = [e[0]] + [fold(part, constant_call) for part in e[1:]]
    head, parts = e[0], e[1:]
    if head in ('and', 'or'):
        return _fold_chain(head, parts)
    if head == '?' and len(parts) == 3 and _is_constant(parts[0]):
        return parts[1] if parts[0] else parts[2]
    if not parts or not all(_is_constant(part) for part in parts):
        return e
    if head == 'not' and not isinstance(parts[0], float):
        return not parts[0]
    if head == 'neg':
        return -parts[0] if isinstance(parts[0], float) else _wrap(-parts[0])
    if head == 'float' and not isinstance(parts[0], float):
        return _f32(float(parts[0]))
    if head in _COMPARE and len(parts) == 2 and isinstance(parts[0], float) == isinstance(parts[1], float):
        a, b = parts
        return {'==': a == b, '!=': a != b, '<': a < b, '<=': a <= b, '>': a > b, '>=': a >= b}[head]
    return e


def _fold_chain(head, parts):
    decides, left = head == 'or', []
    for part in parts:
        if _is_constant(part) and not isinstance(part, float):
            if bool(part) == decides:
                return decides                              # expressions change nothing, so none has to be asked
        else:
            left.append(part)
    return [head] + left if left else not decides
