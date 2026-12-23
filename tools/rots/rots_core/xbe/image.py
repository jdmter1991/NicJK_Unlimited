"""The program of the game, default.xbe: sections laid out in memory as the console does it, and the check that it is a known one."""
import hashlib
import re
import struct

from ..common import FormatError

FIRST_CODE = 0x11000


class Program:
    """memory: the whole address space of the program as bytes. sections: (name, address, size, bytes in the file)."""

    def __init__(self, data, what='default.xbe'):
        if data[:4] != b'XBEH' or len(data) < 0x178:
            raise FormatError(what + ' is not a program of the Xbox')
        self.what, self.file_md5 = what, hashlib.md5(data).hexdigest()
        self.base, header_size = struct.unpack_from('<2I', data, 0x104)
        count, table = struct.unpack_from('<2I', data, 0x11C)
        self.sections = []
        try:
            for number in range(count):
                entry = struct.unpack_from('<6I', data, table - self.base + 0x38 * number)
                _, address, size, at, stored, name = entry
                name = data[name - self.base:data.index(b'\0', name - self.base)].decode('latin1')
                self.sections.append((name, address, size, data[at:at + min(size, stored)]))
        except (struct.error, ValueError):
            raise FormatError(what + ': the list of its sections is damaged') from None
        end = max((address + size for _, address, size, _ in self.sections), default=0)
        if not self.sections or end > 0x4000000:
            raise FormatError(what + ': the list of its sections is damaged')
        memory = bytearray((end + 0xFFF) & ~0xFFF)
        memory[self.base:self.base + header_size] = data[:header_size]
        for _, address, _, content in self.sections:
            memory[address:address + len(content)] = content
        self.memory = bytes(memory)

    def hash(self):
        """Over the contents of all sections: a changed header (region, title) is still the same program."""
        total = hashlib.md5()
        for name, address, size, content in self.sections:
            total.update(('%s %X %X\n' % (name, address, size)).encode('latin1') + content)
        return total.hexdigest()

    def function_starts(self):
        """Addresses that a call instruction or a table names and where the compiler has begun a function: on a multiple of 16, or
        right behind the end of the one before."""
        first, last, _ = self.section('.text')
        memory, named = self.memory, set()
        for call in re.finditer(b'\xE8', memory[first:last - 4]):
            at = first + call.start()
            named.add(at + 5 + struct.unpack_from('<i', memory, at + 1)[0])
        for name in ('.rdata', '.data'):
            begin, _, end = self.section(name)
            named.update(word for word, in struct.iter_unpack('<I', memory[begin:begin + (end - begin & ~3)]))
        return {address for address in named if first <= address < last and (address % 16 == 0 or memory[address - 1] in b'\xCC\xC3\x90')}

    def section(self, name):
        for found, address, size, content in self.sections:
            if found == name:
                return address, address + size, address + len(content)
        raise FormatError('%s has no section %s' % (self.what, name))

    def u32(self, address):
        return struct.unpack_from('<I', self.memory, address)[0]

    def text(self, address, limit=400):
        """The text at an address, or None if there is none."""
        if not 0 < address < len(self.memory):
            return None
        end = self.memory.find(b'\0', address, address + limit)
        raw = self.memory[address:end] if end >= 0 else b'\xff'
        return raw.decode('latin1') if all(32 <= c < 127 for c in raw) else None
