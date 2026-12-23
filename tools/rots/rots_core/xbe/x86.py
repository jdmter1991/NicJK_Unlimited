"""Decoder for the 32-bit x86 code of the Xbox (integer, x87, SSE).

An operand is a tuple: ('r', number), ('i', value), ('cl',) or ('m', base, index, scale, displacement, segment)."""
import struct

EAX, ECX, EDX, EBX, ESP, EBP, ESI, EDI = range(8)

ARITHMETIC = ['add', 'or', 'adc', 'sbb', 'and', 'sub', 'xor', 'cmp']
SHIFTS = ['rol', 'ror', 'rcl', 'rcr', 'shl', 'shr', 'shl', 'sar']
BIT_TESTS = {0xA3: 'bt', 0xAB: 'bts', 0xB3: 'btr', 0xBB: 'btc'}


class Instruction:
    """x, y, z: operands. size: bits. extra: rep prefix or the byte behind an SSE instruction."""
    __slots__ = ('at', 'length', 'op', 'x', 'y', 'z', 'size', 'extra')


class Decoder:
    def __init__(self, memory):
        self.memory, self.cache = memory, {}

    def __call__(self, at):
        found = self.cache.get(at)
        if found is None:
            found = self.cache[at] = self._decode(at)
        return found

    def _operand(self, p, segment):
        """The byte behind the op code: register number and register or memory operand."""
        m, byte = self.memory, self.memory[p]
        p += 1
        mode, register, rm = byte >> 6, (byte >> 3) & 7, byte & 7
        if mode == 3:
            return p, register, ('r', rm)
        base = index = None
        scale, displacement = 1, 0
        if rm == 4:
            s = m[p]
            p += 1
            scale, index, base = 1 << (s >> 6), (s >> 3) & 7, s & 7
            if index == 4:
                index = None
            if base == 5 and mode == 0:
                base, displacement, p = None, struct.unpack_from('<i', m, p)[0], p + 4
        elif rm == 5 and mode == 0:
            displacement, p = struct.unpack_from('<i', m, p)[0], p + 4
        else:
            base = rm
        if mode == 1:
            displacement, p = struct.unpack_from('<b', m, p)[0], p + 1
        elif mode == 2:
            displacement, p = struct.unpack_from('<i', m, p)[0], p + 4
        return p, register, ('m', base, index, scale, displacement, segment)

    def _immediate(self, p, bits):
        size = bits >> 3
        return p + size, ('i', int.from_bytes(self.memory[p:p + size], 'little'))

    def _short(self, p, bits=32):
        return p + 1, ('i', struct.unpack_from('<b', self.memory, p)[0] & ((1 << bits) - 1))

    def _decode(self, at):
        m, p, wide, rep, segment = self.memory, at, 32, 0, 0
        while True:
            b = m[p]
            if b == 0x66:
                wide = 16
            elif b in (0xF2, 0xF3):
                rep = b
            elif b == 0x64:
                segment = b
            elif b not in (0x2E, 0x3E, 0x26, 0x36, 0x65, 0xF0):
                break
            p += 1
        found = Instruction()
        found.at, found.x, found.y, found.z, found.size, found.extra = at, None, None, None, wide, rep
        found.op = 'bad'
        if b == 0x0F:
            p = self._decode_0f(found, m[p + 1], p + 2, wide, rep, segment)
        elif 0xD8 <= b <= 0xDF:
            p = self._decode_fpu(found, b, p + 1, segment)
        elif b < 0x40 or 0x80 <= b < 0x90 or 0xF6 <= b:
            p = self._decode_groups(found, b, p + 1, wide, segment)
        else:
            p = self._decode_plain(found, b, p + 1, wide, segment)
        found.length = p - at
        return found

    def _decode_groups(self, i, b, p, wide, segment):
        size = wide if b & 1 else 8
        if b < 0x40 and (b & 7) < 6:
            i.op, i.size, form = ARITHMETIC[b >> 3], size, b & 7
            if form < 4:
                p, register, rm = self._operand(p, segment)
                i.x, i.y = (rm, ('r', register)) if form < 2 else (('r', register), rm)
            else:
                i.x = ('r', EAX)
                p, i.y = self._immediate(p, size)
        elif b in (0x80, 0x81, 0x83):
            i.size = size
            p, register, i.x = self._operand(p, segment)
            i.op = ARITHMETIC[register]
            p, i.y = self._immediate(p, wide) if b == 0x81 else self._short(p, size)
        elif 0x84 <= b < 0x88:
            i.op, i.size = 'test' if b < 0x86 else 'xchg', size
            p, register, i.x = self._operand(p, segment)
            i.y = ('r', register)
        elif 0x88 <= b < 0x8C:
            i.op, i.size = 'mov', size
            p, register, rm = self._operand(p, segment)
            i.x, i.y = (rm, ('r', register)) if b < 0x8A else (('r', register), rm)
        elif b == 0x8D:
            i.op = 'lea'
            p, register, i.y = self._operand(p, 0)
            i.x = ('r', register)
        elif b == 0x8F:
            i.op = 'pop'
            p, _, i.x = self._operand(p, segment)
        elif b in (0xF6, 0xF7):
            i.size = size
            p, register, i.x = self._operand(p, segment)
            i.op = ['test', 'test', 'not', 'neg', 'mul', 'imul1', 'div', 'idiv'][register]
            if register < 2:
                p, i.y = self._immediate(p, size)
        elif b == 0xFC:
            i.op = 'nop'
        elif b in (0xFE, 0xFF):
            i.size = size
            p, register, i.x = self._operand(p, segment)
            i.op = ['inc', 'dec', 'call', 'bad', 'jmp', 'bad', 'push', 'bad'][register]
        return p

    def _decode_plain(self, i, b, p, wide, segment):
        size = wide if b & 1 else 8
        if 0x40 <= b < 0x50:
            i.op, i.x = 'inc' if b < 0x48 else 'dec', ('r', b & 7)
        elif 0x50 <= b < 0x60:
            i.op, i.x = 'push' if b < 0x58 else 'pop', ('r', b & 7)
        elif b in (0x60, 0x61):
            i.op = 'pushad' if b == 0x60 else 'popad'
        elif b in (0x68, 0x6A):
            i.op = 'push'
            p, i.x = self._immediate(p, 32) if b == 0x68 else self._short(p)
        elif b in (0x69, 0x6B):
            i.op = 'imul3'
            p, register, i.y = self._operand(p, segment)
            i.x = ('r', register)
            p, i.z = self._short(p, wide) if b == 0x6B else self._immediate(p, wide)
        elif 0x70 <= b < 0x80 or b == 0xEB:
            p, (_, distance) = self._short(p)
            i.op, i.x = 'jmp' if b == 0xEB else 'jcc', ('i', (p + distance) & 0xFFFFFFFF)
            i.y = b & 15
        elif b == 0x90 or b == 0x9B:
            i.op = 'nop'
        elif 0x91 <= b < 0x98:
            i.op, i.x, i.y = 'xchg', ('r', EAX), ('r', b & 7)
        elif b in (0x98, 0x99, 0x9F, 0xC9, 0xCC):
            i.op = {0x98: 'cwde', 0x99: 'cdq', 0x9F: 'lahf', 0xC9: 'leave', 0xCC: 'int3'}[b]
        elif 0xA0 <= b < 0xA4:
            i.op, i.size = 'mov', size
            place, p = ('m', None, None, 1, struct.unpack_from('<i', self.memory, p)[0], segment), p + 4
            i.x, i.y = (('r', EAX), place) if b < 0xA2 else (place, ('r', EAX))
        elif b in (0xA4, 0xA5, 0xA6, 0xA7, 0xAA, 0xAB, 0xAE, 0xAF):
            i.op, i.size = {0xA4: 'movs', 0xA6: 'cmps', 0xAA: 'stos', 0xAE: 'scas'}[b & 0xFE], size
        elif b in (0xA8, 0xA9):
            i.op, i.size, i.x = 'test', size, ('r', EAX)
            p, i.y = self._immediate(p, size)
        elif 0xB0 <= b < 0xC0:
            i.op, i.size, i.x = 'mov', 8 if b < 0xB8 else wide, ('r', b & 7)
            p, i.y = self._immediate(p, i.size)
        elif b in (0xC0, 0xC1, 0xD0, 0xD1, 0xD2, 0xD3):
            i.size = size
            p, register, i.x = self._operand(p, segment)
            i.op = SHIFTS[register]
            if b < 0xC2:
                p, i.y = self._immediate(p, 8)
            else:
                i.y = ('i', 1) if b < 0xD2 else ('cl',)
        elif b in (0xC2, 0xC3):
            i.op, i.x = 'ret', ('i', 0)
            if b == 0xC2:
                p, i.x = self._immediate(p, 16)
        elif b in (0xC6, 0xC7):
            i.op, i.size = 'mov', size
            p, _, i.x = self._operand(p, segment)
            p, i.y = self._immediate(p, size)
        elif b in (0xE8, 0xE9):
            i.op = 'call' if b == 0xE8 else 'jmp'
            p, (_, distance) = self._immediate(p, 32)
            i.x = ('i', (p + distance) & 0xFFFFFFFF)
        return p

    def _decode_fpu(self, i, b, p, segment):
        """x = first byte; fpu_memory: y = number of the function, z = operand; fpu: y = second byte."""
        i.x = b
        if self.memory[p] >= 0xC0:
            i.op, i.y = 'fpu', self.memory[p]
            return p + 1
        i.op = 'fpu_memory'
        p, i.y, i.z = self._operand(p, segment)
        return p

    def _decode_0f(self, i, c, p, wide, rep, segment):
        if 0x80 <= c < 0x90:
            i.op, i.y = 'jcc', c & 15
            p, (_, distance) = self._immediate(p, 32)
            i.x = ('i', (p + distance) & 0xFFFFFFFF)
            return p
        if c in (0x31, 0x77, 0xA2):
            i.op = {0x31: 'rdtsc', 0x77: 'nop', 0xA2: 'cpuid'}[c]
            return p
        if 0xC8 <= c < 0xD0:
            i.op, i.x = 'bswap', ('r', c & 7)
            return p
        p, register, rm = self._operand(p, segment)
        if 0x90 <= c < 0xA0:
            i.op, i.y, i.x, i.size = 'setcc', c & 15, rm, 8
        elif 0x40 <= c < 0x50:
            i.op, i.z, i.x, i.y = 'cmovcc', c & 15, ('r', register), rm
        elif c in (0xB6, 0xB7, 0xBE, 0xBF):
            i.op, i.size, i.x, i.y = 'movzx' if c < 0xB8 else 'movsx', 16 if c & 1 else 8, ('r', register), rm
        elif c == 0xAF:
            i.op, i.x, i.y = 'imul2', ('r', register), rm
        elif c in (0x0D, 0x18, 0x1F, 0xAE):
            i.op = 'nop'
        elif c in BIT_TESTS:
            i.op, i.x, i.y = BIT_TESTS[c], rm, ('r', register)
        elif c == 0xBA:
            i.op, i.x = ['bad'] * 4 + ['bt', 'bts', 'btr', 'btc'], rm
            i.op = i.op[register]
            p, i.y = self._immediate(p, 8)
        elif c in (0xA4, 0xA5, 0xAC, 0xAD):
            i.op, i.x, i.y, i.z = 'shld' if c < 0xA8 else 'shrd', rm, ('r', register), ('cl',)
            if not c & 1:
                p, i.z = self._immediate(p, 8)
        elif c in (0xC2, 0xC6):
            i.op, i.x, i.y, i.z, i.extra = 'sse', c, register, rm, self.memory[p]
            p += 1
        elif 0x10 <= c < 0x18 or 0x28 <= c < 0x30 or 0x50 <= c < 0x80 or c >= 0xD0:
            i.op, i.x, i.y, i.z = 'sse', c, register, rm
        return p
