"""Audit mixed JA and native sparring sessions, including an unguarded control.

Read an instrumented local listen game captured with the matching fixture.
Use --require to fail a run that did not actually exercise both guard branches.
No engine settings, game files or sessions are modified.
"""
import argparse
import collections
import csv
import json
from pathlib import Path


def read(path, optional=False):
    if optional and not path.exists():
        return []
    with path.open(encoding='utf-8-sig', newline='') as source:
        rows = list(csv.DictReader(source))
        if any(None in r or None in r.values() for r in rows):
            raise ValueError(f'Incomplete sample in {path}')
    return rows


def segment(rows, lo, hi, field):
    return [r for r in rows if lo <= int(r[field]) <= hi]


def measure(path):
    shots = collections.defaultdict(list)
    for row in read(path / 'lens.csv'):
        if row['shot'] != 'idle':
            shots[row['shot']].append(row)
    events = read(path / 'guard.csv')
    hits = read(path / 'hit.csv', optional=True)
    for tag, frames in shots.items():
        native = read(path / 'nicjk' / 'rots_logs' / (tag + '.csv'))
        if not native or not all(r['who'] == native[0]['who'] for r in native):
            raise ValueError(f'{path.name}/{tag} requires one recorded native participant')
        lo, hi = int(frames[0]['time']), int(frames[-1]['time'])
        group = segment(events, lo, hi, 'time')
        player = [r for r in group if r['event'] == 'step' and r['player'] == '0']
        if not player:
            raise ValueError(f'{path.name}/{tag} has no player samples')
        if any(int(r['native']) for r in player):
            raise ValueError(f'{path.name}/{tag} expected JA controls on player 0')
        contacts = [r for r in group if r['event'] != 'step' and int(r['native'])]
        actions = collections.Counter(r['event'] for r in contacts)
        reactions = [r for r in group if r['event'] == 'react' and not int(r['native'])]
        costs = []
        for reaction in reactions:
            when = int(reaction['time'])
            if any(int(s['time']) >= when and int(s['drain']) == when for s in player):
                costs.append(when)
        wounded = [r for r in segment(hits, lo, hi, 'level')
                   if r['victim'] == native[0]['who'] and r['id'] == '0' and float(r['dmg']) > 0]
        buttons = [int(r['buttons']) for r in player]
        def damage(rows, key):
            return float(rows[0][key]) - min(float(r[key]) for r in rows)
        yield dict(run=path.name, scene=tag, start_ms=lo, end_ms=hi,
                   steps=len(player), ticks=len(native), attack=sum(bool(b & 1) for b in buttons),
                   alt=sum(bool(b & 128) for b in buttons), talk=sum(bool(b & 2) for b in buttons),
                   block_key=sum(bool(b & 65536) for b in buttons),
                   thrown=sum(int(r['flight']) != 0 for r in player),
                   recorded_moves=' '.join(dict.fromkeys(r['move'] for r in player)),
                   style=int(player[0]['style']), ja_guard=sum(int(r['held']) != 0 for r in player),
                   ja_loss=damage(player, 'hp'), reactions=len(reactions), costs=len(set(costs)),
                   points_min=min(float(r['points']) for r in player),
                   native_guard=sum(int(r['blocks']) != 0 for r in native),
                   native_max_loss=damage(native, 'health'), native_loss=float(native[0]['health']) - float(native[-1]['health']),
                   parries=actions['parry'], saved=actions['saved'], idle=actions['idle'],
                   exposed=actions['open'], native_reacts=actions['react'],
                   paired=sum(int(r['partner']) >= 0 for r in native), contacts=len(wounded),
                   first_hit=int(wounded[0]['level'])-lo if wounded else '',
                   first_move=wounded[0]['mv'] if wounded else '',
                   native_states=' '.join(dict.fromkeys(r['sequence'] for r in native)))

def validate(rows, manual=False, controls=False):
    """Report each missing control separately. An empty trace cannot pass."""
    cases = {r['scene']: r for r in rows}
    problems = []
    required = ['openNPC', 'guardNPC', 'guardHigh']
    if controls:
        required += ['openHigh', 'facingAway', 'released']
    if manual:
        required += ['holdJA', 'driveJA']
    for name in required:
        if name not in cases:
            problems.append(f'{name} missing')
            continue
        r = cases[name]
        if r['talk'] or r['steps'] == 0 or r['ticks'] == 0:
            problems.append(f'{name} lost input')
        if name in ('holdJA', 'driveJA'):
            if not r['block_key'] or not r['ja_guard'] or not r['reactions']:
                problems.append(f'{name} no actual manual defense')
            if not r['costs']:
                problems.append(f'{name} missing guard charge')
            continue
        if not r['attack']:
            problems.append(f'{name} attack never arrived')
        if name in ('guardNPC', 'guardHigh'):
            if not r['native_guard'] or not r['parries']:
                problems.append(f'{name} did not parry')
            if r['native_max_loss'] > 0:
                problems.append(f'{name} lost health')
        elif name == 'released':
            if not 0 < r['native_guard'] < r['ticks']:
                problems.append(f'{name} missing held or released interval')
            if not r['parries'] or not r['native_max_loss']:
                problems.append(f'{name} did not both parry and take damage')
        else:
            if name in ('openNPC', 'openHigh') and r['native_guard']:
                problems.append(f'{name} unexpectedly guarded')
            if name == 'facingAway' and not r['native_guard']:
                problems.append(f'{name} never held guard')
            if r['native_max_loss'] <= 0:
                problems.append(f'{name} no damage against exposed target')
    for r in rows:
        if r['paired']:
            problems.append(r['scene'] + ' incompatible scripted pair')
    return problems


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('paths', nargs='+', type=Path)
    parser.add_argument('--csv', type=Path)
    parser.add_argument('--require', action='store_true', help='fail on missing attack, damage or defense')
    parser.add_argument('--manual', action='store_true', help='require JA guard and point charge')
    parser.add_argument('--controls', action='store_true', help='require release, open heavy and reversed facing')
    args = parser.parse_args()
    output, failures = [], 0
    for path in args.paths:
        rows = list(measure(path))
        issues = validate(rows, manual=args.manual, controls=args.controls)
        print(path.name, len(rows), 'cases', json.dumps(issues) if issues else 'all checks passed')
        failures += bool(issues)
        output.extend(rows)
    if args.csv and output:
        with args.csv.open('w', encoding='utf-8-sig', newline='') as dest:
            writer = csv.DictWriter(dest, fieldnames=output[0].keys())
            writer.writeheader()
            writer.writerows(output)
    if args.require and failures:
        raise SystemExit(1)


if __name__ == '__main__':
    main()
