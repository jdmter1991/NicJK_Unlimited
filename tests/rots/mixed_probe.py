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


def manual_charges(player, reactions):
    """Match distinct incoming strike times to the same attacker's actual debit.

    The step trace runs before the hit callback in some frames. Accept a debit
    stamped with the callback time on the next step too. Several saber samples
    may name a single swing on the same frame.
    """
    incoming = {}
    for row in reactions:
        if int(row['dmg']) > 1:
            incoming.setdefault((int(row['time']), row['other']), float(row['points']))
    observed = {}
    for sample in player:
        key = (int(sample['drain']), sample['source'])
        if key in incoming and int(sample['time']) >= key[0] and float(sample['points']) < incoming[key]:
            observed.setdefault(key, int(sample['drainmove']))
    native = {(source, swing) for (_, source), swing in observed.items() if swing < 0}
    return len(incoming), len(observed), len(native)


def guard_changes(rows):
    """Use one clock for both the release and the health change."""
    up = False
    released = lost = None
    initial = float(rows[0]['health'])
    for row in rows:
        held = bool(int(row['blocks']))
        if up and not held and released is None:
            released = int(row['tick'])
        if float(row['health']) < initial and lost is None:
            lost = int(row['tick'])
        up = held
    return released, lost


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
        if any(r['player'] != native[0]['who'] for r in contacts):
            raise ValueError(f'{path.name}/{tag} mixed native participants')
        if any(r['other'] != native[0]['who'] or not int(r['othernative']) for r in reactions):
            raise ValueError(f'{path.name}/{tag} unexpected JA guard opponent')
        incoming, debits, tokens = manual_charges(player, reactions)
        released, lost = guard_changes(native)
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
                   ja_loss=damage(player, 'hp'), reactions=len(reactions), costs=debits,
                   incoming=incoming, charged_swings=tokens, release_tick=released, loss_tick=lost,
                   native_input=' '.join(sorted(set(r['buttons'] for r in native) - {'-'})),
                   points_min=min(float(r['points']) for r in player),
                   native_guard=sum(int(r['blocks']) != 0 for r in native),
                   native_max_loss=damage(native, 'health'), native_loss=float(native[0]['health']) - float(native[-1]['health']),
                   parries=actions['parry'], saved=actions['saved'], idle=actions['idle'],
                   exposed=actions['open'], native_reacts=actions['react'],
                   paired=sum(int(r['partner']) >= 0 for r in native), contacts=len(wounded),
                   first_hit=int(wounded[0]['level'])-lo if wounded else '',
                   first_move=wounded[0]['mv'] if wounded else '',
                   native_states=' '.join(dict.fromkeys(r['sequence'] for r in native)))

def validate(rows, manual=False, controls=False, complete=False):
    """Report each missing control separately. An empty trace cannot pass."""
    cases = {r['scene']: r for r in rows}
    problems = []
    required = ['openNPC', 'guardNPC', 'guardHigh']
    if complete:
        manual = controls = True
        required += ['guardSide', 'openJA', 'trade', 'interrupt']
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
        if name in ('guardSide', 'openJA', 'trade', 'interrupt'):
            if name == 'guardSide':
                if not r['attack'] or not r['native_guard']:
                    problems.append(name + ' missing side attack or guard input')
            elif 'fast' not in r['native_input'].split():
                problems.append(name + ' missing native attack input')
            elif name == 'openJA':
                # Passive JA saber defense is possible even without the block key.
                if r['attack'] or r['block_key'] or r['ja_guard'] or r['costs']:
                    problems.append(name + ' unexpected JA input or charge')
            elif not r['attack'] or r['native_max_loss'] <= 0 or '_Hit_' not in r['native_states']:
                problems.append(name + ' missing JA attack or native hit response')
            continue
        if name in ('holdJA', 'driveJA'):
            if not r['block_key'] or not r['ja_guard'] or not r['reactions']:
                problems.append(f'{name} no actual manual defense')
            if not r['costs']:
                problems.append(f'{name} missing guard charge')
            elif r['costs'] != r['incoming'] or r['charged_swings'] != r['incoming']:
                problems.append(f'{name} missing a distinct debit for each incoming strike')
            if r['ja_loss'] or (complete and r['incoming'] < 2):
                problems.append(f'{name} expected repeated successful manual blocks')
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
            if r['release_tick'] is None or r['loss_tick'] is None or r['loss_tick'] < r['release_tick']:
                problems.append(f'{name} missing post-release damage')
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
    parser.add_argument('--complete', action='store_true', help='require all twelve manual guard scenes')
    args = parser.parse_args()
    output, failures = [], 0
    for path in args.paths:
        rows = list(measure(path))
        issues = validate(rows, manual=args.manual, controls=args.controls, complete=args.complete)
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
