# JK2 1.02 tactical layer - behaviour design

`Bot_JK2X` in `codemp/game/ai_main.c`, `bot_features` 67108864 (on by default since 2026-12-18), active only with
`g_jk2_102sabersystem 1` (the source-based 1.02 implementation, `JK2SABER()`); the `jka_jk2_1.02` profile never
runs it. It runs before `Bot_JK2Tactics` (bot_features 33554432: guard, red DFA, lock tapping, heal), whose parts act
on top of it, and it reads only what a player could see: the enemy's saber move and how far into it he is, his
position, facing and velocity, his blade, and the bot's own state.

Sources: the 1.02 code in the fork (`bg_saber_jk2.c`, `bg_pmove_jk2.c`, `w_saber_jk2.c`, `w_force_jk2.c`) and the
JK2 School of Self Defence channel and its written guide ([CHANNEL_VIDEO_ANALYSIS.md](CHANNEL_VIDEO_ANALYSIS.md)).

## Decision order (one decision per think, the first that applies)

| # | Situation | What the bot does | Source |
|---|---|---|---|
| 0 | Floored | Protect (light) or Rage (dark) | force-fight guide |
| 1 | An unblockable swing (DFA, back attacks, red against defence < 3) about to land | step aside to the free side; jump back from a DFA | 1.02 block rules |
| 2 | Manual Block allowed and a read swing about to land | hold the block (released 0.2 s after, no flicker) | Manual Block Button |
| 3 | DBS set-up running | back to him, crouch (still), back + attack | Basics / specials table |
| 4 | Enemy right behind on the back line (the 1.02 trace) | backslash; crouched DBS for yellow / red, also in the air | specials table |
| 5 | We just blocked | insta-counter: attack as we block | Basic defence |
| 6 | Our swing under way | double hit: turn against the swing while the blade is in him; blue / yellow chain into the opposite direction; let go when a swing threatens us or nothing is open | Basics #1, S6/S8 |
| 7 | Our swing bounced off a block | blue / yellow: chain on into the opposite; red: keep attack, a non-neighbour direction, aimed at his feet | Basic red and comboing |
| 8 | In the return of a blue / yellow swing | late chain: attack + a new direction before idle | Basics #1 |
| 9 | He is down | red / yellow forward slash into him | S8 |
| 10 | Lunge / flip running | lunge: stop, crouch, forward + attack; flip: jump, then forward + attack while rising | 1.02 code |
| 11 | Hit and knocked back | no swing for 0.25 s, face him, close in | knockback |
| 12 | He is open (return, bounce, broken parry, knockaway, special recovering, looking away, swinging elsewhere, his swing lands after ours) | strike at once | timing, Basic defence |
| 13 | We hit him and he flies back | pursue, jump after him when far | knockback |
| 14 | Force combinations | see [FORCE_AI_DESIGN.md](FORCE_AI_DESIGN.md) | |
| 15 | 70-170 units, blue / yellow | blue lunge, yellow flip | specials table |
| 16 | Too far | diagonal approach, strafe jumps when far | |
| 17 | In reach | his swing lands first: hold the idle block (or step out if our saber is busy); otherwise a probing swing every 0.7-1.5 s (sooner at higher skill), the DBS set-up now and then (skill 4+), else circle at the edge of reach in the idle block, turning back at walls | Basic defence, distance keeping |

The idle block: the view on his blade tip, 8 degrees down - the blade lies flatter, covers more and denies red
ripostes (Basic defence).

## Swing directions

The 1.02 keys (`PM_SaberAttackForMovement_JK2`): W overhead, W+D / W+A diagonals down, D / A horizontal, S+D / S+A
rising. A new swing is chosen by weight: lead a target moving sideways, from above against a lower or crouching
enemy, rising against a jumping one, away from directions he has blocked in the last seconds, no straight repeats
(skill 3+). Chains go into the opposite direction (left / right, upper left / lower right, upper right / lower
left), the fastest chains; red ripostes into a non-neighbour.

## Skill and the opponent

Skill 1-5: reactions to a swing 35 % + 12 % per level (one decision per enemy swing); the techniques by level - 2:
direction choice, lunge / flip, chains, pulls, protect; 3: blocked-direction memory, double hit, opposite chains,
late chains, red ripostes, insta-counters, adaptation, drain; 4: DBS set-up, evasive jumps from DFAs. Per opponent the
bot counts his swing starts (aggression) and how often he blocks it; an aggressive one is probed less, one who blocks
often meets more varied directions and side steps.

## Anti-repetition

Cooldowns: lunge 3-5 s, flip 3.5-6 s, DBS set-up 5-9 s, evasion 0.7 s, Force 1.5-5 s, probes 0.7-1.5 s; one reaction
decision per enemy swing; blocked directions remembered and forgotten over a few seconds; the Manual Block held at
least 0.2 s.

## Switches (testing)

`bot_jk2Tactics` bits from 512 up switch parts off (bit set = off): 512 evade, 1024 Manual Block, 2048 swing control,
4096 double hit, 8192 follow-ups, 16384 lunge / flip / back attacks, 32768 recover, 65536 counters, 131072 pursue,
262144 Force, 524288 approach, 1048576 in-reach play. Default 15: all on.

## Diagnostics

The bot report (`bot_profileEval 1`) prints every technique's count (`BOTEVAL jk2x ...`); `developer 3` traces the
specials frame by frame.
