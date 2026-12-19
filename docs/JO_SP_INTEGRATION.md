# Jedi Outcast SinglePlayer integration

Architecture: `NICJK_UNIFIED_GAME_ARCHITECTURE.md`. Engine audit: `debug-session/unified-sp/audit_engine.md`.

## Source

`codeJK2/` (JO game, cgame, older ICARUS) is imported unchanged from OpenJK (via OpenJK-Rend2-tworld-support 8c1a50c0, 2026-12-19). NicJK changes in it
are marked `// NicJK:` / `# NicJK:`. So far:

- `codeJK2/game/CMakeLists.txt`: `${MPDir}` added last to the include path (NicJK's `shared/sys/sys_public.h` includes
  `rd-vulkan/vulkan/vulkan.h`).

## Status

| Stage | State |
|---|---|
| 1 Game module `jospgamex86_64` (game + cgame + ICARUS) builds in NicJK's CMake (`-DBuildJOSPGame=ON`) | done 2026-12-19 |
| 2 nicjk_services_t, `com_gameMode josp`, isolated config / saves | done 2026-12-19 (host stub starts in nicjk.exe) |
| 3 Game import table, SP cvar mirrors, memory tags; the game module Init on a map | next |
| 4-8 SP host (game API, server, renderer SP interface, cgame syscalls, cinematics, UI, savegames) | planned |
| 10 Full campaign run | planned |

## Notes for the host layer

- Game API version 10 (`codeJK2/game/g_public.h`, two more imports than JA: `PrintEntClassname`, `ValidateAnimRange`), cgame syscalls version 4 (the `*_JK2` syscall enum).
- The game module needs: SP-layout `cvar_t`, SP memory tags, `ojk::ISavedGame`, the SP Ghoul2 API (80 `G2API_*`),
  `CGhoul2Info_v`, RMG / terrain, weather queries.
- The SP UI (`code/ui` compiled with `JK2_MODE`) is engine code in OpenJK; in NicJK it becomes the `uijosp` module.
- The JO engine parts are the JA SP engine parts compiled with `JK2_MODE` (struct layouts change), so the SP host and
  the renderer SP interface are compiled a second time for JO. JO uses the `strip` string system, not StringEd, and
  has no gore.
- JO keeps its own movement, Force and saber code (`codeJK2/game`); nothing from JA SP is mixed in.
