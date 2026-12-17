# WoW lighting for cooked-world maps (`r_tworldWoWLight`)

WoW maps exported to Jedi Academy by wow.export (`JATWorldBuilder`, cooked world `maps/<name>.tworld`) are lit the way
the wow.export map viewer and WoW light them, instead of with the tworld lighting that was tuned for Naboo Theed.
Real sun shadows and baked AO / bounce light (DevoGI) go on top when the map has them.

Renderer: `codemp/rd-vulkan/tr_tworld.cpp`, `shaders/glsl/tworld/tworld.vert`, `tworld.frag`
(SPIR-V in `shaders/spirv/tworld_data.c`, regenerated with `tools/naboo/pipeline/compile_tworld_shaders.py`; that script
points at a `naboo_src` checkout, so set its `RD` to this tree's `codemp/rd-vulkan/shaders`).

## When it is on

Only for maps that ship `maps/<name>.twlight` **and** while `r_tworldWoWLight` is 1 (the default). With
`r_tworldWoWLight 0`, or for any map without the file (Naboo Theed and every other map), nothing changes: the old
shaders were recompiled to check that the toolchain gives byte-identical SPIR-V, and every new path is behind the WoW
flag (`lightColor[3].a = -1` in the TWorld block). The cvar can be toggled at run time.

## The formula (WoW's own, since 2026-12-13 evening)

WoW's light model as the client computes it (WebWowViewerCpp, `wowViewerLib/shaders/slang/common/commonLightFunctions.slang`
`calcLight` / `applyAndMixAmbients`; wmoShader passes the WMO vertex light as `vColor.rgb * 2.0`), in display values:

```
P          = WMO precomputed light: 2 x MOCV / 255 after CMapObjGroup::FixColorVertexAlpha (0 for M2s, terrain)
amb_ext(N) = (sky + P) * max(Nz,0) + (horizon + P) * (1 - |Nz|) + (ground + P) * max(-Nz,0)
amb_int(N) = (WMO ambient colour + P)                       interior groups (no sun, no sky)
f(L)       = mix(0.7, 1.1, 0.5 + 0.5 * max(N.L, 0))         0.9 facing away .. 1.1 facing the light
colour     = texture * tint * ( mix(amb_int * f(L_int), amb_ext * f(L_sun), ext) * occ + direct * max(N.L,0) * sun_shadow * ext )
```

* `ext`: how much the vertex is lit from outside (255 for exterior and exterior-lit groups, 0 interior; per vertex from
  `maps/<name>.twvl`; 1 for everything that is not a WMO). `L_int`: the client's default interior light direction.
* `occ`: `.tao` AO, or with a `.tgi` the baked light / the baked light of open upward ground (90th percentile),
  clamped to at most 1 (an occlusion: WoW has no bounce light, open areas keep WoW's brightness).
* `sun_shadow`: the baked sun shadow map, on the direct light only.
* Unlit materials (`rgbGen identity` / vertex / const: wow.export's additive and modulating blends) draw texture x tint.
* Liquids (TWMAT_WATER, animation 1) are drawn like WoW's liquid (the viewer's `mpv_liquid`): their texture, which
  wow.export makes from the light zone's close river / ocean colour plus the liquid texture, lit as a flat upward
  surface (sky ambient x 0.7 .. 1.1 + direct x N.L under the baked sun shadow), at the material's opacity, plus the sun
  glint on the ripples. The tworld water shading (light and sky reflection only, no texture) showed WoW's light as
  flat white water; with `r_tworldWoWLight 0` it is unchanged.
* Foam, glow and window panes keep their tworld shading; no AgX; the normal bloom stays.
* Models: one ambient colour (1/4 sky + 1/2 horizon + 1/4 ground, scaled by the `.tgi` grid light), x 0.9, plus 0.2 x it
  in the directed light (the 0.9 .. 1.1 factor in the model shader's terms); the WoW direct colour and sun.

### maps/<name>.twvl (WMO vertex light, wow.export `JATWorldBuilder.write_vertex_light`)

"TWVL", u32 version 1, u32 vertex count, u32 mesh count (both must match the world file), then 4 bytes per vertex
(rgb: the prepared MOCV, used as 2 x rgb / 255; a: 255 lit from outside .. 0 interior), then per mesh 3 floats: the WMO's
ambient colour (MOHD) for its interior groups. The renderer packs rgb and a into the two spare floats of the vertex
(attribute 10) and the interior colour into the instance record's lamp slots (unused on these maps).

## `maps/<name>.twlight`

Text, written by `JATWorldBuilder.write_twlight` (or `wow_work/tools/ja_map/write_twlight.js` for built maps):

```
twlight 1
sun <x> <y> <z>                  # unit vector towards the sun, game axes (z up)
direct <r> <g> <b>               # display values, already exposed
ambient <r> <g> <b>              # sky-facing ambient
horizon <r> <g> <b>
ground <r> <g> <b>
fog <r> <g> <b> <start> <end>    # optional, game units; end <= start = none
```

`#` starts a comment. Missing `horizon` / `ground` fall back to `ambient`, missing `sun` / `direct` / `ambient` to the
world header. A sun more than 2 degrees from the world header's (which the shadow bake used) prints a warning.

## Cvars

| cvar | default | |
|---|---|---|
| `r_tworldWoWLight` | 1 | WoW lighting for maps with a `.twlight`; 0 = the usual tworld lighting |
| `r_tworldWoWGI` | 1 | strength of the `.tgi` light on the ambient (0 = `.tao` AO only) |
| `r_tworldWoWVertexLight` | 1 | scale of the WMO vertex light on the prepared MOCV / 255 (1: matches the WoW screenshots; 2: WebWowViewerCpp) |
| `r_tworldWoWGIRef` | 0 | `.tgi` luminance that counts as open sky; 0 = found at load |
| `r_tworldShadows`, `r_tworldAO` | 1, 0.6 | as before: sun shadow strength, vertex AO strength |

## Uniform slots (no layout change)

The TWorld block (set 0 binding 0, 12 vec4) is full, so WoW mode reuses slots that only the source-light path and the
four-nearest-lamps path use (both are off in WoW mode, and the shader's lamp loop returns early):
`lightColor[3].a = -1` on; `lightPos[2]` horizon + fog start; `lightPos[3]` ground + fog end; `lightColor[0].rgb` fog
colour; `lightColor[3].rgb` the `.tgi` reference colour; `lightPos[1].z` `.tgi` strength; `lightPos[0].w` identityLight.
The Entity block carries the sky ambient (`ambientLight`), direct (`directedLight`) and sun (`localLightOrigin`).
Per placement and material, `gi.a = -1` marks unlit materials (instance record, only in WoW mode).

## Results, first round (2026-12-13, against the wow.export viewport; superseded below)

Method: game screenshots (1280 x 720, `r_drawentities 0`, cameras by `setviewpos`, eye position, direction and FOV
logged by `r_tworldLogView`) against the wow.export map viewer (own copy `wow_work/dev_test2`, CDP 9445) at the same
eye, direction and vertical FOV, the viewer shading with exactly the `.twlight` values (its light provider is
overridden; its own noon sun stands straight overhead). The wider picture is cropped to the narrower aspect, both
scaled to 614 x 360; figures are mean / median absolute differences per pixel (0..255, mean of R G B) over the
viewer's geometry (its clear colour masked out) and the signed bias (game - viewer).
Tools: `wow_work/tools/ja_map/wowlight_game.sh` (test home `wow_work/ja_home_wowlight`, `fs_cdpath` = ja_home,
bench.lock), `twview_shots.py`, `wowlight_viewer_shots.sh` (+ scratch `mv_cam.js`), `wowlight_sheet.py`.
Sheets: `wow_work/shots/wowlight/`.

**wow_seatofpantheon** (1 WMO + 84 doodads; cameras c1-c4, c6; default `r_bloom 1`):

| | mean abs diff | median | bias (R, G, B) |
|---|---|---|---|
| old tworld light (`r_tworldWoWLight 0`, no bakes) | 61.3 | - | +48 .. +70 |
| WoW lighting, no bakes | 23.0 | 15.9 | -7 .. +29 (c1 -7.5/-3.4/-4.3, c4 +6.9/+9.4/+6.1) |
| WoW lighting + `wmo` lines for the 18 WMO materials | 24.2 | 15.9 | similar; c1 median 12.0 |
| WoW lighting + `.tgi` GI + `.tao`, shadows off (c1, c2, c3) | 22.9 | 16.0 | c1 -0.5/+1.8/-0.9 |
| full bake: + sun shadows | 45 | 43 | -24 .. -41: the giant rings above the platform shade most of it (no shadows in the viewer) |

`sheet_seat_c*.jpg` (old vs WoW), `sheet_seat_bake_c*.jpg`, `sheet_seat_wmo_c*.jpg`, `showcase_seat.jpg` (WoW light +
shadow + AO + GI with the player, WoW light alone, `r_tworldWoWLight 0`, viewport).

**wow_eyeofthestorm** (terrain + 8 WMOs + 1103 M2; e1-e3; this run had `r_bloom 0`, see open issues):
WoW lighting without bakes: mean 15.4 / 20.1 / 41.2, median 8.0 / 11.3 / 35.7, bias -5 / -9 / -22; old tworld light:
mean 26.4 / 25.1 / 50.7. With shadow + AO + GI the picture is about 0.7 times as bright (shadows of the floating rocks
and cliffs, sky occlusion). e3's large difference is geometry the viewer does not draw there (its sky shows through).
`sheet_eots_e*.jpg`.

wow_orgrimmar and wow_antorus: not tested; at the time of the test their `.tworld` files were still the old builds
without `.twlight` files (the map batch had not reached them).

The remaining differences are mostly not light: additive glow cards (white in the game, blue in the viewer: the M2
colour animation is not exported), a WMO floor material drawn with a different layer, and the WMO vertex light.

## Second round (2026-12-13 evening): WoW in-game as the target

Exporter (wow.export `JATWorldBuilder.js`, uncommitted in wow_work/wow.export; patch in
`wow_work/shots/wowlight/JATWorldBuilder_wowlight.patch`):

* **Light zones**: `read_light` mixes the map's default light and each overlapping Light zone over it by weight,
  innermost last, as the client does (WebWowViewerCpp `DayNightLightHolder::getLightResultsFromDB`, `mixStructure`).
  The map viewer adds the weighted colours instead, which went above 1 where zones overlap; that was the "HDR" the old
  exposure (`LIGHT_PEAK`) compensated. No exposure any more: LightData colours are 8-bit and used as they are. Seat of
  the Pantheon (3070): ambient 0.21 0.35 0.42, direct 0.14 0.27 0.39 (its own zone, the same as Antorus 1712's Seat
  zone) instead of 0.51 0.67 0.78 / 0.40 0.44 0.47.
* **Sun**: the client's day table for the exterior direct light (WebWowViewerCpp `mathHelper.cpp`
  `directionalLightPhiTable` 2.2165682 / 1.9198622 rad alternating every quarter day, `directionalLightThetaTable`
  3.9269907, `polarToCartesian`, "from the light"), or LightParams' SunPolar / SunAzimuth where Flags & 0x200
  overrides it. Noon: towards the sun ( 0.565, -0.565, 0.602 ) in game axes (37 degrees up).
* **WMO vertex light**: `wmo_vertex_light` reads each WMO's MOCV from CASC, prepares it like the client
  (FixColorVertexAlpha, wowdev.wiki/WMO), matches it to the OBJ's positions (groups with batches, in order) and writes
  `maps/<name>.twvl` with the interior flag and the WMO's ambient colour.
* **Glow cards**: M2 blending mode 4 ("Add", source alpha / one) and WMO blend mode 3 now get `blendFunc GL_SRC_ALPHA
  GL_ONE` (they were `GL_ONE GL_ONE`, which ignores the alpha and drew the cards as big bright squares); mode 7
  (BlendAdd) gets premultiplied alpha. Each batch's colour (colour track and its alpha, times the texture weight, first
  key of the first animation) becomes the material's tint and opacity (folded into the tint where the blend has no
  alpha); a cut-out batch WoW draws partly transparent is alpha-blended.

Brightness against six WoW screenshots of the Seat (Antorus, Argus fight; numbers only, the pictures are not kept):
median luminance of the whole picture / the sides (walls, thrones) / the floor strip, game divided by the references'
mean (40 / 40 / 37):

| | all | sides | floor |
|---|---|---|---|
| before (old light, c1, c6) | 2.90, 3.08 | 3.42, 2.08 | 3.50, 5.45 |
| now, WoW light + shadow + AO + GI (c1, c3, c4) | 1.33, 1.23, 1.20 | 0.97, 1.60, 0.77 | 2.60, 1.09, 1.72 |
| now, WoW light alone (c1, c3, c4) | 1.50, 1.32, 1.33 | 1.24, 1.65, 1.12 | 2.90, 1.60, 1.73 |

`wow_work/shots/wowlight/refstats_old.jpg`, `refstats_seat_new.jpg` (+ .json). Against the viewport with the same light
the game is now darker (bias -20 .. -70): the viewer lights interior groups like exterior ones and adds an unprepared
white vertex light where a group has none (`sheet2_seat_c*.jpg`).

**Bloom-off "1.35x"**: not a renderer effect. That run had started with `r_tworldWoWLight 0` archived in the test
home's nicjk.cfg by an earlier run that timed out between its toggles, i.e. it showed the old lighting. Measured
properly (same DLL, same cameras): `r_bloom 0` is 0.84 x as bright as `r_bloom 1` on both the WoW and the old
lighting (the bloom's threshold 0.05 adds about a fifth everywhere). The test script now sets every toggled cvar
explicitly (in a cfg exec'd before the map: the engine drops command-line "+" commands beyond 32).

**Naboo unchanged**: renderer at the branch base (7b0c9b79b) and at this commit, `r_bloom 1`, four fixed cameras:
frame means equal within 0.3 / 255, 50-85 % of the pixels identical; the rest is wind-swayed foliage and the camera's
noclip drift between runs (0.2 to 7.5 units).

**WMO vertex light scale** (`r_tworldWoWVertexLight`, default 2 = as WebWowViewerCpp passes it; the Seat's floor is an
interior group whose light is almost all MOCV): floor median against the references' 37 (ratio): x2 96 (2.60) / 64
(1.72) on c1 / c4, x1 63 (1.71) / 55 (1.48), x0 30 (0.81) / 45 (1.23); walls and thrones hardly change (0.97 / 0.77 at
x2, 0.96 / 0.76 at x1). The references' floor reads between x0 and x1; x1 keeps the warm gold of the shots. Since 2026-12-17 the default is x1. The rebuilt
wow_antorus could not settle it: the references' Seat lies about 16000 yards from Antorus' raid floors (its Light zone
at WoW ( 3066, -4515 ), the export keeps 3000 yards around the raid), so it is not in that map; map 3070's Seat uses the
same Light zone values (ambient 0.21 0.35 0.42, direct 0.14 0.27 0.39), so the 3070 comparison is the fair one.
`refstats_seat_vl.jpg`, `showcase_seat2.jpg` (the player in the Seat, glows now small blue lights).

## Open issues

* The Seat's floor reads 1.1 - 2.9 x the references' floor: mostly the WMO vertex light (2 x the prepared MOCV, as
  WebWowViewerCpp passes it). Either WoW scales it differently or the references' floor area is not the same part.
  The Seat is not part of the wow_antorus export, so it can only be compared on map 3070.
* The JA in-game character menu opens by itself about 40 s after joining; test runs must take at most ~3 cameras.
* Glow cards: colour from the first key; WoW animates many of them (pulsing); particle emitters are not exported.
* The bake (wow_bake.py) still calibrates its GI against the old light; only the ratio is used, so it does not matter
  for the picture, but its calibration numbers are meaningless now.
* The non-instanced path (`r_tworldInstancing 0`) is not WoW-lit.
