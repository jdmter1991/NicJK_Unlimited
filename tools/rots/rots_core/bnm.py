"""Animations (.bnm). The file is a memory image; all offsets count from its start.

  0x00 u32 size (minus padding)      0x04 char name[32] (its case matters, the .ban hash is made from it)
  0x24 u32 date of the export        0x28 u16 length in ticks          0x2A u8 root mode    0x2B u8 kind
  0x2C u16 tracks                    0x30 u32 offset of the track table
  0x34 i32[6] auxiliary tracks       0x4C f32[6] range of tracks 0-1   0x64 f32[6] range of the other tracks

The clock has 60 ticks a second; a clip lasts (ticks - 1) / 60 s. Track 0 is always "origin", the way of the character
over the ground (x, z and heading only). Track 1 is the first bone and carries the height and every other turn.
Auxiliary tracks: 0 the partner of a paired move, 1 the weapon in the right hand, 2 in the left hand, 4 and 5 the
weapons in the lower hands of Grievous.
"""
import struct

import numpy as np

from .common import FormatError, cstr

TICKS_PER_SECOND = 60
ROOT_MODES = ('leave translation', 'lock to ground', 'remove translation', 'full root translation', 'no root translation',
              'clear root', 'vertical root', 'standard translation', 'cinematic', 'vertical origin', 'trivial translation')
PARTNER, RIGHT_HAND, LEFT_HAND, LOWER_RIGHT, LOWER_LEFT = 0, 1, 2, 4, 5

# codec -> (bytes a key, bits of x, y, z packed from the highest bit on, bytes with the time)
_ROTATION = {2: (2, (2, 2, 2)), 3: (3, (4, 5, 5)), 4: (4, (7, 7, 8)), 6: (6, (12, 13, 13)), 7: (7, (15, 15, 16)),
             8: (8, (18, 18, 18)), 10: (10, (23, 23, 24)), 11: (11, (24, 24, 24)), 13: (9, (24, 24, 24)),
             14: (5, (13, 13, 14)), 15: (18, None)}
_POSITION = {2: (2, (2, 2, 2)), 3: (3, (4, 5, 5)), 5: (5, (10, 10, 10)), 8: (8, (18, 18, 18)), 9: (9, (19, 19, 18)),
             14: (7, (19, 19, 18)), 15: (14, None)}
_WITHOUT_TIME = (13, 14)


def _unpack(keys, bits):
    out, pos = [], 0
    for width in bits:
        first, last = pos >> 3, (pos + width + 7) >> 3
        value = np.zeros(len(keys), np.uint64)
        for i in range(first, last):
            value = (value << np.uint64(8)) | keys[:, i].astype(np.uint64)
        value >>= np.uint64(last * 8 - (pos + width))
        out.append((value & np.uint64((1 << width) - 1)).astype(float) / ((1 << width) - 1))
        pos += width
    return np.stack(out, 1)


def _times(keys, codec, long_codec, float_at):
    if codec == 15:
        return keys[:, float_at].astype(int) | keys[:, float_at + 1].astype(int) << 8
    if codec in _WITHOUT_TIME:
        return np.zeros(len(keys), int)
    high = keys[:, -2].astype(int)
    if codec != long_codec:
        high &= 3
    return high << 8 | keys[:, -1]


class Track:
    """Keys of one bone: rot_t, rot (quaternions x y z w) and pos_t, pos. Empty arrays = no keys."""
    __slots__ = ('bone', 'parent', 'rot_t', 'rot', 'pos_t', 'pos')

    def __init__(self, data, base, rot_at, rot_count, pos_at, pos_count, codecs, turn_range, box):
        self.bone = self.parent = None
        self.rot_t, self.rot = np.zeros(0, int), np.zeros((0, 4))
        self.pos_t, self.pos = np.zeros(0, int), np.zeros((0, 3))
        if rot_count:
            codec = codecs & 15
            keys = self._keys(data, base + rot_at, rot_count, codec, _ROTATION, 'rotation')
            self.rot_t = _times(keys, codec, 11, 16)
            if codec == 15:
                self.rot = np.frombuffer(keys[:, :16].tobytes(), '<f4').reshape(-1, 4).astype(float)
            else:
                turn_range = np.frombuffer(turn_range, np.uint8) / 127.5
                low, span = turn_range[0::2] - 1, turn_range[1::2]
                self.rot = np.zeros((rot_count, 4))
                self.rot[:, :3] = low + _unpack(keys, _ROTATION[codec][1]) * span
                self.rot[:, 3] = np.sqrt(np.maximum(1 - (self.rot[:, :3] ** 2).sum(1), 0))
        if pos_count:
            codec = codecs >> 4
            keys = self._keys(data, base + pos_at, pos_count, codec, _POSITION, 'position')
            self.pos_t = _times(keys, codec, 9, 12)
            if codec == 15:
                self.pos = np.frombuffer(keys[:, :12].tobytes(), '<f4').reshape(-1, 3).astype(float)
            else:
                part = _unpack(keys, _POSITION[codec][1])
                self.pos = (1 - part) * box[0:3] + part * box[3:6]
        if (np.diff(self.rot_t) <= 0).any() or (np.diff(self.pos_t) <= 0).any():
            raise FormatError('key times do not rise')

    @staticmethod
    def _keys(data, at, count, codec, table, what):
        if codec not in table:
            raise FormatError('unknown %s codec %d' % (what, codec))
        size = table[codec][0]
        if at < 0 or at + count * size > len(data):
            raise FormatError('%s keys lie outside the file' % what)
        return np.frombuffer(data, np.uint8, count * size, at).reshape(count, size)

    def rotations(self, ticks):
        """Quaternions at the given ticks (any numbers), turned along the shorter way. None without keys."""
        if not len(self.rot):
            return None
        ticks = np.asarray(ticks, float)
        if len(self.rot) == 1:
            return np.repeat(self.rot, len(ticks), 0)
        i = np.clip(np.searchsorted(self.rot_t, ticks, 'right') - 1, 0, len(self.rot) - 2)
        start, end = self.rot_t[i], self.rot_t[i + 1]
        part = np.clip((ticks - start) / (end - start), 0, 1)[:, None]
        a, b = self.rot[i], self.rot[i + 1]
        cosine = (a * b).sum(1, keepdims=True)
        b, cosine = np.where(cosine < 0, -b, b), np.clip(np.abs(cosine), 0, 1)
        angle = np.arccos(cosine)
        sine = np.sin(angle)
        flat = sine < 1e-4
        sine = np.where(flat, 1, sine)
        out = a * np.where(flat, 1 - part, np.sin((1 - part) * angle) / sine) + \
            b * np.where(flat, part, np.sin(part * angle) / sine)
        return out / np.linalg.norm(out, axis=1, keepdims=True)

    def positions(self, ticks):
        """Positions at the given ticks, or None without keys."""
        if not len(self.pos):
            return None
        return np.stack([np.interp(ticks, self.pos_t, self.pos[:, i]) for i in range(3)], 1)


class Animation:
    def __init__(self, data, name='animation'):
        try:
            self._parse(bytes(data))
        except (FormatError, struct.error) as error:
            raise FormatError('%s: %s' % (name, error)) from None

    def _parse(self, data):
        self.name = cstr(data[4:36])
        self.date, self.ticks, self.root_mode, self.kind, count, _, table = struct.unpack_from('<IHBBHHI', data, 0x24)
        auxiliary = struct.unpack_from('<6i', data, 0x34)
        box_root, box_rest = np.array(struct.unpack_from('<6f', data, 0x4C)), np.array(struct.unpack_from('<6f', data, 0x64))
        self.has_shape = struct.unpack_from('<i', data, 0x7C)[0] != -1
        if not self.ticks or not count or self.root_mode >= len(ROOT_MODES):
            raise FormatError('%d ticks, %d tracks, root mode %d' % (self.ticks, count, self.root_mode))
        self.tracks = []
        for i, at in enumerate(struct.unpack_from('<%dI' % count, data, table)):
            _, rot_count, pos_count, _ = struct.unpack_from('<IHHI', data, at)
            rot_at, pos_at, bone = struct.unpack_from('<iiH', data, at + 20)
            track = Track(data, at, rot_at, rot_count, pos_at, pos_count, data[at + 18], data[at + 12:at + 18],
                          box_root if i < 2 else box_rest)
            track.bone = bone                          # a number in the list of bone names, see BoneNames
            self.tracks.append(track)
        self.auxiliary = {}
        for slot, at in enumerate(auxiliary):
            if at == -1:
                continue
            _, parent, pos_count, rot_count, codecs = struct.unpack_from('<IHHHB', data, at)
            box, (pos_at, rot_at) = np.array(struct.unpack_from('<6f', data, at + 12)), struct.unpack_from('<ii', data, at + 44)
            if parent >= count:
                raise FormatError('auxiliary track %d hangs on track %d of %d' % (slot, parent, count))
            track = Track(data, at, rot_at, rot_count, pos_at, pos_count, codecs, data[at + 36:at + 42], box)
            track.parent = parent                      # a track number of this animation
            self.auxiliary[slot] = track

    @property
    def seconds(self):
        return (self.ticks - 1) / TICKS_PER_SECOND


class BoneNames:
    """gameinfo\\\\bonename.txt: one quoted name a line. Blank lines do not count, names that come twice do."""
    PATH = 'gameinfo\\bonename.txt'

    def __init__(self, text):
        self.names = [n for n in (line.strip().strip('"') for line in text.split('\n')) if n]

    def __getitem__(self, number):
        if number >= len(self.names):
            raise FormatError('bone number %d of %d' % (number, len(self.names)))
        return self.names[number]

    def __len__(self):
        return len(self.names)
