"""Generate the offline manual defense comparison from captured listen games.

Usage: python mixed_report.py before intermediate corrected output.html
The three arguments are independent capture directories. The five baseline
scenes shown on both sides must be present. The corrected run must pass all
twelve checks in mixed_probe. No screenshots are synthesized or recolored.
"""
import argparse
import base64
import collections
import json
from pathlib import Path

from mixed_probe import measure, read, segment, validate


# The old and new fixtures record a checkpoint after each group of 68 wait
# commands. The checkpoint number is unambiguous. Rendering and game callbacks
# are on different clocks, so never claim a screenshot is the contact tick.
PICKS = {
    'guardNPC': ('Medium vs guard', 'Anakin holds guard while Kyle attacks from the front.'),
    'guardHigh': ('Strong vs guard', 'Kyle makes a heavy overhead attack from 54 units.'),
    'holdJA': ('JA blocks light strikes', 'Kyle holds manual block against a native light chain.'),
    'driveJA': ('JA blocks heavy strikes', 'Kyle holds manual block against two heavy blows.'),
    'openNPC': ('No guard', 'Anakin has no block input. The intermediate build incorrectly prevented damage.'),
    'openHigh': ('No guard · strong', 'The same starting distance as the strong guard test.'),
    'released': ('Guard released', 'Anakin parries the opening strike and releases guard before the next hit.'),
    'facingAway': ('Back turned', 'Anakin holds guard facing away. The first hit comes from behind.'),
    'interrupt': ('Interrupted attack', 'Anakin starts a light attack and plays a hit response when Kyle connects.'),
    'trade': ('Both attacking', 'Both actors receive attack input. Their scripted reactions remain independent.'),
    'guardSide': ('Moving sideways', 'Kyle moves while attacking. Input and guard are checked even if the blade misses.'),
    'openJA': ('Passive JA defense', 'Kyle holds no buttons. Ordinary JA saber defense is still available.'),
}
CAPTURES = (1, 3, 5)


def capture(path, kind):
    rows = list(measure(path))
    about = validate(rows, manual=True, complete=kind == 'fixed')
    if kind == 'fixed' and about:
        raise ValueError(f'Cannot publish failed corrected run: {about}')
    by_scene = {r['scene']: r for r in rows}
    keys = list(PICKS) if kind == 'fixed' else ['openNPC'] if kind == 'middle' else [
        'guardNPC', 'guardHigh', 'holdJA', 'driveJA', 'openJA']
    guard = read(path / 'guard.csv')
    result = {}
    for key in keys:
        stats = by_scene[key]
        start, end = stats['start_ms'], stats['end_ms']
        events = segment(guard, start, end, 'time')
        person = [r for r in events if r['event'] == 'step' and r['player'] == '0']
        native = read(path / 'nicjk' / 'rots_logs' / (key + '.csv'))
        moments = collections.defaultdict(list)
        for r in events:
            if r['event'] == 'step':
                continue
            if r['event'] == 'react' and int(r['native']):
                continue  # Same instant as the successful guard.
            moments[int(r['time']) - start].append(r['event'])
        photos = []
        for number in CAPTURES:
            photo = path / 'nicjk' / 'screenshots' / f'{key}{number}.jpg'
            data = photo.read_bytes()
            if data[:2] != b'\xff\xd8' or data[-2:] != b'\xff\xd9':
                raise ValueError(f'Incomplete JPEG {photo}')
            photos.append(base64.b64encode(data).decode('ascii'))
        result[key] = dict(
            statistics=stats,
            notes=[err for err in about if err.split(' ', 1)[0] == key],
            hp=[[int(r['tick']), float(r['health']), int(r['blocks'])] for r in native],
            points=[[int(r['time']) - start, float(r['points']), int(r['held'])] for r in person],
            events=[[at, dict(collections.Counter(group))] for at, group in sorted(moments.items())],
            photos=photos)
    return result


def page(data):
    template = Path(__file__).with_suffix('.html').read_text(encoding='utf-8')
    content = json.dumps(dict(runs=data, cases=PICKS, shots=[n + 1 for n in CAPTURES]),
                         allow_nan=False, separators=(',', ':')).replace('<', '\\u003c')
    if template.count('/*EVIDENCE*/') != 1:
        raise ValueError('Missing evidence slot')
    return template.replace('/*EVIDENCE*/', content)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ('before', 'middle', 'fixed', 'output'):
        parser.add_argument(key, type=Path)
    args = parser.parse_args()
    result = {k: capture(getattr(args, k), k) for k in ('before', 'middle', 'fixed')}
    if not result['middle']['openNPC']['notes']:
        raise ValueError('Expected the intermediate open-target control to fail')
    if any(not result['before'][key]['notes'] for key in list(PICKS)[:4]):
        raise ValueError('The baseline must reproduce both late hits and both incorrect charges')
    args.output.write_text(page(result), encoding='utf-8')
    print(args.output.name, sum(len(v) for v in result.values()), 'scene captures')


if __name__ == '__main__':
    main()
