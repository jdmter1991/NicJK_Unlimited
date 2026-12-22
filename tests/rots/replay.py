"""Lays recordings of the original beside what rots_replay makes of the same input:

    python replay.py rots_replay.exe rots.dat RECORDING.csv ... [--open] [--renew N] [--rows A B] [--all]

A recording is a table with one row per tick, the state before the tick (columns: see COLUMNS). It passes when every tick has the
same sequence, the frame is within 0.05 and the place within 0.5 units. The original shows only a part of the last tick's root motion,
the part of a tick that is left over ("accumulator"), and moves its fighters once per rendered frame. Places are therefore compared at
the first tick of a frame, with ours put between two ticks in the same way. Recordings without these columns are compared where their
place changes, with the part that fits best.

  --open     the sequences are those of the recording: ours start when they do and where they do, so that one run shows all
             differences inside of sequences; and how often our own choice was the same
  --renew N  the state goes over the network and back after every N ticks
  --rows     prints both tables from tick A to B
  --all      prints a line for the recordings without differences too
"""
import argparse
import csv
import io
import math
import os
import re
import subprocess
import sys
import tempfile

BUTTONS = {'X': 0, 'Y': 1, 'A': 2, 'LT': 3, 'RT': 4, 'B': 5, 'Black': 7, 'White': 8, 'L3': 10, 'R3': 11}   # rotsButton_t
SIDES = {'F': (1, 0), 'BK': (-1, 0), 'L': (0, 1), 'R': (0, -1)}
COLUMNS = 'tick frame accumulator pad1 yaw seq1 frame1 trans1 blend1 blendlen1 x1 y1 z1 fx1 fz1 force1 seq2 x2 y2 z2 fx2 fz2'.split()
CAMERA = -29.3
FRAME, PLACE, YAW, FORCE = 0.05, 0.5, 1.0, 1.0        # how far apart is still the same


def pad(text):
    """'X+LS(0,1)' -> buttons, stick forward, stick left"""
    down, ahead, left = 0, 0.0, 0.0
    for part in re.split(r'\+(?![^(]*\))', text or ''):
        stick = re.fullmatch(r'LS\(([-\d.]+),([-\d.]+)\)', part)
        name = part if part in BUTTONS else part.upper()
        if stick:
            left, ahead = -float(stick[1]), float(stick[2])
            size = math.hypot(left, ahead)
            if size > 0.9:                      # the original counts the outer edge as 1 (column stick1)
                left, ahead = left / size, ahead / size
        elif name in SIDES:
            ahead, left = ahead + SIDES[name][0], left + SIDES[name][1]
        elif name in BUTTONS:
            down |= 1 << BUTTONS[name]
        elif part and not part.startswith('RS('):
            raise ValueError('unknown key %s' % part)
    return down, ahead, left


def _turn(a):
    return (a + 180.0) % 360.0 - 180.0


class Recording:
    def __init__(self, path, camera=CAMERA):
        with open(path, newline='') as file:
            self.rows = [row for row in csv.DictReader(file) if int(row['tick']) >= 0]
        self.name = os.path.splitext(os.path.basename(path))[0]
        first = self.rows[0]
        self.home = [float(first[key + '1']) for key in 'xyz']
        if 'yaw' not in first:
            self._old_camera(camera)

    def _old_camera(self, camera):
        """The first recordings do not hold the camera. Where the fighter runs shows it; it moves a little while he does."""
        for row in self.rows:
            row['yaw'] = camera

    def place(self, row, who):
        """x forward, y left, z up, from the place where fighter 1 begins; heading in degrees to the left"""
        x, y, z = (float(row[key + who]) - home for key, home in zip('xyz', self.home))
        return z, -x, y, math.degrees(math.atan2(-float(row['fx' + who]), float(row['fz' + who])))

    def script(self, classes, correct):
        """The input file of rots_replay."""
        first = self.rows[0]
        yield 'fighter %s' % classes[0]
        yield 'other %s' % classes[1]
        yield 'at %f %f %f %f' % self.place(first, '1')
        yield 'enter %s %d' % (first['seq1'], float(first['frame1']))
        last = first
        for number, (row, after) in enumerate(zip(self.rows, self.rows[1:] + self.rows[-1:])):
            late = 1.0 - float(row.get('accumulator', 0)) + (number > 0 and row.get('frame', number) == last.get('frame'))
            if correct and row['trans1'] != last['trans1']:
                yield self._expect(row, late)
            if correct and row['trans1'] == after['trans1']:
                yield 'quiet'
            yield 't %X %f %f %f %f %f %f %f %f %f %f %f' % (pad(row['pad1']) + (_turn(-float(row['yaw'])),) + self.place(row, '2')
                                                             + self._met(number) + (late,))
            last = row

    def _met(self, number):
        """Where the other one stands when the step of this tick becomes visible: in the first frame that is drawn two ticks later."""
        number = min(number + 2, len(self.rows) - 1)
        while number < len(self.rows) - 1 and self.rows[number].get('frame', number) == self.rows[number - 1].get('frame'):
            number += 1
        return self.place(self.rows[number], '2')[:3]

    def _expect(self, row, late):
        """late: so many ticks of root motion are missing in the place, in flight none"""
        blend = int(row.get('blendlen1') or 1)
        speed = '%s %s %s' % (row['vz1'], -float(row['vx1']), row['vy1']) if row.get('vx1') else ''
        late = 0.0 if speed and float(row['vy1']) else late
        return 'expect %s %d %d %d %f %f %f %f ' % ((row['seq1'], blend, blend - int(row.get('blend1') or 0), float(row['frame1']))
                                                     + self.place(row, '1')) + '%s %s' % (late, speed)


def play(options, recording, classes):
    with tempfile.TemporaryDirectory() as folder:
        path = os.path.join(folder, 'input.txt')
        with open(path, 'w') as file:
            file.write('\n'.join(recording.script(classes, options.open)) + '\n')
        command = [options.program, options.data, 'play', path] + ([str(options.renew)] if options.renew else [])
        done = subprocess.run(command, capture_output=True, text=True)
    if done.returncode not in (0, 1):
        raise RuntimeError('%s: %s' % (recording.name, done.stderr.strip()[-300:]))
    return list(csv.DictReader(io.StringIO(done.stdout))), done.stderr


def shown(ours, part):
    """Where the original would show our fighter before this tick."""
    return [float(ours['x']) - (1.0 - part) * float(ours['rx']), float(ours['y']) - (1.0 - part) * float(ours['ry']), float(ours['z'])]


def new_frame(recording, number):
    """Whether this tick is the first of a frame that was drawn. The old recordings tell it only by a new place."""
    row, before = recording.rows[number], recording.rows[number - 1]
    if number and 'frame' in row:
        return row['frame'] != before['frame']
    return number > 0 and any(row[key] != before[key] for key in ('x1', 'y1', 'z1'))


def parts_of_ticks(recording, mine):
    """The part of a tick that was left over when each frame was drawn: from the recording, else the one that fits best."""
    if 'accumulator' in recording.rows[0]:
        return [float(row['accumulator']) for row in recording.rows]
    parts = []
    for row, ours in zip(recording.rows, mine):
        whole, none, place = shown(ours, 1.0), shown(ours, 0.0), recording.place(row, '1')
        way = [w - n for w, n in zip(whole, none)]
        size = sum(w * w for w in way)
        parts.append(min(1.0, max(0.0, sum(w * (p - n) for w, p, n in zip(way, place, none)) / size)) if size else 1.0)
    return parts


def differences(recording, mine):
    """The first tick of each kind of difference: {kind: (tick, text)}"""
    found, parts = {}, parts_of_ticks(recording, mine)
    old = 'frame' not in recording.rows[0]

    def note(kind, row, text):
        found.setdefault(kind, (int(row['tick']), text))
    for number, (theirs, ours) in enumerate(zip(recording.rows, mine)):
        if theirs['seq1'] != ours['seq']:
            note('sequence', theirs, '%s, we play %s' % (theirs['seq1'], ours['seq']))
        elif abs(float(theirs['frame1']) - float(ours['frame'])) > FRAME:
            note('frame', theirs, '%s %s, we have %.2f' % (theirs['seq1'], theirs['frame1'], float(ours['frame'])))
        place, after = recording.place(theirs, '1'), mine[min(number + 1, len(mine) - 1)]
        if new_frame(recording, number):
            off = [ours_ - theirs_ for ours_, theirs_ in zip(shown(ours, parts[number]), place)]
            if ours['air'] == '1' and max(map(abs, off)) > PLACE:       # a fall moves both ticks of a frame at once
                off = [float(after[key]) - theirs_ for key, theirs_ in zip('xyz', place)]
            if max(map(abs, off)) > PLACE:
                note('place', theirs, '%s, off by %.2f %.2f %.2f' % ((theirs['seq1'],) + tuple(off)))
        # the old recordings have the heading after the turn of the tick
        if min(abs(_turn(float(one['yaw']) - place[3])) for one in ([ours, after] if old else [ours])) > YAW:
            note('heading', theirs, '%s, %.1f, we have %.1f' % (theirs['seq1'], place[3], float(ours['yaw'])))
        if abs(float(ours['force']) - float(theirs['force1'])) > FORCE:
            note('force', theirs, '%s, we have %s' % (theirs['force1'], ours['force']))
    return found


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


def print_rows(recording, mine, first, last):
    parts = parts_of_ticks(recording, mine)
    for number, (theirs, ours) in enumerate(zip(recording.rows, mine)):
        if first <= int(theirs['tick']) <= last:
            place = recording.place(theirs, '1')
            print('%4s %-10s | %-24s %7s %8.2f %7.2f %6.2f %6.1f %6s | %-24s %7.2f %8.2f %7.2f %6.2f %6.1f %6s b%s' % (
                (theirs['tick'], theirs['pad1'][:10], theirs['seq1'][:24], theirs['frame1']) + place + (theirs['force1'], ours['seq'][:24], float(ours['frame']))
                + tuple(shown(ours, parts[number])) + (float(ours['yaw']), ours['force'], ours['blend'])))


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    for name in ('program', 'data'):
        parser.add_argument(name)
    parser.add_argument('recordings', nargs='+')
    parser.add_argument('--open', action='store_true')
    parser.add_argument('--all', action='store_true')
    parser.add_argument('--renew', type=int, default=0)
    parser.add_argument('--rows', type=int, nargs=2)
    parser.add_argument('--classes', nargs=2)
    parser.add_argument('--camera', type=float, default=CAMERA)
    options = parser.parse_args()
    passed = 0
    for path in options.recordings:
        recording = Recording(path, options.camera)
        mine, said = play(options, recording, classes_of(path, options))
        found = differences(recording, mine)
        passed += not found
        if found or options.all:
            print('%s, %d ticks: %s' % (recording.name, len(mine), 'the same' if not found else ''))
        for kind, (tick, text) in sorted(found.items(), key=lambda item: item[1][0]):
            print('    %5d %-9s %s' % (tick, kind, text))
        if options.open or options.renew:
            print(''.join('    %s\n' % line for line in said.splitlines()), end='')
        if options.rows:
            print_rows(recording, mine, *options.rows)
    print('%d of %d the same' % (passed, len(options.recordings)))
    return 0 if passed == len(options.recordings) else 1


if __name__ == '__main__':
    sys.exit(main())
