"""Verify the live native mover at the simulation tick boundary.

The step.csv hook records a tick's starting floor, the world-space root,
the script's total step (including that root) and the separate velocity.
The next tick reports the endpoint the server actually reached after
movement, collision, slopes, and any outside impulses. Compare horizontal
vectors, never assume that the length traveled is the intended direction.
"""
import argparse
from collections import Counter, defaultdict
import csv
import json
import math
from pathlib import Path
import statistics

AXES = 'xy'
RATE = 60


def vector(row, prefix):
    return tuple(float(row[prefix + axis]) for axis in AXES)


def delta(a, b):
    return tuple(y - x for x, y in zip(a, b))


def plus(a, b):
    return tuple(x + y for x, y in zip(a, b))


def steps(rows, exclusions):
    prior = {}
    for after in rows:
        number = after['id']
        r = prior.get(number)
        prior[number] = after
        if not r:
            continue
        if r['spawn'] != after['spawn']:
            exclusions['new_spawn'] += 1
            continue
        if int(after['tick']) - int(r['tick']) != 1 or int(after['t']) - int(r['t']) != int(r['tickms']):
            exclusions['clock_jump'] += 1
            continue
        root = vector(r, 'root')
        step = vector(r, 'step')
        velocity = tuple(s / RATE for s in vector(r, 'v'))
        calculated = plus(step, velocity)
        applied = vector(r, '')
        traveled = delta(vector(r, 'o'), vector(after, 'o'))
        constrained = []
        if int(r['partner']) >= 0:
            constrained.append('leader' if int(r['leads']) else 'follower')
        if int(after['blocked']):
            constrained.append('blocked')
        if int(r['air']) or not int(r['walk']) or not int(after['walk']):
            constrained.append('air')
        if int(r['blend']):
            constrained.append('blend')
        size = math.hypot(*root)
        mode = 'root' if size > 1e-4 else 'no root'
        if math.dist(applied, root) > .0001:
            mode = 'combined' if size > 1e-4 else 'separate'
        yield dict(id=number, tick=int(r['tick']), spawn=int(r['spawn']), t=int(r['t']),
                   tick_ms=int(r['tickms']), scale=float(r['scale']), slot=int(r['slot']),
                   clip=r['clip'], phase=float(r['phase']), mode=mode,
                   state=' '.join(constrained) or 'clear',
                   root_x=root[0], root_y=root[1], root=size,
                   applied_x=applied[0], applied_y=applied[1], intended=math.hypot(*applied),
                   real_x=traveled[0], real_y=traveled[1], actual=math.hypot(*traveled),
                   arithmetic_error=math.dist(applied, calculated),
                   travel_error=math.dist(applied, traveled),
                   twice_error=math.dist(plus(applied, root), traveled),
                   missing_error=math.dist(delta(root, applied), traveled))


def summary(rows):
    if not rows:
        return {'ticks': 0}
    out = {'ticks': len(rows)}
    for field in ('root', 'intended', 'actual', 'arithmetic_error', 'travel_error', 'twice_error', 'missing_error'):
        values = sorted(r[field] for r in rows)
        out[field] = dict(total=sum(values), mean=statistics.fmean(values),
                          p95=values[math.ceil(.95 * len(values)) - 1], worst=values[-1])
    out['actual_speed'] = out['actual']['total'] * 1000 / sum(r['tick_ms'] for r in rows)
    out['intended_speed'] = out['intended']['total'] * 1000 / sum(r['tick_ms'] for r in rows)
    out['tick_durations'] = dict(Counter(r['tick_ms'] for r in rows))
    return out


def audit(folder):
    excluded = Counter()
    with (folder / 'step.csv').open(encoding='utf-8-sig', newline='') as fp:
        rows = list(steps((x for x in csv.DictReader(fp)
                           if None not in x and None not in x.values()), excluded))
    if not rows:
        raise ValueError(f'No consecutive step samples in {folder}')
    groups = defaultdict(list)
    for row in rows:
        groups[(row['id'], row['clip'], row['state'], row['mode'])].append(row)
    result = dict(run=folder.name, samples=len(rows), excluded=dict(excluded),
                  state=dict(Counter(r['state'] for r in rows)), mode=dict(Counter(r['mode'] for r in rows)),
                  clear=summary([r for r in rows if r['state'] == 'clear' and r['mode'] == 'root']),
                  groups=[dict(actor=k[0], clip=k[1], state=k[2], mode=k[3], **summary(g))
                          for k, g in sorted(groups.items())])
    return rows, result

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('destination', type=Path)
    parser.add_argument('runs', type=Path, nargs='+')
    opts = parser.parse_args()
    opts.destination.mkdir(parents=True, exist_ok=True)
    records, summaries = [], []
    for home in opts.runs:
        samples, stats = audit(home)
        summaries.append(stats)
        records.extend(dict(run=home.name, **r) for r in samples)
        g = stats['clear']
        print(home.name, len(samples), 'steps', g['ticks'], 'clear',
              [round(g[k]['mean'], 5) for k in ('travel_error', 'twice_error', 'missing_error')] if g['ticks'] else [])
    with (opts.destination / 'motion-steps.csv').open('w', encoding='utf-8-sig', newline='') as fp:
        table = csv.DictWriter(fp, list(records[0]))
        table.writeheader()
        for row in records:
            table.writerow({k: round(v, 7) if isinstance(v, float) else v for k, v in row.items()})
    (opts.destination / 'motion-summary.json').write_text(json.dumps(summaries, indent=2), encoding='utf-8')


if __name__ == '__main__':
    main()
