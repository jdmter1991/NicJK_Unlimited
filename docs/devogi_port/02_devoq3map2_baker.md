# 02 - DevoQ3Map2, the offline DevoGI baker

Sources read: DevoQ3Map2 master `85ba365` ("Version 0.1.55", 2026-12-10), at
`devoq3map2_src/`, and DevoJK master `5c83df009` `codemp/rd-vulkan/` (only to match
formats). Paths below are relative to `devoq3map2_src/` unless marked `DevoJK:`.

**Short version.** DevoQ3Map2 is the id-tech-3-tools map compiler (itself NetRadiant
q3map2 2.5.17n) with one new stage, `-devogi`. That stage is only a thin host
(`src/devogi.cpp`, 620 lines) around `devogi_core.cpp` and `devogi_gpu.cpp`, the same files
DevoJK's renderer compiles. It reads a finished RBSP, leaves it unchanged, and writes
`maps/<map>_LO_GI.DAT` or `_HI_GI.DAT`. None of q3map2's own light code
(`light*.cpp`, `lightmaps_ydnar.cpp`) is used or changed.

---

## 1. What it is, build, dependencies, platforms

- **Lineage.** README.md:2-4 and changelog.md:27 say it was forked from
  id-tech-3-tools/map-compiler 0.2.0, which is NetRadiant q3map2 2.5.17n
  (`src/CMakeLists.txt:5-6`: `MAPCOMPILER_VERSION 0.2.0`, `Q3MAP2_VERSION 2.5.17n`). It
  targets `-game ja` and keeps the other games.
- **What Devoted added.** A grep for "Devoted|DevoGI" finds code only in `devogi.cpp`,
  `devogi_core.{h,cpp}`, `devogi_gpu.{h,cpp}`, `devogi_trace.comp`/`devogi_trace_spv.h`, and
  small hooks in `main.cpp:270-272` (stage dispatch), `help.cpp:402-466`,
  `image.cpp:389-442` (`DevoGI_LoadImagePixels`), `assets_loader.{hpp,cpp}` (VFS
  `size()`/`listFiles()`, lines 18-21 and 103-135) and `q3map2.h:1761,1833`. The classic
  `-bsp/-vis/-light` stages are upstream code, untouched.
- **Build.** CMake 3.8 (root `CMakeLists.txt`). Targets: `mapcompiler` (src/CMakeLists.txt:24-99),
  static libs `picomodel`, `libtablebuilder`, `liblodepng`, `libjpegd`, and on Windows
  `PrecompileShaders` (`tools/precompile/CMakeLists.txt`, plain Win32 + comctl32/uxtheme/
  powrprof). MSVC uses `/O2 /GL /fp:fast /STACK:8000000`. GCC/Clang use
  `-O3 -ffast-math -march=native -std=c++11 -pthread` (root CMakeLists.txt:8-31).
- **Dependencies.** Everything is vendored in `third_party/`: assetsys (pk3 VFS), lodepng,
  jpeg-compressor, picomodel, tinyformat, Catch2, and the Khronos Vulkan headers
  (src/CMakeLists.txt:19-20). There is **no Embree, no OpenMP and no CUDA**.
  - CPU parallelism is a home-made `std::thread` pool, `gi_parallel_for`
    (devogi_core.cpp:2236-2280). The thread count is `dgSettings::threads`, where 0 means
    `hardware_concurrency`.
  - The ray tracer is a home-made SAH BVH with at most 4 triangles per leaf
    (devogi_core.cpp:942-1180, `gi_build_bvh` at :958, `gi_trace` at :1120).
  - The GPU path is a self-contained Vulkan 1.0 compute tracer. It loads
    `vulkan-1.dll`/`libvulkan.so.1` at run time (devogi_gpu.cpp:28-45), creates its own
    device and runs `devogi_trace.comp`, precompiled to SPIR-V in `devogi_trace_spv.h`. It
    does not need RT hardware (devogi_gpu.h:5-16). If Vulkan is missing, `DG_GpuBegin`
    returns false and the bake runs on the CPU with the same results.
- **Platforms.** Releases are Windows x64 only (README.md:16). The core is portable C++
  with Win32/dlopen branches. However, `devogi.cpp:562,575` calls MSVC's `_fseeki64` with
  no POSIX fallback, so the `-devogi` host as written will not compile on Linux without a
  small shim. The Precompile tool is Win32 only.

## 2. Command line and inputs

The usage is `mapcompiler [general] -devogi [opts] <map.bsp>` (devogi.cpp:393-458,
help.cpp:402-437). The general options `-game ja -fs_basepath <dir> -fs_game <mod>` set
up q3map2's VFS.

- **Mode.** There is only light-only on an existing BSP. The BSP must start with `"RBSP"`
  (devogi.cpp:492). It is read from disk, or if missing from the VFS (pk3) as
  `maps/...bsp` (devogi.cpp:340-370).
- **HI/LO.** `-live` sets `liveOnly=1` and writes `<map>_HI_GI.DAT` (high spec,
  `r_devoGI_live 1`). Without it the stage writes `<map>_LO_GI.DAT` (devogi.cpp:434,507-511).
- **Quality presets.**
  - `-fast` sets rays 32, bounces 4, liveBounces 8, scale 4 (devogi.cpp:464-471).
  - `-extreme` sets rays max(4*rays, 512), bounces max(b, 16), liveBounces 32, scale
    max(s, 12) (devogi.cpp:472-479).
  - Both write the special "extreme" key (devogi.cpp:598), which the game accepts whatever
    its own settings are (devogi_core.cpp:8834-8852).
  - Without a preset, the options mirror the `r_devoGI_*` cvars one for one, with the
    `dgSettings` defaults from devogi_core.h:31-61: scale 4, rays 128, bounces 8,
    liveBounces 24, lampBoost 1.5, liveSky 6, sunBounceBlur 160, aa 2, sheen 0.12,
    intensity 1, exposure 1, sky 0.5, saturation 1.6, ao 1.6, aoDistance 256,
    aoDirect 0.15, glow 4000, relight 1, entityLights 1, gpu 1, normalMaps 1,
    guessLights 0.
- **Other switches.**
  - `-nogpu` traces everything on the CPU.
  - `-gpudirect` also traces the direct light on the GPU (DG_SetGpuDirect).
  - `-maxscale` caps the scale (default 16).
  - `-out <file>` sets the output path.
  - `-check` only validates an existing file and exits 0 ok / 2 changed / 3 outdated /
    4 missing (devogi.cpp:532-590).
- **Inputs read.**
  - The BSP lumps: entities, shaders, models, drawverts, drawindexes, surfaces, the
    **embedded lightmaps** (required: `DG_Bake` returns false if the lump is smaller than
    one 128x128x3 page, devogi_core.cpp:6207-6211), and the lightgrid/lightarray (read
    only by the light guesser).
  - Every `shaders/*.shader`, or the `.mtr` twin of the same name if one exists. They are
    sorted, joined in reverse, compressed and indexed exactly as DevoJK's
    `ScanAndLoadShaderFiles` does it, and files with broken braces are dropped
    (devogi.cpp:116-332).
  - Images as `.jpg`, then `.png`, then `.tga`, stopping at the first that exists
    (image.cpp:397-442). This includes sky-box faces, glow/emit textures and normal maps
    (`.mtr normalMap` or `_n`/`_nh` twins, help.cpp:411).
  - `.efx` files for `fx_runner` lights (`gi_effect_light_color`, devogi_core.cpp:8138-8250).
  - Worldspawn `_minlight` (devogi_core.cpp:4502-4530).
  - There is **no `.devogi` config file**. All configuration comes from the command line.

## 3. Outputs: file names, layout, keys, and how DevoJK loads them

**Names.** `maps/<map>_LO_GI.DAT` / `maps/<map>_HI_GI.DAT`. By default the file goes next
to the BSP, or under `maps/...` in the current directory when the BSP came from a pk3
(devogi.cpp:506-511). DevoJK also still reads the legacy names `<map>.devogi` /
`<map>.live.devogi` (DevoJK: tr_devogi.cpp:436-444).

**Header.** `devogiHeader_t`, `#pragma pack(1)`, 36 bytes (devogi_core.cpp:5210-5220):

| off | type | field |
|---|---|---|
| 0 | char[4] | `"DVGI"` |
| 4 | int32 | version = `DEVOGI_VERSION` = **55** (:346) |
| 8 | uint64 | bspHash |
| 16 | uint64 | settingsHash |
| 24 | int32 | lightmapBytes |
| 28 | int32 | pageSize (128*scale) |
| 32 | int32 | numVertexColors (0 or = BSP drawverts) |

**Body.** The body is written by `DG_WriteCache`, devogi_core.cpp:9002-9075:
1. The lightmaps: `numPages * pageSize^2 * 3` bytes of RGB8, in the BSP's page order, then
   any extra pages for moved surfaces. Values are in BSP lightmap byte units before the
   overbright shift; DevoJK applies `R_DevoGI_Shift`, tr_devogi.cpp:540.
2. The vertex colours: RGBA8, one per BSP draw vertex.
3. Tagged sections, each `char tag[4]; int32 size; data` (:8965-8978, :8990-9000). Unknown
   tags are skipped and the reader requires exact consumption (:9077-9158). The sections
   are written in this order:
   - `MATS`, which comes first so hosts can peek at it: u64 shader-text hash, int32 n, then
     n x {int32 len, name, u64 image stamp}. The stamp is an FNV hash of the extensions
     present and their **file sizes**, not their contents (:8873-8913).
   - `BNCE`: int32 bouncePageSize, int32 relit, then RGBA8 bounce maps. RGB is linear
     bounce light; A is sun visibility. The bounce maps are half resolution whenever
     scale > 1 (:5389-5392).
   - `PRBE`: float origin[3], float spacing, int32 dims[3], then count*18 half floats of
     bounce ambient cube (+X -X +Y -Y +Z -Z), count valid bytes, count sun bytes, and
     count*18 half floats of direct light. Spacing is 64 u, growing x1.25 until there are
     no more than 400k probes (:5451-5465). The section size check is at :9112.
   - `LITE`: int32 n, n x raw `dgFixture` (68 bytes: origin, normal, axisU, halfU, halfV,
     rgb, reach, shader, maskChannel; devogi_core.h:133-142), int32 hasSun, float
     sunDir[3], float sunRgb[3]. A renderer reproduces a fixture's light as
     `rgb*cosR*cosE/max(d^2,16)` (devogi_core.h:121-132).
   - `MASK`: int32 lampsBaked, then RGBA8 layers of the same size as `BNCE`, 2 to 4 layers.
     Channel 3 holds contact AO and the other channels hold per-lamp visibility
     (devogi_core.h:168-195; checked at :9219-9230).
   - `LDIR` (optional): RGBA8 per bounce pixel. RGB is the dominant light direction
     (0..255 = -1..1), A is the direct share.
   - `MOVE`: int32 n, n x `dgLightmapMove` {surf, page, dx, dy, scale}, 20 bytes
     (devogi_core.h:212-217).
   - `VLMP` (optional): RGB8 per drawvert, the sunless light on vertex-lit models.

The file contains raw structs and host-endian data, and it is not compressed.

**Identification and hashes.** All hashes are 64-bit FNV-1a (`gi_fnv`, :514-521).
- `bspHash` covers every lump's length and bytes, in lump order (`gi_bsp_hash`,
  :5222-5231). Any recompile of the map invalidates the file.
- `settingsHash` is FNV-1a over a printf string of the settings, DEVOGI_VERSION, scale
  and `DEVOGI_LIVE_REVISION` (5) or `DEVOGI_LOW_REVISION` (2), with `lb`/`nm` suffixes only
  when they differ from older defaults (:5233-5262).
- Shader texts used to be part of the key and now live in `MATS`. A legacy-key map keeps
  older files valid (:8814-8865).
- `-extreme`/`-fast` files use `FNV("DevoGI extreme v55 live<rev>")` and keep their own
  page size (:8841-8846, :9199-9202).
- `guessLights` is deliberately left out of the hash (devogi_core.h:58-60).

**Validation in DevoJK.** The entry point is `R_DevoGI_Process` (DevoJK:
tr_devogi.cpp:571-760), called from `R_LoadLightmaps` (DevoJK: tr_bsp.cpp:365).
1. DevoGI is skipped when `r_devoGI` is 0, for rend2 maps (any of
   `maps/<n>/lm_0000.hdr|.tga`, `lightgrid.raw`, `vertlight.raw`; tr_devogi.cpp:552-569),
   and when the BSP has no internal lightmaps (:596).
2. The bake file is read through `ri.FS_ReadFile`, so it can sit in a pk3 or the homepath.
   It is checked by `DG_ReadCache` (devogi_core.cpp:9186-9240): magic, version, bspHash,
   settings match, page size, `numVertexColors` equal to the drawverts, sane `MOVE`
   entries, and `numPages == bspPages` unless there are moves.
3. `DG_MaterialsChanged` then compares the texture stamps and shader hash. If they
   changed, or only the settings key mismatched, the player is asked "Rebake?" (:651-689).
4. If there is no usable file, the game bakes in-process when `r_devoGI_prebake` is on,
   then writes the file with `FS_WriteFile` (:691-703).
5. After loading, `DG_ApplyLightmapMoves` and `DG_SmoothMapNormals` patch the BSP **in
   memory** (devogi_core.cpp:9242-9305).

**Shared code.** The code is literally the same files. SHA-256 of `devogi_core.cpp`,
`devogi_core.h`, `devogi_gpu.cpp`, `devogi_gpu.h` and `devogi_trace_spv.h` is identical in
both repos (checked). The header says to copy both files across by hand on every change
(devogi_core.h:15-17). Engine helpers are re-implemented inside an anonymous namespace so
the core needs no engine headers (devogi_core.cpp:66-327).

**Does it modify the BSP?** No. The input is read-only (devogi.cpp:18). Lightmap
reallocation and smooth normals are expressed as data (`MOVE`) that the renderer applies
to its in-memory copy of the BSP.

## 4. Algorithms (DG_ExtractLights + DG_Bake)

The pipeline overview is at devogi_core.cpp:22-49. `DG_Bake` runs from :6197 to :7509.

**Geometry** (`gi_build_geometry`, :809-940).
- Planar faces and triangle soups are taken as-is. Bezier patches are tessellated at 16
  steps per 3x3 block. Flares produce no geometry.
- Only world-model surfaces occlude, so movers and doors do not cast shadows (:823-868).
  This contradicts the changelog line "doors block light", changelog.md:19.
- Nodraw, water, fog, lava, slime and translucent surfaces let light through.
- Smoothed normals come from `gi_smooth_normals` (:711).

**Light sources** (`DG_ExtractLights`, :8260-8790; overview at :7511-7532).
- Shaders with `q3map_surfacelight`, split into patches of `q3map_lightsubdivide` size
  using q3map2's formula `surfacelight*area*0.25`.
- Glowing or additive lamp textures with no surfacelight, starting at `glow` 4000.
- Strips and panels merged into rectangle lights (:8535).
- Flares (`MST_FLARE`) become soft point lights with a 16 u disc and 32 u clearance
  (:348-350, :8678).
- `fx_runner` effects become "fire" lights with a 128 u soft core
  (devogi_core.h:219-221, :8760).
- `light` entities still in the BSP (`gi_parse_lights`, :1466).
- The sun, from `q3map_sun`, `q3map_sunExt`, `sun` or `q3gl2_sun` (:7792). If none is found,
  it is located in the sky box with a fixed intensity of 65 (:7829, :8323-8331).
- Big unlit surfaces such as fake sky boxes glow pixel by pixel through the bounce gather
  instead of becoming thousands of lamps (:8346, :6278-6316).
- The sky radiance comes from the sky-box faces reduced to 16x16 averages, or from one
  colour (:1305-1442).
- **Lamp models (`misc_model_static`) are compiled but switched off**:
  `(void)gi_model_lamps` at :8284-8285, even though the 0.1.54 changelog lists them.

**Texels** (`gi_build_texels`/`gi_rasterize_tri`, :1705-1858).
- Every triangle is rasterised into its lightmap page at `128*scale` resolution, once per
  used light-style slot. Each texel gets a world position, an interpolated normal bent by
  the tangent-space normal map (up to 4x4 samples, `normalMaps` strength), the face normal
  and a texel size.
- Border texels are nudged 0.25 u inward.
- `gi_fix_texel_positions` (:2574-2665) pushes samples out of walls and away from corners
  and marks them "buried".

**Lightmap unsharing and padding** (`gi_unshare_lightmaps`, :1860-2190).
- q3map2 sometimes lets identical surfaces share one lightmap spot. Each such surface
  except the first gets its own spot on new pages. Crowded surfaces get padded spots with
  `DEVOGI_MOVE_PAD` 2 (:1875, :2014-2062).
- The output is the `MOVE` list.

**Calibration** (`gi_calibrate`, :3199-3470).
- The original BSP lightmap is the brightness reference. About 1 in 4 stable texels are
  picked by a world-position hash.
- A positive least-squares fit (normal equations) runs per lamp type, then per lamp, kept
  within 0.3x-3x of the type and pulled towards a shared strength. Flares are fixed
  rather than fitted.
- After the fit, `lampBoost` multiplies the lamp groups and scales their reach by its
  square root (:6585-6603).

**Direct light** (`gi_direct_point`, :2849-3197; GPU variant `gi_direct_gpu`, :3872-4250).
- Lights are bucketed in a 256 u grid (:2864-2909).
- Each light gets 4 probe rays from the texel's quarters. Only when they disagree does it
  trace the full set: 9, 16 or 36 samples by distance relative to lamp size, and 16 for
  flares (:3050-3057).
- Rectangle lamps use an exact form factor (Lambert polygon formula, :2911-2943).
- Sun: 4 probes, then 8x8 samples over the texel and a disc of about 1 degree when they
  disagree (:3155-3194, :496-512).
- Anti-aliasing comes from the texel footprint times `aa` (:2986-3016), followed by
  world-space smoothing (`gi_world_smooth`, :6670-6678).
- Light-style texels (style != 0) keep their original upsampled light.

**Bounce light** (`gi_gather`, :4353-4408; `gi_gather_rays/shade`, :3539-3700).
- Gathers run at grid points (one every `pageSize/256` texels), using cosine-weighted
  hemisphere rays with tmax 8192 plus a sheen cone of `rays/8` rays.
- A hit returns **the radiance currently stored in the lightmap at the hit surface's
  lightmap UV**, times the shader albedo (the texture average with a saturation boost,
  capped at 0.9). Vertex-lit models return their vertex colours, sky returns sky radiance,
  and emissive textures return their emit texels (`gi_hit_radiance`, :3482-3537).
- The bounce is therefore a lightmap-space radiosity iteration: each pass reads the
  previous composed `bake.light`.
- The result is blurred 3 times within 32-64 u without crossing walls (`gi_blur_grid`),
  and texels take a distance-weighted mix of the grid points.
- Ray counts per bounce are `rays`, `rays/2` for bounces 1-2 and `rays/4` after that, with
  a minimum of 16 (:6777).
- GPU batching happens in `gi_gather_many` (:3708-3756).

**Bake chains** (:6747-6939).
- Without relighting there is a single chain of `bounces` bounces.
- With relighting there are two chains:
  - A sun-only chain of 4 bounces, then a very wide blur (`sunBounceBlur`).
  - A sky-plus-lamps chain of `liveBounces` bounces, with the sky multiplied by `liveSky`.
- The live layer is the sum of the two chains times 0.9, with a chroma push of 1.35.
- Low spec is built as "high spec bounce + all direct light baked" (:6800-6808,
  :7244-7267).

**AO.**
- Bounce-ray occlusion (`aoDistance`) feeds `gi_ao_factor`, a gentle 0.21*ao term
  (:4413-4426).
- Contact AO uses 24 rays per texel within 56 u, strength `ao*0.341` (`gi_contact_ao`,
  :3769-3860).
- `aoDirect` applies only when the map cannot be relit.

**Light floor (v55).** `_minlight*0.7`, added as `floor*exp(-lit/floor)` to both layers
(:4490-4530, :6854-6915).

**Light guesser (v55, `-guesslights`, off by default)** (:4560-5180).
- Texels below 70% of the original lightmap and at least 12 units darker are candidates;
  sunlit and sky-lit texels are left out.
- Lamp positions are found by crossing the BSP lightgrid's direction lines (lightgrid and
  lightarray lumps).
- At most 64 lights are placed, no more than 2 per room and at least 512 u apart. Each is
  a 192 u soft sphere with a 384 u core and 1024 u reach.
- They are baked only, with no fixture and no mask.

**Exposure.** One global least-squares factor against the original luma, clamped to
0.6-1.6 (:7077-7094). A soft shoulder above 170 is applied to the final bytes (:5182-5194).

**Leak fixes (0.1.55).**
- Buried texels copy their nearest visible neighbour, including the contact AO minimum
  within ±2 texels (:6945-7016).
- Texels behind walls are clamped to the room side (:7018-7073).
- Bounce downsampling averages only real texels (:5385-5388).
- Island padding is a nearest-edge copy over `max(8, 2*scale)` passes, straight
  neighbours before diagonals (`gi_dilate`, :4443-4488).

**Live/real-time outputs** (`gi_build_live`, :6161).
- Bounce maps (:5308-5440).
- Probes using max(32, rays/2) rays (:5440-5620).
- Fixtures: patches of one shader merged by union-find (:3218-3255, :5625-5719).
- **Per-light occlusion masks** (:5721-6060):
  - For each mask pixel, the 8 strongest lamps are kept, with fade-out against the 9th.
  - Channels are assigned DSATUR-style: the next lamp is the one whose overlapping
    neighbours use the most distinct channels (:5851-5926).
  - There are up to 15 channels (channel 3 is reserved for contact AO), in 2 to 4 RGBA
    layers. When no channel is free, the lamp takes the one where it loses the least
    light.
- `LDIR` (:6110-6158).
- Vertex colours for lightmapped surfaces are sampled from the new lightmap. Vertex-lit
  models are traced per vertex with 4x rays (:7310-7460).

## 5. In-engine vs offline split

There is **no algorithmic split**. DevoJK runs `DG_ExtractLights` and `DG_Bake`
synchronously while the map loads, with a progress screen (DevoJK: tr_devogi.cpp:571-703).
It can also prebake the other spec's file (`r_devoGI_prebake/prebakeSet`, :612-644).
DevoQ3Map2 runs the identical call sequence: `DG_SetHost`, then `DG_ExtractLights`,
`DG_ChooseScale`, `DG_Bake` and `DG_WriteCache` (devogi.cpp:518-608).

The offline tool adds only these:
- running without the game;
- the `-extreme`/`-fast` keys, which the game accepts regardless of its own settings;
- `-check`;
- batch baking through Precompile Shaders. That tool reads the user's
  `eternaljk.cfg` settings and skips rend2 maps (precompile.cpp:1-41).

With `r_devoGI_prebake 0` the game does not bake and falls back to the original lighting
(tr_devogi.cpp:693-696).

**Speed.** No benchmarks are documented. The stated figures are:
- "several minutes for a big map at high settings" (README.md:14);
- `-fast`: "minutes instead of an hour" (devogi.cpp:461-463);
- EQ: "hours per map" (precompile.cpp:14-15).

The bake logs per-stage timings (`dg_print` at :6667, :6780, :7504). Rays are the main
cost, and the GPU path moves the bounce gathers to Vulkan compute. `-gpudirect` is off by
default because on integrated GPUs the CPU threads handle the many short shadow rays
better (devogi_core.h:93-96).

## 6. Baking non-BSP meshes (triangle soup, per-vertex or own UV atlas)

**Reusable almost as-is.**
- The BVH, `gi_trace` and the GPU tracer `DG_GpuBegin`/`DG_GpuTrace`. These need only
  triangles plus an "occluder/sky" flag (devogi_gpu.h:43-56, devogi_core.cpp:6335-6360).
- The `gi_parallel_for` thread pool.
- The gather ray generation/shading split.
- The direct-light kernel `gi_direct_point`, including rectangle form factors and soft
  sun/flare sampling, plus the 256 u light grid. These take only a point, a normal, a
  face normal and a footprint.
- Probe building (`gi_build_probes` works from scene verts only).
- The fixture, mask and channel-colouring logic. It is pixel-indexed, but the
  per-sample core is generic.
- Contact AO.
- Shader, albedo and sky parsing, given a host `shaderText`/`loadImage`.
- The per-vertex path for vertex-lit models (:7386-7457) is already a "bake at arbitrary
  points" example: `gi_fix_point` + gather jobs + `gi_direct_point`.

**Lightmap- and BSP-specific; would need rewriting.**
- **Input parsing.** `gi_build_geometry`, `dsurface_t`/`mapVert_t`, model 0 as the
  occluder set, and patches.
- **The radiance cache.** `gi_hit_radiance` reads the hit surface's light from
  `bake.light` through **lightmap UV slot/page** or BSP vertex colours. A soup needs its
  own per-triangle radiance store, for example a UV atlas, per-vertex values interpolated
  barycentrically, or a texel-per-triangle cache. Multi-bounce depends on this.
- **Texel generation.** `gi_rasterize_tri` and `owner` are tied to 128*scale pages and
  `lm[style]` UVs. Style slots and `LIGHTMAP_BY_VERTEX` are BSP concepts.
- **Calibration and exposure match.** These rely on the **original q3map2 lightmap** as
  ground truth (`origLuma`), as does the light guesser (BSP lightgrid lumps). A new mesh
  has no reference, so lamp strengths would have to be trusted as declared, or calibration
  turned off with a fixed exposure.
- **Unsharing, `MOVE`, `gi_dilate` padding, half-resolution bounce maps, and leak fixes
  using the 2D `owner` neighbourhood.** All of these are atlas operations. They are
  reusable only if the new compiler emits a non-overlapping UV atlas with gutters.
- **The cache format.** It is keyed to `DG_BspHash`. `DG_ReadCache` checks drawvert and
  surface counts, so a non-BSP world needs its own container or new section tags.
- **Global state.** `gi_lights`, `g_set` and `gi_lmSize` are statics, so there is one
  bake at a time per process.

**Two practical routes.**
- (a) Emit a q3map2-style RBSP with a lightmap atlas, so that `DG_Bake` runs unchanged.
  Calibration then needs a non-empty, sensible lightmap lump; zero lightmaps would drive
  every group scale towards zero or its lower bound. Alternatively, patch calibration to
  be optional.
- (b) Fork the core: keep the tracer, lights and kernels; replace geometry ingest, the
  texel set and the radiance lookup. For per-vertex output, use the vertex path
  (:7386-7457) iteratively with vertex radiance as the cache.

## 7. Licence

- **Q3Map2 sources** carry the id Software / GtkRadiant GPL-2.0-or-later header (for
  example `src/light.cpp:1-25`, repeated in README.md:89-114).
- **The DevoGI files** are not formally licensed. They carry only informal notes, with no
  copyright line and no full GPL boilerplate:
  - "Part of DevoJK by Devoted, licensed under GPLv2" (devogi_core.h:19, devogi_gpu.h:19,
    devogi_gpu.cpp:14);
  - "Please read, share and modify it freely (GPLv2)" (devogi_core.cpp:11,54);
  - "licensed under GPLv2 like the rest of q3map2" (devogi.cpp:19);
  - "DevoJK by Devoted, GPLv2" (precompile.cpp:39).
- **Credit.** The core credits ideas from Berk Emre Saribas' Panko-Renderer (MIT) and
  q3map2 (devogi_core.cpp:51-52).
- **Root LICENSE conflict.** The root `LICENSE` is **MIT, "Copyright (c) 2018 isRyven"**,
  inherited from the upstream map-compiler, and `CONTRIBUTING.md` says contributions are
  MIT. That conflicts with the GPL q3map2 base. Treat the combined work as GPL-2.0
  (DevoJK ships GPL-2.0 `LICENSE.txt`).
- **Consequence for NicJK.** Linking `devogi_core.cpp` into NicJK or a custom compiler is
  fine (NicJK/OpenJK is GPL-2.0). Keep the files' notes and credit Devoted.
