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

- **Yellow flip and red DFA:** traced and partly fixed. Four input problems were found and fixed in the layer:
  - forward + jump on the ground is JKA's forward-flip jump;
  - jump held + forward in the air is the forward flip (BOTH_FLIP_F);
  - a grip held by another layer kept the saber from swinging (Force inputs are now cleared during the bot's own
    specials);
  - the attack came a frame too late, 50 units up. Jump, forward and attack now go in one command, so the attack is
    chosen while rising and under 32 units.

  The movement code now gets the attack with every listed condition met (rising, under 32 above the ground, Force
  enough, no special jump), but the flip move is still never set (no PM_SetSaberMove call for it). What rejects it
  after the choice was not found; it needs a debugger session in bg_saber.c. Lunges work (12-40 a match).
  Narrowed further (r10_chain):
  - the attack chain count is 0 at every attempt, so the yellow chain limit is not the cause;
  - on the first airborne frame the attack produces no move at all (the saber stays in ready and only the plain
    200 ms weapon delay is set);
  - so PM_SaberAttackForMovement returns LS_NONE in this case, and the caller falls back to ready.

  Fixed 2026-12-19 (r12_air / r13): the bot pressed attack on the ground together with jump. That started an
  ordinary overhead swing on the ground, and its wind-up kept the saber busy through the whole jump, so no attack
  could be chosen while rising. The bot now presses only jump + forward on the ground and attacks from the first
  airborne frame. Whenever the attack falls while still rising fast (vz 280-400), the game picks the special:
  - r13_jka (BaseJKA, 3 min, 12 bots): 1 yellow flip stab, 1 red DFA;
  - r13_jkajk2 (jka_jk2_1.02): 4 red DFAs.
  No engine change was needed; the flip conditions in bg_saber.c work as written.
  The decision frame itself still pressed attack on the ground; it now presses only jump + forward in the JKA order
  (the 1.02 red DFA order under ST_JK2RDFA keeps attack first). r14, 3 min, 12 bots each:
  - BaseJKA: flips / DFAs tried 5, started 3 (r13: 4 tried, 2 started);
  - jka_jk2_1.02: tried 38, started 18 (r13: 11 tried, 2 started).
  BaseJKA bots now try the flip / DFA more (user, 2026-12-19): a wider band (yellow 90-220, red 95-200), facing
  0.85 instead of 0.92, red without the blocker read, allowed while his saber is at work (only a swing that lands
  before ours keeps it back), every 2-4 s instead of 3.5-6 s. jka_jk2_1.02 keeps the earlier rule.
  - r15 / r20 (3 min, 12 bots, BaseJKA): tried 19 / 14, started 4 / 5 (r14: 5 tried, 3 started).
  - The bot's start counter samples the move at bot frames and misses some: a game-side checkpoint (r19, 2 min)
    showed 15 yellow flips, 4 red DFAs and 3 dual / staff jump attacks chosen while the counter said 11.
- **Ripostes after a blocked swing:** rare (2-3 a match). JKA plays a visible bounce first, and the follow-up branch is
  not counted separately.
- **Saber locks:** none occurred in these runs (`g_saberLocking` is off under BaseJKA's defaults and rare under
  jka_jk2_1.02). The tapping is untested in a real lock.
- **Dual and staff:** the roster characters are single-saber, so the dual / staff tactics (style bias, low swings
  against dual) ran only against the occasional dual enemy.

## Saber trails in big fights (the user's report: cg_SFXSabers 3, about 20 bots on screen, naboo_streets)

Measured with `fx_debug`, 20 bots on naboo_streets, `cg_SFXSabers 3`, a wide third-person view:
- up to **1,678 active effects at once**;
- the old effect list held 1,800.

A heavier moment of melee goes past that. The old code then deleted the effect added just before each new one, and saber
trail segments vanished as soon as they were made. The list now holds 4,096, takes back the effect nearest its end, and
never takes a saber trail segment while anything else can go. In the test nothing was evicted. This is in the build
since 859ce71d7.
