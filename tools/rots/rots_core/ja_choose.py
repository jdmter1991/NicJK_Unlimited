"""Chooses which clip of the game every move of Jedi Academy takes, and why: writes profiles/ja_moves.json.

  python -m rots_core.ja_choose GAME JA_BASE [SET ...]        only for these fighters, the others stay as they are

Swings, their beginnings and ends, parries and what follows them are chosen by the measured way of the blade
(ja_match.py). The other moves are named in TABLE and OWN below; only their length, way and turn are measured.
The result belongs to the repository, so this is only needed after a change here.
"""
import json
import os
import re
import sys
from collections import namedtuple

import numpy as np

from . import ja, ja_map, ja_match, ja_rest, ja_root, native

QUARTERS = ('T__B_', '_L__R', '_R__L', 'TL_BR', 'BR_TL', 'TR_BL', 'BL_TR')      # the seven swings: from where to where
SLOWEST, QUICKEST = 1.7, 0.5    # a piece may be stretched or pressed so far to the length JA needs
LENGTHS = {'quickest': 1 / SLOWEST, 'slowest': 1 / QUICKEST}
FAR = 42.0                      # units: a piece whose blade is farther from JA's on average is no match
STEP = 20.0                     # units: a longer way during a swing counts against the piece
GESTURES = re.compile(r'BOTH_(PAIN|DEATH_LYING|MINDTRICK|CHOKE|FORCE_?(PUSH|PULL|GRIP|LIGHTNING|2HANDED|HEAL|RAGE|DRAIN|ABSORB|PROTECT))')       # they must not push the player
HELD = re.compile(r'BOTH_(FORCE_GETUP|VICTORY|SHOWOFF|\w*TAUNT)')      # the engine holds them without saying how far they are: no way can go with them
STROKES = re.compile(r'BOTH_([ABDT][1-5]_[TBLR_]+$|S[1-5]_S\d_[TBLR_]+$|R[1-5]_[TBLR_]+_S\d$)')      # one lightsaber: swings, wind-ups, ends, links
NEAR = 48.0                     # units: so far a body may step out of the player's box and come back
FAR_STROKES = 56.0              # the same for a fighter who has only the strokes that his set names
SIGNED = 0.55                   # factor on the distance of his strong strokes in the strong styles
FAR_UNIQUE = 90.0               # the same for the own strokes of a fighter with a way of his own ("unique" in ja_moves.json)
VARIED = 8.0                    # units that such a stroke may be farther away for each other one out of the same clip
NO_SWINGS = re.compile(r'atkdf|grapple|trip|kick|rndhse|valor_superpush|decaplunge|jumpslash|test')      # decaplunge: ends with the blade in somebody on the ground, jumpslash: a somersault
PLUNGE, UNDER = 0.8, 3.0        # a blade points at the floor from this on (1: straight down), and its tip is lower than this (units)
PLUNGED = 3                     # pictures of that make a piece a thrust into the ground, which no swing of Jedi Academy is
BLOCKS = re.compile(r'(alt)?block\d?_|blore|superdeflect')
HARD_BLOCKS = re.compile(r'blore2|block2')
DEFLECTED = re.compile(r'atkdf_')

# The game builds a combination out of an opener, a link and an ender (FO, FL, FE), each a clip of its own, in families:
# fast (F), fast after strong (SF), strong (S) and strong after strong (SS). Of strokes that are equally near to Jedi Academy's,
# a style takes the one of its family. style: (first choice, second choice)
FAST, MIXED, STRONG, HEAVY = r'j?f[ole]\d?', r'(rto)?sf[ole]\d?', r's[ole]\d?(_hit2|_new|_v\d)?', r'(rto)?ss[ole]\d?(_hit2)?'
SINGLE = r'(alt)?(left|right|back)fo(_alt|_reg)?|atg_[flrb]|gfe_\w*slash(_alt)?|gse_(alt)?(clearing|launcher)|(alt)?launcher'
GREAT = r'fury_\w+|focus_\w+|valor\w*|special\d|(alt)?gf|clear\w*'
FAMILIES = {1: (FAST, SINGLE), 2: (MIXED, FAST), 3: (HEAVY, STRONG), 4: (STRONG, GREAT), 5: (SINGLE, MIXED), 6: (STRONG + '|' + HEAVY, GREAT)}
OWN_FAMILY, NEXT_FAMILY, STRANGER = 0.96, 0.98, 1.05    # factors on the distance, for near ties only: what is nearest to Jedi Academy's move wins
LINK = 1.0                      # units that a stroke may be farther away if another one follows it in the same clip
BETWEEN = 1.0                   # seconds: so long may the way between the two be

# whose clips a fighter uses, the first ones preferred
PREFIXES = {
    'anakin': ['anakin', 'obi'], 'obi': ['obi', 'anakin'], 'obiold': ['oldobi', 'obiold', 'obi', 'anakin'], 'dooku': ['dooku', 'anakin', 'obi'],
    'mace': ['mace', 'anakin', 'dooku', 'obi'], 'cin': ['cin', 'obi', 'dooku', 'mace', 'anakin'], 'vader': ['vader', 'anakin', 'obi'],
    'serra': ['serra', 'obi', 'anakin'], 'yoda': ['yoda', 'anakin', 'obi'], 'grievous': ['grievous', 'gbguard', 'anakin', 'obi'],
    # the Jedi whom only the computer plays in the original: few clips of their own, all others are Anakin's and Obi-Wan's there too
    'knight': ['jedik', 'anakin', 'obi'], 'sentinel': ['jedis', 'jedik', 'anakin', 'obi'], 'padawan': ['jedip', 'jedik', 'serra', 'anakin', 'obi'],
    'brute': ['jedib', 'nbrute', 'anakin', 'obi'],
}
# clips that show the fighter himself; the others are borrowed
OWN_CLIPS = {name: tuple(clips[:2] if name in ('obiold', 'grievous', 'sentinel', 'padawan', 'brute') else clips[:1]) for name, clips in PREFIXES.items()}
TWO_BLADES = ('serra', 'grievous')
RUN, WALK, WALK_BACK, STRAFE = 230, 80, 80, 80   # units a second the feet should make; JA's own feet: 141, 37, 15, 25

GUARD = 'the guard of the original'
FALLING = 'the original falls like this until it lands'
# (names, clips without the fighter's name: the first one he has, options, why)
TABLE = [
    ('STAND2', 'nav_idle_combat nav_combatidle nav_idle', {'loop': True}, GUARD),
    ('SABERFAST_STANCE', 'nav_stalk_idle nav_stalkidle nav_altstalk_idle nav_combatidle', {'loop': True}, 'the stance from which he stalks his enemy, blade ready'),
    ('SABERSLOW_STANCE', 'nav_altidle nav_idlealt nav_idle_v2 nav_idle', {'loop': True}, 'the other guard, on the other foot'),
    ('WALK1', 'nav_walk nav_run', {'loop': True, 'steps': True, 'physics': True, 'pace': WALK}, 'the walk out of danger'),
    ('WALK2', 'nav_stalkf nav_altstalkf', {'loop': True, 'steps': True, 'physics': True, 'pace': WALK}, 'the walk in a fight'),
    ('WALKBACK1', 'nav_walk nav_run', {'loop': True, 'back': True, 'steps': True, 'physics': True, 'pace': WALK_BACK}, 'the walk played backwards; the game has no own clip'),
    ('WALKBACK2', 'nav_stalkf nav_altstalkf', {'loop': True, 'back': True, 'steps': True, 'physics': True, 'pace': WALK_BACK}, 'as the game does it: the fighting walk played backwards'),
    ('STRAFE_LEFT1', 'nav_stalkl nav_altstalkl', {'loop': True, 'steps': True, 'physics': True, 'pace': STRAFE}, 'the side step in a fight'),
    ('STRAFE_RIGHT1', 'nav_stalkl nav_altstalkl', {'loop': True, 'back': True, 'steps': True, 'physics': True, 'pace': STRAFE}, 'as the game does it: the step to the left played backwards'),
    ('RUN1 RUN2', 'nav_run nav_run_loop', {'loop': True, 'steps': True, 'physics': True, 'pace': RUN}, 'the run'),
    ('JUMP1 JUMPBACK1 JUMPLEFT1 JUMPRIGHT1', 'nav_jump_middle nav_jump_mid', {'from': 0, 'to': 24, 'physics': True}, 'the way up; the original has one jump for all directions'),
    ('INAIR1 INAIRBACK1 INAIRLEFT1 INAIRRIGHT1 FORCEINAIR1 FORCEINAIRBACK1 FORCEINAIRLEFT1 FORCEINAIRRIGHT1', 'nav_fall_loop', {'loop': True}, FALLING),
    ('LAND1 LANDBACK1 LANDLEFT1 LANDRIGHT1', 'nav_jump_out', {'from': 0, 'to': 16, 'physics': True}, 'the landing until the knees are bent; JA gives it a quarter of a second'),
    ('FORCEJUMP1', 'nav_jump_middle nav_jump_mid', {'physics': True}, 'the whole flight of a jump on the spot'),
    ('FORCEJUMPBACK1', 'nav_jump_back', {'from': 10, 'to': 62, 'physics': True, 'lifted': True}, 'the back flip away from the enemy; JA lifts the fighter'),
    ('FORCEJUMPLEFT1', 'nav_jump_left', {'from': 10, 'to': 62, 'physics': True, 'lifted': True}, 'the sideways flip; JA lifts the fighter'),
    ('FORCEJUMPRIGHT1', 'nav_jump_right', {'from': 10, 'to': 62, 'physics': True, 'lifted': True}, 'the sideways flip; JA lifts the fighter'),
    ('FORCELAND1 FORCELANDBACK1 FORCELANDLEFT1 FORCELANDRIGHT1', 'nav_jump_out', {'physics': True}, 'the whole landing'),
    ('FLIP_F', 'nav_rjump_middle nav_rjump_mid', {'from': 14, 'to': 50, 'physics': True, 'lifted': True}, 'the somersault of the running jump, one whole turn'),
    ('FLIP_B', 'nav_jump_back', {'from': 14, 'to': 56, 'physics': True, 'lifted': True}, 'the back flip in the air, one whole turn'),
    ('FLIP_BACK1 FLIP_BACK2 FLIP_BACK3', 'nav_jump_back', {'from': 10, 'to': 62, 'physics': True, 'lifted': True}, 'the back flip away from the enemy; JA lifts the fighter'),
    ('ARIAL_LEFT', 'nav_jump_left', {'from': 6, 'to': 80, 'physics': True, 'lifted': True}, 'the sideways flip; JA lifts the fighter'),
    ('ARIAL_RIGHT', 'nav_jump_right', {'from': 6, 'to': 80, 'physics': True, 'lifted': True}, 'the sideways flip; JA lifts the fighter'),
    ('CARTWHEEL_LEFT', 'nav_jump_left', {'from': 10, 'to': 66, 'physics': True, 'lifted': True}, 'the sideways flip; JA lifts the fighter'),
    ('CARTWHEEL_RIGHT', 'nav_jump_right', {'from': 10, 'to': 66, 'physics': True, 'lifted': True}, 'the sideways flip; JA lifts the fighter'),
    ('BUTTON_HOLD CONSOLE1', 'useconsole', {'from': 38, 'to': 80, 'loop': True}, 'types on a console'),
    ('FLIP_L', 'nav_jump_left', {'from': 14, 'to': 58, 'physics': True, 'lifted': True}, 'the flip to the left in the air'),
    ('FLIP_R', 'nav_jump_right', {'from': 14, 'to': 58, 'physics': True, 'lifted': True}, 'the flip to the right in the air'),
    ('PAIN1 PAIN5', 'hitre1_b hitre2_b', {}, 'a light hit from behind; JA: back'),
    ('PAIN2', 'hitre2_l_hi hitre1_l', {}, 'a hard hit from the left; JA: left shoulder, one of the two for fighters with a lightsaber'),
    ('PAIN3', 'hitre2_r_hi hitre1_r', {}, 'a hard hit from the right; JA: right shoulder, one of the two for fighters with a lightsaber'),
    ('PAIN4 PAIN6 PAIN8 PAIN17', 'hitre1_f hitre2_f', {}, 'a light hit from the front; JA: head, belly, chest'),
    ('PAIN7 PAIN9', 'hitre1_r', {}, 'a light hit from the right; JA: right arm'),
    ('PAIN10 PAIN15 PAIN16', 'hitre1_l', {}, 'a light hit from the left; JA: left arm'),
    ('KNOCKDOWN1', 'hitre4_vspin', {'physics': True}, 'thrown over backwards with a spin, ends on the back'),
    ('KNOCKDOWN2', 'hitre4_vspin_right', {'physics': True}, 'the same to the other side, ends on the back'),
    ('KNOCKDOWN3', 'kd_b_hitground_v1', {'physics': True}, 'struck from behind, ends on the front'),
    ('KNOCKDOWN4', 'kd_f_hitground_v1', {'physics': True}, 'the short fall on the back'),
    ('FORCE_GETUP_B1 FORCE_GETUP_B2 FORCE_GETUP_B3 FORCE_GETUP_B4 FORCE_GETUP_B5', 'nav_onback_flipup', {}, 'the jump from the back to the feet'),
    ('FORCE_GETUP_F1 FORCE_GETUP_F2', 'nav_onfront_flipup', {}, 'the jump from the front to the feet'),
    ('DEATH2 DEATH16', 'death_quick_b', {'dead': True}, 'the quick death of the original, falls on the back'),
    ('DEATH1', 'death death_fall death_quick_b', {'dead': True}, 'his own death'),
    ('DEATH3 DEATH7 DEATH13', 'death death_fall death_quick_b', {'dead': True}, 'his own death if the original has one for him, else the quick one; JA: falls backwards'),
    ('DEATH17 DEATH18 DEATH19', 'death death_fall', {'dead': True}, 'his own slow death; JA: sinks down'),
    ('DEATH4 DEATH5 DEATH15', 'kd_b_hitground_v1', {'dead': True}, 'falls forward; JA: struck in the back or the legs'),
    ('DEATH6', 'hitre4_vspin_right', {'dead': True}, 'falls with a spin; JA: struck on the right'),
    ('DEATH12', 'hitre4_vspin', {'dead': True}, 'falls with a spin; JA: struck on the left'),
    ('DEATH8 DEATH14', 'hitre4_hspin', {'dead': True}, 'whirled through the air; JA: spins high'),
    ('DEATH_LYING_UP', 'hitre3_onback', {}, 'struck while he lies on the back'),
    ('DEATH_LYING_DN', 'hitre3_onfront', {}, 'struck while he lies on the front'),
    ('FORCEPUSH', 'frc_push', {'from': 10, 'to': 50}, 'the hand shoots forward and holds; the legs stay with JA'),
    ('FORCEPULL', 'frc_grab_in', {'from': 10, 'to': 46}, 'reaches out and draws the hand back'),
    ('FORCEGRIP1', 'frc_grab_in', {'from': 0, 'to': 38}, 'reaches for the victim'),
    ('FORCEGRIP_HOLD', 'frc_grab_loop', {'loop': True}, 'holds the victim'),
    ('FORCEGRIP_RELEASE', 'frc_grab_throwf frc_grab_toss_f', {'from': 22, 'to': 48}, 'lets go after the throw'),
    ('FORCELIGHTNING', 'frc_push', {'from': 10, 'to': 62}, 'one stroke of lightning: hand out and back'),
    ('FORCELIGHTNING_START', 'frc_light_in dooku:frc_light_in', {'from': 18, 'to': 28}, 'raises the hand'),
    ('FORCELIGHTNING_HOLD', 'frc_light_loop dooku:frc_light_loop', {'loop': True}, 'the lightning flows'),
    ('FORCELIGHTNING_RELEASE', 'frc_light_out dooku:frc_light_out', {'from': 0, 'to': 24}, 'lowers the hand'),
    ('FORCE_2HANDEDLIGHTNING_START', 'frc_push_2hand_in', {'from': 38, 'to': 56}, 'both hands go up'),
    ('FORCE_2HANDEDLIGHTNING_HOLD', 'frc_push_2hand_loop', {'loop': True}, 'both hands stretched out'),
    ('FORCE_2HANDEDLIGHTNING_RELEASE', 'frc_push_2hand_out', {'from': 40, 'to': 84}, 'both hands go down'),
    ('FORCE_DRAIN_START', 'frc_light_in dooku:frc_light_in', {'from': 12, 'to': 28}, 'raises the hand; the original knows no drain, only the lightning'),
    ('FORCE_DRAIN_HOLD', 'frc_light_loop dooku:frc_light_loop', {'loop': True}, 'the hand of the lightning'),
    ('FORCE_DRAIN_RELEASE', 'frc_light_out dooku:frc_light_out', {}, 'lowers the hand'),
    ('CHOKE3', 'frc_grab_hitstruggle', {'loop': True}, 'struggles in the grip of the Force'),
    ('FORCEHEAL_START', 'frc_heal_loop', {'from': 0, 'to': 60}, 'the original heals standing'),
    ('FORCEHEAL_STOP FORCEHEAL_QUICK', 'frc_heal_out', {}, 'the end of the healing'),
    ('FORCE_RAGE', 'angry3', {}, 'the original lets its anger out'),
    ('SABERPULL', 'frc_saberthrow_loop', {'from': 0, 'to': 20}, 'the hand waits for the thrown lightsaber'),
    ('ENGAGETAUNT', 'angry2', {'from': 8, 'to': 76}, 'raises the blade against the enemy'),
    ('SHOWOFF_STRONG', 'angry', {'from': 6, 'to': 80}, 'shakes his fist'),
    ('SHOWOFF_MEDIUM', 'superdeflect', {'from': 0, 'to': 50}, 'whirls the blade before himself'),
    ('SHOWOFF_FAST', 'superdeflect_alt', {'from': 0, 'to': 50}, 'whirls the blade before himself'),
    ('VICTORY_FAST VICTORY_MEDIUM VICTORY_STRONG', 'outro', {}, 'the end of a won fight'),
    ('LUNGE2_B__T_', 'atk_launcher', {'from': 14, 'to': 62}, 'the rising cut that throws the enemy up'),
    ('STABDOWN STABDOWN_DUAL STABDOWN_STAFF', 'atk_gf', {'from': 0, 'to': 70, 'physics': True}, 'kneels down and drives the blade into the ground; it is there when JA counts the hit'),
    ('A2_STABBACK1', 'atk_backfo', {}, 'strikes at the enemy behind him'),
    ('ATTACK_BACK', 'atk_altbackfo', {}, 'strikes at the enemy behind him'),
    ('A7_KICK_F', 'atk_gfe_backkick obi:atk_gfe_backkick', {'from': 10, 'to': 52}, 'turns and kicks forward'),
    ('A7_KICK_S', 'blockshunt_atk_creskick anakin:blockshunt_atk_creskick', {}, 'the turning kick'),
    ('A7_KICK_BF', 'atk_gse_flipkick', {}, 'the kick out of a flip'),
    ('A1_SPECIAL', 'atk_clearing_360sweep', {}, 'cuts all around himself'),
]
# moves of single fighters, over TABLE. None keeps the frames of Jedi Academy.
OWN = {
    'anakin': [('A2_SPECIAL', 'atk_fury_clearing', {}, 'the fury that clears his surroundings'), ('A3_SPECIAL', 'atk_fury_whirlwind', {}, 'the whirlwind of his fury')],
    'obi': [('A2_SPECIAL', 'atk_focus_frcsweep', {}, 'cuts around and pushes all enemies away'), ('A3_SPECIAL', 'atk_sse3', {}, 'the high leap with the blow at its end'),
            ('FORCELEAP2_T__B_', 'atk_sse3', {'from': 26, 'to': 104, 'lifted': True}, 'the high leap with the blow at its end; its whole way is in rootmotion.cfg')],
    # the original's old Obi-Wan dies 20 units above the ground, for one place of its story
    'obiold': [('DEATH1 DEATH3 DEATH7 DEATH13', 'death_quick_b', {'dead': True}, 'the quick death of the original, falls on the back'),
               ('DEATH17 DEATH18 DEATH19', '', None, '')],
    'dooku': [('A2_SPECIAL', 'atk_focus_whirlwind', {}, 'his whirlwind'), ('A3_SPECIAL', 'atk_focus_groundblast', {}, 'his blow into the ground')],
    'mace': [('A3_SPECIAL', 'atk_ssl', {}, 'the longest of his strokes, with a leap'),
             ('FORCELEAP2_T__B_', 'atk_special1', {'lifted': True, 'physics': True}, 'his own leap attack; it hardly leaves the ground, so Jedi Academy makes the leap')],
    'chancellor': [('A1_SPECIAL', 'anakin:atk_fury_lunge', {}, 'the spinning leap with which he opens the fight in his office'),
                   ('A3_SPECIAL', 'dooku:atk_sse2', {}, 'the turn with the back to the enemy that ends his combos')],
    'cin': [('A2_SPECIAL', 'atk_valor_speedstrikes', {}, 'his row of quick strokes'), ('A3_SPECIAL', 'mace:atk_ssl', {}, 'the longest of his strokes, with a leap')],
    'vader': [('A2_SPECIAL', 'atk_valor', {}, 'his own great attack')],
    'serra': [('SABERDUAL_STANCE', 'nav_idle', {'loop': True}, GUARD), ('RUN_DUAL', 'nav_run', {'loop': True, 'steps': True, 'physics': True, 'pace': RUN}, 'the run'),
              ('WALK_DUAL', 'nav_stalkf', {'loop': True, 'steps': True, 'physics': True, 'pace': WALK}, 'the walk in a fight'),
              ('WALKBACK_DUAL', 'nav_stalkf', {'loop': True, 'back': True, 'steps': True, 'physics': True, 'pace': WALK_BACK}, 'as the game does it: the fighting walk played backwards'),
              ('A1_SPECIAL', 'atk_valor1', {}, 'her first great attack'), ('A2_SPECIAL', 'atk_valor2', {}, 'her second great attack, six turns'),
              ('A3_SPECIAL', 'atk_ssl2', {}, 'the longest of her strokes, with a leap'), ('VICTORY_DUAL', 'outro', {}, 'the end of a won fight'),
              ('DUAL_TAUNT', 'intro', {}, 'the beginning of a fight'), ('FORCELEAP2_T__B_', 'atk_se_v2', {'lifted': True}, 'leaps at the enemy; its whole way is in rootmotion.cfg'),
              ('JUMPATTACK6', 'atk_valor2', {'from': 0, 'to': 110, 'physics': True}, 'whirls through the air with both blades, as JA does it and at the same time'),
              ('SPINATTACK6', 'atk_valor1', {'physics': True}, 'her row of turning strokes'),
              ('ROLL_F', 'nav_dodgef', {}, 'the evasion of the original, a somersault'), ('ROLL_B', 'nav_dodgeb', {}, 'the evasion of the original, a back flip'),
              ('ROLL_L', 'nav_dodgel', {}, 'the evasion of the original, a turn in the air'), ('ROLL_R', 'nav_dodger', {}, 'the evasion of the original, a turn in the air')],
    'yoda': [('STAND2', 'nav_idle', {'loop': True}, 'his own guard'), ('SABERFAST_STANCE', 'nav_stalkidle', {'loop': True}, 'his own stance in a fight'),
             ('FORCEJUMP1', 'frc_jump', {'from': 0, 'to': 70, 'physics': True, 'lifted': True}, 'the start of his Force jump with its somersault; JA lifts him'),
             ('WALKBACK2', 'nav_stalkb', {'loop': True, 'steps': True, 'physics': True, 'pace': WALK_BACK * 1.5}, 'his own leap away'),
             ('WALK2', 'nav_stalkf', {'loop': True, 'steps': True, 'physics': True, 'pace': WALK * 1.5}, 'he fights in leaps; the flight stays in the bones'),
             ('STRAFE_LEFT1', 'nav_stalkl', {'loop': True, 'physics': True, 'pace': WALK * 1.5}, 'his own leap to the left'),
             ('STRAFE_RIGHT1', 'nav_stalkr', {'loop': True, 'physics': True, 'pace': WALK * 1.5}, 'his own leap to the right'),
             ('RUNBACK2', 'nav_stalkb', {'loop': True, 'steps': True, 'physics': True, 'pace': 180}, 'his own leap away'),
             ('ROLL_F', 'nav_dodgef', {}, 'his evasion: the leap keeps its height in the bones and its way in rootmotion.cfg'),
             ('ROLL_B', 'nav_dodgeb', {}, 'his evasion: the leap keeps its height in the bones and its way in rootmotion.cfg'),
             ('ROLL_L', 'nav_dodgel', {}, 'his evasion: the leap keeps its height in the bones and its way in rootmotion.cfg'),
             ('ROLL_R', 'nav_dodger', {}, 'his evasion: the leap keeps its height in the bones and its way in rootmotion.cfg'),
             ('SABERSLOW_STANCE', 'nav_idle', {'loop': True}, 'his own guard'), ('WALK1', 'nav_stalkf', {'loop': True, 'steps': True, 'physics': True, 'pace': WALK * 1.5}, 'he goes in leaps'),
             ('A1_SPECIAL', 'atk_so1', {}, 'the whole of his first spinning leap'), ('A2_SPECIAL', 'atk_so2', {}, 'the whole of his highest leap'),
             ('A3_SPECIAL', 'atk_so3', {}, 'the whole of his third spinning leap'), ('LUNGE2_B__T_', 'atk_fe', {}, 'his leap with the wide cut'),
             ('FLIP_B FLIP_BACK1 FLIP_BACK2 FLIP_BACK3 FORCEJUMPBACK1', 'nav_dodgeb', {'physics': True, 'lifted': True}, 'his own leap away'),
             ('FLIP_L FORCEJUMPLEFT1 ARIAL_LEFT CARTWHEEL_LEFT', 'nav_dodgel', {'physics': True, 'lifted': True}, 'his own leap to the left'),
             ('FLIP_R FORCEJUMPRIGHT1 ARIAL_RIGHT CARTWHEEL_RIGHT', 'nav_dodger', {'physics': True, 'lifted': True}, 'his own leap to the right'),
             ('FORCELEAP2_T__B_', 'atk_so2', {'lifted': True}, 'his highest leap at the enemy; its whole way is in rootmotion.cfg'),
             ('FLIP_F', 'frc_jump', {'from': 20, 'to': 70, 'physics': True, 'lifted': True}, 'the somersault of his Force jump'),
             ('PAIN1 PAIN5', 'hitre2_b', {}, 'a hit from behind; JA: back'), ('PAIN2 PAIN3 PAIN4 PAIN6 PAIN8 PAIN17', 'hitre2_f', {}, 'a hit from the front'),
             ('FORCEPUSH', 'frc_push', {'from': 0, 'to': 40}, 'the hand shoots forward and holds'), ('FORCE_RAGE', 'frc_blast', None, '')],
    'grievous': [('STAND1', 'nav_idle', {'loop': True}, 'stands upright without weapons'), ('SABERDUAL_STANCE', 'nav_combatidle', {'loop': True}, GUARD),
                 ('RUN_DUAL', 'nav_run', {'loop': True, 'steps': True, 'physics': True, 'pace': RUN}, 'the run'),
                 ('WALK_DUAL', 'nav_stalkf', {'loop': True, 'steps': True, 'physics': True, 'pace': WALK}, 'the walk in a fight'),
                 ('WALKBACK_DUAL', 'nav_stalkf', {'loop': True, 'back': True, 'steps': True, 'physics': True, 'pace': WALK_BACK}, 'as the game does it: the fighting walk played backwards'),
                 ('A1_SPECIAL', 'atk_sse', {}, 'the longest of his strokes'), ('A2_SPECIAL', 'chopper_fury', {}, 'the whirling blades'),
                 # falls and get-ups of people and of his guards put his long arms through the floor; JA's own do not. His own fall
                 # on hands and knees (hitre4_b) lasts 1533 ms with the get-up, JA needs 2800
                 ('KNOCKDOWN1 KNOCKDOWN2 KNOCKDOWN3 KNOCKDOWN4 GETUP1 GETUP2 GETUP3 GETUP4 DEATH4 DEATH5 DEATH6 DEATH12 DEATH15 DEATH_LYING_UP DEATH_LYING_DN', '', None, ''),
                 ('STABDOWN STABDOWN_DUAL STABDOWN_STAFF BUTTON_HOLD CONSOLE1 FLIP_BACK1 FLIP_BACK2 FLIP_BACK3 ARIAL_LEFT ARIAL_RIGHT CARTWHEEL_LEFT CARTWHEEL_RIGHT', '', None, ''),
                 ('SPINATTACK6', 'chopper_fury', {'from': 16, 'to': 132, 'physics': True}, 'the whirling blades'),
                 ('ROLL_F', 'nav_dodgef', {}, 'his own evasion, a long step'), ('ROLL_B', 'nav_dodgeb', {}, 'his own evasion, a back flip'),
                 ('ROLL_L', 'nav_dodgel', {}, 'his own evasion, a flip to the side'), ('ROLL_R', 'nav_dodger', {}, 'his own evasion, a flip to the side'),
                 ('FLIP_BACK1 FLIP_BACK2 FLIP_BACK3', 'nav_dodgeb', {'from': 10, 'to': 74, 'physics': True, 'lifted': True}, 'his own back flip'),
                 ('FORCE_GETUP_B1 FORCE_GETUP_B2 FORCE_GETUP_B3 FORCE_GETUP_B4 FORCE_GETUP_B5 FORCE_GETUP_F1 FORCE_GETUP_F2', '', None, ''),
                 ('DEATH2 DEATH16', 'death', {'dead': True}, 'his own death'), ('VICTORY_DUAL', 'outro', {}, 'the end of a won fight'),
                 ('FLIP_B', 'nav_dodgeb', {'from': 14, 'to': 70, 'physics': True, 'lifted': True}, 'his own back flip'), ('FORCEJUMPBACK1', 'nav_dodgeb', {'from': 10, 'to': 74, 'physics': True, 'lifted': True}, 'his own back flip'),
                 ('PAIN1 PAIN5', 'hitre1_b', {}, 'a light hit from behind; JA: back'), ('PAIN2 PAIN3', 'hitre2_f_hi', {}, 'a hard hit from the front'),
                 ('FLIP_L', 'gbguard:nav_jump_left', {'from': 14, 'to': 58, 'physics': True, 'lifted': True}, 'the flip of the guards, who are of his size'),
                 ('FLIP_R', 'gbguard:nav_jump_right', {'from': 14, 'to': 58, 'physics': True, 'lifted': True}, 'the flip of the guards, who are of his size')],
}

Track = namedtuple('Track', 'path ground air kind ticks hands feet upright')


def track(fighter, name):
    clip, feet = fighter.convert(name), []
    for side, _ in ja_rest.SIDES:
        points = fighter.rest.carry[side + 'talus'].places(fighter.mover.soles[side][0])
        foot = clip.final[:, fighter.humanoid.number[side + 'talus']]
        feet.append((foot[:, :, :3] @ points.T).swapaxes(1, 2) + foot[:, None, :, 3] + [0, 0, native.FLOOR])
    head, hips = (clip.final[:, bone, 2, :3] @ fighter.rest.joints[bone] + clip.final[:, bone, 2, 3] for bone in map(fighter.humanoid.number.get, ('cranium', 'pelvis')))
    length = np.linalg.norm(np.subtract(*(fighter.rest.joints[fighter.humanoid.number[bone]] for bone in ('cranium', 'pelvis'))))
    return Track(ja_match.path(fighter, clip.final), clip.ground, clip.air, clip.kind, clip.ticks, clip.hands, np.stack(feet, 1), (head - hips) / length)


def tracks(fighter, progress=print):
    """{clip: Track} of everything the fighter can do."""
    out = {}
    for name, path in sorted(fighter.paths.items()):
        if re.search(r'grapple\\|grappledroid|facialanim|_ck$', path + name):
            continue
        out[name] = track(fighter, name)
        fighter.convert(name).final = None
    progress('%s: %d clips' % (fighter.name, len(out)))
    return out


class Chooser:
    def __init__(self, name, tracks, stock, paths, size=1.0):
        """tracks: {clip: Track}    stock: animation.cfg of Jedi Academy    paths(names): {name: way of the blades there}
        size: of the fighter against a human, for the limit FAR"""
        self.name, self.tracks, self.stock, self.paths = name, tracks, stock, paths
        plan = ja.MOVES['sets'].get(name, {})
        self.like = plan.get('like', plan.get('base', name))
        self.strokes = plan.get('strokes')                                      # the clips of all his strokes, if he takes no others
        self.unique = ja.MOVES['sets'].get(name, {}).get('unique', False)      # his own strokes, however far from JA's
        self.few = plan.get('few', False)                                       # few strokes of his own: these come first in all styles
        self.strong = plan.get('strong', ())                                    # those that Jedi Academy's strong styles prefer
        self.fixed = plan.get('fixed', {})                                      # {swing: the only clip for it}
        self.moves, self.used, self.notes = {}, set(), []
        self.far = (FAR_STROKES if self.strokes else FAR) * max(size, 1)
        self.plunged = {}                              # {clip: how many pictures up to each one hold a blade in the floor}

    def seconds(self, name):
        _, count, _, rate = self.stock[name]
        return count / abs(rate)

    def preferred(self, clip, first, last):
        """Clips made for this fighter come first, and pieces that stay where they are: JA moves the player itself."""
        prefixes = PREFIXES[self.like]
        at = prefixes.index(clip.split('_')[0]) if clip.split('_')[0] in prefixes else len(prefixes)
        ground = self.tracks[clip].ground[:, :2]
        travel = np.linalg.norm(ground[last] - ground[first], axis=1)
        return (1 + 0.02 * min(at, 3)) * (1 + np.maximum(travel - STEP, 0) / 40)

    def plunges(self, clip, first, last, pictures=PLUNGED):
        """Whether a blade stands with its point in the floor in the pictures from first to last (arrays or numbers)"""
        if clip not in self.plunged:
            track = self.tracks[clip]
            down = np.zeros(len(track.path), bool)
            for at in ['rl'.index(hand) * 6 for hand in track.hands]:
                line = track.path[:, at + 5]
                down |= (line < -PLUNGE) & (track.path[:, at + 2] + ja_match.BLADE * line < UNDER)
            self.plunged[clip] = np.concatenate([[0], np.cumsum(down)])
        return self.plunged[clip][np.asarray(last) + 1] - self.plunged[clip][np.asarray(first)] >= pictures

    # ------------------------------------------------------------------------------------------- by the way of the blade
    def grounded(self, pattern, exclude=None, both=False):
        """{clip: way of the blades without the height of the flight}"""
        out = {}
        for clip, track in self.tracks.items():
            if pattern.search(clip) and not (exclude and exclude.search(clip)) and set('rl' if both else 'r') <= set(track.hands):
                out[clip] = track.path - track.air[:, None] * np.array([0, 0, 1, 0, 0, 0] * 2 + [0, 0, 1] * len(ja_match.JOINTS))
        return out

    def entry(self, found, name, why):
        first, last = 2 * found.first, 2 * (found.first + found.count - 1)
        out = {'clip': found.clip, 'from': first, 'to': last, **self.stays(name, found.clip, first, last)}
        out['why'] = '%s: blade %.0f u%s from JA\'s, %.0f ms for %.0f' % (
            why, found.away, ' and %.0f degrees' % found.turned if found.turned else '', 1000 * found.seconds, 1000 * self.seconds(name))
        return out

    def stays(self, name, clip, first, last):
        """What an entry says about the way of a stroke. Jedi Academy leaves the player where he stands. The way in
        rootmotion.cfg takes him along where it is a real lunge or where his feet hold better with it than without. A
        blocked blow (P, K, H, V) is no lunge. No stroke lifts him: a flight stays in the bones."""
        if self.unique and re.match('BOTH_[ASRT]', name):
            return {}                                  # his leaps go as far as they went
        whole = self.tracks[clip]
        way, feet = ja_root.from_start(whole.ground[first // 2:last // 2 + 1]), whole.feet[first // 2:last // 2 + 1]
        far = np.linalg.norm(way[:, :2], axis=1).max()
        if far >= ja_root.RETURNS and re.match('BOTH_[ASRT]', name) or far >= ja_root.SHOWS and ja_root.slip(feet, way) < ja_root.slip(feet):
            return {}
        return {'physics': True}

    def swings(self, style, hands):
        clips = self.grounded(re.compile('_atk_|chopper|dash_attack'), NO_SWINGS, both=len(hands) > 1)
        if self.strokes:
            clips = {clip: path for clip, path in clips.items() if clip in self.strokes}
        if self.unique:
            clips = {clip: path for clip, path in clips.items() if clip.split('_')[0] in OWN_CLIPS[self.like]}
        names = ['BOTH_A%d_%s' % (style, quarters) for quarters in QUARTERS]
        ways, lists = self.paths(names), {}
        for name, quarters in zip(names, QUARTERS):
            only = self.fixed.get(name)
            among = {only: clips[only]} if only else clips
            lists[quarters] = [found for found in ja_match.search(ways[name], self.seconds(name), among, hands, prefer=self.leaping(name) if self.unique else self.of_family(style), **LENGTHS)
                               if only or found.away <= (FAR_UNIQUE if self.unique else self.far)][:12]
            if not lists[quarters]:
                self.notes.append('%s keeps its frames' % name)
        for quarters, best in self.phrased(lists).items():
            name = 'BOTH_A%d_%s' % (style, quarters)
            self.moves[name] = self.entry(best, name, 'nearest swing')
            self.around(style, quarters, best)
        self.linked(style)

    def of_family(self, style):
        families = [re.compile(r'_atk_(%s)$' % family) for family in FAMILIES[style]]

        def prefer(clip, first, last):
            family = OWN_FAMILY if families[0].search(clip) else NEXT_FAMILY if families[1].search(clip) else 1
            own = 1 if clip.split('_')[0] in OWN_CLIPS[self.like] else STRANGER
            own *= SIGNED if style in (3, 4) and clip in self.strong or self.few and own == 1 else 1
            return self.preferred(clip, first, last) * family * own * np.where(self.plunges(clip, first, last), 1e4, 1)
        return prefer

    def leaping(self, name):
        """For a fighter who strikes in leaps: pieces that show as much of the flight as possible, with room for the take-off before them."""
        most = self.seconds(name) / QUICKEST * 30

        def prefer(clip, first, last):
            air = self.tracks[clip].air
            peak = np.array([air[a:b + 1].max() for a, b in zip(first, last)]) / max(0.7 * air.max(), 1)
            return (2 - np.minimum(peak, 1)) * (1.4 - 0.4 * np.minimum((last - first) / most, 1)) * np.where(first < 4, 1.3, 1) * np.where(self.plunges(clip, first, last), 1e4, 1)
        return prefer

    @staticmethod
    def follows(one, other):
        return one.clip == other.clip and 0 <= other.first - one.first - one.count + 1 <= BETWEEN * 30

    def phrased(self, lists):
        """One piece for every quarter: near to Jedi Academy's stroke, and as many as possible follow each other in a clip."""
        lists = {quarters: found for quarters, found in lists.items() if found}
        taken = {quarters: found[0] for quarters, found in lists.items()}

        def cost(quarters, piece):
            others = [other for name, other in taken.items() if name != quarters]
            links = sum(self.follows(piece, other) or self.follows(other, piece) for other in others)
            same = sum(piece.clip == other.clip and abs(piece.first - other.first) < 4 for other in others)      # the same stroke twice
            again = VARIED * sum(piece.clip == other.clip for other in others) if self.unique else 0
            return piece.cost - LINK * min(links, 2) + 2 * LINK * same + again
        for _ in range(8):
            before = dict(taken)
            for quarters, found in lists.items():
                taken[quarters] = min(found, key=lambda piece: cost(quarters, piece))
            if taken == before:
                break
        self.taken = taken
        return taken

    def linked(self, style):
        """Jedi Academy's way from the end of a stroke to the start of the next: what the clip itself does there."""
        for one, before in self.taken.items():
            for other, after in self.taken.items():
                name = 'BOTH_T%d_%s_%s' % (style, one[3:], other[:2])
                if one == other or name not in self.stock or not self.follows(before, after):
                    continue
                first, last = 2 * (before.first + before.count - 1), 2 * after.first
                factor = self.seconds(name) * 60 / max(last - first, 1)
                if last - first >= 4 and QUICKEST <= factor <= SLOWEST and not self.plunges(before.clip, first // 2, last // 2):
                    self.moves[name] = dict(clip=before.clip, **{'from': first, 'to': last}, **self.stays(name, before.clip, first, last),
                                            why='what the clip does between the swings %s and %s' % (one, other))

    def around(self, style, quarters, swing):
        """The pieces of the clip before and after the swing: wind-up, start and end pose, return."""
        own = 1 if style < 6 else style
        start, end = quarters[:2], quarters[3:]
        first, last = 2 * swing.first, 2 * (swing.first + swing.count - 1)
        before, after = (1 / QUICKEST, 1 / QUICKEST) if self.unique else (1.4, 1.5)      # a leap from the ground to the ground, if it fits
        for name, at in (('BOTH_B%d_%s___' % (style, start), first), ('BOTH_D%d_%s___' % (style, end), last - 2)):
            if name in self.stock and self.tracks[swing.clip].upright[at // 2:at // 2 + 2].min() > 0.3:     # not head over heels
                # Jedi Academy plays the start poses backwards, out of the stroke
                back = {'back': True} if self.stock[name][3] < 0 else {}
                self.moves.setdefault(name, dict(clip=swing.clip, **{'from': at, 'to': at + 2}, **back, why='the %s of the swing %s' % ('start' if at == first else 'end', quarters)))
        for name, at, to in (('BOTH_S%d_S%d_%s' % (style, own, start), max(first - self.ticks('BOTH_S%d_S%d_%s' % (style, own, start), before), 0), first),
                             ('BOTH_R%d_%s_S%d' % (style, end, own), last, min(last + self.ticks('BOTH_R%d_%s_S%d' % (style, end, own), after), 2 * len(self.tracks[swing.clip].path) - 2))):
            if name in self.stock and to - at >= max(4, 60 * self.seconds(name) / SLOWEST / 1.3) and not self.plunges(swing.clip, at // 2, to // 2, 2):
                self.moves[name] = dict(clip=swing.clip, **{'from': at, 'to': to}, **self.stays(name, swing.clip, at, to), why='what the clip does %s the swing %s' % ('before' if to == first else 'after', quarters))

    def ticks(self, name, factor):
        return 2 * int(30 * factor * self.seconds(name)) if name in self.stock else 0

    def answers(self, style, hands):
        """Parries, broken parries, knock-aways and strokes that were turned away."""
        both = len(hands) > 1
        blocks, hard = self.grounded(BLOCKS, both=both), self.grounded(HARD_BLOCKS, both=both)
        deflected = self.grounded(DEFLECTED, both=both)
        for kind, clips, why in (('P', blocks, 'nearest hold of a block'), ('K', blocks, 'nearest block'), ('H', hard, 'nearest reaction to a hard block'), ('V', deflected, 'nearest stroke that is turned away')):
            pattern = r'BOTH_V%d_.._S%d$' % (style, style) if kind == 'V' else r'BOTH_%s%d_S%d_..$' % (kind, style, style)
            names = [name for name in self.stock if re.match(pattern, name)]
            ways = self.paths(names)
            for name in names:
                found = ja_match.search(ways[name], self.seconds(name), clips, hands, strike=False, prefer=self.preferred, **LENGTHS)
                if found and found[0].away <= self.far:
                    self.moves[name] = self.entry(found[0], name, why)
                else:
                    self.notes.append('%s keeps its frames, nearest: %s' % (name, '%s %.0f u' % (found[0].clip, found[0].away) if found else 'none'))

    # ------------------------------------------------------------------------------------------------------- by the table
    def clip(self, words, his=False):
        """The first clip of the list that the fighter has; "name:clip" asks for the clip of another fighter.
        his: every name is looked for among his own clips before others are asked. How he stands and goes is what one knows him by."""
        if his:
            own = [name for word in words.split() for prefix in PREFIXES[self.like] for name in ['%s_%s' % (prefix, word)]
                   if prefix in OWN_CLIPS[self.like] and name in self.tracks]
            if own:
                return own[0]
        for word in words.split():
            for prefix in [word.split(':')[0]] if ':' in word else PREFIXES[self.like]:
                name = '%s_%s' % (prefix, word.split(':')[-1])
                if name in self.tracks:
                    return name
        return None

    def table(self, rows):
        for names, words, options, why in rows:
            clip = self.clip(words, bool(options and options.get('loop')))
            for name in ('BOTH_' + short for short in names.split()):
                if options is None or clip is None:
                    if options is None:
                        self.moves.pop(name, None), self.moves.pop(name.replace('DEATH', 'DEAD'), None)
                    else:
                        self.notes.append('%s: no clip of %s' % (name, words))
                    continue
                self.named(name, clip, dict(options), why)

    def named(self, name, clip, options, why):
        track = self.tracks[clip]
        last = 2 * (len(track.path) - 1)
        out = {'clip': clip}
        pace, dead = options.pop('pace', None), options.pop('dead', None)
        if options.get('to', 0) > last:
            options['to'] = last
        out.update(options)
        if track.kind in ('controller', 'hybrid'):
            far = np.linalg.norm(track.ground[:, :2], axis=1).max()
            if dead:
                out['way'] = 'turn'
            elif GESTURES.match(name) or HELD.match(name) and far <= NEAR:
                out['way'] = 'home'
            elif HELD.match(name):
                out['physics'] = True
        if pace:
            speed = np.linalg.norm(track.ground[-1, :2]) / ((len(track.ground) - 1) / 30)
            out['speed'] = round(float(np.clip(pace / speed, 0.7, 1.35)), 2)
            why += '; the feet make %.0f u/s' % (out['speed'] * speed)
        elif not out.get('loop') and not dead and name in self.stock:
            piece = (options.get('to', last) - options.get('from', 0)) / 60
            factor = self.seconds(name) / piece
            if not QUICKEST <= factor <= (1 / QUICKEST if self.unique else SLOWEST):
                self.moves.pop(name, None)
                self.notes.append('%s keeps its frames: %s lasts %.0f ms, JA needs %.0f' % (name, clip, 1000 * piece, 1000 * self.seconds(name)))
                return
            why += '; %.0f ms for %.0f' % (1000 * piece, 1000 * self.seconds(name))
        out['why'] = why
        self.moves[name] = out
        if dead:
            self.moves[name.replace('DEATH', 'DEAD')] = {'clip': clip, 'from': last, 'to': last, **{key: out[key] for key in out if key == 'way'}, 'why': 'how he lies then'}

    def own(self):
        """The rows of the fighter. What only his own body cannot do stays allowed for people."""
        return [row for row in OWN.get(self.like, []) if self.like == self.name or row[2] is not None]

    def strokes_only(self):
        """For a set with a base: strokes and what belongs to them. A stroke without a match keeps the frames of Jedi Academy."""
        for style in (1, 2, 3, 4, 5):
            self.swings(style, (0,))
        self.table([row for row in OWN.get(self.name, [])])
        return {name: self.moves.get(name) for name in sorted({*self.moves, *(name for name in self.stock if STROKES.match(name))})}

    def choose(self):
        for style in (1, 2, 3, 4, 5):
            self.swings(style, (0,))
        self.answers(1, (0,))
        if self.like in TWO_BLADES:
            self.swings(6, (0, 1))
            self.answers(6, (0, 1))
        self.table(TABLE)
        self.table(self.own())
        return {name: self.moves[name] for name in sorted(self.moves)}


def written(sets):
    """The text of ja_moves.json, one move in a line."""
    out = []
    for name, plan in sets.items():
        head = ', '.join('%s: %s' % (json.dumps(key), json.dumps(value)) for key, value in plan.items() if key != 'moves')
        moves = ',\n'.join('   %s: %s' % (json.dumps(move), json.dumps(entry)) for move, entry in plan['moves'].items())
        out.append('  %s: {%s, "moves": {\n%s\n  }}' % (json.dumps(name), head, moves))
    return '{\n "sets": {\n%s\n }\n}\n' % ',\n'.join(out)


def stock_paths(fighter, stock):
    def paths(names):
        out = {}
        for name in names:
            first, count, _, rate = stock[name]
            way = ja_match.path(fighter, fighter.unpacked(fighter.stock(np.arange(first, first + count))))
            out[name] = way[::-1] if rate < 0 else way
        return out
    return paths


def size(fighter):
    head = fighter.humanoid.number['cranium']
    return (fighter.rest.joints[head][2] + 24) / (fighter.humanoid.joint('cranium')[2] + 24)


def _raw(name):
    """A set as it stands in the file, without what its base adds."""
    return ja_map.packaged('ja_moves.json')['sets'][name]


def main(game_folder, base_folder, *names):
    from .game import Game
    with Game(game_folder, os.environ.get('ROTS_CACHE')) as game:
        base = ja.JaBase(base_folder)
        stock, humanoid, sets = ja.read_animations(base.text(ja.HUMANOID + 'animation.cfg')), base.humanoid(), ja.MOVES['sets']
        for name in names or sets:
            plan, fighter = sets[name], ja.Fighter(game, base, name, humanoid)
            chooser = Chooser(name, tracks(fighter), stock, stock_paths(fighter, stock), size(fighter))
            if 'base' in plan:                          # only what differs from the base goes into the file
                if not chooser.strokes:
                    continue
                kept = {move: entry for move, entry in _raw(name)['moves'].items() if not STROKES.match(move)}
                plan['moves'] = dict(sorted({**kept, **chooser.strokes_only()}.items()))
            else:
                plan['moves'] = chooser.choose()
            for other, one in sets.items():
                if 'base' in one and other != name:
                    one['moves'] = _raw(other)['moves']
            print('\n'.join(['%s: %d moves' % (name, len(plan['moves']))] + ['  ' + note for note in chooser.notes]))
    with open(os.path.join(os.path.dirname(__file__), 'profiles', 'ja_moves.json'), 'w', encoding='utf-8', newline='\n') as f:
        f.write(written(sets))


if __name__ == '__main__':
    main(*sys.argv[1:])
