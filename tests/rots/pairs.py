"""Paired moves in the test program against the times recorded in the original game.

  python pairs.py DUEL_PROGRAM ROTS_DAT

DUEL_PROGRAM is duel.c, built as its head says. Every case is played by two fighters 60 units apart; the times are ticks
(60 a second) after the first line named. One tick more or less is allowed: the recordings show a move in the tick after it began.
"""
import re
import subprocess
import sys

PRESSES = ', '.join('%d fast' % tick for tick in range(155, 400, 7))
# name, classes, input of the first and of the second fighter, [(who, sequence or damage, ticks after the first line)]
CASES = [
    ('saber lock, nobody presses', 'Anakin Obiwan', '60 strong', '64 strong',
     [(1, 'SaberLock', 0), (0, 'SaberLock_React', 0), (1, 'SaberLockStrugRight', 60), (0, 'SaberLockStrugRight_React', 60),
      (1, 'SaberLockBreak_React', 142), (0, 'SaberLockBreak', 142)]),
    ('saber lock, the initiator presses and goes on with a fast attack', 'Anakin Obiwan', '60 strong', '64 strong, ' + PRESSES,
     [(1, 'SaberLockStrugRight', 0), (1, 'SaberLockStrugLeft', 38), (0, 'SaberLockStrugLeft_React', 38), (1, 'SaberLockBreak2', 120),
      (0, 'SaberLockBreak_React2', 120), (1, 'SaberLightGrapple2', 142), (0, 40, 202), (0, 40, 225), (0, 40, 246), (0, 80, 284),
      (0, 'R_OnFrontGetup', 356)]),
    ('block shunt', 'Anakin Obiwan', '62 stick 0, 64 stalk', '60 fast',
     [(0, 'BlockShunt_R_Alt', 0), (1, 'BlockShunt_React_R_Alt', 0)]),
    ('trap shunt', 'Anakin Obiwan', '60 strong', '68 stick 180, 70 stalk',
     [(1, 'TrapShunt_L', 0), (0, 'TrapShunt_React_L', 0), (0, 70, 75), (0, 'R3_Hit_Front', 78)]),
]
LATE = 2            # a blow is written down when both fighters have finished its tick


def happened(text):
    """[(tick, who, sequence or damage)]"""
    found = []
    for line in text.splitlines():
        start = re.match(r' *(\d+) +(\d+): (\S+) from frame', line)
        blow = re.match(r' *(\d+) +\d+ hits (\d+): .*damage ([\d.]+)', line)
        if start:
            found.append((int(start[1]), int(start[2]), start[3]))
        elif blow and float(blow[3]):
            found.append((int(blow[1]), int(blow[2]), float(blow[3])))
    return found


def main(program, data):
    wrong = 0
    for name, classes, first, second, expected in CASES:
        text = subprocess.run([program, data, 'play', *classes.split(), first, second], capture_output=True, text=True).stdout
        found = happened(text)
        begin = next((tick for tick, who, what in found if (who, what) == expected[0][:2]), None)
        problems = [] if begin is not None else ['%s never began' % expected[0][1]]
        for who, what, after in expected if begin is not None else []:
            times = [tick - begin for tick, *rest in found if rest == [who, what]]
            if not any(-1 <= time - after <= LATE for time in times):
                problems.append('%s of fighter %d after %d ticks: %s' % (what, who, after, times or 'never'))
        if not text.rstrip().endswith('0 wrong'):
            problems.append('the program found faults')
        print('%-66s %s' % (name, 'ok' if not problems else 'WRONG: ' + '; '.join(problems)))
        wrong += bool(problems)
    return 1 if wrong else 0


if __name__ == '__main__':
    sys.exit(main(*sys.argv[1:3]) if len(sys.argv) == 3 else __doc__)
