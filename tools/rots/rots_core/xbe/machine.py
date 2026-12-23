"""Runs x86 code one instruction at a time on values.py: with known numbers like a processor, with expressions it builds
larger expressions. A jump that depends on an expression is handed to the caller.

Memory: 'cells' holds what the code has written; everything else is asked from the 'world':

  world.load( address, size )            a cell nobody has written, address known
  world.load_at( node, size )            address not known
  world.store( address, size, value )    True = the world has kept it
  world.store_at( node, size, value )
  world.called( machine, target, back )  a call; True = done, go on behind it; False = run the function
  world.jumped( machine, instruction, target )    a jump that may lead into another function; gives the next address
"""
import math
import struct

from . import values as v
from .values import MASK, Node, known
from .x86 import EAX, EBP, ECX, EDI, EDX, ESI, ESP


class Stuck(Exception):
    """The code does something that cannot be followed."""


class Choice:
    """A jump whose condition is an expression."""
    __slots__ = ('condition', 'yes', 'no')

    def __init__(self, condition, yes, no):
        self.condition, self.yes, self.no = condition, yes, no


class JumpTable:
    """jmp [ index * 4 + table ] with an expression as the index."""
    __slots__ = ('index', 'table')

    def __init__(self, index, table):
        self.index, self.table = index, table


RETURN = 0x0BAD                     # return address of the outermost call
STACK = 0x02000000

_RELATION = {2: '<u', 4: '==', 6: '<=u', 12: '<', 14: '<='}


class Machine:
    def __init__(self, decode, world):
        self.decode, self.world = decode, world
        self.clear()

    def clear(self):
        self.registers = [v.node('junk', 'register', i) for i in range(8)]
        self.registers[ESP] = STACK - 0x1000
        self.lanes = [[0, 0, 0, 0] for _ in range(8)]
        self.floats = []
        self.cells = {}                 # address -> (size, value)
        self.flags = None
        self.truncates = False          # rounding of the x87

    # ----------------------------------------------------------------------------------------------------- memory

    def read(self, address, size):
        if address.__class__ is Node:
            return self.world.load_at(address, size)
        cells = self.cells
        cell = cells.get(address)
        if cell is not None:
            if cell[0] == size:
                return cell[1]
            if cell[0] > size:
                return v.low(cell[1], size * 8)
            return self._join(address, size)
        for back in (1, 2, 3):
            cell = cells.get(address - back)
            if cell is not None and cell[0] > back:
                if known(cell[1]):
                    return (cell[1] >> (8 * back)) & ((1 << 8 * size) - 1)
                return v.node('junk', 'part', address)
        return self.world.load(address, size)

    def _join(self, address, size):
        """Several small cells read as one."""
        value, at = 0, 0
        while at < size:
            cell = self.cells.get(address + at)
            if cell is None or not known(cell[1]):
                first, known_bytes = (value, at) if at else (cell[1], cell[0])
                return v.only_low(first, 8 * known_bytes)
            value |= cell[1] << (8 * at)
            at += cell[0]
        return value

    def write(self, address, size, value):
        if address.__class__ is Node:
            self.world.store_at(address, size, value)
            return
        if self.world.store(address, size, value):
            return
        cells = self.cells
        for start in range(address - 3, address + size):
            cell = cells.get(start)
            if cell is None or start + cell[0] <= address:
                continue
            del cells[start]
            if known(cell[1]):                  # keep the bytes that are not overwritten
                for i in range(cell[0]):
                    if not address <= start + i < address + size:
                        cells[start + i] = (1, (cell[1] >> (8 * i)) & 0xFF)
        cells[address] = (size, value if value.__class__ is Node else int(value) & ((1 << 8 * size) - 1))

    def address(self, operand):
        _, base, index, scale, displacement, _ = operand
        value = displacement & MASK
        if base is not None:
            value = v.add(self.registers[base], value)
        if index is not None:
            value = v.add(value, v.multiply(self.registers[index], scale))
        return value

    # --------------------------------------------------------------------------------------------------- operands

    def get(self, operand, bits):
        kind = operand[0]
        if kind == 'r':
            if bits == 32:
                return self.registers[operand[1]]
            if bits == 16:
                return v.low(self.registers[operand[1]], 16)
            value = self.registers[operand[1] & 3]
            return v.low(value, 8) if operand[1] < 4 else self._second_byte(value)
        if kind == 'i':
            return operand[1]
        if kind == 'cl':
            return v.low(self.registers[ECX], 8)
        if operand[5]:
            return 0                            # thread data: only the list of exception handlers
        return self.read(self.address(operand), bits >> 3)

    @staticmethod
    def _second_byte(value):
        if known(value):
            return (value >> 8) & 0xFF
        inner = value.args[1] if value.op == 'low' else value
        if known(inner):
            return (inner >> 8) & 0xFF
        if inner.__class__ is Node and inner.op == 'status':
            return inner
        return v.node('junk', 'second byte', value)

    def put(self, operand, bits, value):
        if operand[0] == 'r':
            self._put_register(operand[1], bits, value)
        elif not operand[5]:
            self.write(self.address(operand), bits >> 3, value)

    def _put_register(self, number, bits, value):
        registers = self.registers
        if bits == 32:
            registers[number] = value if value.__class__ is Node else value & MASK
            return
        shift = 0
        if bits == 8 and number >= 4:
            number, shift = number - 4, 8
        old, mask = registers[number], ((1 << bits) - 1) << shift
        if known(old) and known(value):
            registers[number] = old & ~mask & MASK | (value << shift) & mask
        elif shift:
            registers[number] = v.node('junk', 'second byte written', number)
        elif known(old) and old & ~mask == 0:
            registers[number] = value
        else:
            registers[number] = v.only_low(value, bits)

    def push(self, value):
        self.registers[ESP] -= 4
        self.write(self.registers[ESP], 4, value)

    def pop(self):
        value = self.read(self.registers[ESP], 4)
        self.registers[ESP] += 4
        return value

    def argument(self, number):
        """An argument of a call that is just happening (the return address lies on the stack)."""
        return self.read(self.registers[ESP] + 4 + 4 * number, 4)

    # ------------------------------------------------------------------------------------------------------ flags
    #
    # flags = what set them: ('compare', a, b, bits), ('floats', a, b), ('status', a, b, mask), ('result', value, bits) of a
    # logical operation, ('sum', value, bits, a), ('step', value, bits, carry); carry: known, None or the flags of before

    def condition(self, code):
        """Condition code of jcc, setcc ...: True, False or an expression."""
        if self.flags is None:
            raise Stuck('flags that nobody has set')
        value = self._condition(self.flags, code & ~1)
        return v.opposite(value) if code & 1 else value

    def _condition(self, flags, code):
        kind = flags[0]
        if kind == 'compare':
            _, a, b, bits = flags
            if code == 8:
                return v.compare('<', self._sign(v.subtract(a, b), bits), 0)
            if code not in _RELATION:
                raise Stuck('overflow or parity of a comparison')
            if code >= 12:
                a, b = self._sign(a, bits), self._sign(b, bits)
            return v.compare(_RELATION[code], a, b)
        if kind == 'floats':
            if code == 10:
                return False
            if code not in (2, 4, 6):
                raise Stuck('odd test of floats')
            return v.compare(_RELATION[code].rstrip('u') + 'f', flags[1], flags[2])
        if kind == 'status':
            return self._status_condition(flags, code)
        _, result, bits = flags[:3]
        if code == 2:
            if kind == 'result':
                return False
            if kind == 'sum' and known(result, flags[3]):
                return result < flags[3]
            if kind == 'step' and flags[3].__class__ is bool:
                return flags[3]
            if kind == 'step' and flags[3]:
                return self._condition(flags[3], 2)
            raise Stuck('carry of an expression')
        if code == 0:
            return False
        if code == 10:
            if known(result):
                return bin(result & 0xFF).count('1') % 2 == 0
            raise Stuck('parity of an expression')
        if code in (4, 6):
            return v.compare('==', result, 0)
        return v.compare('<=' if code == 14 else '<', self._sign(result, bits), 0)

    @staticmethod
    def _sign(value, bits):
        """A value of 8 or 16 bits as a number with sign."""
        if bits == 32:
            return value
        if known(value):
            return v.signed(value, bits) & MASK
        if value.bits < bits:
            return value
        raise Stuck('sign of a byte that is an expression')

    @staticmethod
    def _status_condition(flags, code):
        """test ah, mask behind fnstsw: bit 0 smaller, bit 6 equal, none of them greater."""
        _, a, b, mask = flags
        if code == 4:
            smaller, equal, greater = (bits & mask == 0 for bits in (1, 0x40, 0))
        elif code == 10:
            smaller, equal, greater = (bin(bits & mask).count('1') % 2 == 0 for bits in (1, 0x40, 0))
        else:
            raise Stuck('odd test of the float status')
        relation = {(1, 0, 0): '<f', (1, 1, 0): '<=f', (0, 1, 0): '==f', (0, 1, 1): '>=f', (0, 0, 1): '>f', (1, 0, 1): '!=f'}
        if smaller == equal == greater:
            return greater
        return v.compare(relation[smaller, equal, greater], a, b)

    # ------------------------------------------------------------------------------------------------------ steps

    def step(self, instruction):
        """Carries out one instruction. Gives the next address, a Choice or a JumpTable."""
        run = _RUN.get(instruction.op)
        if run is None:
            raise Stuck('instruction %s at %X' % (instruction.op, instruction.at))
        following = run(self, instruction)
        return instruction.at + instruction.length if following is None else following

    def run(self, at):
        """Runs known code until the outermost function returns."""
        decode, get, step = self.decode, self.decode.cache.get, self.step
        while at != RETURN:
            at = step(get(at) or decode(at))
            if at.__class__ is not int:
                raise Stuck('a jump that depends on something unknown')

    def call(self, target, *arguments, this=0):
        for value in reversed(arguments):
            self.push(value)
        self.registers[ECX] = this
        self.push(RETURN)
        self.run(target)
        return self.registers[EAX]

    def _mov(self, i):
        self.put(i.x, i.size, self.get(i.y, i.size))

    def _lea(self, i):
        self.registers[i.x[1]] = self.address(i.y)

    def _push(self, i):
        self.push(self.get(i.x, 32))

    def _pop(self, i):
        self.put(i.x, 32, self.pop())

    def _nop(self, i):
        pass

    def _arithmetic(self, i):
        op, bits, mask = i.op, i.size, (1 << i.size) - 1
        if i.x == i.y and op in ('xor', 'sub'):
            self.put(i.x, bits, 0)
            self.flags = ('result', 0, bits)
            return
        a, b = self.get(i.x, bits), self.get(i.y, bits)
        if op == 'cmp':
            self.flags = ('compare', a, b, bits)
            return
        if op in ('adc', 'sbb'):
            carry = self.condition(2)
            carry = int(carry) if known(carry) else carry
            result = v.add(v.add(a, b), carry) if op == 'adc' else v.subtract(v.subtract(a, b), carry)
            over = (a + b + carry > mask if op == 'adc' else a < b + carry) if known(a, b, carry) else None
            self.flags = ('step', v.low(result, bits), bits, over)
        elif op == 'add':
            result = v.add(a, b)
            self.flags = ('sum', v.low(result, bits), bits, a)
        elif op == 'sub':
            result = v.subtract(a, b)
            self.flags = ('compare', a, b, bits)
            if i.x == ('r', ESP):
                self._forget(result, a)
        else:
            result = v.bit_and(a, b) if op == 'and' else v.bit_op('|' if op == 'or' else '^', a, b)
            self.flags = ('result', result, bits)
        self.put(i.x, bits, result & mask if known(result) else v.low(result, bits))

    def _forget(self, first, end):
        """New local variables: what earlier calls have left there is not theirs."""
        for address in [address for address in self.cells if first <= address < end]:
            del self.cells[address]

    def _test(self, i):
        a, b = self.get(i.x, i.size), self.get(i.y, i.size)
        if a.__class__ is Node and a.op == 'status' and known(b):
            self.flags = ('status', a.args[0], a.args[1], b)
        else:
            self.flags = ('result', a if i.x == i.y else v.bit_and(a, b), i.size)

    def _count(self, i):
        result = v.low(v.add(self.get(i.x, i.size), 1 if i.op == 'inc' else MASK), i.size)
        self.put(i.x, i.size, result)
        previous = self.flags               # the carry stays as it was
        if previous and previous[0] == 'step' and previous[3].__class__ is tuple:
            previous = previous[3]
        self.flags = ('step', result, i.size, previous)

    def _jcc(self, i):
        condition = self.condition(i.y)
        if known(condition):
            return i.x[1] if condition else None
        return Choice(condition, i.x[1], i.at + i.length)

    def _setcc(self, i):
        condition = self.condition(i.y)
        self.put(i.x, 8, int(condition) if known(condition) else condition)

    def _cmovcc(self, i):
        self.put(i.x, i.size, v.choose(self.condition(i.z), self.get(i.y, i.size), self.get(i.x, i.size)))

    def _jmp(self, i):
        if i.x[0] == 'i':
            target = i.x[1]
        else:
            if i.x[0] == 'm' and i.x[1] is None and i.x[2] is not None and i.x[3] == 4 and not known(self.registers[i.x[2]]):
                return JumpTable(self.registers[i.x[2]], i.x[4] & MASK)
            target = self.get(i.x, 32)
        return self.world.jumped(self, i, target)

    def _call(self, i):
        target, back = self.get(i.x, 32), i.at + i.length
        self.push(back)
        if self.world.called(self, target, back):
            return back
        if not known(target):
            raise Stuck('call through an expression at %X' % i.at)
        return target

    def _ret(self, i):
        target = self.pop()
        self.registers[ESP] += i.x[1]
        if not known(target):
            raise Stuck('return to an expression at %X' % i.at)
        return target

    def _leave(self, i):
        self.registers[ESP] = self.registers[EBP]
        self.registers[EBP] = self.pop()

    def _widen(self, i):
        value = self.get(i.y, i.size)
        if i.op == 'movsx':
            value = v.signed(value, i.size) & MASK if known(value) else self._sign(value, i.size)
        self.put(i.x, 32, value)

    def _shift(self, i):
        a, count, bits, op = self.get(i.x, i.size), self.get(i.y, 8), i.size, i.op
        if op in ('rol', 'ror') and known(a, count):
            count = count % bits if op == 'rol' else -count % bits
            result = (a << count | a >> (bits - count)) & ((1 << bits) - 1)
        elif op in ('shl', 'shr', 'sar') and (bits == 32 or known(a, count)):
            a = v.signed(a, bits) & MASK if op == 'sar' and known(a) else a
            result = v.low(v.bit_op({'shl': '<<', 'shr': '>>>', 'sar': '>>'}[op], a, count), bits)
        else:
            raise Stuck('%s of an expression at %X' % (op, i.at))
        self.put(i.x, bits, result)
        self.flags = ('result', result, bits)

    def _double_shift(self, i):
        a, b, count = self.get(i.x, 32), self.get(i.y, 32), self.get(i.z, 8)
        if not known(a, b, count):
            raise Stuck('%s of an expression at %X' % (i.op, i.at))
        count &= 31
        pair = a << 32 | b if i.op == 'shld' else b << 32 | a
        result = (pair << count >> 32 if i.op == 'shld' else pair >> count) & MASK
        self.put(i.x, 32, result)
        self.flags = ('result', result, 32)

    def _imul(self, i):
        result = v.low(v.multiply(self.get(i.y, i.size), self.get(i.z if i.op == 'imul3' else i.x, i.size)), i.size)
        self.put(i.x, i.size, result)
        self.flags = ('result', result, i.size)

    def _long_multiply(self, i):
        a, b = self.registers[EAX], self.get(i.x, i.size)
        if i.size != 32 or not known(a, b):
            raise Stuck('long multiplication of an expression at %X' % i.at)
        product = v.signed(a) * v.signed(b) if i.op == 'imul1' else a * b
        self.registers[EAX], self.registers[EDX] = product & MASK, product >> 32 & MASK
        self.flags = ('result', self.registers[EAX], 32)

    def _divide(self, i):
        by, below, above = self.get(i.x, i.size), self.registers[EAX], self.registers[EDX]
        if i.size != 32:
            raise Stuck('division of %d bits at %X' % (i.size, i.at))
        if known(by, below, above):
            whole = above << 32 | below
            if i.op == 'idiv':
                whole, by = v.signed(whole, 64), v.signed(by)
            if by == 0:
                raise Stuck('division by zero at %X' % i.at)
            quotient = abs(whole) // abs(by) * (1 if (whole < 0) == (by < 0) else -1)
            self.registers[EAX], self.registers[EDX] = quotient & MASK, (whole - quotient * by) & MASK
        elif i.op == 'idiv' and above.__class__ is Node and above.op == 'sign' and above.args[0] is below:
            self.registers[EAX], self.registers[EDX] = v.divide(below, by), v.divide(below, by, rest=True)
        else:
            raise Stuck('division of an expression at %X' % i.at)

    def _not(self, i):
        self.put(i.x, i.size, v.low(v.bit_not(self.get(i.x, i.size)), i.size))

    def _neg(self, i):
        a = self.get(i.x, i.size)
        self.put(i.x, i.size, v.low(v.negative(a), i.size))
        self.flags = ('compare', 0, a, i.size)

    def _lahf(self, i):
        """Behind comiss the bits lie where fnstsw puts them."""
        if self.flags is None or self.flags[0] != 'floats':
            raise Stuck('lahf at %X' % i.at)
        self._put_status(*self.flags[1:3])

    def _put_status(self, a, b):
        if known(a, b):
            self._put_register(EAX, 16, (1 if a < b else 0x40 if a == b else 0) << 8)
        else:
            self.registers[EAX] = v.only_low(v.node('status', a, b), 16)

    def _cdq(self, i):
        a = self.registers[EAX]
        self.registers[EDX] = (MASK if a >> 31 else 0) if known(a) else v.node('sign', a)

    def _cwde(self, i):
        a = v.low(self.registers[EAX], 16)
        self.registers[EAX] = v.signed(a, 16) & MASK if known(a) else self._sign(a, 16)

    def _xchg(self, i):
        a, b = self.get(i.x, i.size), self.get(i.y, i.size)
        self.put(i.x, i.size, b)
        self.put(i.y, i.size, a)

    def _bit_test(self, i):
        a, b = self.get(i.x, 32), self.get(i.y, 32)
        if not known(a, b):
            raise Stuck('bit test of an expression at %X' % i.at)
        bit = 1 << (b & 31)
        self.flags = ('compare', 0, int(a & bit != 0), 32)
        if i.op != 'bt':
            self.put(i.x, 32, a | bit if i.op == 'bts' else a & ~bit if i.op == 'btr' else a ^ bit)

    def _bswap(self, i):
        a = self.registers[i.x[1]]
        if not known(a):
            raise Stuck('bswap of an expression')
        self.registers[i.x[1]] = int.from_bytes(a.to_bytes(4, 'little'), 'big')

    def _string(self, i):
        size, r = i.size >> 3, self.registers
        count = r[ECX] if i.extra else 1
        if not known(count, r[EDI]) or i.op in ('movs', 'cmps') and not known(r[ESI]):
            raise Stuck('%s of unknown length or place at %X' % (i.op, i.at))
        if i.op in ('movs', 'stos'):
            if count > 0x20000:
                raise Stuck('%s of %d elements at %X' % (i.op, count, i.at))
            for _ in range(count):
                if i.op == 'movs':
                    value = self.read(r[ESI], size)
                    r[ESI] += size
                else:
                    value = self.get(('r', EAX), i.size)
                self.write(r[EDI], size, value)
                r[EDI] += size
            r[ECX] = 0 if i.extra else r[ECX]
            return
        while count:
            if i.op == 'cmps':
                a = self.read(r[ESI], size)
                r[ESI] += size
            else:
                a = self.get(('r', EAX), i.size)
            b = self.read(r[EDI], size)
            r[EDI] += size
            self.flags = ('compare', a, b, i.size)
            if not i.extra:
                return
            count -= 1
            r[ECX] = count
            equal = self.condition(4)
            if not known(equal):
                raise Stuck('text comparison with an expression at %X' % i.at)
            if (i.extra == 0xF3) != equal:
                return

    def _int3(self, i):
        raise Stuck('int3 at %X' % i.at)

    def _clock(self, i):
        self.registers[EAX] = self.registers[EDX] = 0

    def _pushad(self, i):
        values = list(self.registers)
        for value in values:
            self.push(value)

    def _popad(self, i):
        for number in range(7, -1, -1):
            value = self.pop()
            if number != ESP:
                self.registers[number] = value

    # -------------------------------------------------------------------------------------------------------- x87

    def _float_arithmetic(self, function, a, b):
        """0 add, 1 multiply, 4 subtract, 5 subtract reversed, 6 divide, 7 divide reversed"""
        if function in (5, 7):
            a, b, function = b, a, function - 1
        return v.float_op({0: '+', 1: '*', 4: '-', 6: '/'}[function], a, b)

    def _load_double(self, address):
        below, above = self.read(address, 4), self.read(v.add(address, 4), 4)
        if known(below, above):
            return struct.unpack('<d', struct.pack('<II', below, above))[0]
        if above.__class__ is Node and above.op == 'upper half' and above.args[0] is below:
            return below
        raise Stuck('a double that is no expression of its own')

    def _store_double(self, address, value):
        if known(value):
            below, above = struct.unpack('<II', struct.pack('<d', value))
        else:
            below, above = value, v.node('upper half', value)
        self.write(address, 4, below)
        self.write(v.add(address, 4), 4, above)

    def _store_whole(self, address, size, value, truncate):
        if not known(value) and not truncate:
            raise Stuck('rounding of an expression')
        if known(value) and not truncate:
            value = float(round(value))
        self.write(address, min(size, 4), v.to_int(value))
        if size == 8:
            self.write(v.add(address, 4), 4, v.node('junk', 'upper half of a whole number') if not known(value) else MASK if value < 0 else 0)

    def _load_whole(self, address, size):
        value = self.read(address, min(size, 4))
        if known(value):
            return float(v.signed(value, 8 * min(size, 4)))
        return v.to_float(self._sign(value, 8 * min(size, 4)))

    def _fpu_memory(self, i):
        byte, function, address, floats = i.x, i.y, self.address(i.z), self.floats
        if not floats and (byte, function) not in _FPU_LOADS:
            raise Stuck('x87 stack is too short at %X' % i.at)
        if byte in (0xD8, 0xDC, 0xDA, 0xDE):
            value = v.as_float(self.read(address, 4)) if byte == 0xD8 else self._load_double(address) if byte == 0xDC \
                else self._load_whole(address, 4 if byte == 0xDA else 2)
            if function in (2, 3):
                self.compared = floats[-1], value
                if function == 3:
                    floats.pop()
            else:
                floats[-1] = self._float_arithmetic(function, floats[-1], value)
            return
        key = byte, function
        if key == (0xD9, 0):
            floats.append(v.as_float(self.read(address, 4)))
        elif key == (0xDD, 0):
            floats.append(self._load_double(address))
        elif key in ((0xDB, 0), (0xDF, 0), (0xDF, 5)):
            floats.append(self._load_whole(address, {0xDB: 4, 0xDF: 2 if function == 0 else 8}[byte]))
        elif key == (0xD9, 5):
            word = self.read(address, 2)
            if not known(word):
                raise Stuck('control word of the x87')
            self.truncates = word >> 10 & 3 == 3
        elif key == (0xD9, 7):
            self.write(address, 2, 0x0E7F if self.truncates else 0x027F)
        elif key in ((0xD9, 2), (0xD9, 3)):
            self.write(address, 4, v.as_bits(floats[-1]))
        elif key in ((0xDD, 2), (0xDD, 3)):
            self._store_double(address, floats[-1])
        elif key in ((0xDB, 1), (0xDB, 2), (0xDB, 3), (0xDF, 2), (0xDF, 3), (0xDF, 7)):
            size = 4 if byte == 0xDB else 8 if function == 7 else 2
            self._store_whole(address, size, floats[-1], self.truncates or key == (0xDB, 1))
        else:
            raise Stuck('x87 instruction %X/%d at %X' % (byte, function, i.at))
        if key in ((0xD9, 3), (0xDD, 3), (0xDB, 1), (0xDB, 3), (0xDF, 3), (0xDF, 7)):
            floats.pop()

    def _fpu(self, i):
        byte, second, floats = i.x, i.y, self.floats
        number, function = second & 7, second >> 3 & 7
        needed = 1 if byte == 0xD9 and second >= 0xD0 else number + 1
        if (byte, second) in ((0xDE, 0xD9), (0xDA, 0xE9), (0xD9, 0xF3), (0xD9, 0xF8)):
            needed = 2
        if byte == 0xD9 and second in _FPU_CONSTANTS or (byte, second) == (0xDF, 0xE0) or second in (0xE2, 0xE3) and byte == 0xDB:
            needed = 0
        if len(floats) < needed:
            raise Stuck('x87 stack is too short at %X' % i.at)
        other = -1 - number
        if byte == 0xD8 and function not in (2, 3):
            floats[-1] = self._float_arithmetic(function, floats[-1], floats[other])
        elif byte in (0xD8, 0xDD) and (function in (2, 3) if byte == 0xD8 else function in (4, 5)):
            self.compared = floats[-1], floats[other]
            if function & 1:
                floats.pop()
        elif (byte, second) in ((0xDE, 0xD9), (0xDA, 0xE9)):
            self.compared = floats[-1], floats[-2]
            del floats[-2:]
        elif byte in (0xDC, 0xDE):
            floats[other] = self._float_arithmetic({4: 5, 5: 4, 6: 7, 7: 6}.get(function, function), floats[other], floats[-1])
            if byte == 0xDE:
                floats.pop()
        elif byte == 0xDD and function in (0, 2, 3):
            if function:
                floats[other] = floats[-1]
            if function == 3:
                floats.pop()
        elif (byte, second) == (0xDF, 0xE0):
            self._put_status(*self.compared)
        elif byte in (0xDB, 0xDF) and function in (5, 6):
            self.flags = ('floats', floats[-1], floats[other])
            if byte == 0xDF:
                floats.pop()
        elif byte in (0xDA, 0xDB) and function < 4:
            condition = self.condition((2, 4, 6, 10)[function] | (byte == 0xDB))
            floats[-1] = v.choose(condition, floats[other], floats[-1])
        elif byte == 0xDB and second in (0xE2, 0xE3):
            pass
        elif byte == 0xD9:
            self._fpu_d9(i, second, number, function)
        else:
            raise Stuck('x87 instruction %X %X at %X' % (byte, second, i.at))

    def _fpu_d9(self, i, second, number, function):
        floats, other = self.floats, -1 - number
        if function == 0:
            floats.append(floats[other])
        elif function == 1:
            floats[-1], floats[other] = floats[other], floats[-1]
        elif second in _FPU_CONSTANTS:
            floats.append(_FPU_CONSTANTS[second])
        elif second == 0xE0:
            floats[-1] = v.float_negative(floats[-1])
        elif second == 0xE1:
            floats[-1] = v.float_abs(floats[-1])
        elif second == 0xE4:
            self.compared = floats[-1], 0.0
        elif second in _FPU_FUNCTIONS:
            name, function = _FPU_FUNCTIONS[second]
            floats[-1] = function(floats[-1]) if known(floats[-1]) else v.float_function(name, floats[-1])
        elif second == 0xF3:
            x, y = floats.pop(), floats[-1]
            floats[-1] = math.atan2(y, x) if known(x, y) else v.float_function('atan2', y, x)
        elif second == 0xF8:
            x, y = floats[-1], floats[-2]
            floats[-1] = math.fmod(x, y) if known(x, y) else v.float_function('fmod', x, y)
            self.compared = 1.0, 0.0
        elif second != 0xD0:
            raise Stuck('x87 instruction D9 %X at %X' % (second, i.at))

    # -------------------------------------------------------------------------------------------------------- SSE

    def _lane(self, operand, number):
        if operand[0] == 'r':
            return self.lanes[operand[1]][number]
        return self.read(v.add(self.address(operand), 4 * number), 4)

    def _sse(self, i):
        function = i.x
        if function in (0x10, 0x11, 0x28, 0x29, 0x2B, 0x12, 0x13, 0x16, 0x17):
            self._sse_move(i)
        elif function in (0x54, 0x55, 0x56, 0x57):
            self._sse_bits(i)
        elif function in (0x14, 0x15, 0xC6):
            a, b, k = self.lanes[i.y], [self._lane(i.z, n) for n in range(4)], i.extra
            self.lanes[i.y] = [a[0], b[0], a[1], b[1]] if function == 0x14 else [a[2], b[2], a[3], b[3]] if function == 0x15 \
                else [a[k & 3], a[k >> 2 & 3], b[k >> 4 & 3], b[k >> 6 & 3]]
        elif function == 0x2A:
            self.lanes[i.y] = [v.as_bits(v.to_float(self.get(i.z, 32)))] + self.lanes[i.y][1:]
        elif function in (0x2C, 0x2D):
            value = v.as_float(self._lane(i.z, 0))
            if function == 0x2D:
                if not known(value):
                    raise Stuck('rounding of an expression at %X' % i.at)
                value = float(round(value))
            self.registers[i.y] = v.to_int(value)
        elif function in (0x2E, 0x2F):
            self.flags = ('floats', v.as_float(self.lanes[i.y][0]), v.as_float(self._lane(i.z, 0)))
        elif function in _SSE_ARITHMETIC:
            result = list(self.lanes[i.y])
            for n in range(1 if i.extra == 0xF3 else 4):
                result[n] = self._sse_value(function, v.as_float(result[n]), v.as_float(self._lane(i.z, n)))
            self.lanes[i.y] = result
        else:
            raise Stuck('SSE instruction %X at %X' % (function, i.at))

    def _sse_value(self, function, a, b):
        name = _SSE_ARITHMETIC[function]
        if name in ('+', '-', '*', '/'):
            return v.as_bits(v.float_op(name, a, b))
        if name in ('min', 'max'):
            return v.as_bits(v.choose(v.compare('<f' if name == 'min' else '>f', a, b), a, b))
        if not known(b):
            return v.float_function(name, b)
        root = math.sqrt(b) if b > 0 else 0.0
        return v.float_bits(root if name == 'sqrt' else 1 / (b if name == 'rcp' else root) if (b if name == 'rcp' else root) else math.inf)

    def _sse_move(self, i):
        function, own, single = i.x, self.lanes[i.y], i.extra == 0xF3
        if function in (0x10, 0x28):
            if single and i.z[0] == 'r':
                self.lanes[i.y] = [self._lane(i.z, 0)] + own[1:]
            else:
                self.lanes[i.y] = [self._lane(i.z, 0), 0, 0, 0] if single else [self._lane(i.z, n) for n in range(4)]
        elif function in (0x12, 0x16):
            first, source = (0, 2) if function == 0x12 else (2, 0)
            source = source if i.z[0] == 'r' else 0
            pair = [self._lane(i.z, source), self._lane(i.z, source + 1)]
            self.lanes[i.y] = pair + own[2:] if first == 0 else own[:2] + pair
        elif i.z[0] == 'r':
            self.lanes[i.z[1]] = [own[0]] + self.lanes[i.z[1]][1:] if single else list(own)
        else:
            lanes = own[2:] if function == 0x17 else own[:2] if function == 0x13 else own[:1] if single else own
            address = self.address(i.z)
            for n, value in enumerate(lanes):
                self.write(v.add(address, 4 * n), 4, value)

    def _sse_bits(self, i):
        function, result = i.x, []
        if function == 0x57 and i.z == ('r', i.y):
            self.lanes[i.y] = [0, 0, 0, 0]
            return
        for n in range(4):
            a, b = self.lanes[i.y][n], self._lane(i.z, n)
            if function == 0x57 and known(a) != known(b) and 0x80000000 in (a, b):
                result.append(v.float_negative(b if known(a) else a))
            elif function in (0x54, 0x55):
                result.append(v.bit_and(v.bit_not(a) if function == 0x55 else a, b))
            else:
                result.append(v.bit_op('|' if function == 0x56 else '^', a, b))
        self.lanes[i.y] = result


_FPU_CONSTANTS = {0xE8: 1.0, 0xE9: math.log2(10), 0xEA: math.log2(math.e), 0xEB: math.pi, 0xEC: math.log10(2), 0xED: math.log(2), 0xEE: 0.0}
_FPU_LOADS = frozenset(((0xD9, 0), (0xDD, 0), (0xDB, 0), (0xDF, 0), (0xDF, 5), (0xD9, 5), (0xD9, 7)))
_FPU_FUNCTIONS = {0xFA: ('sqrt', lambda x: math.sqrt(max(x, 0.0))), 0xFE: ('sin', math.sin), 0xFF: ('cos', math.cos),
                  0xFC: ('round', lambda x: float(round(x)))}
_SSE_ARITHMETIC = {0x51: 'sqrt', 0x52: 'rsqrt', 0x53: 'rcp', 0x58: '+', 0x59: '*', 0x5C: '-', 0x5D: 'min', 0x5E: '/', 0x5F: 'max'}

_RUN = {}
for _method, _names in {
        '_mov': 'mov', '_lea': 'lea', '_push': 'push', '_pop': 'pop', '_nop': 'nop', '_test': 'test', '_jcc': 'jcc',
        '_arithmetic': 'add or adc sbb and sub xor cmp', '_count': 'inc dec', '_setcc': 'setcc', '_cmovcc': 'cmovcc', '_jmp': 'jmp',
        '_call': 'call', '_ret': 'ret', '_leave': 'leave', '_widen': 'movzx movsx', '_shift': 'shl shr sar rol ror',
        '_double_shift': 'shld shrd', '_imul': 'imul2 imul3', '_long_multiply': 'mul imul1', '_divide': 'div idiv', '_not': 'not',
        '_neg': 'neg', '_lahf': 'lahf', '_cdq': 'cdq', '_cwde': 'cwde', '_xchg': 'xchg', '_bit_test': 'bt bts btr btc',
        '_bswap': 'bswap', '_string': 'movs stos cmps scas', '_int3': 'int3', '_clock': 'rdtsc cpuid', '_pushad': 'pushad',
        '_popad': 'popad', '_fpu_memory': 'fpu_memory', '_fpu': 'fpu', '_sse': 'sse'}.items():
    for _name in _names.split():
        _RUN[_name] = getattr(Machine, _method)
