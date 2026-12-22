"""Small helpers that every reader uses."""
import struct


class FormatError(ValueError):
    """The bytes are not what the format says. The message names the place."""


def cstr(raw):
    """Text up to the first NUL."""
    return bytes(raw).split(b'\0')[0].decode('latin1')


class Reader:
    """Reads little-endian values one after the other and never past the end."""

    def __init__(self, data, pos=0, what='file'):
        self.data, self.pos, self.what = data, pos, what

    def fail(self, text):
        raise FormatError('%s: %s at offset %#x' % (self.what, text, self.pos))

    def raw(self, count):
        if count < 0 or self.pos + count > len(self.data):
            self.fail('%d bytes wanted, %d left' % (count, len(self.data) - self.pos))
        out = bytes(self.data[self.pos:self.pos + count])
        self.pos += count
        return out

    def values(self, fmt):
        """A tuple of values, for example values('3f')."""
        fmt = '<' + fmt
        return struct.unpack(fmt, self.raw(struct.calcsize(fmt)))

    def value(self, fmt):
        return self.values(fmt)[0]

    def text(self):
        """u32 length (with the NUL), then the text."""
        length = self.value('I')
        if length > 4096:
            self.fail('text of %d bytes' % length)
        return cstr(self.raw(length))

    def count(self, limit=1 << 20):
        """The two numbers in front of every array: capacity and count. Returns the count."""
        capacity, count = self.values('ii')
        if not 0 <= count <= limit:
            self.fail('array of %d elements' % count)
        return count

    def array(self, read, limit=1 << 20):
        return [read() for _ in range(self.count(limit))]

    def left(self):
        return len(self.data) - self.pos
