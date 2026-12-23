"""Runs code of the game with known values only, on a private copy of its memory. Chosen functions are answered by us."""
import struct

from .machine import EAX, ESP, Machine, RETURN, STACK, Stuck
from .values import Node

HEAP = 0x01000000
FAKE = 0x00F00000                   # addresses of functions that exist only here


class FlatMachine(Machine):
    """hooks: address -> function( machine ) that gives (result, bytes of arguments the callee removes) or None = run it."""

    def __init__(self, program, decode):
        self.memory = bytearray(program.memory) + bytearray(STACK + 0x1000 - len(program.memory))
        self.hooks, self.heap, self._fakes = {}, HEAP, 0
        self.most = None                        # instructions a call may take; None = as many as it likes
        super().__init__(decode, self)

    def clear(self):
        super().clear()
        self.registers = [0] * 8
        self.registers[ESP] = STACK - 0x1000

    def run(self, at):
        if self.most is None:
            super().run(at)
            return
        decode, get, step = self.decode, self.decode.cache.get, self.step
        for _ in range(self.most):
            if at == RETURN:
                return
            at = step(get(at) or decode(at))
        raise Stuck('no end after %d instructions' % self.most)

    def fake(self, hook):
        """A new function of ours."""
        self._fakes += 1
        self.hooks[FAKE + 16 * self._fakes] = hook
        return FAKE + 16 * self._fakes

    def allocate(self, size):
        at = self.heap
        self.heap = (self.heap + size + 31) & ~31
        if self.heap > STACK - 0x100000:
            raise Stuck('out of memory')
        return at

    def read(self, address, size):
        if address.__class__ is Node:
            raise Stuck('unknown address')
        return int.from_bytes(self.memory[address:address + size], 'little')

    def write(self, address, size, value):
        if address.__class__ is Node or value.__class__ is Node:
            raise Stuck('unknown address or value')
        if not 0x10000 <= address < len(self.memory) - 4:
            raise Stuck('write to %X' % address)
        self.memory[address:address + size] = (value & ((1 << 8 * size) - 1)).to_bytes(size, 'little')

    def values(self, address, fmt):
        return struct.unpack_from('<' + fmt, self.memory, address)

    def text(self, address):
        """Text at an address; None for the address 0."""
        if not address:
            return None
        return bytes(self.memory[address:self.memory.index(b'\0', address)]).decode('latin1')

    # what Machine asks of its world

    def _hooked(self, target):
        """Answers a call whose return address lies on the stack."""
        hook = self.hooks.get(target)
        answer = hook(self) if hook else None
        if answer is None:
            return False
        result, removed = answer
        self.registers[EAX] = result
        self.registers[ESP] += 4 + removed
        return True

    def called(self, _, target, back):
        return self._hooked(target)

    def jumped(self, _, instruction, target):
        back = self.read(self.registers[ESP], 4)
        return back if self._hooked(target) else target
