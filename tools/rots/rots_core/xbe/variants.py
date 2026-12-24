"""Fighters that the original does not have: a class of the game with a power of another one.

They are for ported models only. Each is a new class behind those of the game, a child of the class it comes from: whoever asks
for that class finds the variant too. The classes of the game stay as they are."""
import copy
import json
import re

from ..common import FormatError

# Fighters whom only the computer plays in the original. There they fall after a few hits (health 65 to 220 against 1000 of the others).
EXTRAS = ('JediKnight', 'jdsniper', 'PadwFem', 'JDBrute', 'GrievBGuard')

DARK_CIN = 'CinDralligDark'
CHANCELLOR = 'Chancellor'
DARK_ANAKIN = 'AnakinDark'

# what was added to which class, for the lists of the porting tool: {class: (class it comes from, title)}
VARIANTS = {DARK_CIN: ('CinDrallig', 'Cin Drallig, dark side'), CHANCELLOR: (DARK_CIN, 'Chancellor Palpatine'),
            DARK_ANAKIN: ('Anakin', 'Anakin, dark side')}

_LUNGE = 'Fury_Attack_Lunge'            # Anakin's: a leap at the enemy, the blade ahead, turning about himself

_KNEELING, _SLASH = 'SSE3_Cin', 'SSE2_Backclock_Spin_Slice'

# the Chancellor stands as Anakin does and guards himself as Mace Windu does, the blade level beside the shoulder as in his office
_POSES = (('Anakin', re.compile(r'(Alt_)?Idle')),
          ('Mace', re.compile(r'(Alt)?StrafeI|Strafe[FBLR](_In)?|IdleToStalkIdle(_Alt)?|Block[12]_(High|(Low|Spin)?(Left|Right))(_Alt)?')))

_LIGHTNING = ('ForceLightningB', '1F5440'), ('ForceLightningL', '1F5480'), ('ForceLightningR', '1F54C0')      # stick back, left, right


def _changed(part, change):
    """A copy of a part of the program. change( list or dict ) gives something else for it, or None."""
    if isinstance(part, (list, dict)):
        new = change(part)
        if new is not None:
            return new
        return [_changed(p, change) for p in part] if isinstance(part, list) else {k: _changed(v, change) for k, v in part.items()}
    return part


def _swap(pairs, seen):
    """For _changed: the first of a pair becomes the second. seen counts how often."""
    def change(part):
        for old, new in pairs:
            if part == old:
                seen[json.dumps(old)] = seen.get(json.dumps(old), 0) + 1
                return copy.deepcopy(new)
        return None
    return change


def _own(number):
    return ['var', 'own', number]


def _lightning(code):
    """The chooser of moves with lightning where it had the stun: by the direction of the stick, as Dooku and Anakin have it."""
    seen, out = {}, []
    for item in _changed(code, _swap([(_own('2DE'), _own('2DD')), (_own('334'), _own('330'))], seen)):
        name = item['to'][1] if item.get('do') == 'offer' and item['to'][0] == 'seq' else ''
        if name not in ('ForceStun', 'ForceStun_Alt'):
            out.append(item)
            continue
        end = name[len('ForceStun'):]
        for move, asks in _LIGHTNING:
            out.append({**item, 'to': ['seq', move + end], 'input': ['and', item['input'], ['call', asks, _own('FC')]]})
        out.append({**item, 'to': ['seq', 'ForceLightning' + end]})
    if len(out) != len(code) + 6 or len(seen) != 2:
        raise FormatError('%s: the stun is not where it was expected' % DARK_CIN)
    return out


def _child(program, clips, source, name):
    """A new class behind the others with all that the source has."""
    info, classes = copy.deepcopy(program['classes'][source]), program['classes']
    info.update(index=1 + max(c['index'] for c in classes.values()), parent=source)
    classes[name] = info
    for one in program['sequences'] + list(program.get('helpers', {}).values()):
        if source in one.get('classes', ()):
            one['classes'].append(name)
    for clip in clips.values():
        if source in clip.hips:
            clip.hips[name] = clip.hips[source]
    return info


def _dark_cin(program, clips):
    """Cin Drallig with lightning for the stun. All his moves and the damage of them stay."""
    info, seen = _child(program, clips, 'CinDrallig', DARK_CIN), {}
    info['init'] = _changed(info['init'], _swap([(_own('2DE'), _own('2DD'))], seen))
    if list(seen.values()) != [1]:
        raise FormatError('%s: the stun is not where it was expected' % DARK_CIN)
    info['handlers']['StateManager'] = _lightning(info['handlers']['StateManager'])


def _dark_anakin(program, clips):
    """Anakin as he is from the tenth mission of the story on: the original asks one function (Skill10) whether he has lightning or still
    the stun. In a duel it says no; here the answer is yes. Everything else is Anakin's: his finishers and lunges are the dark ones anyway."""
    info, seen, dark = _child(program, clips, 'Anakin', DARK_ANAKIN), {}, ['call', '2BC120']
    info['init'] = _changed(info['init'], _swap([(['not', dark], 0), (dark, 1)], seen))
    if sorted(seen.values()) != [1, 1]:
        raise FormatError('%s: the choice between stun and lightning is not where it was expected' % DARK_ANAKIN)


def _sequence(program, name, owner):
    found = [s for s in program['sequences'] if s['name'] == name and owner in s['classes']]
    if len(found) != 1:
        raise FormatError('%d sequences %s of %s' % (len(found), name, owner))
    return found[0]


def _poses(program, clips, name):
    """The clips of others for the stances of a class: _POSES"""
    info = program['classes'][name]
    for source, wanted in _POSES:
        theirs = {slot: clip for slot, _, _, clip in program['classes'][source]['slots']}
        mine = [one for one in info['slots'] if wanted.fullmatch(one[1])]
        if not mine or any(one[0] not in theirs for one in mine):
            raise FormatError('%s: the stances of %s are not where they were expected' % (name, source))
        for one in mine:
            one[3] = theirs[one[0]]
            hips = clips[one[3].lower()].hips
            if source in hips:
                hips[name] = hips[source]


def _borrow(program, tables, clips, name, source, move, slot):
    """A class gets a move of another one, in a slot of its own list, with what the move does to those it hits."""
    new = {**copy.deepcopy(_sequence(program, move, source)), 'classes': [name], 'slot': slot}
    slots = program['classes'][name]['slots']
    if any(one[0] == slot for one in slots):
        raise FormatError('%s: slot %d is taken' % (name, slot))
    slots.append([slot, new['name'], new['func'], new['anim']])
    program['sequences'].append(new)
    hips = clips[new['anim'].lower()].hips
    hips.setdefault(name, hips.get(source, 0))
    row = [one for one in tables['attack'][source.lower()]['rows'] if one['name'] == move]
    mine = tables['attack'][name.lower()]
    tables['attack'][name.lower()] = {**mine, 'rows': mine['rows'] + row}
    sets = [{**one, 'moves': {move: number}, 'rules': [rule for rule in one['rules'] if rule['Move'] == '!' or number in rule['Move'].split(',')]}
            for one in tables['react'][source.lower()] for number in [one['moves'].get(move)] if number]
    if len(row) != 1 or not sets:
        raise FormatError('%s: the tables of the game do not have %s' % (name, move))
    tables['react'].setdefault(name.lower(), []).extend(sets)


def _spinning_slash(program, tables, clips):
    """Both combos of the Chancellor that ended with Cin Drallig's turn on the knee end with Dooku's turn with the back to the enemy."""
    info, seen = program['classes'][CHANCELLOR], {}
    old = _sequence(program, _KNEELING, CHANCELLOR)
    old['classes'].remove(CHANCELLOR)
    info['slots'] = [one for one in info['slots'] if one[1] != _KNEELING]
    _borrow(program, tables, clips, CHANCELLOR, 'Dooku', _SLASH, old['slot'])
    before = _sequence(program, 'SFL_Cin', CHANCELLOR)
    before['classes'].remove(CHANCELLOR)
    new = {**copy.deepcopy(before), 'classes': [CHANCELLOR]}
    for event in new['events']:
        if event.get('to') == ['seq', _KNEELING]:
            event.update(to=['seq', _SLASH], blend=3, start=3)              # as Dooku's stroke before it hands over to it
            seen[event['on']] = 1
    if len(seen) != 2:
        raise FormatError('%s: the ways to %s are not where they were expected' % (CHANCELLOR, _KNEELING))
    program['sequences'].append(new)
    info['handlers'] = _changed(info['handlers'], _swap([(['seq', _KNEELING], ['seq', _SLASH])], {}))


def _chancellor(program, tables, clips):
    """Palpatine of the film: quick cuts and lunges from the wrist, lightning, a blast of the Force - all of that is in the dark Cin
    Drallig - and the spinning leap with which he opens the fight in his office. The leap is Anakin's fury and takes the place
    of the many quick strikes after a charged fast attack while he moves forward; standing he keeps those, as Anakin also has another
    attack there. The game itself has a Palpatine without any attack."""
    info = _child(program, clips, DARK_CIN, CHANCELLOR)
    _poses(program, clips, CHANCELLOR)
    for name in 'FO_Cin', 'FO_Cin_GU':                                      # moving forward; the second starts from a block
        old = _sequence(program, name, CHANCELLOR)
        old['classes'].remove(CHANCELLOR)
        new = {**copy.deepcopy(old), 'classes': [CHANCELLOR]}
        ways = [e for e in new['events'] if e.get('do') == 'branch' and e['to'] == ['seq', 'ValorAtk1_Cin']]
        if len(ways) != 1:
            raise FormatError('%s: %s has %d ways into its fury' % (CHANCELLOR, name, len(ways)))
        ways[0].update(to=['seq', _LUNGE], blend=1, start=0)                # as Anakin's own attack hands over to it
        program['sequences'].append(new)
    _borrow(program, tables, clips, CHANCELLOR, 'Anakin', _LUNGE, _sequence(program, _LUNGE, 'Anakin')['slot'])
    _spinning_slash(program, tables, clips)


def _yoda_blocks(program):
    """Yoda shows his own reaction whenever he blocks. His list of animations names it for one of the 32 sequences only, but the running
    game was recorded with three others (from the right, the two spins) and played it in all of them. What makes the exchange was not
    found; that it holds for the 28 without a recording is inferred."""
    for one in program['classes'].get('Yoda', {}).get('slots', ()):
        if one[1].startswith(('Block1_React_', 'Block2_React_')):
            one[3] = 'Yoda_BlockRe1'


def add(program, tables, clips):
    """Puts the variants into what compile_moves takes."""
    _yoda_blocks(program)
    for name, info in program['classes'].items():
        if name in EXTRAS and info.get('playable'):
            info['values'].update(health=1000.0, force=1000.0, forceMax=1000.0)     # as the fighters of the players have it
    _dark_cin(program, clips)
    for name, (source, _) in VARIANTS.items():
        tables['attack'][name.lower()] = tables['attack'][source.lower()]           # the reactions are found through the parent
    _chancellor(program, tables, clips)
    _dark_anakin(program, clips)               # last, so the numbers of the others stay
