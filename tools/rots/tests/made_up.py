"""A small fighter that nobody ever played: program, tables and clips in the form of the contract, all made up here.

test_fights.py compiles it, the test program tests/rots/duel.c plays it (tests/rots/run.py). It has one of everything that the interpreter knows:
states, every kind of step, every kind of link, a queued link, substitution, windows, blades, root motion, helpers, temporaries,
rows with a cost and with homing, a layer, and a move that must not start because the game would need code that nobody has written.

    python made_up.py rots.dat         writes the file for the test program
"""
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))

from rots_core.xbe import compile as dat                                             # noqa: E402

BOTH = ['Tester', 'Twin']
MISSING = 'FFFF10'                              # an address without an implementation

# address: name, class, arguments, result, changes nothing
FUNCTIONS = {
    '1': ('SequenceSpeed', 'helper', 'sequence:seq', 'float', True),
    '3': ('StatePriority', 'helper', '', 'int', True),
    '4': ('RunStateTick', 'gameplay', '', None, False),
    '5': ('RunStateTick2', 'gameplay', '', None, False),
    '172950': ('SetAnimSpeed', 'gameplay', 'speed:float', None, False),
    '172980': ('SetStateFlag', 'gameplay', 'flag:int on:bool', None, False),
    '1729B0': ('IsPlaying', 'helper', 'sequence:seq', 'bool', True),
    '173B40': ('PlayLayer', 'gameplay', None, None, False),
    '173DD0': ('Branch', 'gameplay', 'to:seq blend:int start:int', None, False),
    '1741A0': ('StateFlag', 'helper', 'flag:int', 'bool', True),
    '174600': ('StalkLegsStart', 'presentation', '', None, False),
    '1746A0': ('StalkLegsEnd', 'presentation', '', None, False),
    '1746F0': ('StalkLegs', 'presentation', 'angle:float stick:float target:who x:float y:float on:bool', None, False),
    '175D60': ('Offer', 'gameplay', 'input:bool to:seq blend:int start:int flags:int speed:float', None, False),
    '176BB0': ('Random', 'helper', 'low:int high:int', 'int', False),
    '176E70': ('SetReaction', 'gameplay', 'window:window on:bool seconds:float', None, False),
    '177630': ('GetTargetId', 'helper', 'next:bool', 'who', True),
    '177910': ('Once', 'gameplay', 'number:int', 'bool', False),
    '177FF0': ('HeldFrames', 'helper', 'button:button first:int', 'int', True),
    '178070': ('Pressed', 'helper', 'button:button ticks:int', 'bool', True),
    '178BC0': ('ReadSticks', 'gameplay', 'kind:int', None, False),
    '178D80': ('WeaponAttack', 'gameplay', 'on:int all:int', None, False),
    '38A0A0': ('ChooseState', 'gameplay', 'now:bool', None, False),
    '38A140': ('ToState', 'gameplay', 'blend:int start:int', None, False),
    '179000': ('Sparkle', 'presentation', 'much:float', None, False),
    MISSING: ('NobodyWroteThis', 'gameplay', '', None, False),
}
VARS = {
    '10': ('i32', 'state', 'STATE'), 'A0': ('i32', 'target', 'BLOCK_TARGET'), 'C0': ('i32', 'mask', 'STATE_MASK'),
    'E0': ('u8', 'any', 'STICK_ANY'), 'F0': ('f32', 'stick', 'STICK'), 'FC': ('f32', 'angle', 'STICK_ANGLE'),
    '10C': ('f32', 'move', 'MOVE'), '120': ('i32', 'frame', 'FRAME'), '124': ('i32', 'startFrame', 'START_FRAME'),
    '1DB': ('u8', 'inAir', None), '1DC': ('u8', 'onGround', None), '200': ('i32', 'swings', None), '204': ('i16', 'small', None),
    '208': ('f32', 'measure', None),
}


def var(offset):
    return ['var', 'own', offset]


def call(address, *arguments):
    return ['call', address, *arguments]


def do(address, *arguments):
    return {'do': 'call', 'fn': address, 'args': list(arguments)}


def store(offset, value, condition=None):
    item = {'do': 'store', 'var': var(offset), 'val': value}
    return dict(item, **{'if': condition}) if condition is not None else item


def branch(to, blend, start, condition=None):
    item = {'do': 'branch', 'fn': '173DD0', 'to': ['seq', to], 'blend': blend, 'start': start}
    return dict(item, **{'if': condition}) if condition is not None else item


def offer(button, to, blend=3, start=0):
    return {'do': 'offer', 'fn': '175D60', 'input': call('178070', ['button', button], 5), 'to': ['seq', to], 'blend': blend,
            'start': start, 'flags': 0, 'speed': 1.0}


def on(where, *items):
    return [dict(item, on=where) for item in items]


def step(text, kind='range', ticks=None):
    """"3", "3..9", "4..last" as the reader writes them."""
    first, _, last = text.partition('..')
    made = {'text': text, 'kind': kind, 'first': int(first) if first != 'last' else 'last'}
    if last:
        made['last'] = int(last) if last != 'last' else 'last'
    return dict(made, ticks=ticks) if ticks else made


def sequence(slot, name, clip, frames, steps, flags=(), events=(), speed=1.0, follow=None, classes=BOTH):
    return {'name': name, 'owner': 'Tester', 'func': '%X' % (0x400000 + 16 * slot), 'classes': list(classes), 'slot': slot, 'anim': clip,
            'frames': frames, 'speed': speed, 'flags': list(flags), 'category': '', 'tag': None, 'next': follow, 'steps': steps,
            'events': list(events)}


def sequences():
    everywhere = (offer('FAST', 'Slash'), offer('STRONG', 'Smash'), offer('THROW', 'Broken'), offer('STUN', 'Rolling'),
                  offer('GRASP', 'Queued'), offer('CRITICAL', 'NoClip'))
    slash = (
        on('start', do('176E70', ['window', 'High'], True, -1.0), store('208', 0.0), {'do': 'help', 'fn': '500000', 'args': [1]})
        + on('leave', do('178D80', 0, 1), do('176E70', ['window', 'High'], False, -1.0))
        + on('end', {'do': 'to_state', 'fn': '38A140', 'blend': 6, 'start': -1})
        + on('frames',
             {'do': 'let', 't': 0, 'val': ['+', var('120'), 1]},
             store('208', ['*', ['float', ['t', 0]], 0.5]),
             dict(do('178D80', 1, 1), **{'if': ['==', var('120'), 5]}),
             dict(do('178D80', 0, 1), **{'if': ['==', var('120'), 13]}),
             dict(do('177910', 3), t=1),
             {'do': 'jump', 'to': 'L1', 'if': ['not', ['t', 1]]},
             dict(do('176BB0', 1, 6), t=2),
             store('204', ['t', 2]),
             {'do': 'label', 'name': 'L1'})
        + on(3, offer('STRONG', 'Smash')) + on(4, offer('FAST', 'Slash', 4, 2)))
    return [
        sequence(1, 'Idle', 'T_Idle', 20, [step('0..last')], (11, 13), on('frames', *everywhere)),
        sequence(2, 'Run', 'T_Run', 16, [step('0..last')], (11,), on('frames', *everywhere)),
        sequence(3, 'Slash', 'T_Slash', 30, [step('0..4'), step('5..12', 'var'), step('13', 'repeat', 3), step('14..20', 'tween', 4),
                                            step('21..last')], (1, 6), slash),
        sequence(4, 'Smash', 'T_Slash', 30, [step('4..last')], (1, 6), on('start', do('172950', 1.5)) + on(0, do('179000', 2.0)),
                 follow={'to': 'Idle', 'blend': 5, 'start': 3}),
        sequence(5, 'Guard', 'T_Run', 16, [step('0..last')], (3, 5, 11), 
                 on('start', do('173B40', ['text', 'T_Cape'], 0, 0, 1.0, 3, 3, 0, True, 2)) + on('frames', offer('FAST', 'Slash'))),
        sequence(6, 'Drop', 'T_Idle', 20, [step('0..last')], (4, 8, 11)),
        sequence(7, 'AltRun', 'T_Run', 16, [step('last..0')], (11,), on('frames', *everywhere)),
        sequence(8, 'Queued', 'T_Slash', 30, [step('0..last')], (1,), on('start', branch('Rolling', 2, 0))),
        sequence(9, 'NoClip', 'T_Nothing', 30, [step('0..last')]),
        sequence(10, 'Broken', 'T_Idle', 20, [step('0..last')], (1,), on('start', do(MISSING))),
        sequence(11, 'Rolling', 'T_Slash', 30, [step('6..18')], (1,),
                 on('end', do('172980', 50, ['not', call('1741A0', 50)]), {'do': 'to_state', 'fn': '38A140', 'blend': -1, 'start': -1})),
        sequence(12, 'Own', 'T_Idle', 20, [step('0..last')], (1,), classes=['Twin']),
    ]


def states():
    def state(name, priority, mask, **code):
        return {'name': name, 'priority': priority, 'mask': mask, 'code': code}

    def yes_if(condition):
        return [{'do': 'return', 'val': condition}]
    guard = {'enter': [branch('Guard', 4, 0, ['not', call('1729B0', ['seq', 'Guard'])])], 'start': [do('174600')], 'exit': [do('1746A0')],
             'tick': [store('A0', call('177630', False)), do('1746F0', var('FC'), var('F0'), var('A0'), 0.0, 0.0, False)]}
    return [
        state('falling', 80, 2, canEnter=yes_if(['!=', var('1DB'), 0]), enter=[branch('Drop', 4, 0)]),
        state('stalking', 70, 16, canEnter=yes_if(['>', call('177FF0', ['button', 'STALK'], 0), 0]), **guard),
        state('running', 30, 8, canEnter=yes_if(['>=', var('10C'), 0.7]),
              enter=[branch('Run', 3, 0, ['not', ['or', call('1729B0', ['seq', 'Run']), call('1729B0', ['seq', 'AltRun'])]])]),
        state('idle', 10, 1, canEnter=yes_if(True), enter=[branch('Idle', 5, 0, ['not', call('1729B0', ['seq', 'Idle'])])]),
    ]


def rules():
    free = ['not', ['or', call('1741A0', 1), call('1741A0', 2)]]
    return [do('178BC0', 4), dict(do('38A0A0', False), **{'if': free}), dict(do('4'), **{'if': free}), dict(do('5'), **{'if': free})]


def program():
    made = sequences()

    def fighter(name, index, parent):
        return {'parent': parent, 'index': index, 'playable': True, 'init': [store('A0', -1), store('200', 0)],
                'slots': [[s['slot'], s['name'], s['func'], s['anim']] for s in made if name in s['classes']],
                'capes': {'4': 'T_Idle', '7': 'reverse', '8': 'T_Nothing'},
                'values': {'scale': 1.0, 'force': 500.0, 'forceMax': 1000.0, 'blades': 1, 'deflectRadius': 20.0, 'deflectHeight': 70.0,
                           'health': 1000.0, 'criticalLimit': 100.0, 'forceClass': 1, 'bodyRadius': 20.0, 'bodyHeight': 70.0},
                'subs': [{'from': 'Run', 'to': 'AltRun', 'if': call('1741A0', 50)}], 'states': states(), 'handlers': {'StateManager': rules()},
                'walls': [{'to': 'Drop', 'blend': 1, 'start': 0, 'low': True, 'high': True, 'angle': 180.0, 'arc': 180.0, 'minSpeed': 0.0,
                           'stateMask': 0, 'event': None, 'anyFlag': [[8], []]}],
                'counters': [{'window': 'High', 'to': 'Slash', 'chance': 0.25}], 'limbs': [{'bone': 'Fist', 'offset': '838', 'radius': 5.0}]}
    helper = {'name': 'CountSwing', 'args': [['more', 'int']], 'ret': 'bool', 'classes': BOTH, 'code': [
        store('200', ['+', var('200'), ['arg', 0]]), {'do': 'return', 'val': ['>', var('200'), 2]}]}
    layer = 'clip:text start:int unknown:int speed:float blend:int blendOut:int last:int on:bool layer:int'

    def described(name, kind, arguments, ret, pure):
        arguments = layer if arguments is None else arguments
        return {'name': name, 'class': kind, 'args': [word.split(':') for word in arguments.split()], 'ret': ret, 'pure': pure}
    return {
        'schema': 2, 'program': {'name': 'made up', 'md5': '00' * 16},
        'vars': {offset: dict({'type': kind, 'name': name}, **({'role': role} if role else {})) for offset, (kind, name, role) in VARS.items()},
        'functions': {address: described(*info) for address, info in FUNCTIONS.items()}, 'helpers': {'500000': helper}, 'sequences': made,
        'classes': {'Base': {'parent': None, 'index': 0, 'handlers': {}}, 'Tester': fighter('Tester', 1, 'Base'), 'Twin': fighter('Twin', 2, 'Base')},
        'objects': [{'type': 1, 'name': 'WAVE', 'kind': 'grows', 'radius': 5.0, 'endRadius': 50.0, 'seconds': 1.0, 'growSeconds': 0.5,
                     'speed': 0.0, 'attack': 'Slash'}]}


def tables():
    rows = [{'name': 'Slash', 'Damage': '50', 'Range': '0,100', 'Homing': '6,-1,0,45,30', 'Facing': 'front,90', 'PowerLvl': '1', 'Momentum': '10'},
            {'name': 'Smash', 'Damage': '90', 'SlayerPower': '200', 'RecoveryTime': '12', 'LengthMod': '2,4', 'Flags': 'nomercy'}]
    rule = {'Move': '7', 'Reaction': 'Rolling', 'Location': 'high,front', 'Tween': '2,3', 'Defender': 'Base'}
    react = {'section': 'all', 'moves': {'Slash': 7}, 'rules': [rule, {'Move': '-1', 'Reaction': 'NULL'}], 'default': {'Tween': '4', 'Skip': '1,2'}}
    body = {'section': 'body', 'moves': {}, 'rules': [{'Level': '1,2', 'Reaction': 'Queued'}], 'default': None}
    return {'attack': {'human': {'rows': rows[1:]}, 'tester': {'rows': rows[:1]}}, 'react': {'base': [react]}, 'body': {'base': [body]}}


def clips():
    walk = [(2.0 * tick, 0.0, 0.0) for tick in range(16)]
    lunge = [(min(tick, 20) * 1.5, 0.25 * tick, 0.5 * tick) for tick in range(30)]
    blade = dat.Track(dat.Track.BLADE, 0, 5, [(10.0, -5.0, 40.0, 40.0, -5.0, 45.0)] * 9, 1.5)
    place = dat.Track(dat.Track.PLACE, 'Palm', 0, [(8.0, 0.0, 30.0, 0.0)] * 30)
    made = [dat.Clip('T_Idle', 20), dat.Clip('T_Run', 16, walk, cues=[(4, 0, ''), (12, 1, '')]),
            dat.Clip('T_Slash', 30, lunge, [blade, place], [(5, 2, 'swing')]), dat.Clip('T_Cape', 30),
            dat.Clip('T_Slash_CK', 32), dat.Clip('T_Idle_CK', 24), dat.Clip('rv_T_Run_CK', 20)]
    return {clip.name.lower(): clip for clip in made}


def compiled():
    """(bytes, notes, records of each lump)"""
    return dat.compile_moves(program(), tables(), clips())


if __name__ == '__main__':
    with open(sys.argv[1], 'wb') as file:
        file.write(compiled()[0])
