"""Audit isolated two-player JA captures without mistaking a later idle touch for an attack.

Use on directories containing contact.csv, hit.csv and damage.csv. Time here is
command time in milliseconds relative to the attack input. Keep all raw damage
in addition to the narrower interval ending at the observed ready command.
"""
import argparse
from collections import defaultdict
import csv
import json
from pathlib import Path


def table(path):
    with path.open(newline='', encoding='utf-8-sig') as file:
        for i, row in enumerate(csv.DictReader(file), 2):
            if None in row or None in row.values():
                raise ValueError(f'{path} row {i} is incomplete')
            yield row


def index(records, kind):
    result = defaultdict(list)
    for r in records:
        if int(r['actor' if kind == 'damage' else 'id']) == 0 and int(r['victim']) == 1:
            t = int(r['t'])
            item = (int(r['take']), int(r['mod'])) if kind == 'damage' else (int(r['dmg']),)
            result[t].append(item)
    return result


def events(record, field, raw):
    found = defaultdict(list)
    entries = json.loads(record[field])
    for offset, *rest in entries:
        found[offset].append(tuple(rest))
    for offset, expected in found.items():
        if raw.get(int(record['t']) + offset) != expected:
            raise ValueError((record['test'], record['trial'], field, offset, expected))
    return entries


def load(home):
    # A missing newline catches a split record. A clean record boundary by
    # itself says nothing about a block that stayed in the C runtime buffer.
    if not any((home / sub / "qconsole.log").is_file() and
               b"CONTACT_FLUSH_OK" in (home / sub / "qconsole.log").read_bytes()
               for sub in ("base", "nicjk")):
        raise ValueError(f"No end-of-schedule flush confirmation for {home}")
    records = list(table(home / 'contact.csv'))
    trace = index(table(home / 'hit.csv'), 'contacts')
    applied = index(table(home / 'damage.csv'), 'damage')
    if not records or [int(r['trial']) for r in records] != list(range(len(records))):
        raise ValueError(f'Incomplete trial series in {home}')
    for i, r in enumerate(records):
        if r['test'] != home.name:
            raise ValueError(f'Wrong run label in {home}')
        ready = int(r['ready_ms']) if r['ready_ms'] else None
        damage = events(r, 'damage', applied)
        contacts = events(r, 'contacts', trace)
        if sum(d[1] for d in damage) != int(r['total']):
            raise ValueError((home, i, 'damage sum'))
        first = str(damage[0][0]) if damage else ''
        if first != r['first_hit_ms']:
            raise ValueError((home, i, 'first hit'))
        if ready is not None:
            # Also catch an omitted event timestamp from the summary.
            start = int(r['t'])
            for raw, values in ((applied, damage), (trace, contacts)):
                captured = {d[0] for d in values}
                if any(start <= t < start + ready and t-start not in captured for t in raw):
                    raise ValueError((home, i, 'missing trace or damage'))
        yield summarise(r, contacts, damage, ready)


def interval(records, ready):
    if ready is None:
        return None
    return [x for x in records if 0 <= x[0] < ready]


def summarise(r, contacts, damage, ready):
    brief = interval(damage, ready)
    touches = interval(contacts, ready)
    result = {k: r[k] for k in ('test', 'trial', 'style', 'dx', 'dy', 'guard', 'action', 'torso',
                               'legs', 'target_weapon', 'target_pressed_block', 'target_triggered',
                               'target_moves', 'setup_distance_error', 'vx', 'vz', 'max_height')}
    result.update(ready_ms=ready, hit_before_ready=None if brief is None else int(bool(brief)),
                  first_ms=brief[0][0] if brief else None, last_ms=brief[-1][0] if brief else None,
                  damage_before_ready=sum(x[1] for x in brief) if brief is not None else None,
                  contacts_before_ready=len(touches) if touches is not None else None,
                  trace=touches, damage=brief, all_damage=sum(x[1] for x in damage),
                  later=[x for x in damage if x[0] >= ready] if ready is not None else None)
    return result


def compare(reference, cases):
    if len(cases) != len(reference):
        raise ValueError(f'Trial count mismatch, {len(reference)} vs {len(cases)}')
    for a, b in zip(reference, cases):
        for k in ('trial', 'style', 'dx', 'dy', 'guard', 'target_weapon'):
            if a[k] != b[k]:
                raise ValueError((b['test'], b['trial'], k, a[k], b[k]))
        changed = [k for k in ('action', 'torso', 'legs', 'vx', 'vz', 'max_height', 'ready_ms',
                                'hit_before_ready', 'first_ms', 'last_ms', 'damage_before_ready',
                                'trace', 'damage', 'all_damage', 'later', 'target_moves',
                                'target_triggered', 'target_pressed_block') if a[k] != b[k]]
        if a['ready_ms'] is None or b['ready_ms'] is None:
            decision = 'incomplete'
        elif a['hit_before_ready'] != b['hit_before_ready']:
            decision = 'lost' if a['hit_before_ready'] else 'gained'
        else:
            decision = 'hit' if a['hit_before_ready'] else 'miss'
        yield dict(test=b['test'], reference=a['test'], trial=a['trial'], style=a['style'],
                   dx=a['dx'], dy=a['dy'], guard=a['guard'], action=a['action'],
                   decision=decision, changed=' '.join(changed),
                   first_ref_ms=a['first_ms'], first_ms=b['first_ms'],
                   ref_damage=a['damage_before_ready'], damage=b['damage_before_ready'],
                   ref_later=a['later'], later=b['later'])


def save(path, records):
    with path.open('w', newline='', encoding='utf-8') as fp:
        out = csv.DictWriter(fp, list(records[0]))
        out.writeheader()
        for row in records:
            out.writerow({k: json.dumps(v) if isinstance(v, list) else v for k, v in row.items()})


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('out', type=Path)
    parser.add_argument('baseline', type=Path)
    parser.add_argument('variants', type=Path, nargs='+')
    opts = parser.parse_args()
    reference = list(load(opts.baseline))
    all_rows = reference.copy()
    changes = []
    for path in opts.variants:
        cases = list(load(path))
        result = list(compare(reference, cases))
        print(path.name, len(cases), 'trials,',
              sum(r['decision'] in ('hit', 'gained') for r in result), 'hit,',
              sum('damage' in r['changed'] for r in result), 'different damage logs')
        print('  changed hit or incomplete',
              [(r['trial'], r['decision']) for r in result if r['decision'] not in ('hit', 'miss')])
        all_rows.extend(cases)
        changes.extend(result)
    opts.out.mkdir(exist_ok=True, parents=True)
    save(opts.out / 'impacts.csv', all_rows)
    save(opts.out / 'differences.csv', changes)


if __name__ == '__main__':
    main()
