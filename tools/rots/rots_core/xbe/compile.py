"""The compiler: program.json, the tables and the clips of the game -> rots.dat.

The file is described in codemp/game/bg_rots.h, the input in the contract (reports/11_moves_schema.md). The compiler
collects every error of a run and then writes nothing. What it had to leave out without harm stands in the notes.
"""
import re
import struct
import zlib

from ..common import FormatError
from . import bytecode
from .bytecode import CELLS, NONE, CodeError, Coder

VERSION = 5
MAX_SLOTS, MAX_VARS, MAX_WINDOWS, MAX_LIMBS, MAX_CLIP_TICKS, MAX_DEPTH = 2048, 256, 32, 16, 511, 8
LAST, STANDS, NO_ATTACK = 0x7FFF, 0xFFFFFFFF, 0xFFFFFFFF
BY_DEFAULT = -0x200
POINT = 64.0

LUMPS = (('STRINGS', None), ('WORDS', 'I'), ('SHORTS', 'H'), ('CODE', 'I'), ('BLOCKS', 'IHBB'), ('FUNCS', 'IIBBBB'), ('HELPERS', 'IIHBB'),
         ('VARS', 'IHBB'), ('NAMES', 'I'), ('ATTACKS', 'I'), ('WINDOWS', 'I'), ('PLACES', 'I'), ('CLIPS', 'IHBBIIIHH'), ('ROOT', 'fff'),
         ('TRACKS', 'IHHBBHf'), ('SAMPLES', 'h'), ('CUES', 'HBBI'), ('SEQS', 'IIf2IIHH4HHhhH'), ('STEPS', 'hhHHB3x'),
         ('CLASSES', 'I2IHBBI16H9fI26H'), ('SLOTS', '8H'), ('SLOTOF', 'H'), ('SUBS', 'HHHH'), ('STATES', 'IHH7HH'),
         ('WALLS', 'HhhBBfff4III'), ('LIMBS', 'IfHH'), ('OBJECTS', 'IIHBBfffff'), ('ROWS', 'IIII7f16hBBHIII'), ('SETS', 'IIIHH8h'),
         ('MOVES', 'Hh'), ('RULES', 'I2I5IHHhHhBB8h2h4h'),
         ('COUNTERS', 'HHHHf'), ('ROWOF', 'H'))
FORMATS = dict(LUMPS)
# Orders that the engine's own code gives (BG_RotsOrder): they have to be in the file even if no script calls them. cells, results
ORDERS = {'2BBD40': ('DamageOther', 3, 0), '2BCA00': ('Grasp', 1, 1), '2BCD70': ('StartLightning', 3, 0)}
KINDS = {'gameplay': 0, 'helper': 1, 'presentation': 2, 'level': 3, 'bot': 4}
TYPES = {'i32': 0, 'f32': 1, 'u8': 2, 'i8': 3, 'u16': 4, 'i16': 5}
SIZES = {'i32': 4, 'f32': 4, 'u8': 1, 'i8': 1, 'u16': 2, 'i16': 2}
ROLES = ('NONE STATE TURN_RATE BLOCK_UP BLOCK_TARGET STATE_MASK STICK_ANY STICK_FORWARD STICK_BACK STICK_LEFT STICK_RIGHT STICK_X '
         'STICK_Y STICK STICK_ANGLE MOVE_X MOVE_Y MOVE MOVE_ANGLE FRAME START_FRAME HELD CHARGED IS_NPC JUMP_LATCHED NO_INPUT '
         'STALK_MODE CAN_HEAL CAN_GRASP CAN_PUSH CAN_LIGHTNING CAN_STUN CAN_THROW SABER_THROWN COST_LIGHTNING COST_STUN COST_THROW '
         'COST_PUSH COST_GRASP LOCK_SCORE LOCK_WINDOW LOCK_TICKS').split()
PASSES = ('start', 'leave', 'end', 'frames')
STEP_KINDS = {'range': 0, 'var': 1, 'repeat': 2, 'tween': 3}
STATE_PARTS = ('canEnter', 'exit', 'enter', 'start', 'tick', 'tick2', 'leave')
# Grievous' handler SA (0x3BC7C0) only asks for the other one of two handlers. So does the call here, and SA itself is not needed.
CALL_LATER, OTHER_ARMS = '172920', ['text', 'SA']
ARMS = ['?', ['!=', ['var', 'own', '590'], 0], ['text', 'SetTwoArms'], ['text', 'SetFourArms']]
OBJECT_KINDS = {'grows': 0, 'flies': 1}
LAYER_CALL = '173B40'                              # PlayLayer

# events in the order of rotsEvent_t: name in the program, kinds of the parameters ("any": the first use tells)
EVENTS = (('Init', ()), ('StateManager', ()), ('TickHealthCheck', ()), ('UpdateDeflectionCounter', ()),
          ('Force_Pushed', ('any', 'any', 'float', 'int')), ('Force_Grasped', ()), ('Force_Thrown', ('int', 'any')),
          ('Force_LightningHit', ('int',)), ('Force_LightningNearDeath', ()), ('Force_LightningRelease', ('any',)),
          ('Force_LightningDeath', ()), ('Force_LightningTargetsDestroyed', ()), ('Force_StunHit', ()), ('Force_StunRelease', ()),
          ('Force_StunSuccess', ()), ('Force_GraspLostTarget', ()), ('Force_GraspBroken', ()), ('TeleportedToGround', ()),
          ('Event_IncomingProjectile', ('any', 'any')), ('Event_PefectDeflectionCheck', ('any', 'float')),
          ('AllyAggression', ('any', 'any')), ('Event_Hit_By', ('any', 'any')), ('Killed', ('any', 'any')),
          ('Dismemberment_Notify', ('any', 'any')), ('SetTwoArms', ()), ('SetFourArms', ()))
BLOCK_COUNTER = 'CheckBlockCounter'
# Jedi Academy cuts limbs off its own way, and the game never calls the first; the others need a wall to climb or a second MagnaGuard
LEFT_OUT = ('Dismemberment_Notify', 'JumpToWall', 'StartOnWall', 'DeltaStrikeNav', 'DeltaGrapple', 'DeltaGrappleReact_F',
            'DeltaGrappleReact_B', 'DeltaGrappleReact_L', 'DeltaGrappleReact_R')
EVENT_NUMBER = {name.lower(): number for number, (name, _) in enumerate(EVENTS)}

CATEGORIES = {'idle': 0x1, 'walking': 0x2, 'turning': 0x4, 'stalking': 0x8, 'falling': 0x10, 'death': 0x20, 'altstance': 0x40,
              'knockdown': 0x80, 'knockedfacedown': 0x100, 'suspended': 0x200, 'inair': 0x400, 'block': 0x800, 'nonreactive': 0x1000,
              'saberlock': 0x2000, 'reaction': 0x4000}
STATES = {'standing': 1, 'falling': 2, 'walking': 4, 'running': 8, 'stalking': 16}
CONDITIONS = {'critical': 1, 'zero_health': 2}
SIDES = {'front': 0, 'left': 90, 'back': 180, 'right': -90}
ROW_FLAGS = {'grab': 0x1, 'dodge': 0x2, 'taunt': 0x4, 'break': 0x8, 'kill': 0x20, 'chase': 0x40, 'chaseonly': 0x40, 'dashin': 0x80,
             'dashout': 0x100, 'antiblock': 0x200, 'nomercy': 0x400, 'helpless': 0x800, 'teleport': 0x1000, 'range': 0x2000,
             'throw': 0x2000, 'retreat': 0x4000, 'opener': 0x8000, 'counter': 0x10000, 'jump': 0x40000, 'scootout': 0x80000,
             'attack': 0x100000, 'noblock': 0x800000, 'nododge': 0x1000000, 'hitobjects': 0x2000000, 'deadtaunt': 0x4000000,
             'antispell': 0x8000000, 'antiprojectile': 0x10000000, 'takecover': 0x20000000}
LOCATIONS = {'block': 0x2, 'air': 0x4, 'mid': 0x10, 'low': 0x20, 'high': 0x40, 'head': 0x80, 'front': 0x100, 'left': 0x200, 'right': 0x400,
             'back': 0x800, 'chest': 0x1000, 'rshoulder': 0x2000, 'lshoulder': 0x4000, 'groin': 0x8000, 'torso': 0xF000, 'rleg': 0xF0000,
             'lleg': 0xF00000, 'leg': 0xFF0000, 'rarm': 0xF000000, 'larm': 0xF0000000, 'arm': 0xFF000000}
REACT = {'event': 1, 'nothing': 2, 'tween': 4, 'skip': 8, 'homing': 16, 'length': 32, 'momentum': 64, 'sound': 128}


class CompileError(FormatError):
    """problems: every error of the run, one sentence each."""

    def __init__(self, problems):
        self.problems = problems
        super().__init__('%d errors in the moves, the first ones:\n  %s' % (len(problems), '\n  '.join(problems[:20])))


def plain(name):
    """How names are compared: brackets and capitals do not count."""
    return name.replace('(', '').replace(')', '').strip().lower()


class Clip:
    """One animation, baked. root: [(x, y, yaw)] for each tick, or None if it stands on the spot.
    tracks: [Track]. cues: [(tick, kind, name)]. walks_in: root counts from where the character stood before, not from its
    place at tick 0."""

    def __init__(self, name, ticks, root=None, tracks=(), cues=(), walks_in=False):
        self.name, self.ticks, self.root, self.tracks, self.cues = name, ticks, root, list(tracks), list(cues)
        self.walks_in = walks_in
        self.hips = {}


class Track:
    """kind and index as in rotsTrackKind_t; the index of a limb or a place is its name. samples: numbers for each tick from first
    on, in units of the game (a yaw in degrees)."""
    BLADE, LIMB, PARTNER, PLACE, HIPS = range(5)
    WIDTH = {BLADE: 6, LIMB: 6, PARTNER: 4, PLACE: 4, HIPS: 1}

    def __init__(self, kind, index, first, samples, radius=0.0):
        self.kind, self.index, self.first, self.samples, self.radius = kind, index, first, samples, radius


# ---------------------------------------------------------------------------------------------------------------- cells of tables
def _text(row, column):
    """A cell of a table, or "" for an empty one. "//" puts it out of use, "!" and "*" alone mean "any"."""
    cell = row.get(column, '')
    return '' if cell.startswith('//') or cell == '!' else cell


def _words(cell):
    return [word.strip() for word in cell.split(',') if word.strip()]


def _numbers(cell, count, empty=0):
    """count whole numbers; those that are not there are "empty"."""
    values = [int(float(word)) for word in _words(cell)]
    if len(values) > count:
        raise ValueError('%d numbers in "%s", not %d' % (len(values), cell, count))
    return values + [empty] * (count - len(values))


def _pair(cell):
    """Two numbers; a single one counts for both. Numbers with a fraction lose it, as in the original."""
    values = _numbers(cell, 2)
    return [values[0]] * 2 if len(_words(cell)) == 1 else values


def _distance(cell):
    """Nearest, farthest, lowest, highest; no farthest = any, no heights = the usual ones, which the engine knows."""
    values = _numbers(cell, 4)
    if len(_words(cell)) < 2:
        values[1] = -1
    return values


# ---------------------------------------------------------------------------------------------------------------------- compiler
class Compiler:
    """Compiler( program, tables, clips ).compile() -> bytes.

    program  the contents of program.json
    tables   what rots_core.tables.load_all returns
    clips    {name of an animation in small letters: Clip}"""

    def __init__(self, program, tables, clips):
        self.program, self.tables, self.clips = program, tables, clips
        self.problems, self.notes = [], []
        self.lumps = {name: [] for name, _ in LUMPS}
        self._strings, self._bytes = {'': 0}, bytearray(b'\0')
        self._words, self._blocks, self._code = {}, {}, []
        self._where, self._using = '', ()
        self.clip_number = {}                 # name -> (number, Clip): those that some slot plays
        self.playable = [name for name, c in sorted(program['classes'].items(), key=lambda pair: pair[1]['index']) if c.get('playable')]

    # ---------------------------------------------------------------------------------------------------------- messages
    def problem(self, text, at=None):
        where = self._where + (', at %s' % '/'.join(at) if at else '')
        self.problems.append('%s: %s' % (where, text) if where else text)

    def note(self, text):
        self.notes.append('%s: %s' % (self._where, text) if self._where else text)

    # ------------------------------------------------------------------------------------------------- answers for the coder
    def string(self, text):
        if text not in self._strings:
            self._strings[text] = len(self._bytes)
            self._bytes += text.encode('latin1') + b'\0'
        return self._strings[text]

    text = string

    def word(self, bits):
        number = self._words.setdefault(bits, len(self._words))
        if number >= NONE:
            raise CodeError('more than 65,535 constants')
        return number

    def seq(self, name):
        if name is None:
            return NONE
        slots = {self.slot_of[c][name.lower()] for c in self._using if name.lower() in self.slot_of[c]}
        if not slots:
            raise CodeError('no sequence %s in %s' % (name, ', '.join(self._using)))
        if len(slots) > 1:
            raise CodeError('%s has the slots %s' % (name, sorted(slots)))
        return slots.pop()

    def attack(self, name):
        if plain(name) not in self.attack_number:
            raise CodeError('unknown attack %s' % name)
        return self.attack_number[plain(name)]

    def window(self, name):
        if name not in self.window_number:
            if len(self.window_number) == MAX_WINDOWS:
                raise CodeError('more than %d counter windows' % MAX_WINDOWS)
            self.window_number[name] = len(self.window_number)
        return self.window_number[name]

    def limb(self, bone):
        if bone.lower() not in self.limb_number:
            raise CodeError('unknown limb %s' % bone)
        return self.limb_number[bone.lower()]

    def button(self, name):
        if name not in bytecode.BUTTONS:
            raise CodeError('unknown button %s' % name)
        return bytecode.BUTTONS.index(name)

    def object(self, number):
        if number not in self.object_number:
            raise CodeError('unknown object %s' % number)
        return self.object_number[number]

    def place(self, bone):
        return self.place_number.setdefault(bone, len(self.place_number))

    def var(self, offset):
        if offset not in self.var_number:
            raise CodeError('unknown variable %s' % offset)
        return self.var_number[offset]

    def function(self, address):
        entry = self.functions.get(address)
        if entry is None:
            raise CodeError('%s is not in the dictionary' % address)
        return entry

    def helper(self, address):
        entry = self.helpers.get(address)
        if entry is None:
            raise CodeError('no helper %s' % address)
        self._calls.add(address)
        return entry

    def fold(self, expression):
        return bytecode.fold(expression, lambda address: self.program['functions'].get(address, {}).get('value'))

    # ----------------------------------------------------------------------------------------------------------------- code
    def block(self, code, arguments=(), parameters=(), ret=None):
        """The number of a block for a code list, NONE for an empty one. Errors are collected."""
        coder, self._calls = Coder(self, arguments, parameters, ret), set()
        failed = False
        for item in code:
            if item.get('fn') == CALL_LATER and item['args'][0] == OTHER_ARMS:
                item = {**item, 'args': [ARMS] + item['args'][1:]}
            try:
                coder.item(item)
            except CodeError as error:
                self.problem(str(error), item.get('at'))
                failed = True
            except (KeyError, TypeError, IndexError, AttributeError) as error:
                self.problem('malformed item: %s %s' % (type(error).__name__, error), item.get('at'))
                failed = True
        if failed:
            return NONE
        try:
            made = coder.finish()
        except CodeError as error:
            self.problem(str(error))
            return NONE
        return NONE if len(made.words) == 1 and not ret else self._add_block(made)

    def _add_block(self, made):
        key = made.words, made.stack, made.temps
        if key not in self._blocks:
            self._blocks[key] = len(self._blocks)
            self.lumps['BLOCKS'].append((len(self._code), len(made.words), made.stack, made.temps))
            self._code += made.words
            if len(self._blocks) >= NONE:
                self.problem('more than 65,535 blocks')
        return self._blocks[key]

    def expression(self, expression):
        """The block of a condition, NONE if it is always true."""
        folded = self.fold(expression)
        return NONE if folded is True else self.block([{'do': 'return', 'val': folded}], ret='bool')

    # ------------------------------------------------------------------------------------------------------------- compile
    def compile(self):
        self._names()
        self._dictionary()
        self._helpers()
        self._sequences()
        self._classes()
        self._reactions()
        self._clips()
        if self.problems:
            raise CompileError(self.problems)
        return self._file()

    def _names(self):
        """Slots, names, attacks, limbs, objects: everything code can point to."""
        classes = self.program['classes']
        self.slot_of = {}
        for name in self.playable:
            self._where = 'class ' + name
            self.slot_of[name] = {}
            for slot, sequence, _, _ in classes[name]['slots']:
                if not 0 <= slot < MAX_SLOTS:
                    self.problem('%s has slot %d' % (sequence, slot))
                self.slot_of[name][sequence.lower()] = slot
        names = {sequence.lower(): sequence for name in self.playable for _, sequence, _, _ in classes[name]['slots']}
        self.name_number = {key: number for number, key in enumerate(sorted(names))}
        self.lumps['NAMES'] = [(self.string(names[key]),) for key in sorted(names)]
        self._attacks(names)
        limbs = sorted({(int(limb['offset'], 16), limb['bone']) for name in self.playable for limb in classes[name].get('limbs', ())})
        self.limb_number = {}
        for _, bone in limbs:
            self.limb_number.setdefault(bone.lower(), len(self.limb_number))
        self.window_number, self.place_number, self.object_number = {}, {}, {}
        self._where = 'objects'
        for thing in self.program.get('objects', ()):
            self.object_number[thing['type']] = len(self.object_number)
            attack = thing.get('attack')
            self.lumps['OBJECTS'].append((self.string(thing['name']), NO_ATTACK if attack is None else self.attack(attack), thing['type'],
                                          OBJECT_KINDS[thing['kind']], 0, thing['radius'], thing['endRadius'], thing['seconds'], thing['speed'], thing['growSeconds']))
        self._where = ''
        if len(self.limb_number) > MAX_LIMBS:
            self.problem('%d limbs, not more than %d' % (len(self.limb_number), MAX_LIMBS))

    def _attacks(self, names):
        """Attack names: those of the rows, of the reaction sets, and those the code sets."""
        attacks = {}

        def add(name):
            if plain(name) and not name.startswith('//'):
                attacks.setdefault(plain(name), name.replace('(', '').replace(')', '').strip())
        for name in names.values():
            add(name)
        for table in self.tables['attack'].values():
            for row in table['rows']:
                add(row['name'])
        for sets in self.tables['react'].values():
            for one in sets:
                for move in one['moves']:
                    add(move)
        for name in _constants(self.program, 'attack'):
            add(name)
        self.attack_number = {key: number for number, key in enumerate(sorted(attacks))}
        self.lumps['ATTACKS'] = [(self.string(attacks[key]),) for key in sorted(attacks)]

    def _dictionary(self):
        self._where, self.var_number, self.functions = 'variables', {}, {}
        end = 0
        for offset, info in sorted(self.program['vars'].items(), key=lambda pair: int(pair[0], 16)):
            number, at = len(self.var_number), int(offset, 16)
            if at < end:
                self.problem('%s overlaps the variable before it' % offset)
            end = at + SIZES[info['type']]
            role = info.get('role', 'NONE')
            if role not in ROLES:
                self.problem('%s has the unknown role %s' % (offset, role))
                role = 'NONE'
            self.var_number[offset] = number, 'float' if info['type'] == 'f32' else 'int'
            self.lumps['VARS'].append((self.string(info.get('name', '')), at, TYPES[info['type']], ROLES.index(role)))
        if len(self.var_number) > MAX_VARS:
            self.problem('%d variables, not more than %d' % (len(self.var_number), MAX_VARS))
        for address, info in sorted(self.program['functions'].items(), key=lambda pair: int(pair[0], 16)):
            self._where = 'function ' + address
            args, ret, pure = [tuple(arg) for arg in info['args']], info.get('ret'), bool(info.get('pure'))
            strange = [kind for kind in [kind for _, kind in args] + ([ret] if ret else []) if kind not in CELLS]
            if strange or info['class'] not in KINDS:
                self.problem('unknown kind %s' % ', '.join(strange or [info['class']]))
                continue
            self.functions[address] = {'name': info['name'], 'class': info['class'], 'args': args, 'ret': ret, 'pure': pure,
                                       'number': len(self.lumps['FUNCS']), 'helper': False}
            self.lumps['FUNCS'].append((int(address, 16), self.string(info['name']), KINDS[info['class']],
                                        sum(CELLS[kind] for _, kind in args), CELLS[ret] if ret else 0, int(pure)))
        for address, (name, cells, results) in ORDERS.items():
            if address not in self.functions:
                self.lumps['FUNCS'].append((int(address, 16), self.string(name), KINDS['gameplay'], cells, results, 0))

    def _helpers(self):
        """First all heads, so that they can call each other, then their code."""
        self.helpers, self._using = {}, tuple(self.playable)
        for address, info in sorted(self.program.get('helpers', {}).items()):
            self.helpers[address] = {'name': info['name'], 'args': [tuple(arg) for arg in info['args']], 'ret': info.get('ret'),
                                     'number': len(self.helpers), 'helper': True}
        calls = {}
        for address, info in sorted(self.program.get('helpers', {}).items()):
            self._where, mine = 'helper %s %s' % (address, info['name']), self.helpers[address]
            self._using = self._users(info)
            block = self.block(info['code'], mine['args'], (), mine['ret'])
            if block == NONE and not self.problems:
                block = self._add_block(bytecode.Block([0], 0, 0, 0))
            calls[address] = set(self._calls)
            self.lumps['HELPERS'].append((int(address.split('/')[0], 16), self.string(info['name']), block,
                                          sum(CELLS[kind] for _, kind in mine['args']), 1 if mine['ret'] else 0))
        for address in calls:
            self._where = 'helper ' + address
            if _deepest(calls, address, ()) > MAX_DEPTH:
                self.problem('helpers call each other in a ring or more than %d deep' % MAX_DEPTH)

    def _users(self, info):
        return tuple(name for name in self.playable if name in info['classes']) if 'classes' in info else tuple(self.playable)

    # ----------------------------------------------------------------------------------------------------------- sequences
    def _sequences(self):
        self.seq_number = {}
        for one in self.program['sequences']:
            self._where, self._using = 'sequence %s (%s)' % (one['name'], one['func']), self._users(one)
            if not self._using:
                continue
            for name in self._using:
                self.seq_number[name, one['slot']] = len(self.lumps['SEQS'])
            passes, steps = self._events(one)
            flags = [0, 0]
            for flag in one['flags']:
                flags[flag >> 5] |= 1 << (flag & 31)
            follow = one.get('next')
            following = self.name_number.get(follow['to'].lower(), NONE) if follow else NONE
            if follow and following == NONE:
                self.problem('followed by the unknown sequence %s' % follow['to'])
            first = len(self.lumps['STEPS'])
            for number, step in enumerate(one['steps']):
                self._step(one, step, steps.get(number, NONE))
            self.lumps['SEQS'].append((
                self.string(one['name']), int(one['func'], 16), one['speed'], flags[0], flags[1], first, len(one['steps']),
                self._bits(one.get('category') or '', CATEGORIES, 'category'), *(passes.get(name, NONE) for name in PASSES), following,
                follow['blend'] if follow else 0, follow['start'] if follow else 0, 0))

    def _events(self, one):
        """({pass: block}, {step: block})"""
        lists, before = {}, None
        for item in one['events']:
            on = item.get('on')
            if on not in PASSES and not (isinstance(on, int) and 0 <= on < len(one['steps'])):
                self.problem('there is no pass %r' % (on,), item.get('at'))
                continue
            if on != before and on in lists:
                self.problem('the items of pass %s are not together' % on, item.get('at'))
            lists.setdefault(on, []).append(item)
            before = on
        where, blocks = self._where, {}
        for on, items in lists.items():
            self._where = '%s, %s' % (where, 'step %d' % on if isinstance(on, int) else on)
            blocks[on] = self.block(items)
        self._where = where
        return {k: v for k, v in blocks.items() if isinstance(k, str)}, {k: v for k, v in blocks.items() if isinstance(k, int)}

    def _step(self, one, step, block):
        kind = step.get('kind')
        if kind not in STEP_KINDS:
            self.problem('unknown step %s' % step.get('text'))
            return
        first = self._frame(step['first'])
        last = self._frame(step['last']) if 'last' in step else first
        first, last = _below_zero(step.get('text', ''), first, last)
        if isinstance(step['first'], int) and step['first'] >= one.get('frames', MAX_CLIP_TICKS):
            self.note('step %s begins behind the clip of %d frames' % (step.get('text'), one['frames']))
        self.lumps['STEPS'].append((first, last, step.get('ticks', 0), block, STEP_KINDS[kind]))

    def _frame(self, frame):
        if isinstance(frame, int):
            return frame
        match = re.fullmatch(r'last(?:-(\d+))?', frame)
        if not match or int(match.group(1) or 0) > 255:
            self.problem('unknown frame %s' % frame)
            return 0
        return LAST - int(match.group(1) or 0)

    def _bits(self, cell, table, what):
        bits = 0
        for word in _words(cell):
            if word.lower() in table:
                bits |= table[word.lower()]
            else:
                self.note('%s "%s" is not known and counts for nothing' % (what, word))
        return bits

    # ------------------------------------------------------------------------------------------------------------- classes
    def _classes(self):
        classes = self.program['classes']
        order = sorted(classes, key=lambda name: classes[name]['index'])
        self.class_number = {name.lower(): number for number, name in enumerate(order)}
        if [classes[name]['index'] for name in order] != list(range(len(order))) or len(order) > 64:
            self.problem('the indices of the classes are not 0 to %d' % (len(order) - 1))
            return
        self._where = 'attack rows'
        self._rows()
        self._sets()
        self.ancestors = {}
        for name in order:
            self._where, self._using = 'class ' + name, (name,)
            chain = _chain(classes, name)
            self.ancestors[name] = sum(1 << self.class_number[c.lower()] for c in chain)
            parent = classes[name].get('parent')
            head = (self.string(name), self.ancestors[name] & 0xFFFFFFFF, self.ancestors[name] >> 32,
                    self.class_number[parent.lower()] if parent else NONE)
            self.lumps['CLASSES'].append(head + (self._playable(name, chain) if name in self.playable else (0, 0) + (0,) * 17 + (0.0,) * 9 +
                                                 (0,) + (NONE,) * len(EVENTS)))

    def _playable(self, name, chain):
        info, line = self.program['classes'][name], self.playable.index(name)
        tables = [self.lumps[lump] for lump in ('SUBS', 'STATES', 'WALLS', 'LIMBS')]
        first_slot, slots = self._slots(name, info)
        ranges, before = [], [len(table) for table in tables]
        self._subs(info)
        self._states(info)
        self._walls(info)
        self._limbs(info)
        for table, start in zip(tables, before):
            ranges += [start, len(table) - start]
        handlers = self._handlers(chain)
        values = info['values']
        body = [c for c in chain if c.lower() in self.body_sets][:1]
        return (1, values.get('blades', 1), first_slot, slots, line, *ranges, *self._set_range(self.react_sets, name, chain),
                *(self.body_sets[body[0].lower()] if body else (0, 0)), *self._counters(info),
                *(float(values[key]) for key in ('scale', 'bodyRadius', 'bodyHeight', 'health', 'force', 'forceMax', 'criticalLimit',
                                                 'deflectRadius', 'deflectHeight')), values['forceClass'], *handlers)

    def _set_range(self, sets, name, chain):
        """The reaction sets of a class and of its parents lie one behind the other, see _sets."""
        return sets.get(name, (0, 0))

    def _slots(self, name, info):
        table, first = self.lumps['SLOTS'], len(self.lumps['SLOTS'])
        count = max(slot for slot, _, _, _ in info['slots']) + 1
        table += [(NONE,) * 5 + (0, 0, 0)] * count
        for slot, sequence, _, animation in info['slots']:
            number = self.seq_number.get((name, slot), NONE)
            if number == NONE:
                self.problem('slot %d, %s: this sequence is not in the list' % (slot, sequence))
            clip = self.clips.get((animation or '').lower())
            table[first + slot] = (number, self._clip(animation, sequence), self.row_number[name].get(plain(sequence), NONE),
                                   self.name_number[sequence.lower()], *self._cape(animation, info.get('capes', {}).get(str(slot))),
                                   int(round(POINT * clip.hips.get(name, 0))) if clip else 0, 0)
        self.lumps['SLOTOF'] += [(self.slot_of[name].get(key, NONE),) for key in sorted(self.name_number)]
        self.lumps['ROWOF'] += [(self.row_number[name].get(key, NONE),) for key in sorted(self.attack_number)]
        return first, count

    def _clip(self, animation, sequence):
        clip = self.clips.get((animation or '').lower())
        if clip is None:
            self.note('%s: the disc has no animation %s, it cannot start' % (sequence, animation))
            return NONE
        return self.clip_number.setdefault(clip.name, (len(self.clip_number), clip))[0]

    def _cape(self, animation, word):
        """The clip that moves the cape during a sequence, and 1 if that clip is counted from its end."""
        name = cape_clip(animation, word)
        if name not in self.clips:
            return NONE, 0
        clip = self.clips[name]
        return self.clip_number.setdefault(clip.name, (len(self.clip_number), clip))[0], int(name.startswith('rv_'))

    def _subs(self, info):
        for one in info.get('subs', ()):
            self.lumps['SUBS'].append((self._seq(one['from']), self._seq(one['to']), self.expression(one.get('if', True)), 0))

    def _seq(self, name, at=None):
        try:
            return self.seq(name)
        except CodeError as error:
            self.problem(str(error), at)
            return NONE

    def _states(self, info):
        where, states = self._where, info.get('states', ())
        if [s['priority'] for s in states] != sorted((s['priority'] for s in states), reverse=True):
            self.problem('the states do not stand in the order of their priority')
        for one in states:
            blocks = []
            for part in STATE_PARTS:
                self._where = '%s, state %s, %s' % (where, one['name'], part)
                code = one['code'].get(part)
                blocks.append(NONE if code is None else self.block(code, ret='bool' if part == 'canEnter' else None))
            strange = set(one['code']) - set(STATE_PARTS)
            if strange:
                self.problem('unknown part %s' % ', '.join(sorted(strange)))
            self.lumps['STATES'].append((self.string(one['name']), one['priority'], one['mask'], *blocks, 0))
        self._where = where

    def _walls(self, info):
        for one in info.get('walls', ()):
            masks = []
            for flags in one['anyFlag']:
                mask = sum(1 << flag for flag in flags)
                masks += [mask & 0xFFFFFFFF, mask >> 32]
            self.lumps['WALLS'].append((
                self._seq(one['to']), one['blend'], one['start'], int(one['low']), int(one['high']), one['angle'], one['arc'],
                one['minSpeed'], *masks, one['stateMask'], self.string(one['event'] or '')))

    def _counters(self, info):
        """Which sequence answers which window; the numbers of the windows are given out by the attacks that open them."""
        first = len(self.lumps['COUNTERS'])
        for one in info.get('counters', ()):
            fixed = not isinstance(one['chance'], list)
            self.lumps['COUNTERS'].append((self.window(one['window']), self._seq(one['to']), NONE if fixed else self.var_number[one['chance'][2]][0], 0,
                                           one['chance'] if fixed else 0.0))
        return first, len(self.lumps['COUNTERS']) - first

    def _limbs(self, info):
        """Every class has the same list, so that the number of a limb does not depend on who runs the code."""
        mine = {limb['bone'].lower(): limb for limb in info.get('limbs', ())}
        for bone in self.limb_number:
            limb = mine.get(bone, {'bone': bone, 'offset': '0'})
            self.lumps['LIMBS'].append((self.string(limb['bone']), limb.get('radius', 0.0), int(limb['offset'], 16), 0))

    def _handlers(self, chain):
        """The class's own handlers and those it inherits, compiled for this class."""
        where, blocks = self._where, [NONE] * len(EVENTS)
        for number, (name, parameters) in enumerate(EVENTS):
            for source in chain:
                info = self.program['classes'][source]
                code = info.get('init') if name == 'Init' else _of(info.get('handlers', {}), name)
                if code is not None and name not in LEFT_OUT:
                    if name == 'UpdateDeflectionCounter':
                        code = code + self._block_counter(chain)
                    self._where = '%s, %s of %s' % (where, name, source)
                    blocks[number] = self.block(code, (), parameters)
                    break
        self._where = where
        for source in chain:
            for name in self.program['classes'][source].get('handlers', {}):
                if name.lower() not in EVENT_NUMBER and name not in (BLOCK_COUNTER, *LEFT_OUT):
                    self.problem('unknown handler %s' % name)
        return blocks

    def _block_counter(self, chain):
        """Some of the computer's fighters break out with an attack when they had to block too much. In the original this is a handler
        of its own that runs at every tick, like the one that counts for deflected shots; here it stands behind that one's single line."""
        codes = (_of(self.program['classes'][source].get('handlers', {}), BLOCK_COUNTER) for source in chain)
        return next((code for code in codes if code is not None), [])

    # -------------------------------------------------------------------------------------------------------------- tables
    def _rows(self):
        """The attack rows of the playable classes: the class's own table, then that of the humans."""
        self.row_number = {}
        common = self.tables['attack'].get('human', {'rows': []})['rows']
        shared = {}
        for name in self.playable:
            mine = {}
            for row in self.tables['attack'].get(name.lower(), {'rows': []})['rows']:
                if plain(row['name']) and plain(row['name']) not in mine:
                    mine[plain(row['name'])] = self._row(row, 'a_' + name)
            for row in common:
                key = plain(row['name'])
                if key and key not in mine:
                    if key not in shared:
                        shared[key] = self._row(row, 'a_human')
                    mine[key] = shared[key]
            self.row_number[name] = mine

    def _row(self, row, table):
        self._where = '%s, %s' % (table, row['name'])
        try:
            record = self._row_numbers(row)
        except ValueError as error:
            self.problem(str(error))
            return NONE
        self.lumps['ROWS'].append(record)
        return len(self.lumps['ROWS']) - 1

    def _row_numbers(self, row):
        momentum = [float(word) for word in _words(_text(row, 'Momentum'))]
        facing = _words(_text(row, 'Facing')) or ['front', '0']
        counter = _text(row, 'Counter')
        speed = _words(_text(row, 'SpeedOpen')) or ['0']
        if len(momentum) > 4 or facing[0].lower() not in SIDES or len(facing) != 2:
            raise ValueError('momentum %s, facing %s' % (momentum, facing))
        distance = _distance(_text(row, 'Range'))
        return (self.string(row['name']), self._bits(_text(row, 'State'), STATES, 'state'),
                self._bits(_text(row, 'SeqCategory'), CATEGORIES, 'category'), self._bits(_text(row, 'Flags'), ROW_FLAGS, 'flag'),
                float(_text(row, 'Damage') or 0), *(momentum + [0.0] * (4 - len(momentum))), float(speed[0]), float(_text(row, 'Bias') or 0),
                int(_text(row, 'PowerLvl') or 0), *_pair(_text(row, 'LengthMod')), *distance, SIDES[facing[0].lower()], int(facing[1]),
                *_numbers(_text(row, 'Homing'), 5, -1), int(_text(row, 'RecoveryTime') or 0), int(_text(row, 'SlayerPower') or 0),
                len(momentum), self._bits(_text(row, 'Condition'), CONDITIONS, 'condition'),
                self.attack_number.get(plain(counter), NONE) if counter else NONE, self.string(_text(row, 'Hit')),
                self.string(_text(row, 'Attacker')), self.string(_text(row, 'Weapon')))

    def _sets(self):
        """Reaction sets. The search goes through those of the attacker's class and then of its parents. What flies has a table
        of its own; balls that carry the name of a move are found there first."""
        self.react_sets, self.body_sets = {}, {}
        balls = [('react', 'projectile', one) for one in self.tables['react'].get('projectile', ())
                 if all(plain(move) in self.attack_number for move in one['moves'])]
        for name in self.playable:
            first = len(self.lumps['SETS'])
            self.lumps['SETS'] += balls
            for source in _chain(self.program['classes'], name):
                self.lumps['SETS'] += [('react', source.lower(), one) for one in self.tables['react'].get(source.lower(), ())]
            self.react_sets[name] = first, len(self.lumps['SETS']) - first
        for name, sets in sorted(self.tables['body'].items()):
            first = len(self.lumps['SETS'])
            self.lumps['SETS'] += [('body', name, one) for one in sets]
            self.body_sets[name] = first, len(self.lumps['SETS']) - first

    def _reactions(self):
        """Second half of _sets: now that all classes have their numbers."""
        done = {}
        for number, (kind, source, one) in enumerate(self.lumps['SETS']):
            if id(one) not in done:
                self._where = '%s_%s, %s' % (kind[0], source, one['section'])
                done[id(one)] = self._set(kind, one)
            self.lumps['SETS'][number] = done[id(one)]

    def _set(self, kind, one):
        first_move, first_rule = len(self.lumps['MOVES']), len(self.lumps['RULES'])
        for move, number in one['moves'].items():
            if plain(move) and number:
                self.lumps['MOVES'].append((self.attack_number[plain(move)], int(number)))
        default = self._timing(one['default'] or {})[1]
        for rule in one['rules']:
            try:
                self.lumps['RULES'] += [self._rule(rule, move, default) for move in _words(_text(rule, 'Move')) or ['-1']]
            except ValueError as error:
                self.note('rule left out, %s: %s' % (error, {k: v for k, v in rule.items() if k != '_sec'}))
        return (self.string(one['section']), first_move, first_rule, len(self.lumps['MOVES']) - first_move,
                len(self.lumps['RULES']) - first_rule, *default)

    def _timing(self, row, default=(0,) * 8):
        """(flags, numbers of rotsReactDefault_t). 0x1AF1A0: a single number is the victim's, the attacker keeps his own."""
        flags, numbers = 0, []
        for column, flag, count in (('Tween', 'tween', 2), ('Skip', 'skip', 2), ('Homing', 'homing', 3)):
            cell = _text(row, column)
            if cell and cell != 'NULL':
                flags |= REACT[flag]
            else:
                cell = ''
            if count == 2:
                numbers += [_numbers(cell, 2)[0], default[len(numbers) + 1]] if len(_words(cell)) == 1 else _numbers(cell, 2)
            else:
                numbers += _numbers(cell, 3)
        return flags, numbers + [0]

    def _rule(self, rule, move, default):
        """A rule for several moves becomes one record for each, one behind the other."""
        flags, timing = self._timing(rule, default)
        defender, missing = self._class_mask(_text(rule, 'Defender'))
        if missing and not defender:
            raise ValueError('no class %s' % ', '.join(missing))
        reactions, more = self._reaction_names(_text(rule, 'Reaction'))
        length, momentum = _text(rule, 'LengthMod'), _text(rule, 'Momentum')
        sound = _text(rule, 'Sound')
        flags |= more | (REACT['length'] if length else 0) | (REACT['momentum'] if momentum else 0) | (REACT['sound'] if sound.endswith('*') else 0)
        first = len(self.lumps['SHORTS'])
        self.lumps['SHORTS'] += [(number,) for number in reactions]
        answer = _text(rule, 'AttackerReaction')
        levels = sum(1 << int(level) for level in _words(_text(rule, 'Level')))
        effect = _text(rule, 'Effect')
        return (self.string(_text(rule, 'Attacker')), defender & 0xFFFFFFFF, defender >> 32, self._location(_text(rule, 'Location')),
                self._bits(_text(rule, 'SeqCategory'), CATEGORIES, 'category'), first, self.string(sound.rstrip('*')),
                self.string('' if effect == 'NULL' else effect), len(reactions), self._reaction_name(answer), int(move),
                levels, int(_text(rule, 'Damage') or -1), flags, self._bits(_text(rule, 'Conditions'), CONDITIONS, 'condition'), *timing,
                *_pair(length), *_numbers(momentum, 4))

    def _class_mask(self, cell):
        mask, missing = 0, []
        for word in _words(cell):
            if word.lower() in self.class_number:
                mask |= 1 << self.class_number[word.lower()]
            else:
                missing.append(word)
        return mask, missing

    def _location(self, cell):
        bits = 0
        for word in _words(cell):
            word = word.lower()
            if word not in LOCATIONS and word[:1] in 'fblr' and word[1:] in LOCATIONS:     # fhead, lmid ...
                bits |= LOCATIONS[{'f': 'front', 'b': 'back', 'l': 'left', 'r': 'right'}[word[0]]] | LOCATIONS[word[1:]]
            elif word in LOCATIONS:
                bits |= LOCATIONS[word]
            else:
                raise ValueError('unknown location %s' % word)
        return bits

    def _reaction_names(self, cell):
        """(numbers, flags). An empty cell stays open: the body set of the victim fills it. NULL says that nothing happens."""
        if cell == '':
            return [], 0
        if cell == 'NULL':
            return [], REACT['nothing']
        if cell.startswith('*'):
            if cell[1:].lower() not in EVENT_NUMBER:
                self.note('event %s is not known' % cell)
                return [], REACT['nothing']
            return [EVENT_NUMBER[cell[1:].lower()]], REACT['event']
        numbers = [self._reaction_name(word) for word in _words(cell)]
        return [number for number in numbers if number != NONE], 0

    def _reaction_name(self, name):
        if name in ('', 'NULL'):
            return NONE
        number = self.name_number.get(plain(name), NONE)
        if number == NONE:
            self.note('no playable class has the reaction %s' % name)
        return number

    # --------------------------------------------------------------------------------------------------------------- clips
    def _clips(self):
        for name in layer_clips(self.program):
            if name in self.clips:
                self._clip(name, 'the second layer')
        for _, clip in sorted(self.clip_number.values(), key=lambda pair: pair[0]):
            self._where = 'clip ' + clip.name
            if not 0 < clip.ticks <= MAX_CLIP_TICKS:
                self.problem('%d ticks' % clip.ticks)
                continue
            first_root = STANDS
            if clip.root:
                if len(clip.root) != clip.ticks:
                    self.problem('%d places for %d ticks' % (len(clip.root), clip.ticks))
                first_root = len(self.lumps['ROOT'])
                self.lumps['ROOT'] += [tuple(place) for place in clip.root]
            first_track, first_cue = len(self.lumps['TRACKS']), len(self.lumps['CUES'])
            for track in clip.tracks:
                self._track(clip, track)
            self.lumps['CUES'] += [(tick, kind, 0, self.string(name)) for tick, kind, name in clip.cues]
            self.lumps['CLIPS'].append((self.string(clip.name), clip.ticks, len(clip.tracks), len(clip.cues), first_root, first_track,
                                        first_cue, 0, int(clip.walks_in)))
        self._where = ''

    def _track(self, clip, track):
        width = Track.WIDTH[track.kind]
        if track.first + len(track.samples) > clip.ticks:
            self.problem('a track of %d ticks from %d on in a clip of %d' % (len(track.samples), track.first, clip.ticks))
        index = {Track.LIMB: self.limb, Track.PLACE: self.place}.get(track.kind, int)(track.index)
        self.lumps['TRACKS'].append((len(self.lumps['SAMPLES']), track.first, len(track.samples), track.kind, index, 0, track.radius))
        for sample in track.samples:
            if len(sample) != width:
                self.problem('%d numbers in a track of kind %d' % (len(sample), track.kind))
                return
            numbers = [int(round(value * POINT)) for value in sample]
            if track.kind == Track.PARTNER:
                numbers[3] = (int(round(sample[3] * 65536 / 360)) + 0x8000 & 0xFFFF) - 0x8000
            if max(map(abs, numbers)) > 32768:
                self.problem('a track leads more than 511 units away')
                return
            self.lumps['SAMPLES'] += [(min(number, 32767),) for number in numbers]

    # ------------------------------------------------------------------------------------------------------------ the file
    def _file(self):
        self.lumps['WINDOWS'] = [(self.string(name),) for name in self.window_number]
        self.lumps['PLACES'] = [(self.string(name),) for name in self.place_number]
        self.lumps['WORDS'], self.lumps['CODE'] = [(bits,) for bits in self._words], [(word,) for word in self._code]
        head = 40 + 12 * len(LUMPS)
        directory, body = b'', b''
        parts = []
        at = head
        for name, layout in LUMPS:
            if layout is None:
                size, count, data = 1, len(self._bytes), bytes(self._bytes)
            else:
                size, count = struct.calcsize('<' + layout), len(self.lumps[name])
                data = _packed(layout, self.lumps[name], name)
            directory += struct.pack('<III', at, count, size)
            data += b'\0' * (-len(data) % 4)
            parts.append(data)
            at += len(data)
        body = b''.join(parts)
        behind = bytes.fromhex(self.program['program']['md5']) + struct.pack('<II', len(LUMPS), 0) + directory + body
        return struct.pack('<4sIII', b'ROTS', VERSION, head + len(body), zlib.crc32(behind)) + behind

    def report(self):
        """Counts, for the comparison with those of the reader."""
        return {name: len(self._bytes) if layout is None else len(self.lumps[name]) for name, layout in LUMPS}


def _packed(layout, records, name):
    pack = struct.Struct('<' + layout).pack
    try:
        return b''.join([pack(*record) for record in records])
    except struct.error as error:
        for number, record in enumerate(records):
            try:
                pack(*record)
            except struct.error:
                raise FormatError('%s %d does not fit: %s %s' % (name, number, error, record)) from None
        raise


def _constants(value, head):
    """All names in nodes [head, name] of a program."""
    out, waiting = set(), [value]
    while waiting:
        one = waiting.pop()
        if isinstance(one, dict):
            waiting += one.values()
        elif isinstance(one, list):
            if len(one) == 2 and one[0] == head and isinstance(one[1], str):
                out.add(one[1])
            else:
                waiting += [part for part in one if isinstance(part, (list, dict))]
    return sorted(out)


def _of(handlers, name):
    for key, code in handlers.items():
        if key.lower() == name.lower():
            return code
    return None


def _chain(classes, name):
    """A class and all it comes from."""
    chain = []
    while name and name not in chain:
        chain.append(name)
        name = classes[name].get('parent') if name in classes else None
    return chain


def _below_zero(text, first, last):
    """The ticks of a blend have the numbers -blend to -1, and a step "-2..5" is asked in them too. The reader gives such a
    first frame as 0, so the text is asked."""
    match = re.match(r'(-\d+)(?:\.\.(-\d+)?|$)', text.strip())
    if not match:
        return first, last
    return int(match.group(1)), int(match.group(2)) if match.group(2) else (int(match.group(1)) if '..' not in text else last)


def _deepest(calls, address, above):
    if address in above:
        return MAX_DEPTH + 1
    return 1 + max([_deepest(calls, other, above + (address,)) for other in calls.get(address, ())] or [0])


def cape_clip(animation, word):
    """The animation of the cape for a sequence with this animation, in small letters (0x1F8F70). word: what the sequence says
    about it: nothing, "reverse", or the animation whose cape it wants. Such an animation need not be on the disc."""
    name = (animation or '').lower()
    if word:
        name = 'rv_' + name if word.lower() == 'reverse' else word.lower()
    return name + '_ck'


def layer_clips(program):
    """Animations that the code plays on the second layer, in small letters: no slot has them. A name may reach the call through
    a local variable, so every text of a list with such a call counts; not all of them are animations."""
    found = set()

    def inside(part):
        """(texts, whether PlayLayer is called) of a part of the code"""
        if isinstance(part, list) and len(part) == 2 and part[0] == 'text':
            return {part[1].lower()}, False
        children = part.values() if isinstance(part, dict) else part if isinstance(part, list) else ()
        texts, called = set(), isinstance(part, dict) and part.get('fn') == LAYER_CALL
        for child in children:
            more, too = inside(child)
            texts, called = texts | more, called or too
        if called and isinstance(part, list) and part and isinstance(part[0], dict) and 'do' in part[0]:
            found.update(texts)
            return set(), False
        return texts, called
    for sequence in program['sequences']:
        inside(sequence['events'])
    for info in program['classes'].values():
        inside([info.get('handlers'), info.get('states'), info.get('init')])
    return sorted(found)


def compile_moves(program, tables, clips):
    """-> (bytes of rots.dat, notes, counts)"""
    compiler = Compiler(program, tables, clips)
    data = compiler.compile()
    return data, compiler.notes, compiler.report()
