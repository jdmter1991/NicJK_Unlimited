"""Which animations a body may play (.ban), with the height of its lowest bone in each of them.

The number of a record is the number of the animation inside the character. A record names its animation by a hash of
the name and the date of the export.
"""
import struct

import numpy as np

from .common import FormatError

VERSION = 0x000A0042
NO_FLOOR = 1e37


def name_hash(name):
    """The game's hash of an animation name; the case matters."""
    value = 0
    for byte in name.encode('latin1'):
        value = ((value << 5) + byte) % 0x45AD
    return value + 1


class Binding:
    """floor: height of the lowest bone over the clip, or None. curve: heights for root mode 0 at curve_t, or None."""
    __slots__ = ('hash', 'date', 'rest_height', 'floor', 'curve_t', 'curve', 'weapon_bones')


class BindingFile:
    def __init__(self, data, name='bindings'):
        try:
            version, _, count, _, self.mesh_date, self.mesh_size, table = struct.unpack_from('<IIHHIII', data, 0)
            if version != VERSION:
                raise FormatError('version %#x' % version)
            offsets = struct.unpack_from('<%dI' % count, data, table)
            self.records = [_record(data, at) if at else None for at in offsets]
        except (FormatError, struct.error, ValueError) as error:
            raise FormatError('%s: %s' % (name, error)) from None

    def resolve(self, animations):
        """[animation name or None]. animations is a dict (hash, date) -> name."""
        return [animations.get((r.hash, r.date)) if r else None for r in self.records]


def _record(data, at):
    r = Binding()
    _, r.hash, r.date, r.rest_height, floor, keys, _, low, high, codec = struct.unpack_from('<IIIffHHffB', data, at)
    r.weapon_bones = struct.unpack_from('<6H', data, at + 0x22)
    r.floor = floor if abs(floor) < NO_FLOOR else None
    r.curve_t = r.curve = None
    if keys and codec == 3:
        raw = np.frombuffer(data, np.uint8, 3 * keys, at + 0x30).reshape(keys, 3).astype(int)
        word = raw[:, 0] << 16 | raw[:, 1] << 8 | raw[:, 2]
        part = (word >> 10) / 16383.0
        r.curve_t, r.curve = word & 1023, (1 - part) * low + part * high
    elif keys and codec == 15:
        raw = np.frombuffer(data, np.uint8, 6 * keys, at + 0x30).reshape(keys, 6)
        r.curve = np.frombuffer(raw[:, :4].tobytes(), '<f4').astype(float)
        r.curve_t = np.frombuffer(raw[:, 4:].tobytes(), '<u2').astype(int)
    elif keys:
        raise FormatError('unknown curve codec %d' % codec)
    return r


def animation_keys(game):
    """(hash, date) -> resource name, for all animations of the game. Reads only the heads."""
    out = {}
    for name in game.names('animation\\*.bnm', 10):
        data = game.read(name)
        stored = data[4:36].split(b'\0')[0].decode('latin1')
        out[name_hash(stored), struct.unpack_from('<I', data, 0x24)[0]] = name
    return out
