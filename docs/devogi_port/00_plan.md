# DevoGI in NicJK_Unlimited: architecture map and port plan

Branch `devogi-port` (worktree `devogi_port\`), started 2026-12-13 from NicJK_Unlimited 7b0c9b79b.
Sources: DevoJK master 5c83df009 (2026-12-11, bake version 55) and DevoQ3Map2 85ba365 (Version 0.1.55).
DevoJK and DevoQ3Map2 are by Devoted, GPL-2.0, like NicJK. Every ported file keeps its "Part of DevoJK by Devoted"
note, and ported commits say what they take.

Investigation reports (this folder):
- `01_devogi_runtime.md`: DevoGI's bake, files, low/high spec, live lights, clustered culling, lamp masks, shadows, cvars.
- `02_devoq3map2_baker.md`: the offline baker. It shares `devogi_core`/`devogi_gpu` byte for byte with the game.
- `03_base_gap.md`: NicJK's rd-vulkan versus DevoJK's base. That base has 107 EternalJK PBR-line commits NicJK lacks.

## User requirements that shape the plan

- The complete DevoGI feature set: low spec (full bake) and high spec (bake plus live sun, lamps and shadows), clustered
  light culling, per-light occlusion masks, rectangle lights, and character, NPC, Ghoul2 and weapon shadows. Also settings
  in the graphics menu, the bake workflow, and safe caching and validation.
- Naboo Theed keeps its own baked lighting as the default; DevoGI is only an option there. Rend2 maps keep their own
  lighting unless the player turns DevoGI on.
- User decision (2026-12-13): Naboo Theed keeps its baked lighting from the source .blend as it is. Every other tworld
  map (WoW exports and any others without source lighting) uses the new DevoJK-based lighting.
- DevoGI goes into our tworld compiler wherever it helps, including WoW maps (a toggleable "WoW lighting" option).
- Turning DevoGI off restores NicJK's lighting exactly. Everything stays client-side.
- Performance first: measure every stage, and avoid slowing maps down when DevoGI is off.

## Architecture map (short)

| DevoGI part | Where it lives in DevoJK | Depends on | In NicJK |
|---|---|---|---|
| Bake core: light gathering, CPU ray tracer, bounces, AO, probes, masks, `.DAT` I/O | `devogi_core.cpp/.h` (9.6k lines), `devogi_gpu.*` + `devogi_trace.comp` (own Vulkan device) | only the `dgHost` callbacks | drop in unchanged (shared with DevoQ3Map2) |
| Engine glue: lightmap hook, vertex colours, probe entity light, cache, rebake prompt | `tr_devogi.cpp` (bake half), `tr_bsp.cpp` `R_LoadLightmaps`, `tr_light.cpp` | lightmap atlas, shader text index | adapt (stage 1) |
| Live lights: 128-light UBO, CPU tile/slice culling, mask channels, rectangle lights | `tr_devogi.cpp` (live half), `pbr.glsl` uber-shader | EternalJK PBR, GPU dlights, draw items, descriptor sets 10-12 | needs the base (stage 2) |
| Shadows: depth atlas, two sun cascades, four light cubes, PCF | `vk_devo_shadow.cpp`, `tr_main.cpp`/`tr_scene.cpp` shadow views | draw items (depth-only twins), PBR shader sampling | needs the base (stage 2), or a NicJK-native path |
| SSAO, cubemaps, screen-space reflections | EternalJK `vk_ssao.cpp`, cubemaps, DevoJK's SSR | float colour buffer, PBR | with the base (stage 2) |
| Settings | four `japro/ui/jamp/*.menu` files, about 50 `r_devoGI_*` cvars | - | NicJK's graphics menu (stage 3) |
| NicJK cooked world (tworld) | `tr_tworld.cpp`, `shaders/glsl/tworld/*` | its own sets 5-7, baked shadow map, `.tgi` GI | stays; DevoGI feeds it from the compiler (stage 4) |

## Stages

1. **B1, DevoGI bake on NicJK's current renderer (low spec).** Drop in the core, then port `tr_devogi.cpp`'s bake half: the
   lightmap hook with a variable page size, vertex colours, probe entity light, `.DAT` cache and validation, the bake
   status overlay, and in-game bake commands. No shader or descriptor changes. Skipped automatically on maps with a
   `.tworld` (Naboo) and on rend2-lit maps unless forced. Offline baking uses DevoQ3Map2 (same files), added to our tools
   with a script. Off by default; `r_devoGI 0` gives exactly today's lighting. Test on ffa5, Korriban and a stock map.
2. **The EternalJK base plus DevoGI high spec.** Bring DevoJK's rd-vulkan base (PBR line: draw items, PBR uber-shader,
   tangents, HDR/deluxe lightmaps, GPU dlights, SSAO, cubemaps) into NicJK as a 3-way transplant: 18 files and about
   1,050 conflicting lines, as measured. Keep NicJK's seven fixes, `r_shaderPBR` models and the cooked world. The cooked
   world gets its own pipeline layout and draws as a draw-item callback. Then DevoGI's live lights, clustered culling,
   masks, rectangle lights and the shadow atlas (character, NPC, Ghoul2 and weapon shadows). Benchmark Naboo, Korriban
   and ffa5 against beta 11.1 before and after. DevoJK's renderer measured 12 % slower on ffa5 with DevoGI off, so the
   goal is no slowdown when DevoGI is off.
3. **Settings and tools.** A DevoGI section in NicJK's graphics menu: on/off, low/high spec, quality, intensities,
   shadow quality, resolution and distances, coloured light, rectangle lights, bake and delete-cache buttons, and the
   GPU profiler. Debug views for lights, clusters, masks, shadow maps, GI and AO.
4. **Cooked world and WoW maps.** Use `devogi_core`'s tracer and light model in our tworld bake (per vertex, as
   `bake_devogi_tworld` did in the Naboo experiment). The live sun shadow atlas covers tworld casters and receivers in
   high spec. A WoW-lighting option for WoW maps (WoW's sun, ambient, fog and sky per map plus DevoGI bounce and sun
   shadows), off by default for Naboo.

Each stage builds, runs and is checked in game before the next one starts. Progress, modified files, decisions, known
limits and test results go in `PROGRESS.md`.
