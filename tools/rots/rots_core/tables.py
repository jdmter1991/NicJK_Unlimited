"""The combat tables: plain text, one row a line.

a_<class>.csv  attacks       {'header': [...], 'rows': [{'name', 'section', column: text}]}
r_<class>.csv  reactions     [set], a set = {'section', 'moves': {name: number}, 'header', 'default', 'rules': [...]}
b_<class>.csv  body hits     the same without move numbers; column Level instead of Attacker and Move

Texts stay texts: their meaning belongs to the compiler of the combat data."""
import csv

FOLDER = 'meshes\\chars\\common\\'


def _rows(text):
    return [[cell.strip() for cell in row] for row in csv.reader(text.replace('\r', '').split('\n'))]


def _cells(header, row, first=0):
    return {h: c for h, c in list(zip(header, row))[first:] if c and h and not h.startswith('//')}


def attack_table(text):
    rows = _rows(text)
    header, out, section = rows[0], [], ''
    for row in rows[1:]:
        if not any(row):
            continue
        if row[0].startswith('//'):
            section = row[0][2:].strip()
        elif row[0] or any(row[1:20]):
            out.append({'name': row[0], 'section': section, **_cells(header, row, 1)})
    return {'header': header, 'rows': out}


def reaction_table(text):
    sets, current, header, section = [], None, None, ''
    for row in _rows(text)[1:]:
        if not any(row):
            continue
        first = row[0].upper()
        if first == 'ENDFILE':
            break
        if first == 'END':
            current = header = None
            continue
        if row[0].startswith('//'):
            section = row[0][2:].strip()
            continue
        if current is None or first == 'REACTION' and header is not None:
            current, header = {'section': section, 'moves': {}, 'default': None, 'rules': []}, None
            sets.append(current)
        if first == 'REACTION' or not row[0] and header is None:
            if len(row) > 1 and row[1] and not row[1].startswith('//'):
                current['moves'][row[1]] = row[2] if len(row) > 2 else ''
        elif header is None:
            if row[0] in ('Attacker', 'Level'):
                header = current['header'] = row
            else:
                current.setdefault('odd', []).append(row)
        elif current['default'] is None:        # the first line, whatever its first cell says (0x1B0570 counts one rule less than lines)
            current['default'] = _cells(header, row, 1)
        else:
            rule = _cells(header, row)
            if rule:
                current['rules'].append({**rule, '_sec': section})
    return sets


def load_all(game):
    """{'attack': {class: table}, 'react': {class: sets}, 'body': {class: sets}}"""
    out = {'attack': {}, 'react': {}, 'body': {}}
    for name in game.names(FOLDER + '*.csv', 9):
        stem = name.rsplit('\\', 1)[1][:-4].lower()
        kind = {'a_': 'attack', 'r_': 'react', 'b_': 'body'}.get(stem[:2])
        if kind:
            out[kind][stem[2:]] = (attack_table if kind == 'attack' else reaction_table)(game.text(name))
    return out
