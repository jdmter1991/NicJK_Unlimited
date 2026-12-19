# NicJK unified game architecture

Status: design accepted 2026-12-19 ("full native host layer"). Stage 1 done, stage 2 done, stage 3 in progress (2026-12-19).

## Goal

One NicJK client executable (`nicjk.x86_64.exe`) that runs:

| Mode | Game code | Saber system |
|---|---|---|
| JA Multiplayer | the existing NicJK MP game, cgame, UI modules (unchanged) | the existing NicJK systems |
| JA SinglePlayer | the original OpenJK JA SP game module (`code/game` + `code/cgame`) | `JA_SP` (the original SP code) |
| JO SinglePlayer | the original OpenJK JO SP game module (`codeJK2/game` + `codeJK2/cgame`) | `JO_SP` (the original SP code) |

No separate SP engine executables, no separate renderer installations, no OpenJK runtimes. The NicJK dedicated server
stays MP-only.

## Why a host layer is needed (audit summary)

The original SP game code is not an MP-style module. Full audits: `debug-session/unified-sp/audit_engine.md`.

- SP builds one game DLL that contains game **and** cgame; the cgame reads `gentity_t*` directly.
- The SP engine owns parts that the MP engine does not have: a single-client SP server with map transitions
  (`maptransition`, `loadtransition`), the savegame system (`sv_savegame.cpp`, `ojk_saved_game*`), the in-engine SP
  UI (`code/ui` is compiled into the SP exe), datapad / cinematic / dissolve commands, and the server-to-cgame
  camera calls.
- The game DLL dereferences engine structures in the SP layout: `cvar_t` (no `description` field), SP memory tags,
  SP `playerState_t` / `entityState_t` / `usercmd_t` (different field order), `CGhoul2Info_v` with the SP G2 API.
- The SP renderer interface is version 18, the MP one version 9; refEntity_t, refdef_t, glconfig_t and the whole
  Ghoul2 API (which lives inside the renderer) differ.
- JO SP is the same SP engine compiled with `JK2_MODE`, which changes struct layouts, so JA and JO need two
  compilations of every SP-layout part.
- About 560 engine function names exist in both the SP and the MP engine (`Com_*`, `Cvar_*`, `FS_*`, `SV_*`, ...).

## Architecture

```
nicjk.x86_64.exe  (one process, one window, one input/sound/filesystem/cvar/command system)
 |
 |-- NicJK engine (codemp/client, codemp/qcommon, codemp/server, shared/sys, shared/sdl)  -- unchanged for MP
 |
 |-- mode selection: com_gameMode mp | jasp | josp  (startup argument + main-menu entry)
 |
 |-- MP:   jampgame / cgame / ui modules (as today)
 |
 |-- SP host layer (codemp/sphost/, NEW, inside the exe)
 |     compiled twice: namespace sphost_ja (JA layout) and sphost_jo (JK2_MODE layout)
 |     - sp_server:   single-client SP server: spawn, transitions, snapshots for the SP cgame, camera sync
 |     - sp_savegame: savegames (ojk_saved_game format kept for compatibility), on NicJK's filesystem
 |     - sp_gameapi:  game_import_t (v10) implemented on NicJK services
 |     - sp_cgameapi: SP cgame syscalls (v4, JK2 enum for JO) implemented on NicJK services
 |     - sp_cvar:     SP-layout cvar_t mirrors kept in step with NicJK cvars
 |     - sp_memory:   SP memory tags mapped onto the NicJK zone
 |     - sp_cin:      RoQ cinematics, in-game cinematics, dissolve, datapad, end screen
 |     \- talks to the engine only through nicjk_services_t (codemp/sphost/sp_services.h)
 |
 |-- SP UI modules: uijasp / uijosp (the SP UI from code/ui, built as modules, not linked into the exe)
 |
 |-- SP game modules: jaspgame (code/game + code/cgame + code/icarus), jospgame (codeJK2/*)
 |
 \-- renderer (one NicJK renderer family)
       rd-vulkan / rd-vanilla get an SP interface: an SP refexport (API 18) with the SP Ghoul2 API, built from the
       same renderer sources with SP defines (JA and JO variants), next to the MP interface. No renderer is duplicated
       as a separate install.
```

### nicjk_services_t

The only door between SP code and the NicJK engine. SP-layout code never includes MP engine headers and the other way
round, so the duplicated names cannot clash. Contents (stage 2 fixes the exact list):

- filesystem and pk3 (`FS_*`), with per-mode search paths and save roots
- cvars and commands by name (the SP mirrors live in `sp_cvar`)
- console printing, errors, time, zone memory
- collision (`CM_*` on the NicJK collision model, which already has the larger limits)
- sound (NicJK OpenAL Soft / EFX backend)
- input and key catchers, the window and video mode, resolution, FOV
- renderer: the SP interface of the active NicJK renderer

### Mode isolation

- The mode is fixed before `Com_Init` loads any game data: `+set com_gameMode jasp`. Switching mode from the menu
  restarts the game layer (and the renderer when the interface changes); no SP state stays in memory in MP and the
  other way round.
- Each mode has its own config file, save folder and fs_game default:
  - MP: `nicjk/` as today (configs untouched)
  - JA SP: `nicjk_jasp/` (config `nicjk_jasp.cfg`, saves `nicjk_jasp/saves/`)
  - JO SP: `nicjk_josp/` (config `nicjk_josp.cfg`, saves `nicjk_josp/saves/`), JO assets from the JO install path
- JO data is never loaded in JA SP and the other way round (separate search paths, animation tables, ICARUS builds).

## Stage 2 as built

- `codemp/sphost/sp_services.h`: the plain-C interface (`nicjk_services_t` v1: console, errors, time, cvars by name,
  commands, filesystem, memory; `nicjk_sphost_t` v1: Init, Shutdown, Frame, IsActive). One entry point per host:
  `SPHost_JA_GetAPI`, `SPHost_JO_GetAPI`.
- `codemp/sphost/sp_engine.cpp` (MP headers, in nicjk.exe and nicjkded): `com_gameMode` (`mp`/`jasp`/`josp` or
  0/1/2, command line only, MP on the dedicated server), the services table, `Com_StartSPHost` / `Com_SPHostFrame` /
  `Com_ShutdownSPHost`.
- `codemp/sphost/sp_host.cpp` (SP headers): the host, compiled as `sphost_ja` (code/) and `sphost_jo`
  (code/ + `JK2_MODE`), static libraries linked into nicjk.exe when `BuildJASPGame` / `BuildJOSPGame` are on.
  Stage 2 host: starts, registers `sphost_status`, reports its SP layout (JA: playerState_t 4992 bytes, JO: 960).
- Engine hooks: `Com_InitGameMode` right after the command line (before the filesystem), `Com_StartSPHost` after
  `CL_StartHunkUsers`, the host frame next to `SV_Frame`, shutdown in `Com_Quit`.
- Mode isolation: SP modes set `fs_game` and `fs_forcegame` (which the NicJK client otherwise forces to `nicjk`) to
  `nicjk_jasp` / `nicjk_josp`, so the MP mod folder is neither read nor written; configs `nicjk_jasp.cfg` /
  `nicjk_josp.cfg`; the default config and game-data probe is the original SP `default.cfg` (MP: `mpdefault.cfg`).
  JO: `+set com_joBasePath <Jedi Outcast GameData>` becomes `fs_basepath`. The renderers are found next to
  nicjk.exe, so JO mode needs no renderer in the JO install.
- Without a UI module (SP modes until stage 7) the console is the interface; every `UIVM_*` entry point is guarded
  against a missing UI module.
- Start an SP mode: `nicjk.x86_64.exe +set com_gameMode jasp` or
  `nicjk.x86_64.exe +set com_gameMode josp +set com_joBasePath "E:\SteamLibrary\steamapps\common\Jedi Outcast\GameData"`.

## Stage 3 so far

- The original SP engine code the game module needs is compiled unchanged inside the host namespace (unity files,
  `codemp/sphost/sp_*_ns.cpp`): the SP server (`code/server/*`), SP collision (`cm_*`, with sub-BSPs and Ghoul2
  collision records), savegames (`ojk_saved_game`), message encoding, the loopback net channel, `q_shared`, StringEd,
  JO's `strip`, the SP cvar and command systems, MD4. `sp_ns_begin.h` includes the standard headers and the plain-C
  `shared/qcommon` helpers first, so they stay outside the namespace and shared with NicJK.
- Changes to the imported files: 76 `::Name` qualifiers removed (they would bypass the namespace), one duplicate
  default argument, and `sv_game.cpp` loads `jaspgame` (NicJK's JA SP module name).
- `sp_qcommon_ns.cpp`: console, errors, time, files, memory with SP tags (tag lists, so `Z_TagFree` works), the module
  loader, the Ghoul2 instance container (`sp_g2infoarray_ns.cpp`, from OpenJK's G2_API.cpp), stubs for the client,
  cgame, cinematics, sound and renderer (later stages).
- Cvars: the SP `cvar_t` objects (read directly by the game module) are bridged both ways to NicJK cvars, so the
  NicJK console, the mode's config and the command line work on them; the SP rules (ROM, INIT, LATCH, cheats) stay.
- Commands: every SP command is also registered in the NicJK console (replacing an MP command of the same name in the
  SP modes) and dispatched to the SP `Cmd_ExecuteString`.
- Services v3: module loading, forced cvar sets, append, rename.
- First run (`+devmap t1_sour`): the host starts, then the map load stops at the first renderer call
  (`re.RegisterMedia_LevelLoadBegin`). Next: a server-side Ghoul2 for the host (as NicJK MP's server has its own),
  built from the original SP Ghoul2 code, plus the server-side renderer entries (`SVModelInit`, the G2 clock).

## Build

New CMake options next to the existing ones (MP targets unchanged):

| Option | Builds |
|---|---|
| `BuildJASP` | `jaspgamex86_64` (game+cgame), `uijaspx86_64`, the JA SP host variant, the renderer's JA SP interface |
| `BuildJOSP` | `jospgamex86_64`, `uijospx86_64`, the JO SP host variant, the renderer's JO SP interface |

Possible configurations: MP only (both off), MP + JA SP, MP + JO SP, all. The engine itself is built once.

SP source trees are imported from OpenJK (GPLv2, same licence as NicJK) into `code/` and `codeJK2/` of this repo.
They are kept as close to upstream as possible; NicJK changes in them are marked `// NicJK:`.

## Stages

| # | Stage | Done when |
|---|---|---|
| 1 | Import SP game sources, build `jaspgame` / `jospgame` in NicJK's CMake | both DLLs compile and link |
| 2 | `nicjk_services_t` + `com_gameMode` + mode isolation (configs, paths) | nicjk.exe starts in each mode and reaches the SP host stub (done) |
| 3 | SP host: game import table, SP cvar mirrors, memory tags | SP game DLL `Init` runs on a map without a renderer (dedicated-style test) |
| 4 | SP host server: spawn, snapshots, transitions, ICARUS-driven maps | a JA map runs headless, scripts fire, transitions work |
| 5 | Renderer SP interface (rd-vanilla first, then rd-vulkan), SP G2 API | the SP cgame draws the world and Ghoul2 models |
| 6 | SP cgame syscalls, sound, input, cinematics (RoQ, in-game, dissolve) | JA intro and first mission play |
| 7 | SP UI module, main menu, character creation, datapad | New Game / Continue from the menu |
| 8 | Savegames (original format), checkpoints, autosaves | save/load across a transition |
| 9 | JO SP (second compilation, JO UI, strip strings) | JO starts and plays its first mission |
| 10 | Full campaign runs JA and JO, credits, end sequences | see `SP_TESTING.md` |
| 11 | JA_SP / JO_SP as optional MP saber systems | see `SP_SABER_SYSTEMS.md` |
| 12 | JACoop-inspired quality-of-life features | see `SP_CAMPAIGN_QOL.md` |

Related documents: `JA_SP_INTEGRATION.md`, `JO_SP_INTEGRATION.md`, `SP_SABER_SYSTEMS.md`, `SP_CAMPAIGN_QOL.md`,
`SP_TESTING.md`.
