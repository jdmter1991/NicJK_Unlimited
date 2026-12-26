"""Summarize clean 24-bot MP runs and the existing sv_profile timers.

Only use measurements between explicit warm-up and shutdown markers. Engine
millisecond counters are elapsed work in a frame, not a graphics benchmark.
"""
from argparse import ArgumentParser
import csv
import hashlib
import json
import math
from pathlib import Path
import re
from statistics import mean


def quantile(seq, q):
    return sorted(seq)[math.ceil(len(seq)*q)-1]


def digest(path):
    with path.open('rb') as f:
        return hashlib.file_digest(f, 'sha256').hexdigest()


def read(path):
    with path.open(encoding='utf-8-sig', newline='') as f:
        for record in csv.DictReader(f):
            if None in record or None in record.values():
                raise ValueError(f'Truncated table {path}')
            yield record


def frame_summary(rows):
    if not rows or any(a['frame'] + 1 != b['frame'] for a, b in zip(rows, rows[1:])):
        raise ValueError('Incomplete frame series')
    result = dict(count=len(rows), over25=sum(r['all'] > 25 for r in rows))
    for label, key in [('all', 'all'), ('server', 'sv_inclusive'),
                       ('game', 'game'), ('client', 'cl_inclusive')]:
        v = [r[key] for r in rows]
        result.update({label+'_'+m: round(x, 4)
                       for m, x in [('mean', mean(v)), ('p50', quantile(v, .5)),
                                    ('p95', quantile(v, .95)), ('p99', quantile(v, .99)),
                                    ('peak', max(v))]})
    return result


def detail(text):
    """Keep distinct windows. Averages may be weighted by frames, percentiles may not."""
    windows, active = [], None
    for line in text.splitlines():
        if 'SVPROF ' not in line:
            continue
        row = line.split('SVPROF ', 1)[1]
        if row.startswith('window='):
            active = {k:float(v) for k,v in re.findall(r'(\w+)=([0-9.]+)', row)}
            windows.append(active)
            continue
        if active is None:
            continue
        if row.startswith('ms/frame avg'):
            for k, avg, peak in re.findall(r'(\w+)\s+([\d.]+)\s+\(([\d.]+)\)', row):
                active[k+'_mean'] = float(avg)
                active[k+'_peak'] = float(peak)
        elif row.startswith('part '):
            match = re.match(r'part\s+(.+?)\s+ms/frame avg ([\d.]+) p99 ([\d.]+) max ([\d.]+)\s+calls/frame ([\d.]+)', row)
            if match:
                key = match[1].replace(' ', '_')
                for i, label in enumerate(('mean', 'p99', 'peak', 'calls'), 2):
                    active[key+'_'+label] = float(match[i])
        elif row.startswith('g2skel '):
            match = re.match(r'g2skel\s+(.+?)\s+per frame: skeleton builds (.*)$', row)
            if match:
                values = list(map(float, re.findall(r'[\d.]+', match[2])))
                if len(values) != 6:
                    raise ValueError(row)
                for k, val in zip(('builds','posed','same','reuse','verts','saved_verts'), values):
                    active['bones_'+match[1].replace(' ', '_')+'_'+k] = val
        elif row.startswith('percentiles ms:'):
            for key, nums in re.findall(r'(\w+)((?: p\d+ [\d.]+)+)', row):
                for p, val in re.findall(r'(p\d+) ([\d.]+)', nums):
                    active[key+'_'+p] = float(val)
    return windows


def engine_frames(body):
    """Match com_speeds records. SVPROF also contains the words 'per frame:'."""
    pattern = re.compile(r'\bframe:(\d+) all:\s*(-?\d+) sv:\s*(-?\d+) ev:\s*(-?\d+) '
                         r'cl:\s*(-?\d+) gm:\s*(-?\d+) rf:\s*(-?\d+) bk:\s*(-?\d+)')
    for line in body.splitlines():
        if not re.search(r'\bframe:\d', line):
            continue
        found = pattern.search(line)
        if not found or len(re.findall(r'\bframe:\d', line)) != 1:
            raise ValueError('Malformed engine frame record')
        f, total, sv, event, cl, gm, front, back = map(int, found.groups())
        yield dict(frame=f, all=total, sv_minus_game=sv, event=event, cl_minus_renderer=cl,
                   game=gm, front=front, back=back, sv_inclusive=sv+gm, cl_inclusive=cl+front+back)


def capture(home):
    spec = json.loads((home/'scenario.json').read_text())
    path = home / 'nicjk'
    log = (path/'qconsole.log').read_text(encoding='latin1')
    start, stop = 'MATCH_MEASURE_BEGIN', 'MATCH_MEASURE_END'
    if any(log.count(key) != 1 for key in (start, stop, 'MATCH_QUIT')):
        raise ValueError(f'Incomplete match in {home}')
    before, after = log.split(start)
    body, last = after.split(stop)
    bots = len(spec['bots'])
    for segment in (before, last):
        status = re.findall(r'players\s*:.*?(\d+) bots?', segment)
        if not status or int(status[-1]) != bots:
            raise ValueError(f'Wrong player count {status} expected {bots} in {home}')
    data = [{k: int(v) for k,v in row.items()} for row in read(home/'frames.csv')]
    summary = frame_summary(data)
    if list(engine_frames(body)) != data:
        raise ValueError(f'Differing engine frames in {home}')
    count = len(set(r['who'] for r in read(path/'rots_logs/warmup.csv'))) if (path/'rots_logs/warmup.csv').is_file() else 0
    expect = sum(n.startswith('ROTS ') for n in spec['bots'])
    if count != expect:
        raise ValueError(f'{home} has {count} native fighters, expected {expect}')
    memory = list(read(home/'memory.csv'))
    history = (path/'games.log').read_text(encoding='latin1')
    errors = re.findall(r'AnimRemap:.+? no (\w+), using', log)
    omitted = re.findall(r'Unknown token (\w+) in animEvent', log)
    suppress = {k for k in ('name','bots','real') if k in spec}
    info = dict(run=home.name, **{k:v for k,v in spec.items() if k not in suppress},
                bots=bots, native=count, **summary,
                resident_peak=max(float(r['peak_MiB']) for r in memory),
                private_peak=max(float(r['private_MiB']) for r in memory),
                kills_total=len(re.findall(r'Kill: \d+ \d+ \d+:', history)),
                missing=','.join(sorted(set(errors))), event_keys=len(set(omitted)),
                event_warnings=len(omitted))
    files = [home / ('nicjkded.x86_64.exe' if spec['kind']=='ded' else 'nicjk.x86_64.exe'),
             path/'jampgamex86_64.dll']
    if spec['kind'] == 'listen':
        files += [path/'cgamex86_64.dll', home/(spec['renderer']+'_x86_64.dll')]
    binaries = [dict(run=home.name, name=file.name, sha256=digest(file)) for file in files]
    profiles = [dict(run=home.name, sample=i, **r) for i,r in enumerate(detail(body), 1)]
    if any(r['bots'] != bots or r['gameframes'] <= 0 or r['frames'] <= 0 for r in profiles):
        raise ValueError(f'Unstable player count or empty profile in {home}')
    return info, profiles, binaries


def write(target, rows):
    if not rows:
        return
    with target.open('w', encoding='utf-8', newline='') as file:
        csvout = csv.DictWriter(file, list(dict.fromkeys(k for row in rows for k in row)))
        csvout.writeheader()
        csvout.writerows(rows)


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument('out', type=Path)
    parser.add_argument('homes', type=Path, nargs='+')
    opts = parser.parse_args()
    opts.out.mkdir(exist_ok=True,parents=True)
    stats, windows, signatures = [], [], []
    for path in opts.homes:
        info, profiles, binaries = capture(path)
        stats.append(info)
        windows.extend(profiles)
        signatures.extend(binaries)
        print(path.name, info['count'], 'frames,', info['all_mean'], 'ms mean,',
              info['all_p95'], 'p95,', info['resident_peak'], 'MiB,', len(profiles), 'profiles')
    write(opts.out/'matches.csv', stats)
    write(opts.out/'profiles.csv', windows)
    write(opts.out/'binaries.csv', signatures)


if __name__ == '__main__':
    main()
