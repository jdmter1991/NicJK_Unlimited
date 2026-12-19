# SP testing

## Build checks (each stage)

| Check | Command | Last result |
|---|---|---|
| SP game modules | `cmake -S NicJK_Debug -B NicJK_Debug_build_sp -DBuildJASPGame=ON -DBuildJOSPGame=ON` (MP targets off), build `jaspgamex86_64`, `jospgamex86_64` | 2026-12-19: both build, 0 errors |
| MP unchanged | build `jampgamex86_64`, `nicjk.x86_64` in the normal build dir (SP options default OFF) | 2026-12-19: builds |

## Campaign checklists (from stage 6 on)

JA SP: startup, New Game, character creation, intro, gameplay, Force progression, JA_SP combat, NPC AI, weapons,
mission progression, cinematics, save/load, level transitions, ending.

JO SP: startup, New Game, intro, original JO movement and Force powers, JO_SP combat, NPC AI, weapons, mission
progression, cinematics, save/load, level transitions, ending.

Shared engine: Vulkan, OpenGL, renderer switching, 1080p / 1440p / 4K / ultrawide, original and custom assets, model
loading, Ghoul2, sound, cinematics, pk3 loading, no stale state after switching modes. JA MP must stay unchanged
(the usual bot tests on a duel map).
