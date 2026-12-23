"""Values of the program that is being read.

A register or a memory cell holds either a Python int (32 bits, known) or a Node: an expression over the variables and
functions of the game. The floating point stack holds Python floats or Nodes. Equal nodes are the same object, so 'is'
compares expressions.

kind of a node: 'i' whole number, 'f' float, 'b' 0 or 1, 'c' a choice between constants (float or not: the user of the
value decides), anything else: a kind of the dictionary ('seq', 'who', 'dir' ...).
bits: the value is below 1 << bits, or 32.
"""
import math
import struct

MASK = 0xFFFFFFFF


class Node:
    __slots__ = ('op', 'args', 'kind', 'bits')

    def __repr__(self):
        return '(%s %s)' % (self.op, ' '.join(hex(a) if isinstance(a, int) and a > 4096 else repr(a) for a in self.args))


_nodes, _lasting = {}, {}


def forget_nodes():
    """Call between two functions; nodes of before must not be used any more, except those made with lasting()."""
    _nodes.clear()
    _nodes.update(_lasting)


def lasting(node):
    _lasting[node.op, node.kind, node.args] = node
    return node


def node(op, *args, kind='i', bits=32):
    key = (op, kind, args)
    found = _nodes.get(key)
    if found is None:
        found = _nodes[key] = Node()
        found.op, found.args, found.kind, found.bits = op, args, kind, bits
    return found


def known(*values):
    return not any(value.__class__ is Node for value in values)


def signed(value, bits=32):
    value &= (1 << bits) - 1
    return value - (1 << bits) if value >> (bits - 1) else value


def float_bits(value):
    try:
        return struct.unpack('<I', struct.pack('<f', value))[0]
    except (OverflowError, ValueError):
        return 0x7F800000 if value > 0 else 0xFF800000


def bits_float(value):
    return struct.unpack('<f', struct.pack('<I', value & MASK))[0]


# ------------------------------------------------------------------------------------------------------ whole numbers

def width(value):
    """Bits a value may need."""
    return value.bits if value.__class__ is Node else value.bit_length()


def _spread(function, a, b):
    """function( condition ? x : y, b ) with known x, y and b, as a choice; None for anything else."""
    if known(b) and a.op == '?' and known(*a.args[1:]):
        return choose(a.args[0], function(a.args[1], b), function(a.args[2], b))
    return None


def add(a, b):
    if known(a, b):
        return (a + b) & MASK
    if known(a):
        a, b = b, a
    if known(b):
        if b & MASK == 0:
            return a
        spread = _spread(add, a, b)
        if spread is not None:
            return spread
        if a.op == '+' and known(a.args[1]):
            return add(a.args[0], (a.args[1] + b) & MASK)
        return node('+', a, b & MASK)
    return node('+', a, b)


def subtract(a, b):
    if a is b or known(a, b) and a == b:
        return 0
    if known(b):
        return add(a, -b & MASK)
    if known(a) and a == 0:
        return negative(b)
    return node('-', a, b)


def negative(a):
    if known(a):
        return -a & MASK
    if a.op == 'neg':
        return a.args[0]
    if a.kind == 'b':
        return choose(a, MASK, 0)
    if a.op == '?' and known(*a.args[1:]):
        return choose(a.args[0], negative(a.args[1]), negative(a.args[2]))
    return node('neg', a)


def multiply(a, b):
    if known(a, b):
        return (signed(a) * signed(b)) & MASK
    if known(a):
        a, b = b, a
    if known(b) and b in (0, 1):
        return a if b else 0
    spread = _spread(multiply, a, b)
    return node('*', a, b) if spread is None else spread


def bit_and(a, b):
    if known(a, b):
        return a & b
    if known(a):
        a, b = b, a
    if known(b):
        if b == 0:
            return 0
        if b & (b + 1) == 0 and a.bits <= b.bit_length():
            return a
        if a.op == 'low':                               # only the low bits are known, and only they are wanted
            return bit_and(a.args[1], b) if b < 1 << a.args[0] else node('&', a, b)
        if a.kind == 'b':
            return a if b & 1 else 0
        if b == 0x7FFFFFFF and a.kind == 'f':
            return node('abs', a, kind='f')
        spread = _spread(bit_and, a, b)
        if spread is not None:
            return spread
        return node('&', a, b, bits=min(a.bits, b.bit_length()))
    return a if a is b else node('&', a, b, bits=min(a.bits, b.bits))


def bit_op(op, a, b):
    """| ^ << >> >>>"""
    if known(a, b):
        shift = b & 31
        return {'|': a | b, '^': a ^ b, '<<': a << shift, '>>': signed(a) >> shift, '>>>': a >> shift}[op] & MASK
    if known(b) and b == 0:
        return a
    if known(a) and a == 0 and op in ('|', '^'):
        return b
    if op == '^' and a is b:
        return 0
    if op == '^' and known(b) and b == 1 and a.kind == 'b':
        return opposite(a)
    if op == '|' and is_bool(a) and is_bool(b):
        return either(a, b)
    return node(op, a, b, bits=max(width(a), width(b)) if op in ('|', '^') else 32)


def bit_not(a):
    return ~a & MASK if known(a) else node('~', a)


def low(value, bits):
    """The low bits of a register."""
    if known(value):
        return value & ((1 << bits) - 1)
    if value.op == 'low' and value.args[0] >= bits:
        return low(value.args[1], bits)
    return value if value.bits <= bits or value.op in ('status', 'junk', 'partly') else bit_and(value, (1 << bits) - 1)


def only_low(value, bits):
    """A register whose low bits are known and the others are not."""
    return node('low', bits, value, kind=value.kind if value.__class__ is Node else 'i')


def divide(a, b, rest=False):
    if known(a, b):
        a, b = signed(a), signed(b)
        quotient = abs(a) // abs(b) * (1 if (a < 0) == (b < 0) else -1) if b else 0
        return (a - quotient * b if rest else quotient) & MASK
    return node('%' if rest else '/', a, b)


# ----------------------------------------------------------------------------------------------- what two ways bring together

NEVER = lasting(node('junk', 'never written'))


def phi(number, values):
    """The value that way i into block "number" brings as values[i]."""
    first = values[0]
    if all(value is first or known(value, first) and value == first and type(value) is type(first) for value in values):
        return first
    nodes = [value for value in values if not known(value)]
    if any(value.op == 'junk' for value in nodes):
        return NEVER if len(nodes) == len(values) and all(value.op == 'junk' for value in nodes) \
            else node('partly', number, tuple(values))
    lows = [value.args[0] for value in nodes if value.op == 'low']
    if lows:                                        # registers of which only the low bits count
        return only_low(phi(number, [low(value, min(lows)) for value in values]), min(lows))
    kinds = {value.kind for value in nodes} - {'c'}
    whole = [value for value in values if known(value)]
    if any(isinstance(value, float) for value in whole):
        kinds.add('f')
    if all(value.kind == 'b' for value in nodes) and all(value in (0, 1) for value in whole):
        return node('phi', number, tuple(values), kind='b', bits=1)
    kind = 'c' if not kinds else kinds.pop() if len(kinds) == 1 else 'i'
    bits = 32 if kind == 'f' else max(width(value) for value in values)
    return node('phi', number, tuple(values), kind='i' if kind == 'b' else kind, bits=bits)


def each_way(function, value):
    """function( value ) where the value is a constant, or a choice of ways between constants; None for anything else."""
    return _each_way(function, value, {})


def _each_way(function, value, done):
    if known(value):
        return function(value)
    if value.op != 'phi':
        return None
    if value not in done:
        ways = [_each_way(function, way, done) for way in value.args[1]]
        done[value] = None if any(way is None for way in ways) else phi(value.args[0], ways)
    return done[value]


# ------------------------------------------------------------------------------------------------------------- floats

def _spread_floats(function, a, b):
    """function( choice between constants, constant ) as a choice between results: so a loop that counts with it has an end."""
    if known(b):
        return each_way(lambda x: function(x, b), a)
    return each_way(lambda x: function(a, x), b) if known(a) else None


def float_op(op, a, b):
    if known(a, b):
        try:
            return {'+': lambda: a + b, '-': lambda: a - b, '*': lambda: a * b, '/': lambda: a / b if b else math.inf}[op]()
        except OverflowError:
            return math.inf
    spread = _spread_floats(lambda x, y: float_op(op, x, y), a, b)
    return node(op + 'f', a, b, kind='f') if spread is None else spread


def as_float(value):
    """32 bits read as a float."""
    if known(value):
        return bits_float(value)
    if value.kind == 'f':
        return value
    if value.op == '?' and value.kind == 'c':
        return node('?', value.args[0], *(bits_float(part) for part in value.args[1:]), kind='f')
    if value.op == 'phi':                               # the choice between the numbers, not the number of the choice
        ways = tuple(as_float(part) for part in value.args[1])
        if not any(part.__class__ is Node and part.op == 'bits' for part in ways):
            return node('phi', value.args[0], ways, kind='f')
    return node('bits', value, kind='f')


def as_bits(value):
    bits = each_way(float_bits, value)
    return value if bits is None else bits


def to_float(value):
    return float(signed(value)) if known(value) else node('float', value, kind='f')


def to_int(value):
    if known(value):
        return int(value) & MASK if abs(value) < 1 << 31 else 0x80000000
    if value.op == 'float':
        return value.args[0]
    return node('int', value)


def float_negative(value):
    if known(value):
        return -value
    return value.args[0] if value.op == 'negf' else node('negf', value, kind='f')


def float_abs(value):
    return abs(value) if known(value) else node('abs', value, kind='f')


def float_function(name, *values):
    return node(name, *values, kind='f')


# --------------------------------------------------------------------------------------------------------- conditions

OPPOSITE = {'==': '!=', '!=': '==', '<': '>=', '>=': '<', '>': '<=', '<=': '>', '<u': '>=u', '>=u': '<u', '>u': '<=u', '<=u': '>u'}
OPPOSITE.update({a + 'f': b + 'f' for a, b in list(OPPOSITE.items()) if not a.endswith('u')})
_TEST = {'==': lambda a, b: a == b, '!=': lambda a, b: a != b, '<': lambda a, b: a < b, '<=': lambda a, b: a <= b,
         '>': lambda a, b: a > b, '>=': lambda a, b: a >= b}


MIRROR = {'==': '==', '!=': '!=', '<': '>', '>': '<', '<=': '>=', '>=': '<='}
MIRROR.update({a + suffix: b + suffix for a, b in list(MIRROR.items()) for suffix in 'uf'})


def is_bool(value):
    return value.kind == 'b' if value.__class__ is Node else value in (0, 1)


def compare(relation, a, b):
    """relation: == != < <= > >=, with u for numbers without sign, with f for floats. Gives True, False or a node."""
    test, last = _TEST[relation.rstrip('uf')], relation[-1]
    if known(a, b):
        return test(a, b) if last in 'uf' else test(signed(a), signed(b))
    if known(a):
        a, b, relation = b, a, MIRROR[relation]
    if last != 'f':
        if known(b):
            simple = _compare_known(relation, a, b)
            if simple is not None:
                return simple
        elif a is b:
            return test(0, 0)
    else:
        spread = _spread_floats(lambda x, y: compare(relation, x, y), a, b)
        if spread is not None:
            return spread
    return node(relation, a, b, kind='b', bits=1)


def _compare_known(relation, a, b):
    if a.op == '?' and known(*a.args[1:]):
        return choose(a.args[0], *(compare(relation, value, b) for value in a.args[1:]))
    if relation in ('==', '!='):
        if a.bits < b.bit_length():
            return relation == '!='
        if a.kind == 'b':
            return a if (b == 1) == (relation == '==') else opposite(a)
        if a.op == '+' and known(a.args[1]):
            return compare(relation, a.args[0], (b - a.args[1]) & MASK)
        if a.op == 'neg':
            return compare(relation, a.args[0], -b & MASK)
        if a.op == '-' and b == 0:
            return compare(relation, *a.args)
    if a.kind == 'b':
        zero, one = (compare(relation, value, b) for value in (0, 1))
        return choose(a, one, zero)
    if a.bits < 32 and b < 1 << 31 and relation[-1] == 'u':     # both are positive: the sign does not matter
        return compare(relation[:-1], a, b)
    if relation == '>u' and b == 0:
        return compare('!=', a, 0)
    return None


def truth(value):
    """value as a condition."""
    if known(value):
        return bool(value)
    return value if value.kind == 'b' else compare('!=', value, 0)


def opposite(value):
    if known(value):
        return not value
    if value.op == 'not':
        return value.args[0]
    if value.op in OPPOSITE:
        return node(OPPOSITE[value.op], *value.args, kind='b', bits=1)
    return node('not', value, kind='b', bits=1)


def both(a, b):
    if known(a):
        return b if a else False
    if known(b):
        return a if b else False
    if a is b:
        return a
    if a is opposite(b):
        return False
    parts = (a.args if a.op == 'and' else (a,)) + (b.args if b.op == 'and' else (b,))
    return node('and', *dict.fromkeys(parts), kind='b', bits=1)


def either(a, b):
    if known(a):
        return True if a else b
    if known(b):
        return True if b else a
    if a is b:
        return a
    if a is opposite(b):
        return True
    parts = (a.args if a.op == 'or' else (a,)) + (b.args if b.op == 'or' else (b,))
    return node('or', *dict.fromkeys(parts), kind='b', bits=1)


def _same(a, b):
    return a is b or known(a, b) and a == b and isinstance(a, float) == isinstance(b, float)


def _behind(condition, holds, value):
    """The same value, given that the condition holds or does not."""
    if value.__class__ is Node and value.op == '?':
        if value.args[0] is condition:
            return value.args[1 if holds else 2]
        if value.args[0] is opposite(condition):
            return value.args[2 if holds else 1]
    return value


def choose(condition, a, b):
    """a if the condition is true, else b. a and b are values of the same place; True and False count as 1 and 0."""
    if known(condition):
        return a if condition else b
    if _same(a, b):
        return a
    if condition.op == 'not':
        return choose(condition.args[0], b, a)
    a, b = _behind(condition, True, a), _behind(condition, False, b)
    if _same(a, b):
        return a
    if is_bool(a) and is_bool(b) and not (isinstance(a, float) or isinstance(b, float)):
        if known(a):
            return either(condition, b) if a else both(opposite(condition), b)
        if known(b):
            return either(opposite(condition), a) if b else both(condition, a)
    if b.__class__ is Node and b.op == '?' and _same(b.args[1], a):
        return choose(either(condition, b.args[0]), a, b.args[2])
    if a.__class__ is Node and a.op == '?' and _same(a.args[2], b):
        return choose(both(condition, a.args[0]), a.args[1], b)
    kinds = {value.kind for value in (a, b) if value.__class__ is Node}
    if isinstance(a, float) or isinstance(b, float):
        kinds.add('f')
    kind = kinds.pop() if len(kinds) == 1 else 'i' if kinds else 'c'
    a, b = (int(value) if isinstance(value, bool) else value for value in (a, b))
    return node('?', condition, a, b, kind=kind, bits=max(width(value) if not isinstance(value, float) else 32 for value in (a, b)))


def leaves(value, seen=None):
    """All variables, calls and results that an expression reads, calls with their arguments as one leaf."""
    if value.__class__ is not Node:
        return
    if value.op in LEAF_OPS:
        yield value
        return
    seen = set() if seen is None else seen
    for part in value.args:
        if part.__class__ is Node and id(part) not in seen:
            seen.add(id(part))
            yield from leaves(part, seen)


LEAF_OPS = frozenset(('var', 'call', 'result', 'phi', 'partner', 'junk', 'partly', 'param', 'arg', 'global'))
