"""How the characters fight, for the window (serve.py, web/fights.js): the fighters of a rots.dat with their moves and
animations, and the logs that the game writes with "rots log NAME"."""
import csv
import os
import re
import struct
import zlib

from . import native
from .common import FormatError
from .xbe import compile

NONE = 0xFFFF
# rotsSeqFlag_t of codemp/game/bg_rots.h, as far as they tell what kind of move it is
KINDS = {2: 'reaction', 3: 'block', 6: 'attack', 8: 'in the air', 14: 'for two', 15: 'on the ground', 16: 'grab', 17: 'grabbed', 22: 'counter',
         24: 'one hit', 51: 'Force', 52: 'fast', 53: 'strong', 60: 'saber lock'}
FLAGS = {}
for _name, _bit in compile.ROW_FLAGS.items():
    FLAGS.setdefault(_bit, _name)
MOST_CHANGES = 4000
LOG_NAME = re.compile(r'[A-Za-z0-9_-]+')


class Moves:
    """A rots.dat."""

    def __init__(self, path):
        with open(path, 'rb') as file:
            data = file.read()
        head = struct.calcsize('<4sIII') + 16 + 8
        if len(data) < head or data[:4] != b'ROTS':
            raise FormatError(path + ' is no rots.dat')
        _, version, size, check = struct.unpack_from('<4sIII', data)
        if version != compile.VERSION:
            raise FormatError('%s has version %d, this tool knows version %d: make it again with "rots.py dat"' % (path, version, compile.VERSION))
        if size != len(data) or zlib.crc32(data[16:]) != check:
            raise FormatError(path + ' is damaged')
        self.path, self._lumps = path, {}
        for number, (name, layout) in enumerate(compile.LUMPS):
            at, count, size = struct.unpack_from('<III', data, head + 12 * number)
            if at + count * size > len(data) or (layout and size != struct.calcsize('<' + layout)):
                raise FormatError('%s: part %s does not fit' % (path, name))
            self._lumps[name] = data[at:at + count] if layout is None else list(struct.iter_unpack('<' + layout, data[at:at + count * size]))

    def _text(self, at):
        strings = self._lumps['STRINGS']
        return strings[at:strings.index(b'\0', at)].decode('latin1') if at else ''

    def _name(self, number, lump='NAMES'):
        return '' if number == NONE else self._text(self._lumps[lump][number][0])

    def _class(self, name):
        for record in self._lumps['CLASSES']:
            if record[4] and self._text(record[0]).lower() == name.lower():
                return record
        raise FormatError('no fighter "%s"' % name)

    def profiles(self):
        """Everybody who can fight, with the bodies that fight like that."""
        out = []
        for record in self._lumps['CLASSES']:
            if record[4]:
                name = self._text(record[0])
                scale, radius, height, health, force, _, limit = record[23:30]
                out.append(dict(name=name, blades=record[5], health=health, force=force, critical=limit, scale=round(scale, 3),
                                radius=round(radius * scale, 1), height=round(height * scale, 1), slots=record[7],
                                bodies=[dict(name=body, title=info.title) for body, info in native.BODIES.items() if info.rules.lower() == name.lower()]))
        return out

    def _row(self, number):
        if number == NONE:
            return None
        row = self._lumps['ROWS'][number]
        flags, damage = row[3], row[4]
        power, _, _, near, far, low, high = row[11:18]
        return dict(damage=damage, power=power, force=row[26], range=[near, far], height=[low, high], recovery=row[25],
                    flags=[name for bit, name in FLAGS.items() if flags & bit], against=self._name(row[29], 'ATTACKS'), hits=self._text(row[30]))

    def profile(self, name):
        record = self._class(name)
        slots = self._lumps['SLOTS'][record[6]:record[6] + record[7]]
        moves = []
        for seq, clip, row, title, cape, cape_from_end, *_ in slots:
            if seq == NONE:
                continue
            sequence, played = self._lumps['SEQS'][seq], None if clip == NONE else self._lumps['CLIPS'][clip]
            bits = sequence[3] | sequence[4] << 32
            moves.append(dict(name=self._name(title), clip=self._text(played[0]) if played else '', ticks=played[1] if played else 0, speed=round(sequence[2], 3),
                              kinds=[kind for bit, kind in KINDS.items() if bits >> bit & 1], row=self._row(row), next=self._name(sequence[12]),
                              cape='' if cape == NONE else self._text(self._lumps['CLIPS'][cape][0]), cape_from_end=bool(cape_from_end),
                              address='%06X' % sequence[1]))

        def slot(number):
            return '' if number >= len(slots) or slots[number][0] == NONE else self._name(slots[number][3])
        counters = [dict(window=self._name(window, 'WINDOWS'), to=slot(to), chance=None if variable != NONE else round(chance, 3))
                    for window, to, variable, _, chance in self._lumps['COUNTERS'][record[21]:record[21] + record[22]]]
        instead = [dict(of=slot(of), to=slot(to), always=condition == NONE)
                   for of, to, condition, _ in self._lumps['SUBS'][record[9]:record[9] + record[10]]]
        states = [dict(name=self._text(state[0]), priority=state[1]) for state in self._lumps['STATES'][record[11]:record[11] + record[12]]]
        about = next(entry for entry in self.profiles() if entry['name'].lower() == name.lower())
        return dict(about, moves=sorted(moves, key=lambda move: move['name'].lower()), counters=counters, instead=[s for s in instead if s['of'] and s['to']],
                    states=states)


def logs(folder):
    """The logs in a folder: every fight has NAME.csv, and NAME_events.csv for the blows."""
    names = {entry[:-4] for entry in os.listdir(folder) if entry.lower().endswith('.csv')}
    fights = [name for name in names if LOG_NAME.fullmatch(name) and not (name.endswith('_events') and name[:-7] in names)]
    return sorted((dict(name=name, time=int(os.path.getmtime(os.path.join(folder, name + '.csv')))) for name in fights), key=lambda e: (-e['time'], e['name']))


def _lines(path):
    if not os.path.exists(path):
        return []
    with open(path, encoding='latin1', newline='') as file:
        return list(csv.DictReader(file))


def log(folder, name):
    """One fight: who is in it, every change of a move with the whole line of that tick, and the blows."""
    if not any(entry['name'] == name for entry in logs(folder)):
        raise FormatError('no log "%s"' % name)
    lines = _lines(os.path.join(folder, name + '.csv'))
    if not lines or not {'tick', 'who', 'sequence', 'starts', 'animation'} <= set(lines[0]):
        raise FormatError('%s.csv is no log of a fight' % name)
    who, last, changes = {}, {}, []
    for line in lines:
        if None in line or None in line.values():          # the game was stopped while it wrote this line
            continue
        entity, tick = line['who'], int(line['tick'])
        who.setdefault(entity, dict(who=entity, rules=line['class'], ticks=0))['ticks'] += 1
        key = line['sequence'], line['starts']
        if last.get(entity, (None, None))[0] == key:
            last[entity][1]['until'] = tick
            continue
        change = dict(line, tick=tick, until=tick)
        last[entity] = key, change
        changes.append(change)
    events = [dict(line, tick=int(line['tick'])) for line in _lines(os.path.join(folder, name + '_events.csv')) if None not in line.values()]
    return dict(name=name, fighters=list(who.values()), changes=changes[:MOST_CHANGES], left_out=max(0, len(changes) - MOST_CHANGES), events=events[:MOST_CHANGES],
                ticks=max(change['until'] for change in changes) if changes else 0)
