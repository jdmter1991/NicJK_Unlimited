"""Textures (.stx): DXT1, DXT5 and 32-bit pictures. Character textures have no smaller levels and are not swizzled.

On body textures the alpha channel is the strength of the shine, on hair and capes a cut-out (the mesh part tells)."""
import struct
import zlib

import numpy as np

from .common import FormatError, cstr

DXT1, DXT5, DXT5_MENU, BGRA, BGR = 0x40, 0x52, 0x62, 0x56, 0x44
PIXELS_AT = 0x104


class Texture:
    __slots__ = ('name', 'width', 'height', 'format', 'frames', 'levels', 'source_size', 'pixels')

    def __init__(self, data, name='texture'):
        if len(data) < 0x184 or data[:3] != b'STX':
            raise FormatError(name + ': no texture')
        self.width, self.height, source_width, source_height = struct.unpack_from('<4I', data, 0x0C)
        self.frames, self.levels = struct.unpack_from('<2I', data, 0x24)
        _, offset, self.format = struct.unpack_from('<3I', data, 0x34)
        self.name, self.source_size = cstr(data[0x40:0x60]), (source_width, source_height)
        if not (0 < self.width <= 4096 and 0 < self.height <= 4096):
            raise FormatError('%s: %d x %d pixels' % (name, self.width, self.height))
        body = data[PIXELS_AT + offset:]
        blocks = ((self.width + 3) // 4) * ((self.height + 3) // 4)
        wanted = {DXT1: blocks * 8, DXT5: blocks * 16, DXT5_MENU: blocks * 16,
                  BGRA: self.width * self.height * 4, BGR: self.width * self.height * 4}.get(self.format)
        if wanted is None:
            raise FormatError('%s: unknown pixel format %#x' % (name, self.format))
        if len(body) < wanted:
            raise FormatError('%s: %d of %d bytes of pixels' % (name, len(body), wanted))
        self.pixels = body[:wanted]

    def rgba(self):
        """[height, width, 4] bytes."""
        if self.format in (DXT1, DXT5, DXT5_MENU):
            return _blocks(self.pixels, self.width, self.height, self.format != DXT1)
        flat = np.frombuffer(self.pixels, np.uint8).reshape(-1, 4)[:, [2, 1, 0, 3]]
        picture = flat[_swizzle(self.width, self.height)].copy()
        if self.format == BGR:
            picture[:, :, 3] = 255
        return picture


def _swizzle(width, height):
    column, row, bit, x, y = np.zeros(width, np.int64), np.zeros(height, np.int64), 0, 1, 1
    while x < width or y < height:
        if x < width:
            column |= np.where(np.arange(width) & x, 1 << bit, 0)
            bit, x = bit + 1, x << 1
        if y < height:
            row |= np.where(np.arange(height) & y, 1 << bit, 0)
            bit, y = bit + 1, y << 1
    return row[:, None] + column[None, :]


def _blocks(data, width, height, has_alpha):
    across, down = (width + 3) // 4, (height + 3) // 4
    size = 16 if has_alpha else 8
    raw = np.frombuffer(data, np.uint8, across * down * size).reshape(-1, size)
    colour = raw[:, -8:]
    ends = [colour[:, i].astype(int) | colour[:, i + 1].astype(int) << 8 for i in (0, 2)]
    rgb = [np.stack([((e >> 11 & 31) * 255 + 15) // 31, ((e >> 5 & 63) * 255 + 31) // 63, ((e & 31) * 255 + 15) // 31], 1)
           for e in ends]
    four = (ends[0] > ends[1]) | has_alpha
    palette = np.zeros((len(raw), 4, 4), np.uint8)
    palette[:, :, 3] = 255
    palette[:, 0, :3], palette[:, 1, :3] = rgb
    palette[:, 2, :3] = np.where(four[:, None], (2 * rgb[0] + rgb[1]) // 3, (rgb[0] + rgb[1]) // 2)
    palette[:, 3, :3] = np.where(four[:, None], (rgb[0] + 2 * rgb[1]) // 3, 0)
    palette[~four, 3, 3] = 0
    bits = sum(colour[:, 4 + i].astype(np.int64) << 8 * i for i in range(4))
    pixels = palette[np.arange(len(raw))[:, None], bits[:, None] >> 2 * np.arange(16) & 3]
    if has_alpha:
        a, b = raw[:, 0].astype(int), raw[:, 1].astype(int)
        steps, eight = np.zeros((len(raw), 8), int), a > b
        steps[:, 0], steps[:, 1], steps[:, 7] = a, b, 255
        for i in range(1, 7):
            six = ((5 - i) * a + i * b) // 5 if i < 5 else steps[:, i + 1]
            steps[:, i + 1] = np.where(eight, ((7 - i) * a + i * b) // 7, six)
        bits = sum(raw[:, 2 + i].astype(np.int64) << 8 * i for i in range(6))
        pixels[:, :, 3] = steps[np.arange(len(raw))[:, None], bits[:, None] >> 3 * np.arange(16) & 7]
    return pixels.reshape(down, across, 4, 4, 4).transpose(0, 2, 1, 3, 4).reshape(down * 4, across * 4, 4)[:height, :width]


def png(picture):
    """The bytes of a .png file. picture: [height, width, 3 or 4] bytes."""
    height, width, channels = picture.shape
    rows = np.zeros((height, 1 + width * channels), np.uint8)
    rows[:, 1:] = picture.reshape(height, -1)

    def chunk(kind, body):
        return struct.pack('>I', len(body)) + kind + body + struct.pack('>I', zlib.crc32(kind + body))
    return b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>2I5B', width, height, 8, {3: 2, 4: 6}[channels], 0, 0, 0)) + \
        chunk(b'IDAT', zlib.compress(rows.tobytes(), 6)) + chunk(b'IEND', b'')
