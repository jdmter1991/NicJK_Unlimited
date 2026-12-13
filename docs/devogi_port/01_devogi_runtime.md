# 01 - DevoGI runtime: architecture and dependency map

Source: DevoJK master `5c83df0092a3` (2026-12-11), `devojk_src/codemp/rd-vulkan/`. All paths below are relative to that folder unless noted. Line numbers are 1-based for that commit.

## 0. One-paragraph summary

DevoGI is two layers. (1) An engine-free CPU/GPU **baker** (`devogi_core.cpp` + `devogi_gpu.cpp` + `devogi_trace.comp`), shared word for word with the DevoQ3Map2 compiler. It re-extracts light sources from the BSP and its shaders and ray-traces new lightmaps, vertex colours, a probe grid, per-lamp shadow masks and a "live" split. It writes them to `maps/<map>_HI_GI.DAT` / `_LO_GI.DAT`. (2) A **renderer glue + runtime** layer (`tr_devogi.cpp`, `vk_devo_shadow.cpp`, many small hooks in the EternalJK Vulkan renderer, and `pbr.glsl` / `gen_frag.tmpl`). It replaces the lightmap lump at load time and lights models from the probes. Every frame it pushes a 128-entry light list, a sun, two sun cascades and up to 4x6 point-light shadow tiles into the existing light UBO. The work runs on EternalJK's GPU dynamic-light path (`VK_DLIGHT_GPU`, `vk.useGPUDLight`) inside the PBR uber-shader. There is no separate lighting pass or compute culling: tile and slice culling happens on the CPU into UBO bitmasks.

---

## 1. Subsystems and data flow

### 1.1 Call graph (load time)

Documented in `tr_local.h:2887-2894`:

| Caller | Callee | Purpose |
|---|---|---|
| `RE_LoadWorldMap_Actual` (`tr_bsp.cpp:3560`) | `R_DevoLights_Extract` (`tr_devogi.cpp:2064`) -> `DG_ExtractLights` (`devogi_core.cpp:8260`) | find lamps and sun |
| `R_LoadLightmaps` (`tr_bsp.cpp:380`) | `R_DevoGI_Process` (`tr_devogi.cpp:571`) | load or bake; returns replacement lightmap lump |
| `RE_LoadWorldMap_Actual` (`tr_bsp.cpp:3566`) | `R_DevoGI_PatchVertexColors` (`tr_devogi.cpp:1971`) | new vertex colours, lightmap moves, smooth normals |
| `R_LoadLightmaps` (`tr_bsp.cpp:629,672`) | `R_DevoGI_LightmapAlpha` (`tr_devogi.cpp:852`) | baked sun visibility into the lightmap alpha |
| `R_LoadLightmaps` (`tr_bsp.cpp:477-487, 697-746`) | `R_DevoGI_LampMask` / `R_DevoGI_LightDirMap` | upload mask atlas (`image_t::devoMask`, `tr_local.h:309`) |
| `tr_bsp.cpp:901` | `R_DevoGI_FreeLampMasks` | free CPU copies |
| `R_SetupEntityLighting` (`tr_light.cpp:292`) | `R_DevoGI_EntityLighting` (`tr_devogi.cpp:983`) | model light from probes (replaces lightgrid) |
| `R_LightDirForPoint` (`tr_light.cpp:451`) | same | per-vertex light dir for world verts |

### 1.2 Light extraction (`DG_ExtractLights`, `devogi_core.cpp:8260-8792`)

- **Sun**: first `SURF_SKY` shader with `q3map_sun` / `q3map_sunExt` / `sun` (`gi_parse_sun`, 7792: rgb, intensity, azimuth, elevation). Otherwise `gi_sky_find_sun` (7829) looks for a small pure-white disc in the skybox faces, with intensity fixed at 65 (8328).
- **Emissive shaders**: `gi_parse_light_shader` (7575). Takes `q3map_surfacelight`, or infers strength for glow/additive stages with no surfacelight, starting from `r_devoLights_glow` (4000). Subdivide comes from `q3map_lightsubdivide` (default 120, min 8). Colour follows the q3map2 order: lightRGB, lightImage, editorImage, first stage, shader name. Emitting triangles are binned into subdivide-sized patches (8368-8426). Coplanar, touching patches of one shader are merged into one rectangle when the group fills at least 80 % of its rectangle (8439-8537). Each patch becomes a `devoLight_t` with `photons = value*area*0.25`, `radius = clamp(32,4096,sqrt(photons))`, and `axisU/axisV/halfU/halfV` (8539-8594). Big unlit emitters (>256x256 units) are not lamps: they glow through the bounce pass as texture emitters (8349-8366, 6278-6315).
- **Light entities** left in the BSP: `gi_parse_lights` (1466) -> point lights, group `gi_entityGroup` (8598-8616).
- **Flares** (`MST_FLARE` surfaces): point lights at 300x7500 photons with `clearance=32` and `softRadius=16` (8618-8679).
- **fx_runner effects** whose fxFile name contains fire|flame|torch|glow|light|lamp|plasma|ember|brazier|candle, and whose particles glow (`gi_effect_light_color`, 8146). They become 3x-strength point lights with soft core `DG_FIRE_CORE=128` (header `devogi_core.h:221`). The fixture gets `shader=-2` (8691-8761, 5680-5681).
- **Lamp models** (`gi_model_lamps`, 7977): implemented but disabled (`(void)gi_model_lamps`, 8285).
- **Fingerprint** `gi_lightsHash`: FNV over every shader name and the tokenised text of every shader (8770-8787). Shader text comes from `R_DevoGI_FindShaderText` (`tr_shader.cpp:2539`) through `dgHost::shaderText`.
- **Rend2 maps**: DevoGI stays off if `maps/<m>/lm_0000.hdr|.tga`, `lightgrid.raw` or `vertlight.raw` exists (`R_DevoGI_IsRend2Map`, `tr_devogi.cpp:552`).
- **Preview only**: `R_DevoLights_AddToScene` (`tr_devogi.cpp:2080`, called from `tr_scene.cpp:540`, `r_devoLights 1`) pushes the nearest lamps as ordinary dlights. Console command `devolights` (`tr_init.cpp:785`).

### 1.3 The bake (`DG_Bake`, `devogi_core.cpp:6197`, ~1300 lines)

Stages, with progress fractions from `gi_progress_stage`:

1. Geometry and BVH (6320-6323).
2. Unshare lightmaps (`gi_unshare_lightmaps`, 1917): adds pages, emitted as `dgLightmapMove`.
3. GPU tracer upload (6337-6360).
4. Texels at `128*scale` per page (`gi_build_texels`) and normal maps (`gi_load_normal_maps`, 1644).
5. Keep samples out of walls (6385).
6. Calibrate lamp groups against the original lightmap (`gi_calibrate`, 3262; "Matching lamp brightness", 6582); `lampBoost` applies to every group except the sun (6600).
7. Direct light with soft shadows (6605; `gi_direct_point` 2980, rectangle form factor `gi_rect_form_factor` 2918).
8. Bounces (6775).
9. Contact AO (6937).
10. Models and vertex colours (7388).
11. Probes (5476).
12. Live split (`gi_build_live` 6161: bounce maps 5318, light dir 6110, fixtures 5625, lamp masks 5729, probes 5440).

Tone shoulder `gi_shoulder` (5186): knee 170, room 85, exponential roll-off. The shader mirrors it exactly (`gen_frag.tmpl:887-901`).

**CPU vs GPU tracing.** `gi_trace` (1120) is a CPU BVH with Möller-Trumbore and a back-face bias of 0.25. `gi_trace_many` (3757) sends batches to `DG_GpuTrace` when `gi_gpuActive`, and falls back to `gi_trace_cpu` (3667) otherwise.

- GPU tracing covers gather/bounce rays (3819), the probe/blur grid (4317) and lamp-mask rays (6037).
- Direct light runs on the GPU only if `DG_SetGpuDirect(true)` (3702). No caller in the renderer sets it, so in-game direct light stays on CPU threads (`gi_parallel_for`, 2243, `std::thread`, `hardware_concurrency`).

`devogi_gpu.cpp` (510 lines) brings its own Vulkan instance and device. It `LoadLibrary("vulkan-1.dll")` / `dlopen("libvulkan.so.1")` itself, prefers a dedicated GPU and uses a compute queue, a staging upload of the scene, and host-visible ray/hit streaming buffers (header comment 1-16). It is independent of the renderer's `vk` device.

`devogi_trace.comp` (152 lines):
- `local_size_x=64`, 2D dispatch.
- std430 bindings 0 nodes, 1 tris, 2 rays, 3 hits.
- Push constants `{count, anyHit}`.
- Wide 2-child node layout, stack depth 40, two-sided triangles with back-face bias.

It compiles by hand into `devogi_trace_spv.h` with `glslangValidator -V --target-env vulkan1.0 --vn devogi_trace_spv` (`devogi_trace.comp:9-10`).

### 1.4 Outputs and bake file

**Names** (`R_DevoGI_BakeName`, `tr_devogi.cpp:436`): `maps/<map>_HI_GI.DAT` (high spec, `r_devoGI_live 1`) and `maps/<map>_LO_GI.DAT` (low spec).
- Legacy names `<map>.live.devogi` and `<map>.devogi` are accepted when reading.
- Files are written through `ri.FS_WriteFile`, so they land in the home path. Shipped copies are read through the normal FS search (pk3 too).

**Header** `devogiHeader_t` (`devogi_core.cpp:5210-5220`, packed, 36 bytes):

| Field | Meaning |
|---|---|
| `char magic[4]` | `"DVGI"` |
| `int32 version` | `DEVOGI_VERSION = 55` (346) |
| `uint64 bspHash` | BSP hash |
| `uint64 settingsHash` | settings hash |
| `int32 lightmapBytes` | size of the lightmap block |
| `int32 pageSize` | `128*scale` |
| `int32 numVertexColors` | RGBA count, 0 or the number of draw verts |

**Body**: RGB8 lightmap pages (BSP pages first, then added pages), then RGBA8 vertex colours, then tagged sections `{tag[4], int32 size, data}` (`DG_WriteCache`, 9002-9075):

| Tag | Content |
|---|---|
| `MATS` | `gi_lightsHash` u64, count, then {len, name, size-stamp u64} per image read (8893). Drives the "Texture and shader change detected. Rebake?" prompt. |
| `BNCE` | `bouncePageSize` i32, `relit` i32, RGBA8 bounce maps (RGB = bounce only, A = baked sun visibility). Page size is half the lightmap when `128*scale > 128` (5389-5391). |
| `PRBE` | `origin[3]`, `spacing` (64, grown x1.25 until <= 400 000 probes, 5451-5465), `dims[3]`; 18 half floats per probe (ambient cube +X-X+Y-Y+Z-Z bounce), valid byte, sun-visibility byte, 18 half floats direct |
| `LITE` | count, `dgFixture[]` (`devogi_core.h:133-142`, 64 bytes each: origin, normal, axisU, halfU/V, rgb, reach, shader, maskChannel), `hasSun`, `sunDir[3]`, `sunRgb[3]` |
| `MASK` | `lampsBaked` i32, then mask layers (RGBA8 per bounce pixel x 2..4 layers). Channel 3 = contact shadows (6172-6180). |
| `LDIR` | optional; RGBA8 per bounce pixel: RGB = direction to the dominant direct light (0..255 = -1..1, length = one-sidedness), A = direct share (`devogi_core.h:186-193`) |
| `MOVE` | count, `dgLightmapMove[]` {surf, page, dx, dy, scale} |
| `VLMP` | optional; RGB per draw vert: vertex-lit model light without the sun (high spec) |

**Validation** (`DG_ReadCache`, 9186-9240): magic, version, bspHash and settings match. `outBytes % pageBytes == 0`, `numPages >= bspPages`, `h.pageSize == 128*scale` (EQ bakes may use their own size up to `gi_maxScale`), `numVertexColors` is 0 or `numDrawVerts`, and the moves are sane. Mask size is normalised to whole layers.

**Hashes**:
- `gi_bsp_hash` (5222): FNV-1a over every lump's length and bytes.
- `gi_settings_hash_ex` (5245): FNV of a printf string of aa, sheen, version, exposure, rays, bounces*100+liveBounces, intensity, sky, liveSky, live/low revision (`DEVOGI_LIVE_REVISION 5`, `DEVOGI_LOW_REVISION 2`), sunBounceBlur, entityLights, ao, aoDirect, aoDistance, saturation, scale, relight and glow. `lb` and `nm` are appended only when they differ from 1 / are greater than 0.
- Legacy keys included `gi_lightsHash` (8821-8825).
- EQ key: `"DevoGI extreme v%d live%d"` (8841), accepted at any quality.

**Invalidation flow** (`tr_devogi.cpp:650-703`):
1. Exact match: use the file.
2. Materials changed, or the settings key mismatched but the file is otherwise valid: re-read with `DG_SetAcceptAnySettings(true)` and show an in-engine Y/N prompt (`R_DevoGI_AskRebake`, 308-412). It is Win32-only (`GetAsyncKeyState`), times out after 30 s, and remembers "No" in the `r_devoGI_keptBakes` CVAR_TEMP.
3. Otherwise bake, unless `r_devoGI_prebake 0`.

`r_devoGI_prebakeSet` can also bake the other mode's file first (612-644, which reads only the header).

### 1.5 What the renderer keeps from a bake (`R_DevoGI_Process` 3a/3b, `tr_devogi.cpp:714-836`)

**High spec** requires `r_devoGI_live 1`, `vk.useGPUDLight`, `live.relit`, and a valid bounce block. The lightmap lump becomes the bounce RGB at `bouncePageSize`, and its alpha becomes `gi_liveAlpha` (sun visibility).
- `gi_live` (fixtures, probes, masks, sun) stays resident.
- `LDIR` from the same file, or else resampled from the `_LO_GI.DAT` of the same map, becomes the last band of the mask image (748-781).

**Low spec** uses the full lightmaps. When `r_devoGI_lowShadows` is on, bounce alpha is bilinearly upsampled into the lightmap alpha (sun visibility, 795-818), and masks stay at bounce resolution (half), so `R_DevoGI_LampMaskScale` returns 2.

**Lightmap upload**: with the default `r_hdr 1`, lightmaps are `R16G16B16A16_SFLOAT`, and alpha is forced back to the baked sun visibility after `ColorToRGBA16F` (`tr_bsp.cpp:628-636`). The LDR path writes the same value into the byte alpha (672). An atlas that exceeds `maxTextureSize` falls back to one image per page (393-396).

**Mask image**: one RGBA8 image per atlas with the bands stacked vertically: layer0..layerN-1, then the optional LDIR band (`tr_bsp.cpp:480-486, 722-745`), flags `DEVO_MASK_FLAGS` (`tr_bsp.cpp:37`). It is bound as descriptor set 10 (`VK_DESC_DEVO_MASK`) from `vk_shade_geometry.cpp:3105-3113`, with whiteImage when absent. The shader samples band b with `DevoMaskBand` (`gen_frag.tmpl:279-284`), clamped half a texel inside the band.

**Vertex patching**: baked vertex colours are written into draw-vertex `color[0]`. In high spec, `LIGHTMAP_BY_VERTEX` surfaces get `VLMP`, or else a probe cube evaluated along the vertex normal (`tr_devogi.cpp:2009-2049`). `DG_SmoothMapNormals` rewrites the BSP normals.

**Models**: `R_DevoGI_ProbeCube` (941) trilinearly blends 8 probes, weighting invalid ones by 0.05.
- Low spec adds bounce + direct and derives ambient, directed and dir from the luma difference of the cube faces (1003-1024).
- High spec uses bounce only, averaged as ambient, with directed 0 (995-1000).
- Sun visibility goes to `trRefEntity_t::devoSunVis` (`tr_local.h:226`), then `vkUniformEntity_t.ambientLight.w` (`tr_backend.cpp:617`).

---

## 2. Low spec vs high spec: per-frame work

Mode flag to the shader: `devo_sun_dir.w` (`tr_devogi.cpp:1623-1640`). 0 = DevoGI live off, 1 = high spec, 2 = low spec with shadows.

| Per frame | Low spec (`r_devoGI_live 0`, `r_devoGI_lowShadows 1`) | High spec (`r_devoGI_live 1`) |
|---|---|---|
| Lightmap content | full bake (direct + bounce), A = sun vis | bounce only (+ live sky), A = sun vis |
| Sun shadow views | cascade 0 (and 1 if `r_devoGI_sunShadowFar`), **characters only**: no world (`tr_main.cpp:1679`), entities filtered by `R_DevoGI_IsCharacter` (`tr_main.cpp:1561`) | cascade 0 (+1), world (all opaque/see-through, back faces kept, `tr_world.cpp:145`, `tr_main.cpp:1403`) + entities + remembered static models (`tr_scene.cpp:659-684`) |
| Lamp shadow tiles | up to `r_devoGI_lampShadows` lights x <= 6 faces, characters only, only fixtures with a mask channel (`tr_devogi.cpp:1217, 1326`) | same count, all movers (models, brush movers, pickups; item-only views out to `r_devoGI_itemShadowRange`), never the world (`tr_main.cpp:1679`) |
| Light list | game dlights + shadow-slot fixtures + up to 4 strongest masked fixtures for bump shading (0 if an LDIR band exists) (`tr_devogi.cpp:1737-1786`) | game dlights + up to (128 - dlights) fixtures in PVS, ranked by `power/(d²+128²)`, x2 hysteresis for already-picked lamps, shadow lamps forced first, 1 s smoothstep fade in/out (1789-1958) |
| Shader on lightmapped pixels | baked light + `DevoBakedLamp` from LDIR (relief and highlights) + subtraction of baked sun/lamp light where a character's shadow map blocks it (`pbr.glsl:514-551, 752-762`) | bounce + `DevoBakedLamp` for the non-sun share (`gen_frag.tmpl:810-823`) + per-lamp specular inside its mask + live sun with CSM, min'd with baked sun vis on world surfaces (`pbr.glsl:306-334, 766-782`) |
| Models | probes bounce+direct (lightgrid replacement), game dlights | probe bounce + live sun (CSM) + live lamps (full diffuse+spec) |
| Prepass | `r_devoDepthPrepass` (both) | same |

High spec needs `vk.useGPUDLight`. Otherwise it logs and falls back to the full bake (`tr_devogi.cpp:719-721`).

---

## 3. Live lights

### 3.1 UBO layout (`shaders/glsl/global.h:250-335`, shared with C via the `STRUCT` macros)

`vkUniformLightEntry_t` is 64 B: `origin(vec4)`, `color(vec3)+radius`, `normal(vec4)`, `axis(vec4)`.

`origin.w` is a packed float: `type + 10*(maskChannel+1) + 1000*(shadowSlot+1)`.
- Types: 0 = game dlight (q3 falloff), 1 = DevoGI rect/surface lamp, 2 = omni lamp, 4/5 = "coloured" variants.
- 4/5 are dead in practice, because `DG_FixtureColored` returns false (`devogi_core.cpp:9161-9169`).

`normal.w` = `16 + 4*halfU*halfV/pi` (area softening, `tr_devogi.cpp:1956`). Fires add `128²` (1599-1600). `axis.xyz = axisU*halfU`, `axis.w = halfV`.

`vkUniformLight_t` header:
- `num_lights`, `devo_mask_layers`, `devo_blend_r1` (unused), `devo_mask_bands`
- `devo_sun_dir`, `devo_sun_color` (w = GPU units per lightmap step)
- `devo_shadow_mvp0/1`, `devo_shadow_params`, `devo_shadow_offset`
- `devo_lamp_shadow_params`, `devo_lamp_shadow[8]`, `devo_lamp_shadow_mvp[24]`
- `devo_tile_rect`, `devo_far`, `devo_view_fwd`, `devo_chan_mask[17]`
- `light[128]`, `devo_tile_mask[32*18]` (uvec4 each), `devo_slice_mask[32]`

That is about 19.6 KB at full size. Upload is truncated after the used lights unless the view has tiles (`tr_backend.cpp:588-593`).

Filled in `vk_update_light_constants` (`tr_backend.cpp:559-609`):
1. game dlights, with colour scaled by `radius/25`;
2. `R_DevoGI_FillLights`;
3. `R_DevoGI_TileLights`.

### 3.2 Attenuation (`pbr.glsl:190-204`)

`att = cosE * fade² / (d² + normal.w)` with `fade = 1 - d⁴/r⁴`, and `cosE = -dot(n, L)` for surface lamps. A lamp is rejected if `cosE*d < 1.5`. This matches the bake's `rgb*cosR*cosE/max(d²,16)` (`devogi_core.h:122-132`).

- Lamps below an arriving intensity of 0.0005 are skipped, and lamps are smoothstep-faded between 0.0005 and 0.001 (`pbr.glsl:637-648`).
- Game dlights keep `clamp(0.5*r²/d² - 0.5, 0, 1)` (180-185).

### 3.3 Area lights

`DevoRectLight` (`pbr.glsl:214-255`) computes the exact polygon form factor (4-edge contour integral), and L points to the nearest point on the rectangle. Within 3-4x the rectangle size it blends into the point formula; beyond that it is the point formula with the nearest-point direction (596-631).

### 3.4 Tiled and sliced culling (CPU)

`R_DevoGI_TileLights` (`tr_backend.cpp:410-556`):
- 32x18 screen tiles (`DEVO_TILE_COLS/ROWS`).
- 32 log-depth slices: `slice = floor(log2(max(z,16)/16)*4)`.
- Each light gets a 128-bit membership. Its sphere is projected conservatively with a one-tile margin; the slices it spans get a one-slice margin.
- A DevoGI lamp's radius is cut to `sqrt(maxRGB/0.0005)`, but not below 4x the rect extent.
- Portal, cubemap and shadow views get no tiles, so every light is visible everywhere there.

`devo_chan_mask[c]` lists the lights on mask channel c. `[16]` lists the lights drawn regardless: dlights, coloured lamps and shadow lamps (413-428).

Shader side (`pbr.glsl:433-497`):
1. `tileBits = tile_mask[tile] & slice_mask[slice]`.
2. On lightmapped surfaces in high spec, also AND with the union of channel masks whose sampled mask > 0 (channel 3 skipped).
3. Iterate set bits with `findLSB`.

Low spec caps the loop at `devo_far.x` entries. Test switches live in `devo_far.z = r_devoGI_debugSkip`.

### 3.5 Per-lamp occlusion masks

**Bake** (`gi_build_lamp_masks`, `devogi_core.cpp:5729-6060`):
1. Per bounce pixel, find the top 8 lamps by `power*cosR*cosE/max(d²,16)` (ignored below 0.5).
2. Build a conflict graph: two lamps conflict when the weaker gives at least 15 % of the stronger's light on a shared pixel.
3. Assign channels with DSATUR colouring into 15 channels (0-15, skipping 3). When a lamp finds every channel taken, it joins the channel with the least overlap loss.
4. Size the image at 2..4 layers (`highest/4+1`).
5. Trace visibility rays to 4x4 points over the rectangle (16 rays, jittered per texel) to fill the mask.

Channel 3 (layer 0 alpha) holds contact shadows (6172-6180). The renderer reads it, but the live light does not use it (`gen_frag.tmpl:848-850`).

**Sampling**: `devoMasks[0..3]` are fetched once per pixel (`gen_frag.tmpl:833-847`). `DevoMaskVis` uses select chains to avoid dynamic indexing (`pbr.glsl:396-402`).

**Usage, high spec**: a masked lamp adds only `lit*spec*moverVis`, plus the bump-minus-flat diffuse delta when there is no LDIR, and subtracts `lit*diffuse*(1-moverVis)` (`pbr.glsl:694-731`). A lamp without a channel is skipped on map surfaces unless it is a near-shadow lamp. Fully live lighting applies only to non-lightmapped surfaces (models, vertex-lit with `devoAllowed`).

---

## 4. Shadows (`vk_devo_shadow.cpp`, 290 lines; `tr_devogi.cpp:1043-1534`)

### 4.1 Resource

One depth image (`vk.depth_format`) of width `2*S` and height `S + rows*T`, where S = `r_devoGI_sunShadowSize` (default 2048, clamped 512-4096) and T = `r_devoGI_lampShadowSize` (default 512, clamped 128-1024). Rows are `ceil(24 / (2S/T))`, giving 4096x2560 at defaults. Layout (`vk_devo_shadow.cpp:114-126`): the two cascades sit side by side on top, and the lamp tiles go below them.

Two views: depth+stencil for attachment, depth-only for sampling. The sampler is a `LINEAR` comparison sampler (`LESS_OR_EQUAL`, `CLAMP_TO_BORDER`, opaque white border), which gives hardware 2x2 PCF (187-201).

The render pass uses a single depth attachment: clear, then store, and finally `DEPTH_STENCIL_READ_ONLY_OPTIMAL`. Two subpass dependencies handle sync (frag-read -> depth-write and back, 84-99); there are no explicit barriers per frame.

It is bound at binding 7 of the uniform set (`VK_DESC_UNIFORM_DEVO_SHADOW_BINDING`, `global.h:65`; layout `vk_pipelines.cpp:95`; written in `vk_shade_geometry.cpp:485`). It is created before the uniform sets (`vk_init.cpp:631`) and is always present, even with DevoGI off.

### 4.2 Sun

There are two cascades (`R_DevoGI_SunShadowView`, `tr_devogi.cpp:1043-1107`):

| | Half-extent | Enabled |
|---|---|---|
| Cascade 0 | `r_devoGI_sunShadowRange` (1024, clamp 256-2048) | always |
| Cascade 1 | `r_devoGI_sunShadowRangeFar` (4096, clamp 2r-8192) | only with `r_devoGI_sunShadowFar 1` (default 0) |

Both are orthographic (`tr_main.cpp:584-610, 663-668`, depth 0..1 from near 16 to the far corner, `tr_main.cpp:528-530`).

- **Centre**: 0.4 x range ahead of the camera, horizontally. It is snapped to whole texels in light space, which stabilises the cascades. The camera sits at `range+4096` up-sun.
- **PVS**: disabled for sun views; all non-solid nodes are marked visible (`tr_world.cpp:1442-1450`).
- **Culling**: none in the shadow pass (`vk_pipelines.cpp:1354`), and no back-face cull of world faces (`tr_world.cpp:145`).
- **Bias**: the lookup position is offset by `(vertexNormal + sunDir) * 1.5 texels` (`devo_shadow_offset.xy`); there is no depth bias.
- **Filtering**: 4x4 taps over hardware 2x2 PCF, so 16 taps per cascade (`pbr.glsl:284-304`).
- **Blending**: cascades fade from `edge > 0.85` to 0.98, near into far into baked. On world surfaces the result is `min(live, baked)` (306-334).
- If cascade 1 is off, its MVP is set so that every lookup is out of range (`tr_devogi.cpp:1711-1716`).

### 4.3 Local-light shadows

These are cube faces packed into the atlas, not cube maps (`R_DevoGI_LampShadowViews`, `tr_devogi.cpp:1199-1534`).

- **Lights**: up to `r_devoGI_lampShadows` (4, `DEVO_LAMP_SHADOW_MAX 4`), chosen from fixtures and game dlights (sabers, bolts) that light a mover within `r_devoGI_lampShadowRange` (4096). Item-only views reach out to `r_devoGI_itemShadowRange` (3072) and need masked fixtures. Candidates must pass a PVS test on the rect corners (`DG_FixtureInPVS`, 1171).
- **Faces**: only the cube faces with a mover sphere inside the 96-degree FOV are rendered, each as a perspective view with FOV 96, zNear 2 and zFar = reach (`tr_main.cpp:478-482`).
- **Fading**: shadows fade in over 1.2 s (0.15 s up close) and out over 0.8 s, with slot persistence.
- **Shader**: `DevoLampShadow` (`pbr.glsl:343-386`) picks the dominant axis face, pushes the lookup by `1.5*tileTexel*dist + 0.5` along the normal and towards the light, and filters with 3x3 taps clamped inside the tile.
- **Wiring**: a light finds its slot through `origin.w`. Matrices come from `R_DevoGI_SunShadowDrawn` after each view is drawn (1110-1131), using the y-flipped projection times the modelview.

### 4.4 Casters

- **Sun**: opaque and `SS_SEE_THROUGH` world shaders; RT_MODEL entities except those flagged `RF_FIRST_PERSON|RF_NOSHADOW|RF_DEPTHHACK`; and remembered `misc_model_static` models, which carry `RF_NOSHADOW` with non-normalised axes but count as casters in sun views only (`tr_main.cpp:1545-1563`; `tr_scene.cpp:43-77`).
- **Lamp tiles**: entities only (Ghoul2 players and NPCs, weapons inside the Ghoul2 player, brush movers, pickup models identified by path prefix in `R_DevoGI_IsPickup`, `tr_devogi.cpp:1150`).
- **Low spec**: Ghoul2 non-pickup models only (`R_DevoGI_IsCharacter`, 898).
- When DevoGI owns shadows, the old `cg_shadows 2/3` stencil and projected shadows are suppressed (`tr_ghoul2.cpp:2634,2657`, `tr_mesh.cpp:398,406`).

### 4.5 Frame order and sync

1. **Front end** (`RE_RenderScene`, `tr_scene.cpp:655-696`): before the main view, it runs `R_RenderView` for the sun cascades and lamp views, storing their draw-surf commands in `backEndData->devoShadowCmds[2+24]` (`tr_local.h:2825`).
2. **Back end**: `vk_begin_frame` (`vk_frame.cpp:610-651`) begins the shadow render pass first and calls `RB_DrawDevoShadowViews` (`tr_backend.cpp:1520-1550`). For each view it rebuilds the UBOs, draws through the normal `RB_RenderDrawSurfList` / `RB_DrawItems`, and records the matrix. It then ends the pass and begins the main or screenmap pass.
3. `RB_DrawSurfs` skips views flagged devoShadow (1558).
4. **Depth-only pipelines in shadow views**: solid surfaces swap to a twin pipeline (`devo_depth_only=2`, fragment shader `color_fs`, no colour attachment) through `RB_DevoDepthPipeline` (`tr_backend.cpp:797-852`; `vk_pipelines.cpp:1039, 1484, 1533`). Alpha-tested surfaces keep their own fragment shader.
5. `R_DevoGI_FillLights` returns early inside shadow views (`tr_devogi.cpp:1619`), so the shadow map is never sampled while being written.

---

## 5. SSAO, reflections and the PBR interaction

- **SSAO** (`vk_ssao.cpp`, `ssao*.frag`) is unmodified EternalJK code. It has no DevoGI references, `r_ssao` defaults to 0, and MANUAL.md:97 recommends it off because DevoGI bakes AO. DevoGI's own AO is baked into the lightmaps (`ao`, `aoDistance`) plus the contact-shadow channel 3.
- **Cubemaps**: EternalJK `VK_CUBEMAP` env maps and the BRDF LUT. DevoJK adds parallax-style lookup with `r_devoCubeRadius` through `u_global.devoCube` (`gen_frag.tmpl:933-949`).
  - IBL is attenuated by the incoming light at the pixel: `smoothstep(0,0.35,luma(out/albedo))`.
  - It is also multiplied by `max(share², 0.2)`, where `share = lit/(lit+devoBlockedLight)`. `devoBlockedLight` accumulates the sun and lamp light that the movers' shadow maps block (`pbr.glsl:390, 712, 737, 761, 781`), so player shadows darken reflections (`gen_frag.tmpl:960-985`).
  - Cubemap capture views take lamps at full fade (`tr_devogi.cpp:1847-1853`).
- **SSR** (`r_devoSSR`, default 0) is a DevoJK extra. It uses descriptor sets 11 and 12 and mixes over the IBL (`gen_frag.tmpl:954-989`). It is not strictly part of DevoGI.
- **PBR coupling** (all in the `PER_PIXEL_LIGHTING` path of `gen_frag.tmpl`):
  - Lightmap mode: the lightmap goes into `ambientColor`, multiplied by `bakedAlbedo` (pre-metal albedo, so metals keep baked light, 778-788). `lightColor = 0` whenever live or LDIR mode is on (662-675).
  - Relief: a height-map-based darkening of baked light (717-725), parallax (`DevoParallax`), and height self-shadowing `DevoHeightShadow` (`pbr.glsl:31-36`), budgeted to 4 lamps per pixel.
  - Dominant direction: rend2 deluxe maps are still read for `L` when present (`gen_frag.tmpl:572-575`). DevoGI uses its own LDIR band instead, through `DevoBakedLamp` (295-306), which adds only `(NLbump - NLgeom)*albedo` plus specular so baked brightness is preserved.
  - Double lighting is avoided by: (a) the high-spec lightmap holding bounce only; (b) masked lamps adding only highlights and deltas; (c) high-spec vertex-lit models getting a bounce/VLMP colour, with `devoLampsBaked` skipping lamps (`pbr.glsl:504`); (d) world sun visibility being `min(live, baked)`; (e) live diffuse on map surfaces using `bakedAlbedo`.
  - Final tone is a 170/85 shoulder (887-901), then the float colour buffer, bloom, and the `r_devoToneKnee` curve in `gamma.frag`.

---

## 6. Cvars

**Bake** (LATCH = takes effect on the next map load; these are in the settings key):

| Cvar | Default | Meaning |
|---|---|---|
| `r_devoGI` | 1 | master |
| `r_devoGI_scale` | 12 | lightmap multiplier 1-16, capped by `maxTextureSize/128` |
| `r_devoGI_rays` | 128 | 8-1024 |
| `r_devoGI_bounces` | 16 | 1-16, low spec |
| `r_devoGI_liveBounces` | 24 | 1-32, high spec |
| `r_devoGI_aa` | 2.0 | shadow anti-aliasing in texels |
| `r_devoGI_sheen` | 0.12 | |
| `r_devoGI_intensity` | 1.0 | bounce strength |
| `r_devoGI_exposure` | 1.0 | |
| `r_devoGI_sky` | 0.5 | |
| `r_devoGI_liveSky` | 6 | multiplier on sky in the live layer |
| `r_devoGI_saturation` | 1.6 | |
| `r_devoGI_ao` | 1.6 | |
| `r_devoGI_aoDistance` | 256 | |
| `r_devoGI_aoDirect` | 0.15 | |
| `r_devoGI_relight` | 1 | |
| `r_devoGI_entityLights` | 1 | |
| `r_devoGI_lampBoost` | 1.5 | |
| `r_devoGI_normalMaps` | 1 | |
| `r_devoLights_glow` | 4000 | |
| `r_devoGI_live` | 0 | 0 = low spec, 1 = high spec |
| `r_devoGI_lowShadows` | 1 | |

`r_devoGI_guessLights` (1, not in the hash) and `r_devoGI_threads` (0) are archived without LATCH. `r_devoGI_gpu` (1) is not in the hash.

**Bake control**:

| Cvar | Default | Meaning |
|---|---|---|
| `r_devoGI_prebake` | 1 | bake in the game when a map has no file |
| `r_devoGI_prebakeSet` | 0 | 0-3, which modes to bake on load |
| `r_devoGI_progress` | 1 | progress screen |
| `r_devoGI_rebuild` | 0 | TEMP; force a rebake |
| `r_devoGI_keptBakes` | "" | TEMP; maps where the player chose "No" |

**Runtime** (archived, not latched unless noted):

| Cvar | Default | Notes |
|---|---|---|
| `r_devoGI_sunShadow` | 1 | |
| `r_devoGI_sunStrength` | 1 | 0-2 |
| `r_devoGI_sunShadowSize` | 2048 | LATCH; read raw by `vk_devo_shadow.cpp:44` |
| `r_devoGI_sunShadowRange` | 1024 | |
| `r_devoGI_sunShadowRangeFar` | 4096 | |
| `r_devoGI_sunShadowFar` | 0 | |
| `r_devoGI_lampShadows` | 4 | |
| `r_devoGI_lampShadowSize` | 512 | LATCH |
| `r_devoGI_lampShadowRange` | 4096 | |
| `r_devoGI_itemShadowRange` | 3072 | |
| `r_devoGI_movers` | 1 | brush movers keep map lighting (`vk_shade_geometry.cpp:2992-3001`) |

**Debug**:
- `r_devoGI_debugSkip` (TEMP, bit mask 1..262144, `tr_devogi.cpp:133`)
- `r_devoGI_lampLog` (TEMP; writes `devogi_lamps.log` through `fopen`)
- `r_devoGI_tileStats` (TEMP)
- `r_devoProfile` (TEMP; GPU timestamps per stage, `vk_local.h:1388-1405`)

**Preview**: `r_devoLights` 0, `r_devoLights_max` 48, `r_devoLights_intensity` 1.0, `r_devoLights_range` 1.0.

**Related renderer cvars**:
- `r_devoShadowDepthOnly` 1 (`tr_backend.cpp:832`)
- `r_devoDepthPrepass` 1 (966)
- `r_devoToneKnee` 0.9
- `r_devoSSR` 0
- `r_devoCubeRadius` 1000 (`tr_init.cpp:985, 1047-1048`)

**Stale reference**: `r_devoGI_blendRadius` appears in a `global.h:326` comment but is never registered, and the `devoFullBake` argument is always `false` (`gen_frag.tmpl:872`).

**UI files**: `assets/japro/ui/jamp/devojk.menu`, `ingame_devojk.menu`, `setup.menu`, `ingame_setup.menu` (generated by `tools/devojk_menu.py`), plus DevoQ3Map2's Precompile tool, which lives outside this repo.

---

## 7. Hard dependencies on the EternalJK Vulkan base

| Dependency | Where | Depth |
|---|---|---|
| `USE_VK_PBR` uber-shader `gen_frag.tmpl` / `pbr.glsl` (`CalcSpecular`, `CalcNormal`, BRDF LUT, `physical_texture`, `normal_texture`, specialisation constants) | `tr_local.h:29`, `global.h:6` | **Total.** All live lighting, masks and shadows are inside `CalcDynamicLightContribution` and the `PER_PIXEL_LIGHTING` branch. |
| `VK_DLIGHT_GPU` + `vk.useGPUDLight` (needs `r_normalMapping`, `r_specularMapping`, `r_dlightMethod 1`, and `maxBoundDescriptorSets >= 11`) | `vk_init.cpp:531-543` | **Gate.** Without it high spec is refused and `vkUniformLight_t` shrinks to one vec4. Low-spec shadows also require it (`gpuLights`, `tr_devogi.cpp:719, 795`). |
| Light UBO at binding 2, dynamic offsets, `vk_append_uniform` | `tr_backend.cpp:559-609` | **Deep.** The whole DevoGI header lives in this UBO. |
| Descriptor sets 10-12 (`VK_DESC_COUNT 13`) and uniform-set binding 7 | `global.h:29-65`, `vk_pipelines.cpp:95, 197` | **Deep.** Pipeline layout changes. |
| `RB_DrawItems` / `DrawItem` / `Pass` (deferred draw lists), `Vk_Pipeline_Def` + `vk_find_pipeline_ext` | `tr_backend.cpp:799-983` | **Medium.** Needed for the depth-only twins and prepass; shadows could be drawn without them, only slower. |
| `RENDER_PASS_*` enum, `vk.renderPassIndex`, per-pass pipeline variants | `vk_local.h:502`, `vk_pipelines.cpp:1354-1533` | **Medium.** |
| `drawSurfsCommand_t` per view, `viewParms_t` fields `devoShadow`, `devoShadowRange`, `devoItemsOnly`, `targetCube` | `tr_local.h:933-942` | **Deep** (front-end changes in `tr_main`, `tr_world`, `tr_scene`). |
| Lightmap atlas (`tr.worldInternalLightmapping`, `lightmapAtlasSize`) and `R_ColorShiftLighting*` | `tr_bsp.cpp:364-746` | **Deep.** The mask atlas mirrors the lightmap atlas. |
| HDR lightmaps (`HDR_DELUXE_LIGHTMAP`, `r_hdr`, RGBA16F) | `tr_bsp.cpp:593-637` | **Soft.** The LDR path is also handled; sun visibility must sit in the lightmap alpha either way. |
| Deluxe maps | `gen_frag.tmpl:572` | **None.** DevoGI uses LDIR instead and drops pages added for deluxe maps (`tr_bsp.cpp:386`). |
| MikkTSpace tangents (`vk_mikktspace.cpp`, `vk_mikkt_bsp_*`, `tr_bsp.cpp:1273, 1461`) | normal mapping | **Indirect.** The bake reads normal maps itself; the runtime relies on `var_Tangent` for `CalcNormal`, `DevoHeightShadow` and parallax. |
| `VK_CUBEMAP` env maps, `brdflut` | `gen_frag.tmpl:929-989` | **Soft.** Only the reflection dimming. |
| Float colour buffer (`r_hdr 1` gives `vk.color_format = R16G16B16A16_SFLOAT`, `vk_instance.cpp:525-529`) | tone/bloom | **Soft.** Shader roll-off works on UNORM too; looks differ. |
| `R_inPVS`, `R_PointInLeaf`, `tr.visCount` marking | `tr_devogi.cpp:1171-1197`, `tr_world.cpp:1442` | **Medium.** |
| `R_DevoGI_FindShaderText` (renderer shader-text index), `R_LoadImage`, `ri.FS_*`, `RE_Font_DrawString`, Win32 `GetAsyncKeyState` | `tr_shader.cpp:2539`, `tr_devogi.cpp:179-412` | **Host shim.** Small; the rebake prompt is Win32-only. |
| Ghoul2 entity info (`e.ghoul2`, `R_GetModelByHandle`, `MOD_BRUSH` bmodel bounds) | `tr_devogi.cpp:898, 1150-1236` | **Medium.** |
| `cg_shadows` suppression | `tr_ghoul2.cpp:2634, 2657`, `tr_mesh.cpp:398, 406` | **Trivial.** |
| Vulkan loader for the bake (own device) | `devogi_gpu.cpp` | **None.** Fully self-contained. |

The baker (`devogi_core.*`, `devogi_gpu.*`, `devogi_trace.comp`) has **no** renderer dependency beyond `dgHost`. It can be dropped into NicJK as is (C++17: `<thread>`, `<mutex>`, `<atomic>`).

### GLSL to SPIR-V

The build does **not** compile shaders.
- `shaders/compile.bat` (MSVC + `%VULKAN_SDK%\Bin\glslangValidator.exe`) or `compile_threaded.bat`, which builds `tools/compile_threaded.cpp`, compiles every `.vert/.frag/.geom/.comp` and every `*.tmpl` permutation. Axes: VBO type, fast light, light type (lightmap/vector/vertex), tx, cl, env, fog, atest (`compile_threaded.cpp:206-228`).
- `bin2hex` packs the results into the committed `shaders/spirv/shader_data.c` (80.5 MB, 823 001 lines). `bindshader` produces `shader_binding.c` (`vk.shaders.*` table).
- `devogi_trace_spv.h` is generated separately by hand.
- CMake lists only the `.cpp` files (`codemp/rd-vulkan/CMakeLists.txt:48-52`).

---

## 8. Size (physical lines, `ReadAllLines`)

| File | Lines | Lines mentioning "devo" |
|---|---|---|
| devogi_core.cpp | 9340 | 316 |
| devogi_core.h | 293 | 13 |
| devogi_gpu.cpp | 510 | 15 |
| devogi_gpu.h | 62 | 6 |
| devogi_trace.comp | 152 | 6 |
| devogi_trace_spv.h (generated) | 402 | 1 |
| tr_devogi.cpp | 2147 | 340 |
| vk_devo_shadow.cpp | 290 | 69 |
| shaders/glsl/common/pbr.glsl | 789 | 176 (about 610 lines, 179-786, are DevoGI-specific) |
| shaders/glsl/gen_frag.tmpl | 1050 | 145 |
| shaders/glsl/global.h | 424 | 51 |
| tr_backend.cpp | 1913 | 75 (tile culling about 150 lines, prepass/depth-only about 180, shadow-view draw about 30) |
| tr_bsp.cpp | 3664 | 51 (about 200 lines of hooks) |
| tr_scene.cpp | 755 | 29 |
| tr_main.cpp | 1753 | 20 |
| tr_world.cpp | 1568 | 4 |
| tr_light.cpp | 499 | 6 |
| vk_frame.cpp | 1414 | 102 (mostly profiler and SSR) |
| vk_shade_geometry.cpp | 3237 | 29 |
| vk_pipelines.cpp | 2657 | 19 |
| tr_local.h | 3050 | 55 |
| vk_local.h | 1569 | 31 |
| vk_ssao.cpp | 182 | 0 |
| vk_depth.cpp | 130 | 0 |
| tr_shade.cpp | 180 | 0 |

Core portable baker: about 10.4 k lines. Renderer runtime: about 2.4 k lines of new files, plus about 1.5 k lines of hooks and shader code.

## 9. Licence and copyright headers

- `devogi_core.cpp/.h`, `devogi_gpu.cpp/.h`, `devogi_trace.comp`, `tr_devogi.cpp` and `vk_devo_shadow.cpp`: block comment "Part of DevoJK by Devoted, licensed under GPLv2" (e.g. `devogi_core.h:19`, `devogi_core.cpp:54`, `vk_devo_shadow.cpp:32`). There is **no copyright line or year**.
  - `devogi_core.cpp:11` adds "Please read, share and modify it freely (GPLv2)".
  - `devogi_core.cpp:51-52` credits ideas from Berk Emre Saribas' Panko-Renderer (MIT) and q3map2. The implementation is described as their own.
- `devogi_trace_spv.h`: no header (generated glslang output).
- Modified base files (`tr_backend.cpp`, `tr_bsp.cpp`, `tr_local.h`, `vk_local.h`, `vk_frame.cpp`, `tr_light.cpp`, `tr_world.cpp`, `tr_scene.cpp`, `tr_shade.cpp`, `vk_ssao.cpp`, `vk_depth.cpp`): the standard OpenJK GPLv2 header (Id 1999-2005, Raven 2000-2013, Activision 2001-2013, OpenJK contributors 2013-2015).
- GLSL files (`pbr.glsl`, `gen_frag.tmpl`, `global.h`): no header.
- Repo: `README.md:172-175`, "DevoJK, like OpenJK, is licensed under GPLv2" (`LICENSE.txt`). NicJK (OpenJK-derived, GPLv2) is licence-compatible; keep the DevoJK attribution in ported files.
