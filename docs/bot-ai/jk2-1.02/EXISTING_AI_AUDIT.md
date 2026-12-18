# Existing bot AI under the JK2 1.02 saber system - audit

## 1. The two JK2-related systems

| | Original JK2 1.02 (source-based) - **the target** | `jka_jk2_1.02` (cvar profile) |
|---|---|---|
| Selected by | `g_jk2_102sabersystem 1` | `g_jka_jk2_102sabersystem 1` |
| Code-level test | `JK2SABER()` (bg_local.h / g_local.h): `g_jk2_102sabersystem.integer` server, `cgs.jk2_102sabersystem` client | `JKAJK2SABER()`; only the profile in `g_cvar.c` (`G_SaberProfileEnforce`) |
| Code | own files ported from jk2mv's game code: `bg_pmove_jk2.c` (`PmoveSingle_JK2`), `bg_saber_jk2.c` (saber moves, `PM_SaberAttackForMovement_JK2`, specials), `w_saber_jk2.c` (`WP_SaberCanBlock_JK2`, damage), `w_force_jk2.c` (Force), 1.02 tables (`BG_JK2SetTables`) | JKA's code (`bg_saber.c`, `w_saber.c`, `w_force.c`) with JKA tweak cvars set to 1.02-like values |
| Bot code | `Bot_JK2Tactics` and every `g_jk2_102sabersystem.integer` branch in `ai_main.c` | none of its own: JKA bot logic |

The two never overlap: the server cannot run both (`g_jka_jk2_102sabersystem` is ignored while `g_jk2_102sabersystem` is on), and no bot code tests the profile.

## 2. The 1.02 mechanics bots must use (from the ported code)

- **Attack direction = movement keys** (`PM_SaberAttackForMovement_JK2`): W+D top-left to bottom-right, W+A top-right to bottom-left, S+D / S+A rising (bottom-left / bottom-right up), D / A horizontal (left-to-right / right-to-left), W overhead, none: a random attack.
- **Chaining** (kata done, `PM_SaberKataDone_1_02`): red stops after 1-2 swings, yellow after 3-6, blue never.
- **Specials**: red **DFA** (`LS_A_JUMP_T__B_`: red, W held, near the ground at an attack's start: a forward leap, +40 damage, unblockable); yellow **flip** (`LS_A_FLIP_STAB` / `_SLASH`: yellow, jumping (z velocity > 100, under 32 units off the ground), someone within 200 ahead, W + attack); blue **lunge** (`LS_A_LUNGE`: blue, crouched, W + attack, also in the air); **back attacks** (`LS_A_BACK`, `_CR`, `LS_A_BACKSTAB`: S + attack with someone right behind, 128-unit trace; crouched for the yellow/red version; unblockable).
- **Blocking** (`WP_SaberCanBlock_JK2`): automatic, only in the ready pose or a parry, not attacking, attack released, hit in front, with random failures by attack strength against Saber Defence level; red is not blocked below defence 3.
- **Damage**: per hit - blue 35, yellow 60, red 100 - repeated every 100 ms while the blade stays in the body; 125 health, 25 armour: red kills in 2 hits, yellow 3, blue 5. A swing dragged through a body therefore hits more than once.
- **Force**: 1.02 costs and effects (`w_force_jk2.c`); push knocks down when the target's push level is lower or he is moving.
- **Manual Block Button** (independent, all systems, `g_manualBlock`): while held, `WP_SaberCanBlock_JK2` always blocks with block points; the outcome is `G_ManualBlockReact` (knockaway + attacker bounce, guard break at 0 points).

## 3. What bots do today under 1.02

Order in `BotInputToUserCommand_Head`: general saber AI -> duel timing (bot_features 8388608) -> `Bot_JK2Tactics` (bot_features 33554432) -> combat walking -> the Manual Block section (when `g_manualBlock` is on; all systems).

`Bot_JK2Tactics` parts (`bot_jk2Tactics`, default 15): guard (release attack and face a swing landing within 150 ms), red DFA (start an overhead swing, jump at its start, 100-200 units), saber-lock tapping, heal; off after A/B tests: back attack, red / yellow stance, push knockdown, patient fighting. Default set: won 7 of 8 A/B matches (+14-18 % kills).

The Manual Block section (g_manualBlock on): reads an enemy swing (20 % per skill level), keeps the saber free, holds the block aimed at the swing's side, ripostes at openings, backs off under 15 block points.

## 4. Human versus bot capability

| Mechanic | Human | Bot today |
|---|---|---|
| Directional attacks by keys | yes | indirectly: the general AI's movement keys pick the direction, not a choice |
| Attack variety / avoid a blocked direction | yes | no |
| Saber dragging (turning during a swing to keep the blade in the body) | yes | no |
| Red DFA | yes | yes (part 2) |
| Rotating during the DFA | yes | no |
| Yellow flip attack | yes | no (JKA flip logic is off under 1.02) |
| Blue lunge | yes | no |
| Back attacks | yes | part 16, off (starts a third of the time) |
| Guard (1.02 auto block) | yes | part 1 |
| Manual Block Button | yes (if on) | yes, generic, not 1.02-aware |
| Counter at openings | yes | part 256 off; Manual Block ripostes only with the button |
| Circle strafing at reach | yes | duel timing: random 0.9-1.8 s side, no wall check |
| Strafe jumps, evasive back jumps | yes | no (in a saber fight) |
| Knockback follow-up / recovery | yes | no |
| Force push / pull / heal / speed / absorb / protect / grip / lightning / drain | yes | general Force AI (all systems) + 1.02 heal / push parts; no saber + Force combos for 1.02 |
| Adapting to an opponent | yes | no |
| Skill differences in technique | yes | read chance only |

## 5. Gaps to close (this project)

A 1.02 tactical layer on top of `Bot_JK2Tactics` (own `bot_features` bit, so it can be A/B-tested and switched off): directional attack selection with variety and blocked-direction memory; saber dragging; yellow flip, blue lunge, DFA rotation; counters; circle strafing with wall checks; jump evasion; knockback follow-up; 1.02-aware Manual Block use; Force combos; skill and per-opponent adaptation; telemetry in the bot report.
