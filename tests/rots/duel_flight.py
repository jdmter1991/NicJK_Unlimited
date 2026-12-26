"""Audit one JA Strong DFA in a mixed, two-client MP recording.

Use the command clock recorded by the Pmove probes. Preserve both the very
first prediction and the last replay of each command. A landing on another
fighter is distinct from a landing on the empty map.
"""
import argparse
import collections
import csv
import json
import math
from pathlib import Path


NUM_NONE, NUM_WORLD = 2047, 2046
STRONG, RED_LEAP, READY, SABER = 3, 16, 1, 3
DISCRETE = ('style', 'mv', 'ground', 'wt', 'legs', 'torso', 'native')
COMPONENTS = ('x', 'y', 'z', 'vx', 'vy', 'vz')


def inputs(path, actor):
    with path.open(newline='', encoding='ascii') as source:
        for record in csv.DictReader(source):
            if None in record or None in record.values():
                raise ValueError(f'Incomplete command in {path.name}')
            if int(record['id']) != actor:
                continue
            row = {key: (float(value) if key in COMPONENTS else int(value))
                   for key, value in record.items()
                   if key in DISCRETE + COMPONENTS + ('id', 't', 'weap', 'buttons', 'f', 'u', 'hp')}
            if not all(math.isfinite(v) for v in row.values()):
                raise ValueError('Nonfinite coordinate')
            yield row


def delta(a, b, start):
    names = COMPONENTS[start:start + 3]
    return math.dist([a[k] for k in names], [b[k] for k in names])


def flight(commands, predictions):
    start = next((i for i, v in enumerate(commands)
                  if v['native'] == 0 and v['style'] == STRONG and v['mv'] == RED_LEAP and v['weap'] == SABER
                  and v['f'] > 0 and v['u'] > 0 and v['buttons'] & 1 and v['hp'] > 0), None)
    if start is None or start == 0:
        raise ValueError('Missing Strong leap or preceding command')
    launch = commands[start]
    finish = next((i for i in range(start + 1, len(commands))
                   if commands[i]['mv'] == READY and commands[i]['wt'] <= 0), None)
    if finish is None:
        raise ValueError('No recovery to ready')
    window = commands[start:finish]
    if (launch['ground'] != NUM_NONE or launch['vz'] <= 0 or len(window) < 2
            or commands[start - 1]['mv'] == RED_LEAP or any(r['native'] or r['hp'] <= 0 for r in window)):
        raise ValueError('No unbroken JA launch')
    for prev, row in zip(window, commands[start + 1:finish + 1]):
        if not 0 < row['t'] - prev['t'] <= 66:
            raise ValueError(f"Discontinuous server record at {row['t']}")
    land = next((r for r in window if r['ground'] != NUM_NONE), None)
    if land is None:
        raise ValueError('No landing within the attack')
    lookup = collections.defaultdict(list)
    for r in predictions:
        if launch['t'] <= r['t'] < commands[finish]['t'] and r['id'] == launch['id']:
            lookup[r['t']].append(r)
    samples = []
    for r in window:
        retries = lookup[r['t']]
        pair = dict(ms=r['t'] - launch['t'], attempts=len(retries), **r)
        for title, index in [('first', 0), ('last', -1)]:
            v = retries[index] if retries else None
            pair[title + '_position'] = delta(r, v, 0) if v else None
            pair[title + '_velocity'] = delta(r, v, 3) if v else None
            pair[title + '_fields'] = ' '.join(k for k in DISCRETE if r[k] != v[k]) if v else 'missing'
            for key in DISCRETE:
                pair[title + '_' + key] = v[key] if v else None
        samples.append(pair)
    matched = [r for r in samples if r['attempts']]
    if not matched:
        raise ValueError('No matching client command clock')
    stats = dict(start=launch['t'], commands=len(window), joined=len(matched),
                 launch_velocity=[launch[k] for k in COMPONENTS[3:]],
                 next_velocity=[window[1][k] for k in COMPONENTS[3:]],
                 landing_ms=land['t'] - launch['t'], ground=land['ground'],
                 landing='world' if land['ground'] == NUM_WORLD else 'entity',
                 ready_ms=commands[finish]['t'] - launch['t'],
                 peak_z=max(r['z'] for r in window) - commands[start - 1]['z'])
    for title in ('first', 'last'):
        stats[title] = dict(different_fields=sum(bool(r[title + '_fields']) for r in matched),
                            differences={k: sum(r[title + '_' + k] != r[k] for r in matched) for k in DISCRETE},
                            position=max(r[title + '_position'] for r in matched),
                            velocity=max(r[title + '_velocity'] for r in matched))
    return stats, samples


def all_match(stats):
    return (stats['commands'] == stats['joined'] and
            all(stats[k]['different_fields'] == 0 and stats[k]['position'] == 0 and stats[k]['velocity'] == 0
                for k in ('first', 'last')))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('server', type=Path)
    parser.add_argument('client', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--actor', type=int, required=True)
    parser.add_argument('--exact', action='store_true')
    args = parser.parse_args()
    stats, samples = flight(list(inputs(args.server / 'flight-server.csv', args.actor)),
                            inputs(args.client / 'flight-client.csv', args.actor))
    args.output.mkdir(exist_ok=True, parents=True)
    with (args.output / 'leap.csv').open('w', encoding='utf-8', newline='') as dest:
        writer = csv.DictWriter(dest, fieldnames=samples[0])
        writer.writeheader()
        writer.writerows(samples)
    (args.output / 'leap.json').write_text(json.dumps(stats, indent=2) + '\n', encoding='utf-8')
    print(args.client.name, stats)
    if args.exact and not all_match(stats):
        raise SystemExit('Not all predicted commands matched the server. See leap.csv.')


if __name__ == '__main__':
    main()
