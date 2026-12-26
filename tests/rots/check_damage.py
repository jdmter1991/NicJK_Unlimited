"""Cross-check per-event JA damage against every recorded damage callback.

The damage probe flushes each call. The earlier, separately buffered *contact*
probe was not designed to survive an external shutdown. Do not audit final
collision counts using that older stream.
"""
import csv
import json
from pathlib import Path
import sys


def rows(path):
    with path.open(newline='', encoding='utf-8-sig') as file:
        for i, row in enumerate(csv.DictReader(file), 2):
            if None in row or None in row.values():
                raise ValueError(f'{path} truncated at row {i}')
            yield row


def verify(home):
    table = list(rows(home/'contact-100.csv'))
    totals = []
    profiles = sorted(set(r['test'] for r in table))
    if len(profiles) != 8:
        raise ValueError('Missing profiles')
    for test in profiles:
        attempts = [r for r in table if r['test'] == test]
        if [int(r['trial']) for r in attempts] != list(range(52)):
            raise ValueError((test, 'wrong schedule'))
        times = json.loads((home/'callbacks'/(test+'.json')).read_text())
        if len(times) != 52 or any(b <= a for a, b in zip(times, times[1:])):
            raise ValueError((test, 'bad start times'))
        calls = [r for r in rows(home/'callbacks'/(test+'.csv'))
                 if int(r['actor']) == 0 and int(r['victim']) == 1]
        hits = 0
        for i, r in enumerate(attempts):
            start = int(r['t'])
            end = times[i+1] if i+1 < len(times) else times[i] + 4500
            if not (times[i] <= start < end):
                raise ValueError((test, i, 'invalid command time'))
            events = [[int(c['t'])-start, int(c['take']), int(c['mod'])]
                      for c in calls if start <= int(c['t']) < end]
            first = str(events[0][0]) if events else ''
            if (events != json.loads(r['damage']) or first != r['first_hit_ms']
                    or sum(e[1] for e in events) != int(r['total'])):
                raise ValueError((test, i, 'damage mismatch'))
            hits += bool(events)
        totals.append((test, len(attempts), hits))
    ref, actual = [[r for r in table if r['test'] == name] for name in ('pairedFull', 'pairedStock')]
    for a, b in zip(ref, actual):
        for k in ('style', 'dx', 'dy', 'action', 'legs', 'torso', 'guard', 'damage',
                  'first_hit_ms', 'ready_ms', 'total', 'vx', 'vz', 'max_height'):
            if a[k] != b[k]:
                raise ValueError((a['trial'], k))
    return totals


if __name__ == '__main__':
    data = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(__file__).parent / 'evidence'
    result = verify(data)
    for name, count, hits in result:
        print(name, count, 'trials,', hits, 'with damage')
    print(sum(n for name, n, hits in result), 'damage tables checked')
