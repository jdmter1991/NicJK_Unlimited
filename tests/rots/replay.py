"""Lays recordings of the original beside what our rules make of the same input:

    python replay.py PROGRAMS rots.dat RECORDING.csv|FOLDER ... [--detail] [--jobs 4] [--one] [--open] [--renew N ... [--back K]]
                                                                [--rows A B] [--camera A] [--classes A B] [--input {auto,raw,csv}]

PROGRAMS is the folder that build.bat has filled. A recording is a table with one row per tick, the state before the tick (columns: see
COLUMNS); of a folder all are taken. Where only the first fighter does something, rots_replay plays him and the other one stands where
the recording has him. Where both do, duel plays both with the rules.

The result is a line per fighter: the tick at which sequence, frame, place, heading, health and Force differ for the first time, or a
dot. Still the same is a frame within 0.05, a place within 0.5 units, a heading within 1 degree, health within 1.5 and Force within 4
of 1000 (the original takes both once per rendered frame, for all its ticks). The
original shows only a part of the last tick's root motion, the part of a tick that is left over ("accumulator"), and moves its fighters
once per rendered frame. Places are therefore compared at the first tick of a frame, with ours put between two ticks in the same way.
Recordings without these columns are compared where their place changes, with the part that fits best. Where the original's Versus mode
keeps the two from getting further apart, places are not compared any more ("leash").

  --input    auto reads exact stick, camera and fighter data where possible and labels fallback ticks.
           raw requires all of them from the .raw.zst sidecar (Python with compression.zstd).
           csv intentionally uses the rounded tables. All modes still compare the recorded CSV states.
  --facing   seed the initial yaw from the unrounded facing vector with --input raw.
             At a half-turn, preserve its side with the nearest distinct float.
  --report   write the per-actor differences and input settings to a JSON file.
  --detail   what differs
  --one      only the first fighter plays, the other one goes the way of the recording
  --open     the sequences are those of the recording: ours start when they do and where they do, so that one run shows all
             differences inside of sequences; and how often our own choice was the same. Only the first fighter
  --renew    the state goes over the network and back after every N ticks; says where such a run parts from the one without
  --back     of the rest, which the network leaves out, only the state of K ticks ago is known then; less than 0: of a later one
  --rows     prints both tables from tick A to B
  --camera   yaw of the camera for recordings that do not hold it
"""
import argparse
import collections
import concurrent.futures
import csv
import io
import json
import math
import os
import re
import struct
import subprocess
import sys
import tempfile

BUTTONS = {'X': 0, 'Y': 1, 'A': 2, 'LT': 3, 'RT': 4, 'B': 5, 'Black': 7, 'White': 8, 'L3': 10, 'R3': 11}   # rotsButton_t
SIDES = {'F': (1, 0), 'BK': (-1, 0), 'L': (0, 1), 'R': (0, -1)}
COLUMNS = 'tick frame accumulator pad1 yaw seq1 frame1 trans1 blend1 blendlen1 x1 y1 z1 fx1 fz1 hp1 force1 vars1'.split()     # and those with a 2
CAMERA = -29.3
JUMP_SPEED = 0x50                  # script variable that outlives the jump and that the tables do not hold
RESISTANCE = 0xADC                 # part of the damage that does not count; -1 for those whom the original has in Versus, 0 for Yoda
MOVES_AT_ONCE = 1 << 46 - 32       # flag of the few sequences whose movement shows in the same tick
FRAME, PLACE, YAW = 0.05, 0.5, 1.0        # how far apart is still the same
POINTS = {'health': 1.5, 'Force': 4.0}     # more than one tick of the stun and of the grip take
KINDS = 'sequence', 'frame', 'place', 'heading', 'health', 'Force'
STANDS = {'Idle', 'Alt_Idle'}
RUN_TURN = 400.0
LEFT_OVER = 1.5                    # units; the longest way that the recordings bring in themselves, see _shift
LEASH = 420.0                      # units; the two do not get further apart in the original's Versus mode


def stick(right, ahead):
    """What the scripts of the original get of a stick: nothing within 0.4, the edge a little early, and 127 steps for each axis."""
    size = math.hypot(right, ahead)
    part = 1.08 * (size - 0.4) / 0.6 / size if size > 0.4 else 0.0
    return [max(-127, min(127, math.floor(value * part * 127))) / 127 for value in (right, ahead)]


def pad(text, sticks=None):
    """'X+LS(0,1)' -> buttons, stick forward, stick left. sticks: right and ahead, where they are known better than in the text"""
    down, ahead, left = 0, 0.0, 0.0
    for part in re.split(r'\+(?![^(]*\))', text or ''):
        push = re.fullmatch(r'LS\(([-\d.]+),([-\d.]+)\)', part, re.I)
        name = part if part in BUTTONS else part.upper()
        if push:
            right, ahead = stick(*(sticks or (float(push[1]), float(push[2]))))
            left = -right
        elif name in SIDES:
            ahead, left = ahead + SIDES[name][0], left + SIDES[name][1]
        elif name in BUTTONS:
            down |= 1 << BUTTONS[name]
        elif part and not name.startswith('RS('):
            raise ValueError('unknown key %s' % part)
    return down, ahead, left


def facing_angle(x, z):
    """Keep the original side of a half-turn in the simulator's float yaw."""
    yaw = math.degrees(math.atan2(-x, z))
    if x and abs(yaw) > 180.0 - 2**-17:
        # The next binary32 value toward zero is one ULP below 180.
        # An exactly axial input has no such side and stays axial.
        yaw = math.copysign(180.0 - 2**-16, yaw)
    return yaw


def exact(path, initial=None):
    """{tick: (sticks of both fighters, yaw of the camera, JUMP_SPEED and RESISTANCE of both)}, without the rounding of the table, from the raw file
    beside it. ForceRun begins or not by a hundredth of a degree."""
    try:
        from compression import zstd
        with open(path, 'rb') as file:
            data = zstd.decompress(file.read())
    except (ImportError, FileNotFoundError):
        return {}
    begin = data.index(b'\n') + 1
    head = json.loads(data[:begin])
    regions = {(name, fighter): at for name, fighter, at, size, bit in head['regions']}
    parts = (0, 84), (regions['context', 1] + 0x260, 12), (regions['instance', 1] + JUMP_SPEED, 4), (regions['instance', 2] + JUMP_SPEED, 4), \
        (regions['char', 1] + RESISTANCE, 4), (regions['char', 2] + RESISTANCE, 4)
    if initial is not None:
        parts += tuple((regions['char', i] + 0x170, 12) for i in (1, 2))
    size, last, ticks = head['record_bytes'], [0] * len(parts), {}
    if size < 84 or head['records'] < 1 or len(data) != begin + size * head['records']:
        raise ValueError('Incomplete raw controller recording: %s' % path)
    if any(start < 0 or start + length > size for start, length in parts):
        raise ValueError('Invalid raw recording offsets: %s' % path)
    for at in range(begin, len(data), size):       # each record is XORed with the one before
        for i, (start, length) in enumerate(parts):
            last[i] ^= int.from_bytes(data[at + start:at + start + length], 'little')
        record = last[0].to_bytes(84, 'little')
        if struct.unpack_from('<I', record, 4)[0] == 0:                 # the state before a tick
            x, _, z = struct.unpack('<3f', last[1].to_bytes(12, 'little'))
            sticks = [tuple(value / 32767 for value in struct.unpack_from('<2h', record, 58 + 18 * who)) for who in range(2)]
            tick = struct.unpack_from('<I', record, 8)[0] - head['start']
            ticks[tick] = (sticks, math.degrees(math.atan2(x, z)),
                           [struct.unpack('<f', value.to_bytes(4, 'little'))[0] for value in last[2:6]])
            if initial is not None and tick == 0:
                for who, value in zip('12', last[6:]):
                    fx, _, fz = struct.unpack('<3f', value.to_bytes(12, 'little'))
                    initial[who] = facing_angle(fx, fz)
    return ticks


def _turn(a):
    return (a + 180.0) % 360.0 - 180.0


class Recording:
    def __init__(self, path, camera=CAMERA, input_mode='auto', facing=False):
        with open(path, newline='') as file:
            rows = list(csv.DictReader(file))
        self.old = 'frame' not in rows[0]
        if self.old:
            self._even_out(rows)
        self.rows = [row for row in rows if int(row['tick']) >= 0]
        self.name = os.path.splitext(os.path.basename(path))[0]
        first = self.rows[0]
        self.home = [float(first[key + '1']) for key in 'xyz']
        self.marks = self._marks()
        if 'yaw' not in first:                  # the first recordings do not hold the camera; it moves a little while somebody runs
            for row in self.rows:
                row['yaw'] = camera
        if input_mode not in ('auto', 'raw', 'csv'):
            raise ValueError('Unknown recording input mode: ' + input_mode)
        sidecar = os.path.splitext(path)[0] + '.raw.zst'
        if facing and input_mode != 'raw':
            raise ValueError('Unrounded initial yaw requires --input raw')
        self.initial_yaw = {}
        ticks = {} if input_mode == 'csv' else exact(sidecar, self.initial_yaw if facing else None)
        self.csv_ticks = sum(int(row['tick']) not in ticks for row in self.rows)
        if self.csv_ticks:
            if input_mode == 'raw':
                raise ValueError('%s is missing exact input for %d ticks. Check the sidecar and compression.zstd support.'
                                 % (sidecar, self.csv_ticks))
            self.marks.append('CSV input %d/%d' % (self.csv_ticks, len(self.rows)))
        if facing and set(self.initial_yaw) != {'1', '2'}:
            raise ValueError('Missing initial facing in %s' % sidecar)
        for row in self.rows:
            row['sticks'], row['yaw'] = ticks.get(int(row['tick']), ((None, None), row['yaw']))[:2]
        self.jump = ticks[0][2][:2] if 0 in ticks else None
        self.resist = ticks[0][2][2:] if 0 in ticks else None

    @staticmethod
    def _even_out(rows):
        """The first recorder took its rows between the ticks of the two: fighter 2 was one ahead, though not in health.
        A new picture shows in the counter of the pads."""
        for row, before in reversed(list(zip(rows[1:], rows))):
            for key in ('seq2', 'anim2', 'frame2', 'last2', 'speed2', 'trans2', 'force2', 'fx2', 'fz2'):
                row[key] = before[key]
        for row in rows:
            row['frame'] = row['poll']

    def _marks(self):
        """What the recording itself brings in."""
        rows, marks = self.rows, []
        far = [int(row['tick']) for row, before in zip(rows[1:], rows) if self._held_back(float(before['dist']), float(row['dist']))]
        self.free = far[0] if far else len(rows)
        if self.old:
            marks.append('no camera')
        elif 'history' not in rows[0]:          # the first of the present recorder: it did not wait for the ring either
            marks.append('uneven pad')
        elif any((int(after['history']) - int(row['history'])) % 60 != 1 for row, after in zip(rows, rows[1:])):
            marks.append('uneven pad')
        if far:
            marks.append('leash from %d' % far[0])
        return marks

    @staticmethod
    def _held_back(before, now):
        """Near the end of the leash a frame gives at most half of what is left."""
        return now > before > LEASH - 30 and abs(now - before - (LEASH - before) / 2) < 0.1

    def is_duel(self):
        """Whether the second fighter does more than stand there."""
        first = self.rows[0]
        return any(row['pad2'] or row['hp2'] != first['hp2'] or row['seq2'] not in STANDS for row in self.rows)

    def place(self, row, who):
        """x forward, y left, z up, from the place where fighter 1 begins; heading in degrees to the left"""
        x, y, z = (float(row[key + who]) - home for key, home in zip('xyz', self.home))
        return z, -x, y, math.degrees(math.atan2(-float(row['fx' + who]), float(row['fz' + who])))

    def spawn(self, who):
        at = self.place(self.rows[0], who)
        return at[:3] + (self.initial_yaw.get(who, at[3]),)

    def _late(self, number):
        """So many ticks of root motion the original does not show yet."""
        row = self.rows[number]
        first = number
        while first and row['frame'] == self.rows[first - 1]['frame']:
            first -= 1
        return 1.0 - float(row.get('accumulator', 0)) + number - first

    def _variables(self, who, word):
        yield '%s 34 %f' % (word, self._turns_back(who))
        if self.jump:
            yield '%s %X %f' % (word, JUMP_SPEED, self.jump[int(who) - 1])
        for one in (self.rows[0].get('vars' + who) or '').split():
            yield '%s %s %s' % ((word,) + tuple(one.split('=')))

    def _turns_back(self, who):
        """Degrees a second with which he turns back to his direction when he stands: nothing until he has run for the first time,
        and that may have been before the recording."""
        for before, now in zip(self.rows, self.rows[1:]):
            if now['seq' + who] in STANDS and before['seq' + who] in STANDS:
                if abs(abs(_turn(self.place(now, who)[3] - self.place(before, who)[3])) - RUN_TURN / 60) < 0.02:
                    return RUN_TURN
        return 0.0

    def _shift(self, who):
        """(row, x, y): who was put to his place while an idle clip ran has the way until then left over, and the original gives it
        to him when that loop ends."""
        rows, trans = self.rows, 'trans' + who
        for number in range(1, len(rows)):
            if rows[number][trans] != rows[0][trans] or rows[number]['seq' + who] not in STANDS:
                return None
            if float(rows[number]['frame' + who]) < float(rows[number - 1]['frame' + who]):
                seen = next((later for later in range(number + 1, len(rows)) if new_frame(self, later)), None)
                if seen is None or rows[seen][trans] != rows[0][trans]:
                    return None
                x, y = (now - before for now, before in zip(self.place(rows[seen], who)[:2], self.place(rows[seen - 1], who)[:2]))
                return (seen, x, y) if math.hypot(x, y) < LEFT_OVER else None
        return None

    def both(self, classes):
        """The input file of duel."""
        first = self.rows[0]
        for name, who in zip(classes, '12'):
            yield 'fighter %s %s %s %f %f %f %f %s %s' % ((name, first['seq' + who], first['frame' + who]) + self.spawn(who)
                                                          + (first['hp' + who], first['force' + who]))
        for who in '12':
            yield from self._variables(who, 'set %d' % (int(who) - 1))
            if self.resist:
                yield 'damage %d %f' % (int(who) - 1, self.resist[int(who) - 1])
        shifts = [self._shift(who) for who in '12']
        for number, row in enumerate(self.rows):
            for who, shift in enumerate(shifts):
                if shift and shift[0] == number:
                    yield 'shift %d %f %f' % ((who,) + shift[1:])
            yield 't %f %f %X %f %f %X %f %f' % ((_turn(-float(row['yaw'])), self._late(number)) + pad(row['pad1'], row['sticks'][0]) + pad(row['pad2'], row['sticks'][1]))

    def script(self, classes, correct):
        """The input file of rots_replay."""
        first = self.rows[0]
        yield 'fighter %s' % classes[0]
        yield 'other %s' % classes[1]
        yield 'at %f %f %f %f' % self.spawn('1')
        yield 'enter %s %d' % (first['seq1'], float(first['frame1']))
        yield 'points %s %s' % (first['hp1'], first['force1'])
        yield from self._variables('1', 'set')
        last = first
        for number, (row, after) in enumerate(zip(self.rows, self.rows[1:] + self.rows[-1:])):
            late = self._late(number)
            if correct and row['trans1'] != last['trans1']:
                yield self._expect(row, late)
            if correct and row['trans1'] == after['trans1']:
                yield 'quiet'
            yield 't %X %f %f %f %f %f %f %f %f %f %f %f' % (pad(row['pad1'], row['sticks'][0]) + (_turn(-float(row['yaw'])),) + self.place(row, '2')
                                                             + self._met(number) + (late,))
            last = row

    def _met(self, number):
        """Where the other one stands when the step of this tick becomes visible: in the first frame that is drawn two ticks later."""
        number = min(number + 2, len(self.rows) - 1)
        while number < len(self.rows) - 1 and self.rows[number]['frame'] == self.rows[number - 1]['frame']:
            number += 1
        return self.place(self.rows[number], '2')[:3]

    def _expect(self, row, late):
        """late: so many ticks of root motion are missing in the place, in flight none"""
        blend = int(row.get('blendlen1') or 1)
        speed = '%s %s %s' % (row['vz1'], -float(row['vx1']), row['vy1']) if row.get('vx1') else ''
        late = 0.0 if speed and float(row['vy1']) else late
        return 'expect %s %d %d %d %f %f %f %f ' % ((row['seq1'], blend, blend - int(row.get('blend1') or 0), float(row['frame1']))
                                                     + self.place(row, '1')) + '%s %s' % (late, speed)


def _run(options, program, mode, recording, lines, *more):
    with tempfile.TemporaryDirectory() as folder:
        path = os.path.join(folder, 'input.txt')
        with open(path, 'w') as file:
            file.write('\n'.join(lines) + '\n')
        done = subprocess.run([os.path.join(options.programs, program), options.data, mode, path] + [str(number) for number in more],
                              capture_output=True, text=True, timeout=60)
    if done.returncode not in (0, 1):
        raise RuntimeError('%s: %s' % (recording.name, (done.stderr or done.stdout).strip()[-300:]))
    return list(csv.DictReader(io.StringIO(done.stdout))), done.stderr


def play(options, recording, classes, *renew):
    return _run(options, 'rots_replay', 'play', recording, recording.script(classes, options.open), *renew)


def shown(ours, part):
    """Where the original would show our fighter before this tick."""
    if 'rx' not in ours or int(ours['flags1'], 16) & MOVES_AT_ONCE:
        return [float(ours[key]) for key in 'xyz']
    return [float(ours['x']) - (1.0 - part) * float(ours['rx']), float(ours['y']) - (1.0 - part) * float(ours['ry']), float(ours['z'])]


def new_frame(recording, number):
    """Whether this tick is the first of a frame that was drawn."""
    return number > 0 and recording.rows[number]['frame'] != recording.rows[number - 1]['frame']


def parts_of_ticks(recording, mine, who='1'):
    """The part of a tick that was left over when each frame was drawn: from the recording, else the one that fits best."""
    if 'accumulator' in recording.rows[0]:
        return [float(row['accumulator']) for row in recording.rows]
    parts = []
    for row, ours in zip(recording.rows, mine):
        whole, none, place = shown(ours, 1.0), shown(ours, 0.0), recording.place(row, who)
        way = [w - n for w, n in zip(whole, none)]
        size = sum(w * w for w in way)
        parts.append(min(1.0, max(0.0, sum(w * (p - n) for w, p, n in zip(way, place, none)) / size)) if size else 1.0)
    return parts


def differences(recording, mine, who='1'):
    """The first tick of each kind of difference: {kind: (tick, text)}"""
    found, parts = {}, parts_of_ticks(recording, mine, who)

    def note(kind, row, text):
        found.setdefault(kind, (int(row['tick']), text))
    for number, (theirs, ours) in enumerate(zip(recording.rows, mine)):
        name = theirs['seq' + who]
        if name != ours['seq']:
            note('sequence', theirs, '%s, we play %s' % (name, ours['seq']))
        elif abs(float(theirs['frame' + who]) - float(ours['frame'])) > FRAME:
            note('frame', theirs, '%s %s, we have %.2f' % (name, theirs['frame' + who], float(ours['frame'])))
        place, after = recording.place(theirs, who), mine[min(number + 1, len(mine) - 1)]
        if new_frame(recording, number) and int(theirs['tick']) < recording.free:
            off = [ours_ - theirs_ for ours_, theirs_ in zip(shown(ours, parts[number]), place)]
            if 'rx' in ours and ours['air'] == '1' and max(map(abs, off)) > PLACE:       # a fall moves both ticks of a frame at once
                off = [float(after[key]) - theirs_ for key, theirs_ in zip('xyz', place)]
            if max(map(abs, off)) > PLACE:
                note('place', theirs, '%s, off by %.2f %.2f %.2f' % ((name,) + tuple(off)))
        # the old recordings have the heading after the turn of the tick
        if min(abs(_turn(float(one['yaw']) - place[3])) for one in ([ours, after] if recording.old else [ours])) > YAW:
            note('heading', theirs, '%s, %.1f, we have %.1f' % (name, place[3], float(ours['yaw'])))
        for kind, column, key in (('health', 'hp', 'hp'), ('Force', 'force', 'force')):
            if new_frame(recording, number) and abs(float(ours[key]) - max(0.0, float(theirs[column + who]))) > POINTS[kind]:
                note(kind, theirs, '%s, %s, we have %s' % (name, theirs[column + who], ours[key]))
    return found


def parted(whole, renewed):
    """The first tick at which a run with a state made anew leaves the run without."""
    for number, (one, other) in enumerate(zip(whole, renewed)):
        off = max(abs(float(one[key]) - float(other[key])) for key in 'xyz')
        turned = abs(_turn(float(one['yaw']) - float(other['yaw'])))
        if one['seq'] != other['seq']:
            return 'at %d, %s instead of %s' % (number, other['seq'], one['seq'])
        if abs(float(one['frame']) - float(other['frame'])) > FRAME or off > PLACE or turned > YAW:
            return 'at %d in %s, frame %s and %s, place %.2f, heading %.1f apart' % (
                number, one['seq'], one['frame'], other['frame'], off, turned)
    return None


def classes_of(path, options):
    if options.classes:
        return options.classes
    index = os.path.join(os.path.dirname(path), 'index.csv')
    if os.path.exists(index):
        with open(index, newline='') as file:
            for row in csv.DictReader(file):
                if row.get('p1') and row['name'] == os.path.splitext(os.path.basename(path))[0]:
                    return row['p1'], row['p2']
    found = re.search(r'_([A-Z]\w+)$', os.path.basename(os.path.dirname(path)))
    return (found[1] if found else 'Anakin'), 'Obiwan'


def rows_beside(recording, mine, who, first, last):
    parts = parts_of_ticks(recording, mine, who)
    for number, (theirs, ours) in enumerate(zip(recording.rows, mine)):
        if first <= int(theirs['tick']) <= last:
            place = recording.place(theirs, who)
            yield '%4s %-10s | %-24s %7s %8.2f %7.2f %6.2f %6.1f %6s %6s | %-24s %7.2f %8.2f %7.2f %6.2f %6.1f %6s %6s b%s' % (
                (theirs['tick'], theirs['pad' + who][:10], theirs['seq' + who][:24], theirs['frame' + who]) + place
                + (theirs['hp' + who], theirs['force' + who], ours['seq'][:24], float(ours['frame'])) + tuple(shown(ours, parts[number]))
                + (float(ours['yaw']), ours['hp'], ours['force'], ours['blend']))


def replay(path, options):
    """-> name, folder, [(fighter, ticks, {kind: (tick, text)})], marks, lines of text"""
    recording = Recording(path, options.camera, getattr(options, 'input_mode', 'auto'), getattr(options, 'facing', False))
    classes, lines, results = classes_of(path, options), [], []
    if not options.one and not options.open and not options.renew:
        rows, _ = _run(options, 'duel', 'replay', recording, recording.both(classes))
        sides = [(who, [row for row in rows if row['who'] == who]) for who in ('12' if recording.is_duel() else '1')]
    else:
        mine, said = play(options, recording, classes)
        sides = [('1', mine)]
        for renew in options.renew:
            way = parted(mine, play(options, recording, classes, renew, options.back)[0])
            lines.append('made anew every %d ticks: %s' % (renew, 'the same' if way is None else 'parts ' + way))
        if options.open:
            lines += said.splitlines()
    for who, mine in sides:
        results.append((who if len(sides) > 1 else ' ', len(mine), differences(recording, mine, who)))
        if options.rows:
            lines += rows_beside(recording, mine, who, *options.rows)
    return recording.name, os.path.basename(os.path.dirname(os.path.abspath(path))), results, recording.marks, lines


def files_of(paths):
    for path in paths:
        if not os.path.isdir(path):
            yield path
            continue
        for name in sorted(os.listdir(path)):
            if name.endswith('.csv') and not name.endswith('_events.csv') and name != 'index.csv':
                yield os.path.join(path, name)


def print_totals(results):
    """results: [(folder, [differences of a fighter], ticks until the first one, ticks)]"""
    folders = collections.OrderedDict()
    for folder, found, good, ticks in results:
        folders.setdefault(folder, []).append((found, good, ticks))
    folders['all'] = [one for ones in folders.values() for one in ones]
    print('%-34s %5s %5s %7s  recordings in which this differs: %s' % ('', 'all', 'same', 'ticks', '  '.join(KINDS)))
    for folder, ones in folders.items():
        count = ['%*d' % (len(kind), sum(any(kind in side for side in found) for found, _, _ in ones)) for kind in KINDS]
        print('%-34s %5d %5d %6.1f%%  %32s %s' % (folder, len(ones), sum(not any(found) for found, _, _ in ones),
                                                  100.0 * sum(good for _, good, _ in ones) / sum(ticks for _, _, ticks in ones), '', '  '.join(count)))


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    for name in ('programs', 'data'):
        parser.add_argument(name)
    parser.add_argument('recordings', nargs='+')
    for name in ('detail', 'one', 'open'):
        parser.add_argument('--' + name, action='store_true')
    parser.add_argument('--input', dest='input_mode', choices=('auto', 'raw', 'csv'), default='auto')
    parser.add_argument('--facing', action='store_true')
    parser.add_argument('--report')
    parser.add_argument('--jobs', type=int, default=4)
    parser.add_argument('--renew', type=int, nargs='+', default=[])
    parser.add_argument('--back', type=int, default=0)
    parser.add_argument('--rows', type=int, nargs=2)
    parser.add_argument('--classes', nargs=2)
    parser.add_argument('--camera', type=float, default=CAMERA)
    options = parser.parse_args()
    if options.facing and options.input_mode != 'raw':
        parser.error('--facing requires --input raw.')
    paths, results, report = list(files_of(options.recordings)), [], []
    if not paths or options.jobs < 1:
        parser.error('Supply at least one recording and a positive --jobs count.')
    if options.input_mode == 'raw':
        try:
            from compression import zstd
        except ImportError:
            parser.error('--input raw requires a Python installation with compression.zstd.')
        missing = [os.path.splitext(p)[0] + '.raw.zst' for p in paths if not os.path.isfile(os.path.splitext(p)[0] + '.raw.zst')]
        if missing:
            parser.error('No raw sidecar for %d recording(s), including %s.' % (len(missing), missing[0]))
    print('%-40s %5s' % ('', 'ticks') + ''.join('%9s' % kind for kind in KINDS))
    with concurrent.futures.ProcessPoolExecutor(min(options.jobs, len(paths))) as pool:
        for name, folder, sides, marks, lines in pool.map(replay, paths, [options] * len(paths), chunksize=4 if len(paths) > 40 else 1):
            if options.report:
                report.append(dict(name=name, folder=folder, sides=sides, marks=marks, detail=lines))
            for who, ticks, found in sides:
                print('%-38s %s %5d' % (name, who, ticks) + ''.join('%9s' % (found[kind][0] if kind in found else '.') for kind in KINDS)
                      + ('   ' + ', '.join(marks) if marks else ''))
                if options.detail:
                    for kind, (tick, text) in sorted(found.items(), key=lambda item: item[1][0]):
                        print('    %5d %-9s %s' % (tick, kind, text))
            for line in lines:
                print('    ' + line)
            firsts = [tick for _, _, found in sides for tick, _ in found.values()]
            results.append((folder, [found for _, _, found in sides], min(firsts + [sides[0][1]]), sides[0][1]))
    if options.report:
        with open(options.report, 'w', encoding='utf-8') as file:
            json.dump(dict(input=options.input_mode, facing=options.facing, renew=options.renew,
                           back=options.back, one=options.one, open=options.open, cases=report), file, indent=2)
    print_totals(results)
    return 0 if not any(any(found) for _, found, _, _ in results) else 1


if __name__ == '__main__':
    sys.exit(main())
