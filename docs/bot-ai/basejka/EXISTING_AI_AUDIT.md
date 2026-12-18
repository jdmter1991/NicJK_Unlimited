# BaseJKA bot saber AI: audit (2026-12-18)

Scope:
- **In scope:** bots under BaseJKA and jka_jk2_1.02 (`g_jka_jk2_102sabersystem 1`).
- **Not touched:** JK2 1.02 (`g_jk2_102sabersystem 1`). It has its own layer (Bot_JK2X, docs/bot-ai/jk2-1.02).

## How a bot command is made (codemp/game/ai_main.c)

`BotInputToUserCommand_Head` first builds the command in `BotInputToUserCommand_Inner`, where the general bot logic and
most `bot_features` layers run. Then it adds these layers on top, in order:
- duel timing (8388608);
- the JK2 1.02 layers, only under JK2 1.02;
- walking (4194304, off by default);
- the Manual Block Button section (with `g_manualBlock`);
- the cliff check;
- Force gating (`Bot_ForceGate`), held buttons and generic commands.

Layers active by default before this work (`bot_features` 113240575):

| Bit | Name | What it does |
|---|---|---|
| 1 | FORCESEL | Selects a Force power |
| 2 | TAUNTS | Taunts |
| 4 | SWINGDIR | Picks a swing direction from the enemy's position |
| 8 | KATA | Katas |
| 16 | STYLE | Stance choice by matchup and by what the enemy does (`Bot_SelectStyleTargeted`) |
| 32 | SPECIALS | Special moves as sequences of real inputs (roll stab, long leap, pull attack, SP kicks, boss melee) |
| 64 | AGGRO | Aggression |
| 128 | NAV | Navigation |
| 256 | DEFENSE | Evasion (`Bot_DefensiveReaction`) |
| 2048 | MACHINE | Evade-distance machine |
| 8192 | FORCE | Tactical Force use |
| 16384 | SWINGTRACK | Swing tracking |
| 32768 | TUNE | Learned tuning |
| 65536 | AWARE | Awareness |
| 131072 | FPMGMT | Force point management |
| 262144 | GUNS | Gun use |
| 524288, 1048576, 2097152 | WORLD, OBJECTIVE, CLIFF | World objects, objectives, cliff check |
| 8388608 | DUEL | Duel timing |

## What was missing (from the code and the JK2 1.02 work's measurements)

- **No layer decides the whole fight.** Each layer acts on its own part of the command. Nothing says "hold the guard
  now", so swings, jumps and Force start whenever a layer wants them.
- **Blocks:** JKA blocks only from the ready pose or a parry, with attack released and the hit in front
  (`WP_SaberCanBlock`). The bots' own swings, jumps and Force hand-outs kept them out of that state when the enemy's
  swing arrived.
- **Saber locks:** the general logic presses attack at random (half the thinks). JKA counts only new presses, one a
  server frame, so holding or random presses lose locks.
- **Stance-based blocking:** not read anywhere. Under BaseJKA's `ST_REDUCE_SABERBLOCK` an equal or stronger stance
  gets through; `japp_saberTweaks` (jka_jk2_1.02: 0.95 for everything) changes that. No layer knew which incoming swings
  can be blocked.
- **Chain limits** (`PM_SaberKataDone`) were not read: attack was held into a used-up chain.
- **Jumping** in saber reach came from several layers.
- **Force** with a hand held out (push, pull, grip, lightning, drain) leaves no block.
- **No opponent model** in the fight: whether he ripostes, blocks, punishes, or plays red.

## jka_jk2_1.02 vs BaseJKA (g_cvar.c `saberProfile_jkajk2`)

The same code with other cvar values. The ones that change what the AI should do:

| Setting | Effect on the AI |
|---|---|
| `g_saberAlwaysBlock 1`, `japp_saberTweaks 1` with block chance 0.95 | Every stance blocks every other almost always |
| `d_saberGhoul2Collision 1` | The front block zone is narrower (block factor 0.3 instead of 0.05), so facing matters more |
| `g_saberLocking 1` | Saber locks happen |
| `g_tweakSaber` with ST_JK2RDFA | The red DFA is attack first, then jump (the 1.02 order) |
| `g_tweakSaber` with ST_JK2LUNGE, ST_ALLOW_ROLLCANCEL, ST_FASTCYCLE | Other move details |
| `g_lightningBlockEnabled 1` | A facing, ready saber blocks lightning |
| `g_tweakForce` | JK2-style push/pull knockdowns, grip |

The layer reads all of these from the live cvars (the profile writes into the game's cvar copies). It has no per-system
branches.
