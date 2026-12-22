"""The .pak archives of the game (version 0xA0042).

A level archive res_<level>.pak:

  0x00  u32 version, u32 0, u32 has segment archives, u32 segmented entries, u32 image entries,
        u32 offset of the image block, u32 its size
  0x1C  string table: u32 bytes, u32 0, u32 used, u32 capacity, u32 count, u32 offsets[count], text
        u32 file capacity, u32 file count, u32 folder count
        folders: char name[34], s16 parent (-1 = top), s16 -1
        types, ended by i32 -1
  then  the entries, one after the other, interrupted once by zeros and the image block

Every entry has a head of 48 bytes plus its name and stores its own file offset, which makes a good check. The bytes of
a resource are in one of three places: behind the head (inline), in the image block (animations and camera files, stored
as ready-made memory images), or in a segment archive res_<level>_segNN.pak (big textures and level meshes).
"""
import mmap
import os
import struct

from .common import FormatError, cstr

VERSION = 0x000A0042
INLINE, IMAGE, SEGMENT = 'inline', 'image', 'segment'
TYPE_TEXTURE, TYPE_MESH, TYPE_TABLE, TYPE_ANIMATION, TYPE_CLASS = 0, 4, 9, 10, 38


class Entry:
    """One resource inside one level archive."""
    __slots__ = ('name', 'type', 'where', 'offset', 'size', 'segment')

    def __init__(self, name, type_, where, offset, size, segment=-1):
        self.name, self.type, self.where = name, type_, where
        self.offset, self.size, self.segment = offset, size, segment


class _Mapped:
    """A file that is mapped into memory for reading only."""

    def __init__(self, path):
        self.path, self.file = path, os.path.basename(path)
        with open(path, 'rb') as handle:
            if os.fstat(handle.fileno()).st_size < 0x20:
                raise FormatError(self.file + ': too short for an archive')
            self.data = mmap.mmap(handle.fileno(), 0, access=mmap.ACCESS_READ)

    def close(self):
        self.data.close()

    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.close()

    def unpack(self, fmt, offset):
        try:
            return struct.unpack_from('<' + fmt, self.data, offset)
        except struct.error:
            raise FormatError('%s: the file ends inside a structure at %#x' % (self.file, offset)) from None


class LevelPak(_Mapped):
    def __init__(self, path):
        super().__init__(path)
        try:
            self._head()
        except FormatError:
            self.close()
            raise

    def _head(self):
        magic, _, self.has_segments, self.segmented_count, self.image_count, self.image_base, self.image_size = \
            self.unpack('7I', 0)
        if magic != VERSION:
            raise FormatError('%s: not a level archive (version %#x)' % (self.file, magic))
        if self.image_base + self.image_size > len(self.data):
            raise FormatError(self.file + ': the image block reaches past the end')
        pos = 0x1C
        text_bytes, _, _, _, count = self.unpack('5I', pos)
        pos += 20
        offsets = self.unpack('%dI' % count, pos)
        pos += 4 * count
        self._text, self._text_at = self.data[pos:pos + text_bytes], offsets
        pos += text_bytes
        _, self.file_count, folder_count = self.unpack('3I', pos)
        pos += 12
        self.folders = []
        for i in range(folder_count):
            name = cstr(self.data[pos:pos + 34])
            parent = self.unpack('h', pos + 34)[0]
            if parent >= i:
                raise FormatError('%s: folder %d has the later folder %d as parent' % (self.file, i, parent))
            self.folders.append((self.folders[parent] + '\\' if parent >= 0 else '') + name)
            pos += 38
        self.types = {}
        while True:
            type_id = self.unpack('i', pos)[0]
            pos += 4
            if type_id == -1:
                break
            extension, pos = self._string(pos)
            _, folders = self.unpack('2I', pos)
            pos += 8
            for _ in range(folders):
                _, pos = self._string(pos)
            _, files = self.unpack('2I', pos)
            pos += 8
            for _ in range(files):
                _, file_type, _, places = self.unpack('HHHI', pos)
                if file_type != type_id or places > 64:
                    raise FormatError('%s: bad file record at %#x' % (self.file, pos))
                pos += 10 + 8 * places
            self.types[type_id] = extension
        self.first_entry = pos

    def _string(self, pos):
        length = self.unpack('I', pos)[0]
        if length > 4096:
            raise FormatError('%s: text of %d bytes at %#x' % (self.file, length, pos))
        return cstr(self.data[pos + 4:pos + 4 + length]), pos + 4 + length

    def string(self, index):
        start = self._text_at[index]
        return cstr(self._text[start:start + 260])

    def _entry(self, pos):
        """(entry, position of the next one), or None if no entry starts here."""
        if pos + 48 > len(self.data):
            return None
        flag, own, size, raw, manual, length = self.unpack('6I', pos)
        if own != pos or not 0 < length < 260 or flag > 1 or manual > 1 or size < 48 or pos + size > len(self.data):
            return None
        name = cstr(self.data[pos + 24:pos + 24 + length])
        _, segmented, type_id, segment, image_at, image_size = self.unpack('IIIiii', pos + 24 + length)
        body = pos + 48 + length
        if image_at >= 0:
            if image_at + image_size > self.image_size:
                raise FormatError('%s: %s lies outside the image block' % (self.file, name))
            entry = Entry(name, type_id, IMAGE, self.image_base + image_at, image_size)
        elif segmented:
            entry = Entry(name, type_id, SEGMENT, -1, 0, segment)
        else:
            entry = Entry(name, type_id, INLINE, body, pos + size - body)
        return entry, pos + size

    def entries(self):
        """All entries. Raises FormatError where the chain breaks."""
        pos, block_passed = self.first_entry, self.image_count == 0
        while pos < len(self.data):
            found = self._entry(pos)
            if found is None:
                if block_passed or pos > self.image_base or any(self.data[pos:self.image_base]):
                    raise FormatError('%s: no entry at %#x' % (self.file, pos))
                pos, block_passed = self.image_base + self.image_size, True
                continue
            entry, pos = found
            yield entry

    def read(self, entry):
        return bytes(self.data[entry.offset:entry.offset + entry.size])


class SegmentPak(_Mapped):
    """res_<level>_segNN.pak. Its records are named by the parent level archive."""
    FIRST = 0x800

    def __init__(self, path):
        super().__init__(path)
        count, _, _, _, _, magic, _ = self.unpack('7I', 0)
        if magic != VERSION:
            self.close()
            raise FormatError('%s: not a segment archive (version %#x)' % (self.file, magic))
        self.records, pos = [], self.FIRST
        for _ in range(count):
            short = cstr(self.data[pos:pos + 32])
            type_id, _, size, folder, name = self.unpack('IIIHH', pos + 32)
            if size < 0x30 or pos + size > len(self.data):
                raise FormatError('%s: bad record at %#x' % (self.file, pos))
            self.records.append((pos, size, type_id, short, folder, name))
            pos += size

    def texture(self, pos):
        """A texture is stored whole; its own head tells the length."""
        return bytes(self.data[pos + 0x30:pos + 0x30 + 0x104 + self.unpack('I', pos + 0x30 + 0x34)[0]])
