"""Evaluate the displayed foot bolts and sound callbacks on a flat, constant-speed JA trial.

Use plant.csv and walkcue.csv from the private cgame probe, plus the scenario's
gait.json. This tests the mesh's foot tags, not sole contact or player collision.
"""
from argparse import ArgumentParser
import csv
import json
import math
from pathlib import Path
from statistics import median


def quantile(values, q):
    v = sorted(values)
    if not v:
        return None
    h = (len(v) - 1) * q
    a = int(h)
    return v[a] + (v[min(a + 1, len(v) - 1)] - v[a]) * (h - a)


def rows(path):
    with path.open(newline='', encoding='utf-8-sig') as source:
        for record in csv.DictReader(source):
            if None in record or None in record.values():
                raise ValueError(f'{path} has an incomplete sample')
            data = {k: float(v) for k, v in record.items()}
            if not all(map(math.isfinite, data.values())):
                raise ValueError(f'{path} contains a nonfinite value')
            yield data


def measurements(samples, cues, first, last, name, tag, floor_band=1.5):
    """Test overlapping ~32 ms windows. Require a low bolt and small vertical excursion."""
    frames = [s for s in samples if first <= s['t'] <= last]
    if len(frames) < 6 or any(a['time'] >= b['time'] for a, b in zip(frames, frames[1:])):
        raise ValueError((name, tag, 'missing or nonmonotone display clock'))
    if any(f['lfoot'] < 0 or f['rfoot'] < 0 or f['legkey'] < 0 for f in frames):
        raise ValueError((name, tag, 'foot bolt or frame unavailable'))
    floors = {side: quantile([r[side+'z'] for r in frames], .05) for side in 'lr'}
    accepted = []
    rate = []
    for i, a in enumerate(frames[:-1]):
        nxt = frames[i + 1]
        delta = (nxt['time'] - a['time']) * .001
        key = nxt['legkey'] - a['legkey']
        if delta < .05 and abs(key) < 3 and a['shown'] == nxt['shown']:
            rate.append(key / delta)
        j = i + 1
        while j < len(frames) and frames[j]['time'] - a['time'] < 28:
            j += 1
        if j == len(frames):
            break
        b = frames[j]
        dt = (b['time'] - a['time']) * .001
        if dt > .05 or abs(a['z'] - b['z']) > .25 or a['shown'] != b['shown']:
            continue
        vx, vy = (b['x'] - a['x']) / dt, (b['y'] - a['y']) / dt
        speed = math.hypot(vx, vy)
        actual = math.hypot(a['velX'], a['velY'])
        if actual < 10 or abs(speed - actual) > actual * .15:
            continue
        for side, other in [('l', 'r'), ('r', 'l')]:
            heights = [s[side+'z'] for s in frames[i:j+1]]
            if (max(heights) > floors[side] + floor_band or
                    max(heights) - min(heights) > .85 or
                    any(s[side+'z'] > s[other+'z'] + .75 for s in frames[i:j+1])):
                continue
            fx, fy = ((b[side+c] - a[side+c]) / dt for c in 'xy')
            along = (vx * fx + vy * fy) / speed
            across = (vx * fy - vy * fx) / speed
            relative = along - speed
            accepted.append(dict(run=name, case=tag, time=int(a['time']), end=int(b['time']),
                                 side=side, key=a['legkey'], height=a[side+'z'], speed=speed,
                                 forward=along, lateral=across, slide=math.hypot(fx, fy),
                                 opposite=-relative))
    events = []
    for c in cues:
        if not (first <= c['t'] <= last):
            continue
        if c['type'] not in (0, 1, 2, 3):
            raise ValueError(f'unknown sound cue {c}')
        side = 'r' if c['type'] in (0, 2) else 'l'
        other = 'r' if side == 'l' else 'l'
        f = min(frames, key=lambda s: abs(s['time'] - c['time']))
        offset = c['time'] - f['time']
        events.append(dict(run=name, case=tag, time=int(c['time']), key=c['frame'], side=side,
                           offset=offset, above=f[side+'z'] - floors[side],
                           relative=f[side+'z'] - f[other+'z']))
    def stat(key, q=.5):
        return quantile([r[key] for r in accepted], q)
    # This ratio is a diagnostic only. A different rate also changes which
    # part of a stride is on the floor when a movement begins or ends.
    opp, speed = stat('opposite'), stat('speed')
    gain = speed / opp if opp and speed and opp > 0 else None
    summary = dict(run=name, case=tag, span_ms=int(frames[-1]['time'] - frames[0]['time']),
                   frames=len(frames), shown=','.join(str(int(x)) for x in sorted(set(r['shown'] for r in frames))),
                   keys_s=median(rate) if rate else None, band=floor_band, floor_l=floors['l'], floor_r=floors['r'],
                   windows=len(accepted), left=sum(r['side'] == 'l' for r in accepted),
                   speed=speed, median_slide=stat('slide'), p95_slide=stat('slide', .95),
                   forward=stat('forward'), lateral=stat('lateral'), opposite=opp, pace_hint=gain,
                   cues=len(events), pattern=''.join(e['side'] for e in events),
                   worst_lift=max((r['above'] for r in events), default=None))
    return summary, accepted, events


def save(path, values):
    if not values:
        return
    with path.open('w', newline='', encoding='utf-8') as f:
        writer = csv.DictWriter(f, fieldnames=list(values[0]))
        writer.writeheader()
        for row in values:
            writer.writerow({k: round(v, 5) if isinstance(v, float) else v for k, v in row.items()})


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument('out', type=Path)
    parser.add_argument('homes', type=Path, nargs='+')
    parser.add_argument('--band', type=float, default=1.5)
    opts = parser.parse_args()
    cases, windows, callbacks = [], [], []
    for home in opts.homes:
        by_tag = json.loads((home / 'gait.json').read_text(encoding='utf-8'))
        sample = list(rows(home / 'plant.csv'))
        cue_file = home / 'walkcue.csv'
        cues = list(rows(cue_file)) if cue_file.exists() else []
        for tag, record in by_tag.items():
            stamps = record['steps'].values()
            case, probes, events = measurements(sample, cues, min(stamps) + 400,
                                                max(stamps), home.name, tag, opts.band)
            case['cue_file'] = int(cue_file.is_file())
            cases.append(case)
            windows.extend(probes)
            callbacks.extend(events)
            print(home.name, tag, len(probes), case['pattern'],
                  *(round(case[k], 2) if case[k] is not None else 'n/a'
                    for k in ('keys_s', 'speed', 'median_slide', 'pace_hint')))
    opts.out.mkdir(exist_ok=True, parents=True)
    save(opts.out / 'feet.csv', cases)
    save(opts.out / 'support.csv', windows)
    save(opts.out / 'sounds.csv', callbacks)


if __name__ == '__main__':
    main()
