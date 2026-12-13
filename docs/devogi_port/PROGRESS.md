# DevoGI port - progress

Branch `devogi-port`. Plan: `00_plan.md`. Source: DevoJK master 5c83df009 (by Devoted, GPLv2).

## Stage 1 (B1): low spec bake on NicJK's current renderer

### Done
- DevoJK's bake core copied unchanged (blob-identical to 5c83df009): `devogi_core.cpp/.h`, `devogi_gpu.cpp/.h`,
  `devogi_trace.comp`, `devogi_trace_spv.h` (commit 40844d30c).
- Bake glue `tr_devogi.cpp` ported (commits f91aecf8a, 26ad9a4d9, 476935f68, 1cbebf8c4, 0a6cb7dcd): settings, host callbacks, `.DAT` cache read/validate/write,
  rebake question, in-game bake with progress screen and console progress, bake timing, light-probe model lighting,
  vertex-colour patch, commands.
- Hooks: `R_LoadLightmaps` (variable page size, DevoGI's extra pages, one image per page when the atlas would exceed
  `maxTextureSize`), `RE_LoadWorldMap_Actual` (vertex-colour patch), `R_SetupEntityLighting` (probes),
  `R_Register` (cvars), command table, `R_DevoGI_FindShaderText` in `tr_shader.cpp`.

### Remaining (stage 1)
- swtor_korriban (1.66 GB BSP) not tried: at these bake times it needs a long dedicated run.

### Modified files
| File | Change |
|---|---|
| `codemp/rd-vulkan/devogi_core.*`, `devogi_gpu.*`, `devogi_trace.comp`, `devogi_trace_spv.h` | new, unchanged from DevoJK |
| `codemp/rd-vulkan/tr_devogi.cpp` | new: bake half of DevoJK's file, adapted |
| `codemp/rd-vulkan/tr_bsp.cpp` | `R_LoadLightmaps(..., index)`: DevoGI hook; `RE_LoadWorldMap_Actual`: vertex-colour patch |
| `codemp/rd-vulkan/tr_light.cpp` | probe lighting after the light grid (grid branch only) |
| `codemp/rd-vulkan/tr_init.cpp` | `R_DevoGI_Register()`, commands `devolights`, `devogi_rebake`, `devogi_deletecache` |
| `codemp/rd-vulkan/tr_local.h` | prototypes |
| `codemp/rd-vulkan/tr_shader.cpp` | `R_DevoGI_FindShaderText` (wraps NicJK's `FindShaderInShaderText`, same index as DevoJK's) |
| `codemp/rd-vulkan/CMakeLists.txt` | the new sources |

No shader, descriptor-set, pipeline or SPIR-V change.

### Decisions
- `r_devoGI` defaults to **0**. All other kept cvars use DevoJK's names and defaults (`r_devoGI_scale 12`, `rays 128`,
  `bounces 16`, `aa 2`, `sheen 0.12`, `intensity 1`, `exposure 1`, `sky 0.5`, `saturation 1.6`, `ao 1.6`, `aoDistance 256`,
  `aoDirect 0.15`, `relight 1`, `entityLights 1`, `lampBoost 1.5`, `normalMaps 1`, `guessLights 1`, `liveBounces 24`,
  `liveSky 6`, `r_devoLights_glow 4000`, `threads 0`, `gpu 1`, `progress 1`, `prebake 1`, `rebuild 0`).
  `liveBounces`/`liveSky` stay registered only because they are part of the bake file's settings key, so DevoQ3Map2's
  default bakes match.
- Live/high-spec features are forced off by not porting them: `r_devoGI_live`, `r_devoGI_lowShadows`, shadow,
  lamp-mask and light-list cvars are not registered. The renderer runs low spec (`liveOnly` 0) and reads only
  `_LO_GI.DAT`.
- **User decision 2026-12-13: "the better way" = DevoJK's quality approach.** `r_devoGI_scale` stays **12** (DevoJK's
  default) and the bake file is written in full as DevoJK writes it (live layer, lamp masks, light directions), ready
  for low-spec character shadows later. 476935f68's trimming and its 2 GB refusal were undone in 0a6cb7dcd.
- Bake files of any size (0a6cb7dcd): files of 2 GB or more are written through the system's 64-bit file functions
  (`_wfopen`/`_fseeki64` on Windows, `fopen`/`fseeko` elsewhere), only to `fs_homepath/<fs_game or base>/<qpath>`
  (folders made on the way, size checked after writing, removed if short). They are read from a loose file in the
  home or base folder (`fs_game` first, then `base`). Anything smaller keeps the game's file system (pk3s work).
  Paths with `..`, `:` or a leading slash are refused.
- `r_devoGI_prebakeSet` ported (0a6cb7dcd, DevoJK default 0): 1 and 3 also bake `<map>_HI_GI.DAT` for a future high
  spec renderer (header checked first, as in DevoJK); 2 equals 0 because NicJK is always in low spec. Nothing in stage 1
  reads the `_HI_GI.DAT`.
- New cvar `r_devoGI_force` (0): relight rend2-lit maps anyway. It cannot relight maps without BSP lightmaps (the core
  refuses them) and never relights cooked-world maps.
- Skip order in `R_DevoGI_Process`: `r_devoGI 0` -> cooked world (`maps/<name>.tworld` found anywhere in the search
  path, whatever `r_tworld` says) -> no BSP lightmaps -> rend2 files (unless forced).
- DevoGI runs only for the main world (`index 0`). misc_bsp parts are never relit and never reset the main world's state.
  Every main-world load resets the probes, moves and vertex colours (DevoJK keeps the last map's probes when the next
  map is skipped).
- The light extraction (`DG_ExtractLights`) runs inside `R_DevoGI_Process` only when DevoGI is on (DevoJK runs it on
  every map load from `RE_LoadWorldMap_Actual`). With DevoGI off, map loading does no extra work.
- Probe lighting replaces the light grid only in the grid branch of `R_SetupEntityLighting`, as in DevoJK. The cooked
  world's `R_TWorldEntityLight` branch is untouched and wins because DevoGI never has probes on a cooked-world map.
- `devogi_rebake` sets `r_devoGI_rebuild 1` and asks for `vid_restart`: the renderer cannot restart itself because
  `vid_restart` unloads the renderer DLL while the command is still running in it.
- `devogi_deletecache [map]` deletes `<map>_LO_GI.DAT`, `_HI_GI.DAT` and the legacy names from
  `fs_homepath/<fs_game or base>/maps/` only (checked with `FS_FileExists`); shipped copies in pk3s or the base path stay.
- The per-page fallback (atlas too big) sets `lightmapAtlasSize` to 0 only when DevoGI caused it. NicJK's own
  external-lightmap path (`lm_%04d.tga`) is left as it was (it does not reset `lightmapAtlasSize`, see Known limits).
- Console progress: one line per 10 % of the bake, in addition to DevoJK's progress screen.
- On-screen progress must keep redrawing through every bake step (user request, 2026-12-13). The first ffa5 bake's screen
  froze at 3 % while the console went on. Two causes: DevoJK's core reports only from its `report` loops (some steps run
  for minutes without a call), and nothing looked at window messages, so Windows showed a ghosted "not responding" copy.
  Fix (commit 26ad9a4d9, core unchanged): a helper thread redraws the last state with the elapsed time whenever nothing
  was drawn for 0.5 s, for the length of `DG_Bake`. All host callbacks into the engine/renderer and all progress draws
  share one mutex. `Host_Progress` peeks window messages, and `DisableProcessWindowsGhosting()` is called before a bake
  (process-wide for the rest of the session).

### Settings changed (for MapForge's DEVOGI_SETTINGS)
- 2026-12-13, 0a6cb7dcd: **new** `r_devoGI_prebakeSet` (default 0). It only picks which files are baked and is not
  part of the bake's settings key. **No bake setting's name or default changed**: the key settings stay DevoJK's
  (`scale 12, rays 128, bounces 16, liveBounces 24, aa 2, sheen 0.12, intensity 1, exposure 1, sky 0.5, liveSky 6,
  saturation 1.6, ao 1.6, aoDistance 256, aoDirect 0.15, relight 1, entityLights 1, lampBoost 1.5, normalMaps 1,
  r_devoLights_glow 4000`). `guessLights 1`, `threads 0` and `gpu 1` are not in the key.
- Earlier: `r_devoGI` default 0 (DevoJK 1) and the new `r_devoGI_force 0`; neither is in the key.

### Bake file size and bake time (ffa5, RTX 2070, in game)
| `r_devoGI_scale` | Pages | Bake time | `.DAT` size | Notes |
|---|---|---|---|---|
| 12 (DevoJK default) | 104 x 1536x1536 (46 BSP pages + 58 for unshared surfaces) | **8581 s (2 h 23 min)** | **2.18 GB** with DevoJK's full content: not saved (32-bit `FS_WriteFile` size, wrote 0 bytes) | before 476935f68 |
| 12, full file through 64-bit I/O | same | **8674 s (2 h 25 min)** | **2,231,470,955 bytes (2.08 GiB)**, written through 64-bit I/O; reload **4.6 s**, no bake | 0a6cb7dcd |
| 4 | 104 x 512x512 | **1099 s (18 min)** | **102 MB** (measured, trimmed file of 476935f68) | |

- 2.18 GB is what DevoJK writes at its defaults for this map: 736 MB lightmaps (RGB), plus its live layer at half
  resolution: RGBA bounce maps (245 MB), 2-4 RGBA lamp-mask layers (490-980 MB) and RGBA light directions (245 MB),
  plus probes. All of it grows with scale²; ffa5's 46 BSP pages also grow to 104 because DevoGI unshares 3685 surfaces.
  DevoJK's own engine has the same 32-bit `FS_WriteFile`, so it would hit the same limit on this map at scale 12.
- Most of the bake time is the direct light, which DevoJK runs on CPU threads in the game (`DG_SetGpuDirect` is never
  set by the renderer): 384 s of the 1099 s at scale 4.
- Size and time grow with scale²: scale 4 is about 1/9 of scale 12. The user chose to keep DevoJK's 12 (see Decisions);
  players who want a quick bake can set `r_devoGI_scale 4`.

### Known limits
- Low spec only: no live sun/lamps, no character shadows, no lamp masks, no LDIR relief, no `r_devoLights` preview.
- Maps whose lightmaps are external `lm_*.tga` files, or that have none, cannot be baked (core limitation).
- The rebake question is Win32-only (as in DevoJK) and waits up to 30 s during the load.
- With the default `r_devoGI_scale 12`, pages are 1536x1536. With NicJK's `maxTextureSize` (capped by
  `IMAGE_CHUNK_SIZE`), more than one page never fits one atlas, so DevoGI maps use one lightmap image per page.
- Found, not changed (pre-existing NicJK behaviour): when a map with external `lm_*.tga` lightmaps loads after an
  atlas map, `tr.lightmapAtlasSize` keeps the previous map's values.

### Build
- Build dir `build_devogi_port\` (VS 17 2022 BuildTools, x64, options copied from `build_devogi\CMakeCache.txt`),
  target `rd-vulkant_x86_64`, RelWithDebInfo: builds clean; only DevoJK's own two C4551 warnings in `devogi_core.cpp`.
- Baseline for comparisons: HEAD 7b0c9b79b exported with `git archive` and built the same way (scratch folder).

### Test results (2026-12-13)
Setup: test home `devogi_test_home\` (engine, SDL, OpenAL and game DLLs copied from `devgame_naboo\`), base game
`Jedi Academy TaystJK_AI test\GameData`, 1280x720 windowed, `fixedtime 16`, `g_gametype 1` (gametype 0 opens the force/
character menu over every shot), camera placed with `setviewpos`. `rd-vkbase` = unmodified HEAD 7b0c9b79b,
`rd-vkdevogi` = this branch. Script `devogi_test_home\dg_game.sh` (respects `bench.lock`), diffs with
`devogi_test_home\imgdiff.py`. Results and sheets in `devogi_test_home\results\`.

| Check | Result |
|---|---|
| `r_devoGI 0` vs unmodified renderer, ffa5, 4 views | 3 views **pixel-identical**; 1 view 1212 px differ (max 9), the same as two runs of the unmodified renderer against each other (1024 px, max 5: an animated texture) |
| Bake ffa5, scale 12 (DevoJK default) | 8581 s; 104 pages of 1536²; file not saved (2.18 GB, see above), fixed |
| Bake ffa5, scale 4 | **1099 s**, 104 pages of 512², 102 MB `.DAT`, 507 lights, sun found in the sky box |
| ffa5 reload from `.DAT` | read in **193 ms**, no bake; screenshots identical to the bake run (2 of 4 views pixel-identical, the others animation noise) |
| ffa5 look | red bounce from the lava/lamps on walls and floor, softer shadows; mean luma 17.5 -> 21.4, 27.4 -> 35.2, 34.5 -> 39.7; chroma up 30-40 %. Sheets: `results\sheet_ffa5_s1..s4.jpg` (baseline / `r_devoGI 0` / DevoGI) |
| Bad `.DAT` (version 54, truncated to half, 100 bytes damaged at the end) with `r_devoGI_prebake 0` | all three rejected ("not a valid bake ... not used"), original lighting, file untouched on disk |
| Cooked world: ffa5 BSP + `naboo_proto.tworld` as `tw_ffa5` | "has a cooked world ... DevoGI stays off", no `.DAT` written, tworld loads |
| `naboo_proto` (real cooked-world map, BSP without lightmaps) | DevoGI never reached (no lightmaps), tworld loads normally |
| rend2 map `duel1_reborn` (`lm_0000.hdr`) | skipped; with `r_devoGI_force 1` it proceeds (stopped there by `r_devoGI_prebake 0`) |
| Bake duel1, scale 2, rays 32 | 2577 s (24 live bounces dominate on this open, sunny map; an earlier scale-4 run was stopped at 1 h, partly while another session's game ran), 75 pages, 18 MB `.DAT`; reload 141 ms, pixel-identical |
| `devogi_rebake`, `devogi_deletecache`, `devolights` | rebake flag set and message; home-folder `duel1_LO_GI.DAT` deleted; light list printed |
| ffa5 scale 12 (default), 64-bit save path | baked 8674 s, saved 2.23 GB, reloaded in 4614 ms with `r_devoGI_prebake 0`; reload shots vs bake shots: 3 of 4 pixel-identical, 1 animation noise (1056 px, max 6) |
| ffa5 scale 4 vs scale 12 | same overall light (mean luma within 1); mean abs difference 0.6-1.3 per view, max 47-73: sharper light/shadow transitions and finer contact darkening at 12. Sheets `results\sheet12_ffa5_s1..s4.jpg` (original / scale 4 / scale 12), 2x crops of the 200x200 area where 4 and 12 differ most: `results\crop12_ffa5_s1..s4.png` |
| Synthetic 2.28 GB `.DAT` (the scale-4 bake plus two 1088 MB unknown sections) | read through the 64-bit path (`read ... (2276 MB) through the system's 64-bit file functions`), accepted, 31 s to read; same lighting as the small file |
| Progress screen (after 26ad9a4d9) | window captures 34 s apart during "Sun bounce 1 of 4" (a step without core reports): timer 0:44 -> 1:18 -> 2:27, bar and stage redraw. `results\sheet_progress.jpg` |
| DevoQ3Map2 `.DAT` (MapForge, `mapcompiler -game ja -devogi -fast`, 0.1.55) copied as `maps/mp/duel1_LO_GI.DAT` | **accepted without a bake or question**, at the default settings (the `-fast` file carries DevoGI's "extreme" key, which matches any settings; its own page size 512 is used). Read 2663 ms (180 MB incl. live layer). Result within mean 0.5 of the in-game bake. `results\sheet_duel1_d1..d3.jpg` (baseline / in-game bake / DevoQ3Map2 bake) |

Offline `.DAT` rules (for MapForge and DevoQ3Map2 users):
- Name: `<bsp path without .bsp>_LO_GI.DAT` next to the BSP's game path, e.g. `maps/mp/duel1_LO_GI.DAT` for
  `maps/mp/duel1.bsp` (loose in any search path or in a pk3). Legacy `maps/mp/duel1.devogi` is read too.
  `_HI_GI.DAT` is not read in stage 1.
- The BSP must be byte-identical to the one baked (FNV over every lump): MapForge's `mf_duel1_devogi.bsp` is the stock
  duel1, so its file works under the stock name; for its own map name it must be `maps/mf_duel1_devogi_LO_GI.DAT`.
- `-fast`/`-extreme` bakes load at any in-game settings. A plain `-devogi` bake loads only when every `r_devoGI_*` bake
  setting (and the shader text) matches; otherwise the "Lighting settings changed. Rebake?" question comes up (30 s,
  default keeps the file).
- Any size (since 0a6cb7dcd). Files of 2 GB or more must be loose files (in the home or base folder), not in a pk3.
- Observation, duel1: DevoGI (both the in-game bake and DevoQ3Map2's) lights it much brighter and flatter than the
  original (luma 58-85 -> 106-109); the sun patch through the windows and the blue lamp pools fade into the fill.
  This is DevoGI's own output, not a port difference.
