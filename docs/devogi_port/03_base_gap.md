# 03 - The base gap between NicJK's and DevoJK's rd-vulkan

Measured 2026-12-13. NicJK = `devogi-port` at 7b0c9b79b (NicJK_Unlimited). DevoJK = `devojk_src` master 5c83df009 (2026-12-11).
Line counts exclude `shaders/spirv/*` and `vulkan/*` (generated SPIR-V and Khronos headers) unless stated. Trial merges used
`git merge-tree --write-tree`. It writes objects only: no refs, no checkout, no commit.

## 0. Summary

- The real merge base is **fe2dffdb6 (2022-06-23)**, a JKSunny commit. DevoJK's history is linear: JKSunny's PBR line of
  EternalJK Vulkan (169 upstream commits, ending 1d212c87d on 2026-09-26), then 167 DevoJK commits.
- NicJK's rd-vulkan follows taysta/TaystJK master, last merged 2026-11-10 (9455b8d77, taysta 77851b2c2, called **T** below).
  That already contains the non-PBR half of JKSunny's work: Ghoul2/MD3/surface-sprite VBOs, indirect draws inside
  `vk_shade_geometry.cpp`, lightmap atlas, refraction, the shared C/GLSL header, the memory rework and the render-pass refactor.
  **62 of the 169 upstream commits are already in NicJK** under the same subject (23 of them patch-identical).
- So the gap is **107 PBR-line commits**. Measured as a tree diff T -> P (P = 1d212c87d, DevoJK's last upstream commit), that is
  about **+10,000 / -3,500 lines of real code in 60 files**, plus about 36,700 lines of vendored code (json.hpp, stb_image.h,
  mikktspace).
- DevoGI itself (P -> 5c83df009) is **+17,578 / -136 in 46 files**. About 12.7k of that is new files. It is almost purely additive.
- NicJK's own rd-vulkan work (T -> 7b0c9b79b) is **+5,506 / -63 in 36 files**. 3,867 of those lines are the cooked world
  (`tr_tworld.cpp` plus `tworld.vert/.frag`).
- A plain `git merge` explodes: **52 files, about 450 conflict hunks and 10,100 conflicting lines**. Both sides re-applied the
  same JKSunny work under different hashes. A **3-way transplant with T as base** is small: **18 files, 43 hunks, 949
  lines** for the base alone, and **20 files, 49 hunks, 1,048 lines** for base plus DevoGI. The textual conflicts are
  therefore cheap. The real cost is semantic (see section 3).

## 1. DevoJK side since the merge base

336 of DevoJK's 374 commits since fe2dffdb6 touch rd-vulkan: 165 JKSunny, 1 Sunny, 3 tayst, 167 DevoJK Team.

### 1.1 The 107 upstream commits NicJK lacks, grouped

Lines are the T -> P tree diff per file group (added/removed). Hashes are DevoJK's.

| Group | Key commits | Files (T -> P) | ~Lines |
|---|---|---|---|
| **PBR materials** (`USE_VK_PBR`, `PER_PIXEL_LIGHTING`, BRDF LUT, packed physical maps, specular workflow, normal-map generation from albedo) | 75e553b63, ccdfd95bd, 84d03a7cb, 4ceb3385a, 9f0e3d109, b7d25634e, af7e4c938, 403f0ab75, 55359e917, 439d5b08a | `common/pbr.glsl` +148, `brdflut.frag` +92, `vk_normalmap.cpp` +334, `normalmap.comp` +35, most of `tr_shader.cpp` +567/-293, `gen_frag.tmpl` +205/-235, `gen_vert.tmpl` +132/-79, `global.h` +116 | 1,700 |
| **Cubemaps / reflections** | fabd2b9c2, d0f125aab, d2d21e0e3, ba9692c58, a49ab54fb, df2152f2b | `vk_cubemap.cpp` +489, `prefilterenvmap.frag` +122, `irradiancecube.frag` +56, `filtercube.*` +28, json (env.json) | 700 |
| **Draw items** (rend2-style deferred `Pass`/`DrawItem`, `RB_DrawItems`, `tr_allocator`) | 16f348f08, 086aa0598, b3b95ad87, 819cf6ce7 (rend2 workflows), 641788569 (forces VBO+FBO) | `tr_backend.cpp` +608/-341, `vk_shade_geometry.cpp` +621/-300, `tr_allocator.*` +150, `tr_sky.cpp`, `vk_debug.cpp` | 1,500 |
| **Tangents** (MikkTSpace) | 982ae70ce, f898a68a5, 52676bd6c | `vk_mikktspace.cpp` +353, `vk_vbo.cpp` +141/-43, `tr_curve.cpp` +168, `tr_surface.cpp` +93 (+2,044 vendored) | 750 |
| **Lightmaps** (HDR + deluxe, lightdir from the lightgrid, collapsed styles) | 397ec2de8, 4c2f70bf2, 06f97a52b, 8b1a33214 | `tr_bsp.cpp` +936/-63, `tr_light.cpp` +62, `stb_image.h` (HDR, vendored) | 1,000 |
| **SSAO + depth extract** | 85c87af1b | `vk_ssao.cpp` +182, `vk_depth.cpp` +130, `ssao*.frag/.glsl` +466, `depth_extract.tmpl` +41 | 820 |
| **GPU dlights** (`r_dlightMethod`, `VK_DLIGHT_GPU`, light UBO) | 3e48f726e, 5f3502b1d, eb94578cf | `tr_backend.cpp` (`vk_update_light_constants`), `global.h` light structs, `vk_init.cpp` +78 | 400 |
| **Post / float colour buffer, render passes** | 7e54930fb, 4824a879e, 32d0f0df3, dab39cb82 ("hardware" fog), bb7096722 | `vk_frame.cpp` +326/-198, `vk_renderpass.cpp` +285, `vk_attachments.cpp` +219/-91, `vk_pipelines.cpp` +455/-238, `vk_shaders.cpp` +143 | 1,800 |
| **Lightgrid visualiser** | b94d4cba0, 4bb206ae7, 3605d43a7, 8b422745d | `vk_lightgrid.cpp` +219, `lightgrid.*` +90 | 310 |
| **Misc** (Ghoul2 VBO and MD3 VBO variants on the PBR line, gore VBO, upload queue, descriptor refactors, clang fixes) | ee0cca48f..f64eedc97, ddc14ba7a, d4b0dca34, ff476217d, e1df7aae3, 39abeb349 | `tr_model.cpp`, `tr_ghoul2.cpp` +108/-398, `G2_misc.cpp`, `vk_image.cpp` +351 | 1,000 |

T also has rd-vulkan changes that P lacks. A transplant must **keep** them:
- ffc2997de (Ghoul2 slot crash)
- 38ec52ff4, 00ba98541 (vid_restart / failed init)
- cd704aa7f (ref exports)
- df4164884 (libjpeg-turbo in `rd-vulkan/CMakeLists.txt`, which the Steam CI builds need)
- 6ddb6ef3a (`r_vbo_models` default off)
- 181a565cd (16:9 splash)

### 1.2 What DevoGI's code actually calls into

The baker has no renderer dependency beyond its `dgHost` callbacks (`tr_devogi.cpp:179-412`): `devogi_core.cpp` 9,340
lines, `devogi_gpu.cpp` 510, `devogi_trace.comp`. Everything else hooks the base:

| Base feature | Used by DevoGI? | Where |
|---|---|---|
| Lightmap atlas (`tr.worldInternalLightmapping`, `lightmapAtlasSize`) | **Yes, deep.** Variable page size, mask atlas | DevoJK `tr_bsp.cpp:364-746`. NicJK has the atlas (`tr_bsp.cpp:180-260`), but with fixed `LIGHTMAP_WIDTH` |
| HDR lightmaps (RGBA16F) | Soft (LDR path exists) | DevoJK `tr_bsp.cpp:628-636` vs `672` |
| Deluxe maps | No (DevoGI skips their pages) | `tr_bsp.cpp:386` |
| PBR uber-shader (`PER_PIXEL_LIGHTING` in `gen_frag.tmpl`, `pbr.glsl`) | **Yes, for every live or low-spec-shadow effect.** DevoGI adds +563 lines to `gen_frag.tmpl` and +656 to `pbr.glsl`, all inside `PER_PIXEL_LIGHTING` (`gen_frag.tmpl:323, 566`; switched on by `global.h:6, 16-22`) | |
| GPU dlights (`vk.useGPUDLight`, light UBO binding 2) | **Gate.** No high spec, and no low-spec character shadows, without it | `tr_devogi.cpp:719-721`, `vk_init.cpp:537` (`maxBoundDescriptorSets < 11` disables it) |
| Draw items | Yes: depth pre-pass, depth-only twins, shadow views | `tr_backend.cpp:777-983` (`RB_DevoPrepassItem`, `RB_DrawItems(..., depthOnly)`, `RENDER_PASS_DEVO_SHADOW`) |
| Descriptor sets 5-12, `VK_DESC_COUNT 13`, uniform binding 7 | Yes | `global.h:37-46, 65` |
| Cubemaps | Soft (reflection dimming, `r_devoGI_debugSkip 4`) | `gen_frag.tmpl:929-989` |
| MikkTSpace tangents | Indirect (`CalcNormal`, parallax) | |
| SSAO | No. Only `vk.ssaoActive` in the post-pass test | `tr_backend.cpp:1469-1471` |
| Post pass (`vk_postfx_pass`) | Motion blur and SSR only | `tr_backend.cpp:1469-1499`, `vk_frame.cpp` +258 |
| Probe entity lighting | Own code, hooks `R_SetupEntityLighting` | `tr_light.cpp:292, 451` |

The pure "full bake" mode (`r_devoGI_live 0`, `r_devoGI_lowShadows 0`) needs only four things: the lightmap loader hook, the
vertex-colour patch (`tr_bsp.cpp:3566`), the probe entity lighting and cvar registration (`tr_init.cpp:1019`). The bake output
is plain lightmap RGB, so NicJK's existing generic shaders can draw it.

## 2. NicJK side since the merge base

2,683 commits. 237 of them touch rd-vulkan: 86 are NicJK's own (jdmter1991), the rest are taysta/tayst/JKSunny via the TaystJK merges.
Own work relative to T, by feature:

| Feature (commits) | Files (T -> NicJK lines) | Hook points |
|---|---|---|
| **Cooked world** (d555f9291 .. e444e8fd6, about 45 commits 2026-11-24 .. 12-07) | `tr_tworld.cpp` +2,849 (new), `shaders/glsl/tworld/tworld.vert/.frag` +1,018 (new, own compiler `naboo/tools/compile_tworld_shaders.py` -> `spirv/tworld_data.c`) | `tr_bsp.cpp:2423` `R_LoadTWorld`; `tr_world.cpp:1691` `R_AddTWorldSurface`; `tr_surface.cpp:2367` `SF_TWORLD` -> `RB_SurfaceTWorld` (immediate `qvkCmdDrawIndexed`); `tr_light.cpp:290` `R_TWorldEntityLight`; `tr_local.h:894, 2028-2047, 2091`; `vk_local.h:277` `TYPE_TWORLD`, `921-922`, `1133-1134`; `vk_pipelines.cpp:58` (10 vertex attribs), `153-155` (sets 5-7), `268`, `768-770`; `vk_shade_geometry.cpp:860-866`; `vk_shaders.cpp:26, 164-165, 301-302`; `vk_bloom.cpp:36`; `global.h:19-22` (`VK_DESC_TWORLD_EXTRA/GI/SHADOW2` = 5/6/7, `VK_DESC_COUNT 8`); `tr_init.cpp:1152` |
| **Shader-level PBR on models + .mtr** (d343199b8; docs a660d75c3) | `gen_frag.tmpl` +85, `gen_vert.tmpl` +7, `tr_shader.cpp` +97 (`.mtr` at `3004-3028`), `vk_shade_geometry.cpp:2632-2696` (normal/ORM bound into the **tworld slots 5 and 7**), `vk_shaders.cpp` +16, `compile_pbr.py` -> `spirv/pbr_data.c`, `global.h` entity UBO `pbr` vec4 | `r_shaderPBR` (`tr_init.cpp:220, 970`) |
| **layerModulate / second UV on Ghoul2** (a1939874e) | `vk_vbo.cpp` +47, `tr_shader.cpp` +42, `compile_mul2x.py` -> `spirv/mul2x_data.c` | |
| **GPU profiler** (9cd8b4110, adapted from DevoJK aeeedc2a7) | `vk_gpuprofile.cpp` +222 (new) | `tr_backend.cpp:298, 1069, 1115`; `vk_frame.cpp:412, 510, 630, 670`; `tr_cmds.cpp:445`; `tr_init.cpp:781`; `vk_init.cpp:633` |
| **Flare depth fix** (from DevoJK 68454d500) | `vk_flares.cpp:220-229` (`r_flareDepthFix`) | DevoJK has the same fix, so it duplicates |
| **LOD hysteresis** (46ff65f83, 9ce0d8781) | `tr_tworld.cpp`, `tr_ghoul2.cpp:917-1081` | |
| **Engine fixes 1/2** (0f86e7008, cf3d90b33) | `tr_ghoul2.cpp` +95, pipeline cache on disk `vk_init.cpp` +24, `vk_instance.cpp` | |
| **misc_bsp parts** (2aa956d6c, ff706b9c7) | `tr_world.cpp:660-755` +132, `tr_bsp.cpp:1746` | |
| Pipeline lookup cache, 4095 entities, DDS loader, 65536 G2 slots, swapchain SUBOPTIMAL throttle (a7945bfb5, 7ce16584d, 6acbc890a, 61805a6f9, fceebf9e9) | `vk_pipelines.cpp` +37, `tr_main.cpp` +29, `vk_image.cpp` +149, `G2_API.cpp` +37, `vk_frame.cpp` +13 | |

NicJK avoids regenerating the big permutation blob. `spirv/shader_data.c` is 15.2 MB in NicJK against **80.6 MB** in
DevoJK. Its own shaders live in sidecar blobs (`tworld_data.c`, `pbr_data.c`, `mul2x_data.c`, about 0.7-0.8 MB each).

## 3. File-by-file conflict forecast (bringing DevoJK's base into NicJK)

The transplant columns are real `merge-tree` hunks with base T: "base" means NicJK + P, "+GI" means NicJK + DevoJK HEAD.
Severity covers semantics as well as text.

| File | Transplant hunks base / +GI (lines) | Severity | What collides |
|---|---|---|---|
| `vk_pipelines.cpp` | 7 / 7 (84) | **High** | Vertex attribs 10 (tworld) vs 8 (tangent/lightdir layout) at `:58`. `set_layouts[5..7]` = tworld samplers vs PBR BRDF/normal/physical (`:175-193`). `TYPE_TWORLD` pipeline (`:406`). NicJK `def->pbr` model PBR and `mul2x` module selection (`:943-1027`) vs EternalJK's permutation selection |
| `shaders/glsl/global.h` | 2 / 2 (33) | **High** | Descriptor numbering: NicJK 5-7 = tworld, `VK_DESC_COUNT 8`; DevoJK 5-9 = PBR, 10-12 = DevoGI, `COUNT 13`. Entity UBO: NicJK `pbr` vec4 vs EternalJK `specularScale` (`:240`). Changes the C/GLSL shared struct, so every SPIR-V must be rebuilt |
| `vk_shade_geometry.cpp` | 4 / 4 (133) | **High** | NicJK model PBR binds normal/ORM into slots 5/7 (`:2632-2696`). EternalJK binds PBR/deluxe/cubemap/DevoGI masks (DevoJK `:3105-3113`). `vk_tworld_*` helpers survive |
| `tr_backend.cpp` | 2 / 2 (13) | **High (semantic)** | Text is easy: GPU-profiler marks at `:309, :1617`. But with draw items the surface loop only *records* `DrawItem`s, and `RB_SubmitRenderPass` (DevoJK `:964-983`) draws them later. NicJK's `RB_SurfaceTWorld` issues `qvkCmdDrawIndexed` immediately, so it would run **before** every BSP/model item of the pass, and its blended second pass would draw before opaque world items. It needs a callback DrawItem or a split submit. The profiler marks must move into `RB_DrawItems`, and DevoJK's own `vk_devo_profile_*` duplicates `vk_gpuprofile.cpp` |
| `tr_shader.cpp` | 5 / 5 (137) | Medium | Both read `.mtr`: NicJK `:3004-3028` "as rend2 does" and EternalJK `:3228`. Normal/physical auto-detect (`FinishShader`) vs NicJK `normalMap/ormMap` stage keys, plus layerModulate |
| `tr_init.cpp` | 5 / 5 (91) | Low | cvar blocks (`r_shaderPBR`, `r_gpuProfile`, tworld cvars vs `r_normalMapping`, `r_ssao`, `r_dlightMethod`, `r_devoGI_*`) |
| `tr_local.h`, `vk_local.h` | 3+2 / 3+2 (97) | Medium | `SF_TWORLD`, `TYPE_TWORLD`, prototypes vs `DrawItem`/`Pass`, `viewParms_t.devoShadow/targetCube`, `vk.useGPUDLight` |
| `vk_image.cpp` | 1 / 1 (135) | Medium | NicJK DDS/BC7 loader (+149) vs the upload queue and RGBA16F lightmap formats |
| `vk_frame.cpp` | 1 / 3 (26) | Medium | Profiler begin/end vs DevoJK profile + SSR + motion blur (+258). SUBOPTIMAL throttle (`fceebf9e9`) |
| `vk_flares.cpp` | 0 / 3 (39) | Low | The same DevoJK flare fix twice: keep one |
| `gen_frag.tmpl` / `gen_vert.tmpl` | 2 / 2 (131) + 2 (39) | **High (rebuild)** | NicJK `USE_PBR` (`:48, :498`) + mul2x vs EternalJK `PER_PIXEL_LIGHTING` + DevoGI. The whole `shader_data.c` (and `compile_pbr.py`/`compile_mul2x.py` sidecars) must be regenerated: `shader_data.c` merges as a binary-like conflict |
| `tr_bsp.cpp` | 1 / 1 (10) | Medium | Text: the misc_bsp world VBO guard (`:3580`). DevoGI hooks `R_LoadLightmaps` (DevoJK `:364-746`). NicJK's `R_LoadTWorld` sits at the end of `RE_LoadWorldMap` (`:2423`), so they do not overlap |
| `tr_light.cpp` | auto-merged | **Semantic** | `R_TWorldEntityLight` (NicJK `:290`) and `R_DevoGI_EntityLighting` (DevoJK `:292`) both override entity light. Tworld must win, and DevoGI must be off on maps with a `.tworld` (Naboo's BSP has no lightmaps: 6 draw surfaces) |
| `tr_world.cpp`, `tr_main.cpp`, `tr_scene.cpp` | 1 / 1, 2 / 2, 0 / 0 | Low-Medium | misc_bsp part vis (`:753`), entity limit 4095; DevoGI shadow views in `tr_main.cpp:1403-1679`, `tr_scene.cpp:659-684` |
| `vk_vbo.cpp`, `vk_shaders.cpp`, `vk_instance.cpp` | 1 each | Low-Medium | Second UV for Ghoul2 vs tangent streams; shader module tables (tworld/pbr/mul2x vs cubemap/ssao/lightgrid/DevoGI) |
| `CMakeLists.txt` (rd-vulkan) | auto | Low | Add 6 EternalJK + 7 DevoGI sources and mikktspace. **Keep** the turbo-JPEG include that P drops |
| `tr_tworld.cpp`, `tworld.*`, `vk_gpuprofile.cpp` | no conflict (NicJK only) | **Medium (semantic)** | They depend on `vk_update_descriptor`, `vk_bind_descriptor_sets`, `vk_append_uniform`, `vk.vboMdvActive`, `SF_VBO_MDVMESH`, `VK_DESC_UNIFORM_*_BINDING`. All of these still exist in DevoJK, but slot numbers and the pipeline layout change underneath them |

Descriptor-set budget: tworld 8 sets, plus EternalJK PBR/DevoGI 13, means about 16 if they are simply stacked. Tworld should get its own `VkPipelineLayout` and
keep slots 5-7 locally. DevoJK already drops GPU dlights below 11 sets (`vk_init.cpp:537`).

## 4. Port strategies

### (A) Base first: transplant the PBR line, then DevoGI almost as is

Steps:
1. On a branch, apply `diff(T, P) -- codemp/rd-vulkan codemp/rd-common` 3-way with T as base. That gives 18 files, 43 hunks.
   Revert the reversals of the 7 T-only fixes from section 1.1.
2. Give tworld its own pipeline layout. Retire NicJK's `r_shaderPBR` in favour of EternalJK PBR: same `.mtr` source, but
   check the look on NicSithSidious Vanilla and the other PBR models. Alternatively, rebase it onto `VK_DESC_PBR_*`.
3. Make `SF_TWORLD` a draw-item callback so the opaque and blended order stays right. Move the profiler marks into `RB_DrawItems`.
4. Rebuild all SPIR-V (`compile_threaded`, 80 MB `shader_data.c`), plus the three sidecars.
5. Apply `diff(P, HEAD)` for DevoGI: about 6 more hunks, flares and profiler duplicates.
6. Benchmark Naboo, Korriban and ffa5 against beta 11.1.

**Effort:** about 8-12 working days of renderer work plus a benchmark round.

**Risk: high.**
- The whole BSP/model path changes for every map: draw items, uber-shader, forced VBO/FBO (641788569).
- On ffa5 the DevoJK renderer with DevoGI off measured **3.22 ms vs NicJK 2.88 ms (+12 %)**
  (`reports/DEVOGI_NABOO_EXPERIMENT.md` section 4). That runs against the performance-first rule, unless the PBR path stays off for
  stock maps.
- The tworld timing (95 % of Naboo's GPU time) must be re-verified.

**Gain:** full DevoGI (high spec live lamps, CSM, masks, reflections), EternalJK PBR/cubemaps/SSAO for stock maps, and easy
pulls from JKSunny later.

### (B) Adapt DevoGI onto NicJK's current renderer

Staged:
- **B1, bake only:**
  - Drop in `devogi_core.*`, `devogi_gpu.*` and `devogi_trace.comp/_spv.h` unchanged.
  - Port `tr_devogi.cpp` minus the live and shadow sections, about 1,000 of its 2,147 lines. The `R_DevoGI_FindShaderText` shim goes
    against NicJK's shader index.
  - Hook NicJK `R_LoadLightmaps` (`tr_bsp.cpp:180`). It needs a variable `lightmapSize` instead of `LIGHTMAP_WIDTH/HEIGHT`, the
    surface moves and the oversize-atlas fallback.
  - Add the vertex-colour patch, and the probe lighting in `tr_light.cpp` after the tworld check.
  - Force `r_devoGI_live 0, r_devoGI_lowShadows 0`. No shader, descriptor or draw-item changes.
  - Skip DevoGI when a `.tworld` loads.
  - The offline `.DAT` from DevoQ3Map2 is the same file.
  - **About 2-4 days, low risk.** Stock-map frame cost is unchanged: the output is just lightmap texels.
- **B2, low-spec character shadows:**
  - `vk_devo_shadow.cpp` (290 lines) and the shadow views in `tr_main`/`tr_scene`.
  - Depth-only drawing without draw items, through the immediate `vk_draw_geometry` path with a depth-only pipeline variant.
  - About 60 lines of the `pbr.glsl` shadow test grafted into NicJK `gen_frag.tmpl` for lightmapped stages.
  - A sidecar SPIR-V like `pbr_data.c`.
  - One descriptor set (`VK_DESC_DEVO_MASK`/shadow) beyond 8.
  - **About 4-6 more days, medium risk.**
- **B3, high spec:** this needs a per-pixel world lighting model, GPU light lists, normal maps on BSP surfaces and tangents.
  That is re-implementing most of the PBR line, so B3 means doing (A).

### Recommendation: **B (B1 now, B2 only on request), with A kept as the path if high spec is ever wanted.**

1. DevoGI's only target is BSP lightmaps. Naboo draws from the cooked world, and its DevoGI test was closed by the user on
   2026-12-05. The value is on stock and Korriban-like BSP maps, and B1 delivers the bake there.
2. B1 touches 4 existing NicJK files (`tr_bsp.cpp`, `tr_light.cpp`, `tr_init.cpp`, `CMakeLists.txt`) plus about 12.5k lines
   of self-contained new code. The cooked world, `r_shaderPBR`, the profiler, the SPIR-V sidecars and the Steam CI build stay as they are.
3. A changes the draw path of every map and carries a measured +12 % frame-time cost on ffa5. Every Naboo/Korriban figure would
   have to be re-benchmarked. That conflicts with performance-first and with the Naboo exact-look rules.
4. The textual merge cost of A is now known to be small (about 1,050 lines with T as base). If the live look is wanted later,
   A can be scheduled as its own renderer project, and B1's files carry over unchanged.

## 5. rend2

- CMake: `BuildMPRdVanilla` -> `rd-nicjk_<arch>` from `codemp/rd-vanilla`; `BuildMPRdVulkan` -> `rd-vulkant_<arch>` from
  `codemp/rd-vulkan`; `BuildMPRend2` -> `rd-rend2t_<arch>` from `codemp/rd-rend2` + `shared/rd-rend2` (root `CMakeLists.txt:39-45,
  188-190`; `codemp/CMakeLists.txt:63-75`). DevoJK names its Vulkan target `rd-vulkan_<arch>` (`CMakeLists.txt:156`).
- rd-vulkan compiles no rend2 source. It shares only `rd-common` (`codemp/rd-vulkan/CMakeLists.txt:108-119`).
- DevoGI touches neither `rd-rend2`, `shared/rd-rend2` nor `rd-common`. P -> HEAD changes one line outside rd-vulkan
  (`shared/sdl/sdl_window.cpp`).
- rend2 is involved only indirectly:
  - EternalJK's draw items, allocator and lightmap atlas are ports of rend2 designs (16f348f08, 819cf6ce7, 06d3325ed).
  - NicJK's `.mtr` reading copies rend2 behaviour.
  - DevoGI deliberately skips "rend2 maps" that ship `maps/<name>/lm_0000.hdr`, `lightgrid.raw` or `vertlight.raw`
    (`tr_devogi.cpp:545-571`).
- The tworld-on-rend2 work lives in the separate Theed Rend2 repos, not in `rd-rend2t`. No `tworld` code exists in
  `shared/rd-rend2`.
- rd-common: P lacks TaystJK's newer `tr_font.cpp`/`tr_image_tga.cpp`/`tr_types.h` (-149 lines vs T). NicJK adds
  `tr_animremap_gla.h` and 5 lines each to `tr_public.h`/`tr_types.h`. DevoJK's DLL nevertheless loaded in NicJK's engine on
  2026-12-04. A transplant should keep NicJK's rd-common.

## 6. Licences

- Both repos: `LICENSE.txt` = GNU GPL version 2 (June 1991).
- OpenJK-derived files on both sides carry the standard header: Id 1999-2005, Raven 2000-2013, Activision 2001-2013, OpenJK
  2013-2015, "GNU General Public License version 2". That includes EternalJK's new files, e.g. `vk_cubemap.cpp`, `vk_ssao.cpp`,
  `vk_mikktspace.cpp`.
- DevoGI files (`devogi_core.*`, `devogi_gpu.*`, `tr_devogi.cpp`, `vk_devo_shadow.cpp`) say "DevoJK by Devoted ... GPLv2", with no
  copyright line. `devogi_core.cpp` credits Panko-Renderer (MIT) ideas. `vk_motionblur.cpp` has the OpenJK header.
- Vendored code is GPL-compatible: `json.hpp` (nlohmann, MIT), `mikktspace.c/.h` (zlib-style), `stb_image.h`/`stb_dxt.h` (MIT /
  public domain).
- NicJK's `tr_tworld.cpp` and `shaders/glsl/tworld/*` have **no** licence header; they fall under the repo GPL-2.0. Add the
  OpenJK-style header when touching them. `vk_gpuprofile.cpp` already credits DevoJK.
- Any ported DevoGI file keeps "DevoJK by Devoted, GPLv2", and each commit names DevoJK master 5c83df009.
