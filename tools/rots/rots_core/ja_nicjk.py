"""Moves that Jedi Academy does not know and NicJK does: two stances, the guard of the block button, a saber attack, ledges.

NicJK's own humanoid is in its file japro-assets.pk3. Four of the names point there to frames of Jedi Academy; those get the
moves that this fighter has for them. The five for climbing a ledge are frames of the Open Jedi Project behind the ones of
Jedi Academy. They are taken from the user's own copy of the file; without it the fighter does not hold on to ledges.
"""
import glob
import os
import zipfile

import numpy as np

from . import ghoul2
from .common import FormatError

PACK = 'japro-assets.pk3'
HUMANOID = 'models/players/_humanoid/'
# name of NicJK: (move of Jedi Academy that has its frames, only its last picture)
ALIKE = {'BOTH_SABERTAVION_STANCE': ('BOTH_SABERFAST_STANCE', False), 'BOTH_SABERDESANN_STANCE': ('BOTH_STAND2', False),
         'BOTH_MANUALBLOCK_GUARD': ('BOTH_P1_S1_T_', True), 'BOTH_A1_SPECIAL_YODA': ('BOTH_A1_SPECIAL', False)}
LEDGES = ('BOTH_LEDGE_GRAB', 'BOTH_LEDGE_HOLD', 'BOTH_LEDGE_LEFT', 'BOTH_LEDGE_RIGHT', 'BOTH_LEDGE_MERCPULL')


def find(base_folder, given=None):
    """Path of the pack, or None. given: the pack or a folder with it, from the command line"""
    if given:
        path = os.path.join(given, PACK) if os.path.isdir(given) else given
        if not os.path.isfile(path):
            raise FormatError('%s: no %s there' % (given, PACK))
        return os.path.abspath(path)
    base_folder = os.path.abspath(base_folder)
    beside = os.path.dirname(base_folder)
    places = [os.path.join(base_folder, PACK)] + sorted(glob.glob(os.path.join(glob.escape(beside), '*', PACK)))
    places.sort(key=lambda path: 0 if os.path.basename(os.path.dirname(path)).lower() == 'nicjk' else 1)
    return next((path for path in places if os.path.isfile(path)), None)


class Ledges:
    """packed [frames, bones, 7] u16 of the climbing moves; moves {name: (first of these frames, count, loop, rate)}"""

    def __init__(self, packed, moves):
        self.packed, self.moves = packed, moves


def read(path, humanoid, read_animations):
    """The Ledges of a NicJK pack. humanoid: a ghoul2.SkeletonFile, Jedi Academy's own"""
    with zipfile.ZipFile(path) as pack:
        stored = {name.lower(): name for name in pack.namelist()}
        missing = [name for name in ('_humanoid.gla', 'animation.cfg') if HUMANOID + name not in stored]
        if missing:
            raise FormatError('%s: it has no %s' % (path, HUMANOID + missing[0]))
        lines = read_animations(pack.read(stored[HUMANOID + 'animation.cfg']).decode('latin1'))
        file = ghoul2.SkeletonFile.read(pack.read(stored[HUMANOID + '_humanoid.gla']))
    found = {name: lines[name] for name in LEDGES if name in lines}
    if file.names != humanoid.names or len(found) != len(LEDGES):
        raise FormatError('%s: its humanoid has no moves for ledges' % path)
    frames, moves = [], {}
    for name, (first, count, loop, rate) in found.items():
        if count < 1 or first + count > len(file.packed):
            raise FormatError('%s: %s lies outside of its frames' % (path, name))
        moves[name] = (sum(map(len, frames)), count, loop, rate)
        frames.append(file.packed[first:first + count])
    return Ledges(np.concatenate(frames), moves)
