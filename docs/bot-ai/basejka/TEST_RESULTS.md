# Shared BaseJKA / jka_jk2_1.02 saber layer: tests (2026-12-18)

The test bots are the user's roster characters, at skill 5 in the duels and skill 4 elsewhere, with both bots at
saber defence 3 (`bot_saberDefense 3`).
- **The new layer:** `bot_features 247458303`.
- **The old bots:** `381676031`, the old default plus an unused bit, so the automatic upgrade of the old default leaves
  them alone.

## Duels, 3 minutes, mp/duel1

| | Full hits | Blocks | Kills | Parries | Insta-counters (hits) | Counters at an opening | Lunges started (special hits) |
|---|---|---|---|---|---|---|---|
| BaseJKA, new layer | 89 | 33 | 9 | 19 | 13 (10) | 43 | 13 (12) |
| BaseJKA, old bots | 92 | 43 | 18 | - | - | - | - |
| jka_jk2_1.02, new layer | 156 | 54 | 15 | 38 | 21 (13) | 48 | 8 (5) |
| jka_jk2_1.02, old bots | 152 | 53 | 18 | - | - | - | - |

## 12-bot FFA, 4 minutes, mp/ffa3: 6 old bots against 6 new (bot_abTest 6)

| | Old bots: kills / deaths | New layer: kills / deaths | Ratio | Parries | Insta-counters (hits) | Counters at an opening |
|---|---|---|---|---|---|---|
| BaseJKA | 46 / 37 | 32 / 41 | 0.70 | 121 | 96 (51) | 142 |
| jka_jk2_1.02 | 43 / 37 | 34 / 40 | 0.79 | 107 | 57 (34) | 148 |

An A/A run with identical bots showed the second slot group at 0.84 of the first's kills, so the new layer is somewhat
below parity on kills. It fights more defensively:
- blocks, parries and insta-counters;
- no swings into a running chain;
- about 1,500 frames a duel of other layers' Force kept out of saber reach;
- about 190 jumps taken out of saber reach per FFA.

## Exclusion

Under JK2 1.02 (`g_jk2_102sabersystem 1`) with the layer's bit on, every counter of the layer was 0, and the JK2 layer
ran as before (r6_jk2_excl). The JK2 layer's function is byte-identical to before this work (checked after each
build), and no *_jk2.c file changed.

## Fixed during the tests

- The layer first read hits, blocks and parries from the JK2 1.02 statistics, which only that system keeps. It now reads
  them from health changes and the parry / bounce moves, which both configurations have.
- The back-hop out of a coming swing was dropped for JKA: the bot was hit anyway after half the hops (1.02: 15 %).

## Not working yet / not verified

- **Yellow flip and red DFA:** under BaseJKA they never started (2 of 28 started under jka_jk2_1.02). The JKA input
  sequence (jump, then forward + attack while rising) needs a frame trace.
- **Ripostes after a blocked swing:** rare (2-3 a match). JKA plays a visible bounce first, and the follow-up branch is
  not counted separately.
- **Saber locks:** none occurred in these runs (`g_saberLocking` is off under BaseJKA's defaults and rare under
  jka_jk2_1.02). The tapping is untested in a real lock.
- **Dual and staff:** the roster characters are single-saber, so the dual / staff tactics (style bias, low swings
  against dual) ran only against the occasional dual enemy.
