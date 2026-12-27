"""Plays the scenes of scenes.txt in the running game and in the test program and compares them tick by tick:

    python scenes.py GAME PROGRAMS rots.dat [SCENE|GROUP ...] [--base FOLDER] [--home FOLDER] [--size 1280x720] [--compare]

GAME is the program of the game (nicjk.x86_64.exe), PROGRAMS the folder that build.bat has filled, rots.dat the file that is in the game's
packs. --base is the folder with base/assets0.pk3, --home the one in which the game writes and whose mod folder may hold the packs of the
fighters; both are the game's folder if they are not given. Take a --home of its own if your settings shall stay as they are.
--compare only reads the tables of the last run (HOME/nicjk/rots_logs).

A scene is alike when both fighters play the same moves at the same ticks, 3 apart at most, and the same damage is done. Places and
directions are printed: 2 units and 5 degrees are far, and count as different. Pictures go to HOME/nicjk/screenshots.
The result is 0 when all scenes are alike. Needs a screen: the game opens a window.
"""
import argparse
import csv
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
UNIT = 0.858                                # ROTS_UNIT
MAP, X, Y, FLOOR = 'mp/duel1', 1230.0, 416.0, 0.12
CAMERA = 'setviewpos 1260 250 40 90'
BODIES = {'Anakin': 'anakin', 'Obiwan': 'obi', 'OldObiwan': 'obiold', 'Dooku': 'dooku', 'Mace': 'mace', 'Yoda': 'yoda', 'Grievous': 'grievous',
          'Vader': 'darthvader', 'Serra': 'serra', 'CinDrallig': 'cin'}
TICKS_APART, FAR, TURNED = 3, 2.0, 5.0
LINE = 700                                  # characters; the console cuts longer ones


def read_scenes(wanted):
    """[(group, [scene])] of scenes.txt"""
    groups = []
    with open(os.path.join(HERE, 'scenes.txt'), encoding='utf-8') as lines:
        for line in lines:
            if line.startswith('='):
                groups.append((line[1:].split()[0], []))
            elif line.strip() and line[0] != '#':
                name, classes, distance, first, second, ticks, *pictures = [part.strip() for part in line.split('|')]
                if not wanted or name in wanted or groups[-1][0] in wanted:
                    groups[-1][1].append({'name': name, 'classes': classes.split(), 'distance': float(distance) * UNIT, 'keys': [first, second],
                                          'ticks': int(ticks), 'pictures': [int(tick) for tick in ' '.join(pictures).split()]})
    return [group for group in groups if group[1]]


def console(scenes):
    """The scenes as commands. The console counts a "wait" twice for each picture, and the game makes 60 pictures a second."""
    steps = [CAMERA, 'wait 5']
    for scene in scenes:
        fighters = ['rots_' + BODIES[scene['classes'][0]], 'rots_%s_ally' % BODIES[scene['classes'][1]]]
        steps += ['rots scene', 'wait 5']
        for i, name in enumerate(fighters):         # one after the other: both appear at the same spot
            steps += ['npc spawn ' + name, 'wait 50', 'rots place %s %.2f %.2f %d' % (name, X + i * scene['distance'], Y, 180 * i), 'wait 5']
        steps += [CAMERA, 'wait 60', 'rots log ' + scene['name']]
        steps += ['rots keys %s %s' % (name, '0 -fast' if keys == '-' else keys) for name, keys in zip(fighters, scene['keys'])]
        now = 0
        for tick in scene['pictures']:
            steps += ['wait %d' % max(1, 2 * (tick - now)), 'screenshot %s_%d' % (scene['name'], tick), 'wait 2']
            now = tick + 2
        steps += ['wait %d' % max(1, int(2.1 * (scene['ticks'] - now))), 'rots log', 'wait 5']
    return steps + ['wait 5', 'quit']


def play(options, scenes):
    folder = os.path.join(options.home, options.mod)
    os.makedirs(folder, exist_ok=True)
    for scene in scenes:                            # an old table must not pass for a new one
        for path in tables(options, scene):
            if os.path.exists(path):
                os.remove(path)
    steps, lines = console(scenes), ['']
    for step in steps:
        if len(lines[-1]) + len(step) > LINE:
            lines.append('')
        lines[-1] += step + '; '
    with open(os.path.join(folder, 'rots_scenes.cfg'), 'w') as file:
        for i, line in enumerate(lines):
            file.write('set scene%d "%s%s"\n' % (i, line, 'vstr scene%d' % (i + 1) if i + 1 < len(lines) else ''))
        # A failed switch within five seconds of spawning leaves the camera player attackable.
        file.write('set cg_draw2D 0\nset cg_thirdPerson 1\nset com_maxfps 60\nwait 660\nteam s\nwait 120\ntogglemenu\nwait 150\nvstr scene0\n')
    width, height = options.size.split('x')
    settings = ('fs_game %s sv_fps 60 sv_pure 0 g_gametype 0 bot_minplayers 0 r_fullscreen 0 r_mode -1 r_customwidth %s r_customheight %s in_mouse 0 '
                'com_introplayed 1 g_warmup 0' % (options.mod, width, height)).split()
    command = [options.game, '+set', 'fs_basepath', options.base, '+set', 'fs_homepath', options.home]
    for name, value in zip(settings[::2], settings[1::2]):
        command += ['+set', name, value]
    waits = sum(int(step[5:]) for step in steps if step.startswith('wait '))
    try:
        subprocess.run(command + ['+devmap', MAP, '+exec', 'rots_scenes.cfg'], cwd=os.path.dirname(options.game), timeout=60 + waits / 50)
    except subprocess.TimeoutExpired:
        print('the game did not come to the end and was stopped')


def tables(options, scene):
    return [os.path.join(options.home, options.mod, 'rots_logs', scene['name'] + end) for end in ('.csv', '_events.csv')]


def of_the_game(options, scene):
    """The rows of the game's table with 'fighter' 0 or 1, and [(tick, fighter, name of a move or damage)]"""
    states, events = tables(options, scene)
    if not os.path.exists(states):
        return None, None
    with open(states, encoding='utf-8') as file:
        rows = list(csv.DictReader(file))
    # the first one stands on the left; both may be of the same class
    start = {}
    for row in rows:
        start.setdefault(row['who'], float(row['x']))
    fighters = {who: i for i, who in enumerate(sorted(start, key=start.get))}
    happened, last = [], {}
    for row in rows:
        row['fighter'] = who = fighters[row['who']]
        now = row['sequence'], row['starts']
        if last.setdefault(who, now) != now:
            happened.append((int(row['tick']), who, row['sequence']))
        last[who] = now
    if os.path.exists(events):
        with open(events, encoding='utf-8') as file:
            happened += [(int(row['tick']), fighters[row['victim']], float(row['damage'])) for row in csv.DictReader(file)
                         if row['victim'] in fighters and float(row['damage'] or 0)]
    return rows, sorted(happened, key=lambda event: event[0])


def of_the_program(options, scene):
    """What the test program does with the same keys, and {(tick, fighter): (move, frame, x, y, z, yaw)}"""
    keys = ['0 -fast' if text == '-' else text for text in scene['keys']]
    text = subprocess.run([options.duel, options.data, 'play', *scene['classes'], *keys, '%.2f' % scene['distance'],
                           'look', 'places', 'through=%d' % scene['ticks']],
                          capture_output=True, text=True, check=True).stdout
    happened, places = [], {}
    for line in text.splitlines():                  # its first tick is 1000
        move = re.match(r' *(\d+) +(\d+): (\S+) from frame', line)
        blow = re.match(r' *(\d+) +\d+ hits (\d+): .*damage ([\d.]+)', line)
        if line.startswith('place '):
            tick, who, name, *numbers = line.split()[1:]
            places[int(tick) - 1000, int(who)] = (name, *map(float, numbers))
        elif move and int(move[1]) > 1001:
            happened.append((int(move[1]) - 1000, int(move[2]), move[3]))
        elif blow and float(blow[3]):
            happened.append((int(blow[1]) - 1000, int(blow[2]), float(blow[3])))
    return happened, places


def coverage(options, scene, rows, places, end):
    """Report contaminated or truncated scenes before comparing combat."""
    actors = {r['who'] for r in rows}
    if len(actors) != 2 or {r['fighter'] for r in rows} != {0, 1}:
        return ['expected a pair, found %d actors' % len(actors)]
    wrong = []
    outsiders = {r['target'] for r in rows}
    events = tables(options, scene)[1]
    if os.path.isfile(events):
        with open(events, encoding='utf-8-sig', newline='') as source:
            outsiders.update(r[k] for r in csv.DictReader(source) for k in ('attacker', 'victim'))
    else:
        wrong.append('missing event table')
    outsiders -= actors | {'', '-1', '2047'}
    if outsiders:
        wrong.append('outside target or hit involving ' + ', '.join(sorted(outsiders)))
    for who in (0, 1):
        fighter = [r for r in rows if r['fighter'] == who]
        ticks = [int(r['tick']) for r in fighter]
        if len(set(ticks)) != len(ticks):
            wrong.append('fighter %d has duplicate game ticks' % (who + 1))
        # A defeated NPC can legitimately be removed near the end of the scene.
        last = max(fighter, key=lambda r: int(r['tick']))
        until = min(max(ticks), end) if float(last['health']) <= 0 else end
        absent = sorted(set(range(1, until + 1)) - set(ticks))
        if absent:
            wrong.append('fighter %d missing %d game ticks from %d' % (who + 1, len(absent), absent[0]))
        missing = [i for i in range(1, end + 1) if (i, who) not in places]
        if missing:
            wrong.append('fighter %d missing %d reference ticks from %d' % (who + 1, len(missing), missing[0]))
    return wrong


def compare(options, scene):
    """True if both are alike; prints what differs"""
    rows, game = of_the_game(options, scene)
    if not rows:
        print('%-14s no table: the scene did not run' % scene['name'])
        return False
    program, places = of_the_program(options, scene)
    last = max(int(row['tick']) for row in rows)
    end = min(scene['ticks'], last) - 6             # the game's table ends a little earlier or later
    wrong, far = [], []
    wrong.extend(coverage(options, scene, rows, places, end))
    if last < 0.8 * scene['ticks']:
        wrong.append('the table ends at tick %d of %d' % (last, scene['ticks']))
    for who in (0, 1):
        ours, theirs = ([(tick, what) for tick, one, what in events if one == who and isinstance(what, str) and tick <= end] for events in (game, program))
        for i in range(max(len(ours), len(theirs))):
            a, b = (moves[i] if i < len(moves) else (end, 'nothing more') for moves in (ours, theirs))
            if a[1] != b[1] and min(a[0], b[0]) < end - TICKS_APART or abs(a[0] - b[0]) > TICKS_APART:
                wrong.append('fighter %d: %s at %d, the program %s at %d' % (who + 1, a[1], a[0], b[1], b[0]))
                break
        blows = [[what for tick, one, what in events if one == who and isinstance(what, float) and tick <= end] for events in (game, program)]
        if blows[0] != blows[1]:
            wrong.append('fighter %d takes %s, in the program %s' % (who + 1, *blows))
    for row in rows:
        tick = int(row['tick'])
        name, _, x, y, z, yaw = places.get((tick, row['fighter']), ('',) + (0.0,) * 5)
        if name == row['sequence'] and tick <= end:
            away = max(((float(row['x']) - X - x) ** 2 + (float(row['y']) - Y - y) ** 2) ** 0.5, abs(float(row['z']) - FLOOR - z))
            far.append((away, abs((float(row['yaw']) - yaw + 180) % 360 - 180), tick, name))
    if not far:
        wrong.append('no corresponding positions')
    place, turn = max(far, default=(0, 0, 0, '')), max(far, key=lambda one: one[1], default=(0, 0, 0, ''))
    if place[0] > FAR:
        wrong.append('%.1f units apart at tick %d (%s)' % (place[0], *place[2:]))
    if turn[1] > TURNED:
        wrong.append('%.0f degrees apart at tick %d (%s)' % (turn[1], *turn[2:]))
    print('%-14s %-9s at most %.1f units and %.0f degrees apart' % (scene['name'], 'different' if wrong else 'alike', place[0], turn[1]))
    for line in wrong:
        print('    ' + line)
    return not wrong


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    for name in ('game', 'programs', 'data'):
        parser.add_argument(name)
    parser.add_argument('scenes', nargs='*')
    parser.add_argument('--base')
    parser.add_argument('--home')
    parser.add_argument('--mod', default='nicjk')
    parser.add_argument('--size', default='1280x720')
    parser.add_argument('--compare', action='store_true')
    options = parser.parse_args()
    options.game = os.path.abspath(options.game)
    for name in ('base', 'home'):
        setattr(options, name, os.path.abspath(getattr(options, name) or os.path.dirname(options.game)))
    options.duel = next((path for path in (os.path.join(options.programs, 'duel' + end) for end in ('.exe', '')) if os.path.isfile(path)), None)
    groups, alike, count = read_scenes(options.scenes), 0, 0
    if not options.duel or not groups:
        sys.exit('no program duel in %s' % options.programs if groups else 'no such scene')
    for group, scenes in groups:
        if not options.compare:
            play(options, scenes)
        alike += sum(compare(options, scene) for scene in scenes)
        count += len(scenes)
    print('%d of %d scenes alike' % (alike, count))
    return 0 if alike == count else 1


if __name__ == '__main__':
    sys.exit(main())
