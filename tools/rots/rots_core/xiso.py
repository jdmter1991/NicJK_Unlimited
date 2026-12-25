"""The file system of an Xbox disc image (.iso), read only: enough to take the few files out that the tools need.

  sector 32 of the game partition: "MICROSOFT*XBOX*MEDIA", u32 sector and u32 size of the first folder
  a folder is a binary tree of entries: u16 left, u16 right (offsets in units of 4 bytes, 0 = none), u32 sector, u32 size,
  u8 attributes (0x10 = folder), u8 length of the name, the name

An image of the whole disc has a video partition in front of the game partition.
"""
import os
import struct

from .common import FormatError

SECTOR = 2048
MAGIC = b'MICROSOFT*XBOX*MEDIA'
PARTITIONS = 0, 0x18300000, 0xFD90000, 0x2080000
FOLDER = 0x10
PIECE = 4 << 20


class Image:
    def __init__(self, path):
        self.path, self.file = path, open(path, 'rb')
        self.size = os.path.getsize(path)
        for self.base in PARTITIONS:
            head = self._read(32 * SECTOR, 28)
            if head[:20] == MAGIC:
                self.root = struct.unpack('<2I', head[20:])
                return
        self.file.close()
        raise FormatError('%s: no image of an Xbox disc' % path)

    def _read(self, offset, size):
        self.file.seek(self.base + offset)
        return self.file.read(size)

    def entries(self, folder=None):
        """{name: (sector, size, is a folder)} of a folder, given as such a (sector, size); None = the top one"""
        sector, size = (folder or self.root)[:2]
        if size > 16 << 20:
            raise FormatError('%s: a folder of %d bytes' % (self.path, size))
        data, out, waiting, seen = self._read(sector * SECTOR, size), {}, [0], set()
        while waiting:
            at = waiting.pop() * 4
            if at in seen or at + 14 > len(data):
                continue
            seen.add(at)
            left, right, start, length, attributes, letters = struct.unpack_from('<2H2I2B', data, at)
            if left == 0xFFFF:                              # the filling behind the last entry of a sector
                continue
            name = data[at + 14:at + 14 + letters].decode('latin1')
            if name and not set(name) & set('/\\:') and name not in ('.', '..'):
                out[name] = (start, length, bool(attributes & FOLDER))
            waiting += [n for n in (left, right) if n]
        return out

    def find(self, name):
        for entry, info in self.entries().items():
            if entry.lower() == name:
                return info
        return None

    def pieces(self, info):
        at, left = info[0] * SECTOR, info[1]
        if self.base + at + left > self.size:
            raise FormatError('%s: the image is cut off' % self.path)
        while left:
            data = self._read(at, min(left, PIECE))
            if not data:
                raise FormatError('%s: the image cannot be read to its end' % self.path)
            yield data
            at, left = at + len(data), left - len(data)

    def close(self):
        self.file.close()

    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.close()


def is_game(path):
    """Does the image hold default.xbe and pak?"""
    try:
        with Image(path) as image:
            program, archives = image.find('default.xbe'), image.find('pak')
            return bool(program and not program[2] and archives and archives[2])
    except (FormatError, OSError):
        return False


def unpack(path, folder):
    """default.xbe and the archives in pak, all that the tools read, into a folder. Returns the number of bytes."""
    done = 0
    with Image(path) as image:
        program, archives = image.find('default.xbe'), image.find('pak')
        if not program or not archives or not archives[2]:
            raise FormatError('%s: no default.xbe with a folder pak' % path)
        files = {'default.xbe': program}
        files.update({os.path.join('pak', name): info for name, info in image.entries(archives).items() if name.lower().endswith('.pak') and not info[2]})
        os.makedirs(os.path.join(folder, 'pak'), exist_ok=True)
        for name, info in files.items():
            with open(os.path.join(folder, name), 'wb') as out:
                for data in image.pieces(info):
                    out.write(data)
                    done += len(data)
    return done
