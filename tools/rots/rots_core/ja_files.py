"""The small files of a body on Jedi Academy's skeleton: as a computer-controlled character and as a bot.

They have names of their own (rots_yoda_ja, "JA Yoda"), so they stand beside those of the fighters on the original skeletons
(rots_yoda, "ROTS Yoda") without touching them. These characters fight by Jedi Academy's rules, so they get what its own
masters of the saber have: saber styles, Force powers, health."""
from . import native

HEALTH = 300                                           # like Alora and Tavion
LIGHT = 'HEAL TELEPATHY PROTECT ABSORB SEE'.split()
DARK = 'GRIP LIGHTNING RAGE DRAIN'.split()
BOTH = 'LEVITATION SPEED PUSH PULL SABERTHROW SABER_DEFENSE SABER_OFFENSE'.split()
SITH = {'dooku', 'darthvader', 'grievous', 'palpatine_grey'}
NO_FORCE = {'grievous'}                                # he knows no Force powers; the saber and his leaps are his
STYLES = {'dooku': (4, 5), 'darthvader': (3, 4), 'yoda': (1, 2), 'mace': (3, 2), 'palpatine_grey': (5, 1)}       # single blades; the others: 2, 1, 3


def model_name(body):
    return 'rots_%s_ja' % body


def npc_file(body, box=1):
    """An enemy of the players, and with "_ally" a friend. box: height of his box for people's ("box" in ja_moves.json); a
    player gets it from modelscale.cfg, a computer-controlled character from here. Rounded as G_ModelBoxHeights does."""
    info, name, dark = native.BODIES[body], model_name(body), body in SITH
    sabers = [native.hilt_name(hilt) + '_' + colour for hilt, colour in info.hilts[:2]]
    level = {power: 3 for power in BOTH + (DARK if dark else LIGHT)}
    if body in NO_FORCE:
        level = {power: 3 for power in ('LEVITATION', 'SABER_DEFENSE', 'SABER_OFFENSE')}
    styles = STYLES.get(body, (2, 1, 3)) if len(sabers) == 1 else ()
    entries = []
    for ending, team, enemy, kind in (('', 'TEAM_ENEMY', 'TEAM_PLAYER', 'CLASS_REBORN'), ('_ally', 'TEAM_PLAYER', 'TEAM_ENEMY', 'CLASS_JEDI')):
        lines = ['playerModel\t' + name, 'fullName\t"%s"' % info.title, 'weapon\t\tWP_SABER']
        lines += ['saber%s\t\t%s' % ('2' if i else '', saber) for i, saber in enumerate(sabers)] + ['saberStyle\t%d' % style for style in styles]
        lines += ['FP_%s\t%d' % (power, level.get(power, 0)) for power in LIGHT + DARK + BOTH]
        lines += ['rank\t\tcaptain', 'reactions\t3', 'aim\t\t3', 'move\t\t5', 'aggression\t3', 'evasion\t\t5', 'intelligence\t5', 'hfov\t\t160', 'vfov\t\t160',
                  'playerTeam\t' + team, 'enemyTeam\t' + enemy, 'class\t\t' + kind, 'yawSpeed\t120', 'walkSpeed\t55', 'runSpeed\t200', 'health\t\t%d' % HEALTH]
        lines += ['height\t\t%d' % (64 * box + .5), 'crouchheight\t%d' % max(40 * box + .5, 24)] * (box != 1)
        lines += ['sex\t\tfemale'] * (body == 'serra') + ['%s\t%s' % (key, info.voice) for key in ('snd\t', 'sndcombat', 'sndjedi')]
        entries.append('%s%s\n{\n\t%s\n}\n' % (name, ending, '\n\t'.join(lines)))
    return '// written by tools/rots of NicJK: npc spawn %s\n\n%s' % (name, '\n'.join(entries))


def bot_file(body):
    info = native.BODIES[body]
    return native.bot_text(model_name(body), info.title, info.hilts, 'JA')


def write_all(body, write, box=1):
    write('ext_data/npcs/%s.npc' % model_name(body), npc_file(body, box).encode())
    write('scripts/%s.bot' % model_name(body), bot_file(body).encode())
