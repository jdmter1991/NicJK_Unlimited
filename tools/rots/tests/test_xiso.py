"""The reader of disc images, with an image made here."""
import os
import struct
import tempfile
import unittest

from rots_core import xiso
from rots_core.common import FormatError


def entry(name, sector, size, attributes=0, left=0, right=0):
    data = struct.pack('<2H2I2B', left, right, sector, size, attributes, len(name)) + name.encode()
    return data + b'\xff' * (-len(data) % 4)


def image(base=0, cut=0):
    pak = entry('res_a.pak', 40, 5000)
    first = entry('pak', 35, len(pak), xiso.FOLDER)
    second = entry('default.xbe', 36, 7)
    third = entry('movie.bik', 37, 3)
    first = entry('pak', 35, len(pak), xiso.FOLDER, len(first) // 4, (len(first) + len(second)) // 4)
    root = first + second + third
    out = bytearray(44 * xiso.SECTOR)

    def put(sector, data):
        out[sector * xiso.SECTOR:sector * xiso.SECTOR + len(data)] = data
    put(32, xiso.MAGIC + struct.pack('<2I', 34, len(root)))
    put(34, root)
    put(35, pak)
    put(36, b'program')
    put(37, b'bik')
    put(40, bytes(range(250)) * 20)
    return bytes(base) + bytes(out[:len(out) - cut])


class Images(unittest.TestCase):
    def setUp(self):
        self.folder = tempfile.TemporaryDirectory()
        self.addCleanup(self.folder.cleanup)

    def file(self, data):
        path = os.path.join(self.folder.name, 'game.iso')
        with open(path, 'wb') as out:
            out.write(data)
        return path

    def test_only_what_is_needed_comes_out(self):
        for base in (0, 0x2080000):
            path, to = self.file(image(base)), os.path.join(self.folder.name, 'out%d' % base)
            self.assertTrue(xiso.is_game(path))
            self.assertEqual(xiso.unpack(path, to), 5007)
            self.assertEqual(sorted(os.listdir(to)), ['default.xbe', 'pak'])
            with open(os.path.join(to, 'pak', 'res_a.pak'), 'rb') as made:
                self.assertEqual(made.read(), bytes(range(250)) * 20)

    def test_other_files_and_damaged_ones(self):
        self.assertFalse(xiso.is_game(self.file(b'something else' * 9000)))
        path = self.file(image(cut=4 * xiso.SECTOR))
        with self.assertRaises(FormatError):
            xiso.unpack(path, os.path.join(self.folder.name, 'cut'))


if __name__ == '__main__':
    unittest.main()
