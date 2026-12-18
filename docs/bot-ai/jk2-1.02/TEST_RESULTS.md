# Test results (2026-12-18)

## Techniques in play (the measure the user asked for)

From the bot report of the final runs (all parts on, Manual Block off):

| Technique | Duel, 4 min | 12-bot FFA, 4 min |
|---|---|---|
| Swings with a chosen direction (W / W+D / W+A / D / A / S+D / S+A) | 173 (23/21/20/31/36/21/21) | 740 (68/106/114/123/124/98/107) |
| Opposite-pair chains | 89 | 712 |
| Late chains | 95 | 571 |
| Idle-block frames (view on his blade tip, 8 degrees down) | 2168 | 10372 |
| Counters at an opening | 70 | 315 |
| Insta-counters (attack as we block) | 1 | 15 |
| Double-hit frames (turning against the swing) | 10 | 70 |
| DBS: turned away for it / started / back-attack hits | 6 / 2 / 2 | 12 / 5 / 15 |
| Yellow flips started (of tried) | 2 (5) | 17 (43) |
| Blue lunges started (of tried) | 0 (14) | 22 (89) |
| Lunge / flip hits | 0 | 15 |
| Red DFAs started / landed (Bot_JK2Tactics) | 5 / 1 | 53 / 9 (4 kills) |
| Evades of unblockable swings (jumps back) | 33 (11) | 171 (94) |
| Forward slashes on a fallen enemy | 1 | 2 |
| Protect / rage when floored | 1 | 0 |
| Drain / pull / speed / absorb / protect | 14 / 4 / 2 / 0 / 0 | 17 / 14 / 20 / 1 / 2 |
| Circling at reach (turned back at walls) | 2052 frames (84) | 9861 frames (840) |
| Strafe jumps | 60 | 198 |
| Errors | 0 | 0 |

Manual Block on (`mb_on`): the layer held the button 79 times (556 frames), always releasing it after the threat.
Separation (`sep_jkajk2`): every counter of the layer 0 under the jka_jk2_1.02 profile.

## Not seen in the final runs

- Red ripostes aimed low: they need a red swing that is blocked; 1.02 rarely blocks red (not below defence 3,
  one in five at 3), so none happened in these runs.
- Adaptation (patient / varied): the thresholds (over 1.2 swing starts a second; over half our swings blocked) were
  not reached.

## Bugs found and fixed through the traces

- Crouch while moving rolls in 1.02: the lunge and the DBS now stop, crouch, then strike.
- The DBS turn-away was undone by the bot's own aim every other frame: the turn is held for the whole move.
- The yellow flip is jump pressed during an attack that began under 0.5 s ago (as the red DFA), not attack during a
  jump; and the flip phase was handled after the "own swing" branch, which swallowed it.
- The test server's saved config disabled most Force powers (`g_forcePowerDisable 163837` from an earlier test):
  the tests now set 0.

## Against today's bots (for information; the user asked to judge by technique, not kills)

24 bots, 12 + 12, 5 min, mp/ffa3. An A/A run (identical bots) showed the second slot group at 0.84 of the first's
kills, so only runs in both orders mean anything. With all parts on the layer lost clearly (0.71); with the
in-reach waiting off it was about even; the final set was not A/B-tested again after the techniques were added.

## Round 2 (blocking, ripostes, counters, adaptation, Force discipline)

4-minute duels on mp/duel1: "NicSithSidious Vanilla" against "Reborn", skill 5, JK2 1.02, Force on. 1.02 duels
vary a lot from run to run; each figure is one run.

| | Round 1 final | r2 first build | r2_duel8 | r2_duel9 | r2_ffa12 (12 bots) |
|---|---|---|---|---|---|
| Full hits / blocks | 35 / 2 | 34 / 4 | 35 / 17 | 36 / 9 | 201 / 36 |
| Parries / insta-counters (hits) | 2 / 1 | 4 / 4 (0) | 17 / 8 (4) | 9 / 7 (0) | 36 / 35 (7) |
| Ripostes (hits) | 0 | 9 (0) | 15 (2) | 5 (0) | 147 (7), 20 red low |
| First parry kept for a known riposter | - | 0 | 9 | 1 | 0 |
| His ripostes seen (model) | - | 0 | 15 | 6 | 39 |
| Other layers' Force kept out of saber reach (frames) | - | 2794 | 2546 | 2503 | 10236 |
| Pushes at a jumper / pulls after his swing | - | 6 / 7 | 6 / 6 | 5 / 4 | 28 / 15 |
| Kept at red's reach (frames) / probes held back against a punisher | - | 32 / 1 | 52 / 14 | 126 / 21 | 330 / 36 |
| Errors | 0 | 0 | 0 | 0 | 0 |

What still limits blocking: most hits still land while the victim's saber is busy:
- r2_duel9: 18 in a start, return or transition, 9 mid-swing;
- r2_ffa12: 115 and 46.

Many swings end without contact. 1.02 traces the blade once a server frame (sv_fps 20), so fast swings pass
through bodies; the guide's "double hit" exists for that reason. One of the two test characters has saber
defence 1 (the "bots by saber defence" figure). In 1.02 that gives a 0.9 facing requirement and no blocks
against red, so it blocks far less than a defence 3 character could.

### Both bots at saber defence 3 (`bot_saberDefense 3`, a test cvar; 0 = each character's own)

r2_def3c, 3-minute duel:
- 23 full hits and 4 blocks; 4 parries, 4 insta-counters (1 hit); 2 ripostes.
- Hits by the block check that said no: 16 with the saber busy (start, return, transition), 3 mid-swing,
  3 not in front, 1 holstered.

Defence 3 alone does not raise blocking much. What stops blocks is timing: the defender's saber is busy when
the blade arrives.

Low health (new, same run):
- 27 retreats (355 frames), 4 drains from outside reach, 0 heals;
- 66 frames of fighting on with no Force for healing.

### Busy-saber timing (round 3; both bots at defence 3, 3-minute duels)

Traced hits (r3_trace): most land while the victim is still in the return of an earlier swing, which usually
missed. The enemy's wind-up is visible 300-350 ms ahead. In 3 of the 18 hits both bots started a swing in the
same frame.

Changes:
- **Look-ahead:** the threat look-ahead along a running swing is 0.45 s (was 0.15 s).
- **Reach:** corrected to 80 units, 90 for red (was 95 / 105). Full hits were measured landing at 30-86 units,
  median 50, so probes, counters and late chains now start inside real reach.
- **Back-hop:** with the saber busy and his swing coming, the bot hops back and to a side, out of the blade's
  way (skill 3+).

| Run | Full hits | Blocks | Hops / hit anyway | Swings missed | Kills |
|---|---|---|---|---|---|
| r2_def3c (before) | 23 | 4 | - | 143 of 169 | 12 |
| r3_hop_a | 23 | 6 | 50 / 8 | 109 of 135 | 10 |
| r3_hop_b | 26 | 7 | 60 / 7 | 112 of 139 | 11 |
| r3_hop_c | 20 | 6 | 56 / 1 | 110 of 132 | 12 |

Most remaining hits are still "saber busy" (9-16 a run). The 1.02 return cannot be cut short or blocked from.

### Why swings miss (round 4; defence 3, 3-minute duels)

A per-swing trace recorded the closest the blade line came to the enemy's axis during each swing.
- Of 159 missed swings, 142 never brought the blade within 25 units, even against a ready enemy 30-70 units away.
- The blade's best samples reach 60-78 units from the swinger; the median sample passes far to the side.

1.02 tests the blade once a server frame, and a swing sweeps 30-45 degrees between two frames. At sv_fps 40
contact rose only from 21 % to 28 % of swings.

Tried and dropped:
- Turning against the swing from its start (yaw, and pitch for overheads): it moves the whole arc off him.
  Contact fell to 13-16 %. Back to the double hit, which only turns once the blade is in him.

Kept: a closer fighting distance, reach 65 (red 75) instead of 80 / 90.

| Run | Swings | Contact (hit or blocked) | Full hits | Blocks | Hops / hit anyway | Kills |
|---|---|---|---|---|---|---|
| r3_hop_a-c (reach 80) | 132-139 | 19-21 % | 20-26 | 6-7 | 50-60 / 1-8 | 10-12 |
| r4_r65_a | 75 | 32 % | 22 | 9 | 31 / 4 | 16 |
| r4_r65_b | 110 | 25 % | 25 | 11 | 38 / 4 | 13 |

Fewer swings that miss means fewer returns to be caught in, and blocks rise.
