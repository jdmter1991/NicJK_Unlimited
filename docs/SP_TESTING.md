# SP testing

## Build checks (each stage)

| Check | Command | Last result |
|---|---|---|
| SP game modules | `cmake -S NicJK_Debug -B NicJK_Debug_build_sp -DBuildJASPGame=ON -DBuildJOSPGame=ON` (MP targets off), build `jaspgamex86_64`, `jospgamex86_64` | 2026-12-19: both build, 0 errors |
| Game modes start (stage 2) | debug nicjk.exe, isolated `fs_homepath`, working directory = the JA GameData, `+set com_gameMode jasp|josp|mp` | 2026-12-19: jasp and josp start the SP host (layouts JA 4992 / JO 960 bytes) and write only `nicjk_jasp/` / `nicjk_josp/`; mp loads the MP UI as before, no SP host - search paths: josp = home `nicjk_josp` + the JO install's `nicjk_josp` and `base` only; jasp = home `nicjk_jasp` + the JA install's `nicjk_jasp` and `base`; no `nicjk/` in either |
| MP unchanged | build `jampgamex86_64`, `nicjk.x86_64` in the normal build dir (SP options default OFF) | 2026-12-19: builds |

Test notes: start nicjk.exe with the game folder as working directory (from the build folder it stalls before the
window); renderers must sit next to nicjk.exe (JO mode reads data from the JO install only).

## Campaign checklists (from stage 6 on)

JA SP: startup, New Game, character creation, intro, gameplay, Force progression, JA_SP combat, NPC AI, weapons,
mission progression, cinematics, save/load, level transitions, ending.

JO SP: startup, New Game, intro, original JO movement and Force powers, JO_SP combat, NPC AI, weapons, mission
progression, cinematics, save/load, level transitions, ending.

Shared engine: Vulkan, OpenGL, renderer switching, 1080p / 1440p / 4K / ultrawide, original and custom assets, model
loading, Ghoul2, sound, cinematics, pk3 loading, no stale state after switching modes. JA MP must stay unchanged
(the usual bot tests on a duel map).
