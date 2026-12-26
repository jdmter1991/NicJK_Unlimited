"""Measure single-saber contact and chain fixtures using server commands and blade sweeps.

Accepts a directory from the private two-player fixture and the game sources
from which its enumerations came. The catalog is only used to check the path
expected by the review. Gameplay results come exclusively from the capture.
"""
import argparse
import collections
import csv
import itertools
import json
import math
from pathlib import Path
import re


DIRECTIONS = ('T__B_', 'TR_BL', '_R__L', 'BR_TL', 'BL_TR', '_L__R', 'TL_BR')
FOLLOW = (4, 2, 5, 0, 6, 1, 3)
KEYS = dict(zip(DIRECTIONS, ((1, 0), (1, -1), (0, -1), (-1, -1), (-1, 1), (0, 1), (1, 1))))


def rows(path):
    with path.open(encoding='utf-8-sig', newline='') as f:
        for record in csv.DictReader(f):
            if None not in record and None not in record.values():
                yield record


def vocabulary(root):
    enums = []
    for name, first, last in [('anims.h', 'FACE_TALK0', 'MAX_ANIMATIONS'),
                              ('bg_public.h', 'LS_INVALID', 'LS_MOVE_MAX')]:
        code = (root / name).read_text(errors='replace')
        code = re.sub(r'//.*', '', re.sub(r'/\*.*?\*/', '', code, flags=re.S))
        part = code[code.index(first):].split(last, 1)[0]
        if first == 'LS_INVALID':
            part = part[part.index('LS_NONE'):]
        names = [s.split('=')[0].strip() for s in part.split(',') if s.strip()]
        if not names or not all(re.fullmatch(r'[A-Za-z0-9_]+', v) for v in names):
            raise ValueError(f'Check {name} enum in {root}')
        enums.append(dict(enumerate(names)))
    if enums[0][0] != 'FACE_TALK0' or enums[1][16] != 'LS_A_JUMP_T__B_':
        raise ValueError('Wrong saber or animation vocabulary')
    return enums


def xyz(r, prefix):
    return [float(r[prefix + key]) for key in ('XYZ' if prefix else 'xyz')]


def current(points):
    """The first sweep goes from the previous emitter to the current emitter.

    Its *end* and the final sweep's end describe this tick. For an unmoving
    blade the engine instead traces one line directly from emitter to tip.
    The fixture uses a 40-unit single saber and a step of eight. Keep shortened
    or partial groups in the count, but never treat them as complete poses.
    """
    base = xyz(points[0], 'base' if len(points) == 1 else 'tip')
    tip = xyz(points[-1], 'tip')
    length = math.dist(base, tip)
    ok = (len(points) - 1) % 5 == 0 and abs(length - 40) <= 0.001
    return base, tip, length, ok


def move_name(direction):
    return 'LS_A_' + direction[:2].strip('_') + '2' + direction[-2:].strip('_')


def second_cut(route, direction, follow):
    """For a repeat, the first attack alone cannot establish that the second ran."""
    first = move_name(direction)
    return bool(follow and first in route and move_name(follow) in route[route.index(first) + 1:])


def follow_input(attack, follow):
    if not follow:
        return 0
    f, r = KEYS[follow]
    return sum(bool(int(c["buttons"]) & 1) and int(c["f"]) == 127 * f and int(c["r"]) == 127 * r
               and int(c["wt"]) <= 66 for c in attack)


def observed(path, root, catalog, samples, trials=None):
    anims, moves = vocabulary(root)
    commands = {int(r['t']): r for r in rows(path / 'flight-server.csv') if r['id'] == '0'}
    blades = collections.defaultdict(list)
    for r in rows(path / 'blade.csv'):
        if all(r.get(key) == '0' for key in ('id', 'saber', 'blade', 'interp')):
            blades[int(r['t'])].append(r)
    slots = {r['id']: r for r in catalog['slots']}
    for case in rows(path / 'contact.csv'):
        n = int(case['trial'])
        if trials is not None and n not in trials:
            continue
        if not case.get('case') or not case['case'].startswith(('contact ', 'follow ')):
            if not case['action'].startswith('LS_S_'):
                continue
            motion = 'LS_A_' + case['action'][5:]
            suffix = next(k for k in DIRECTIONS if move_name(k) == motion)
            slot = f"BOTH_A{case['style']}_{suffix}"
            kind = 'other'
        else:
            kind, slot = case['case'].split()
        if slot not in slots:
            raise ValueError(f'{path.name} unknown slot {slot}')
        record = slots[slot]
        suffix = slot[8:]
        follow = DIRECTIONS[FOLLOW[DIRECTIONS.index(suffix)]] if kind == 'follow' else None
        if case.get('requested'):
            if kind != 'follow' or case['requested'] not in DIRECTIONS:
                raise ValueError(f"{path.name} trial {n} invalid second cut")
            follow = case['requested']
        plan = record['plan']
        expected = (plan['choices'][follow] if follow else plan['flow'])[1:-1]
        first = int(case['t'])
        ready = int(case['ready_ms']) if case['ready_ms'] else None
        until = first + (ready or 3120)
        observed = [r for t, r in commands.items() if first <= t < until]
        if not observed:
            raise ValueError(f'No samples for {n} in {path.name}')
        runs = [list(g) for k, g in itertools.groupby(observed, key=lambda x: x['mv'])]
        actual = [anims[int(g[0]['torso'])] for g in runs]
        timings = [int(g[0]['wt']) for g in runs]
        route = [moves[int(g[0]['mv'])] for g in runs]
        offsets = [int(g[0]['t']) - first for g in runs]
        wanted = [record['times'].get(key) for key in expected]
        attack = next((g for g in runs if anims[int(g[0]['torso'])] == slot), [])
        valid, skipped = 0, 0
        for r in attack:
            time = int(r['t'])
            line = blades.get(time)
            if not line:
                continue
            a, b, length, ok = current(line)
            valid += ok
            skipped += not ok
            origin = xyz(r, '')
            sample = dict(test=path.name, trial=n, slot=slot, ms=time-first,
                          cut_ms=time-int(attack[0]['t']), timer=int(r['wt']),
                          rays=len(line), length=round(length, 5), complete=ok)
            for tag, vector in [('origin', origin), ('base', a), ('tip', b)]:
                for k, value in zip('xyz', vector):
                    sample[tag + '_' + k] = value
            samples.append(sample)
        damage = json.loads(case['damage'])
        yield dict(test=path.name, trial=n, kind=kind, slot=slot, follow=follow or '',
                   expected=expected, actual=actual, route=route, ms=offsets, timers=timings,
                   wanted=wanted, motions_match=actual == expected, timings_match=timings == wanted,
                   command_count=len(observed), start_ms=first, ready_ms=ready,
                   emitted=len(attack), complete_blades=valid, other_blades=skipped,
                   dx=int(case['dx']), dy=int(case['dy']), setup_error=float(case['setup_distance_error']),
                   target_weapon=int(case['target_weapon']), guard=int(case.get('guard', -1)),
                   first_hit_ms=case['first_hit_ms'],
                   last_hit_ms=damage[-1][0] if damage else '', damage=int(case['total']),
                   hits=damage, received_second=second_cut(route, suffix, follow),
                   follow_commands=follow_input(attack, follow),
                   expected_second=bool(follow and expected != plan['flow'][1:-1]),
                   command_pairs=sum(bool(int(r['buttons']) & 1) for r in observed),
                   has_jump=any(int(r['u']) > 0 for r in observed),
                   native=any(int(r['native']) for r in observed))

def write(path, records):
    if not records:
        raise ValueError(f'No results for {path}')
    with path.open('w', encoding='utf-8-sig', newline='') as fp:
        table = csv.DictWriter(fp, records[0])
        table.writeheader()
        for row in records:
            table.writerow({k: json.dumps(v) if isinstance(v, list) else v for k, v in row.items()})


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('game', type=Path, help='codemp/game directory for these captures')
    parser.add_argument('catalog', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('captures', nargs='+', type=Path)
    parser.add_argument('--require', action='store_true', help='require all 70 trials and initial attacks')
    parser.add_argument('--grid', action='store_true',
                        help='require all ordered pairs for five styles, exact timers and transitions')
    args = parser.parse_args()
    if args.grid and args.require:
        parser.error('Choose the 70-trial schedule or the full grid')
    args.output.mkdir(parents=True, exist_ok=True)
    catalog = json.loads(args.catalog.read_text(encoding='utf-8-sig'))
    cases, samples, errors = [], [], []
    for path in args.captures:
        captured = list(observed(path, args.game, catalog, samples))
        print(path.name, len(captured), 'trials,',
              sum(r['motions_match'] for r in captured), 'paths,',
              sum(r['timings_match'] for r in captured), 'clocks,',
              sum(r['received_second'] for r in captured), 'follow-up cuts')
        if args.require:
            if len(captured) != 70 or len({(r['slot'], r['kind']) for r in captured}) != 70:
                errors.append(f'{path.name} incomplete coverage')
            for r in captured:
                if not r['emitted'] or not r['complete_blades'] or not r['ready_ms'] or r['native'] or r['has_jump']:
                    errors.append(f"{path.name} trial {r['trial']} incomplete or unexpected action")
        if args.grid:
            want = {(f"BOTH_A{s}_{d}", f) for s in range(1, 6) for d in DIRECTIONS for f in DIRECTIONS}
            if len(captured) != len(want) or {(r["slot"], r["follow"]) for r in captured} != want:
                errors.append(f"{path.name} incomplete pair grid")
            for r in captured:
                if (r['kind'] != 'follow' or not r['follow_commands'] or not r['ready_ms']
                        or r['native'] or r['has_jump'] or r['damage'] or r['setup_error'] > .5
                        or r['received_second'] != r['expected_second']
                        or not r['motions_match'] or not r['timings_match']):
                    errors.append(f"{path.name} trial {r['trial']} check input, route and timers")
        cases.extend(captured)
    write(args.output / 'styles.csv', cases)
    write(args.output / 'blade-poses.csv', samples)
    if errors:
        raise SystemExit('\n'.join(errors))


if __name__ == '__main__':
    main()
