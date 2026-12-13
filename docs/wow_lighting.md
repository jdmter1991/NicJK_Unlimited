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

## The formula

The viewer's `calc_exterior_light` (`wow.export/src/shaders/mpv_light.inc.glsl`), in display values (no linear
conversion, no tone curve: the viewer multiplies the texture by the light and writes the result):

```
ambient(N) = ambient * max(Nz, 0) + horizon * (1 - |Nz|) + ground * max(-Nz, 0)
colour     = texture * tint * ( ambient(N) * occ + direct * max(N.L, 0) * sun_shadow )
```

* `N` is the interpolated normal as it is (no flip for back faces, as in the viewer), per pixel.
* `sun_shadow`: the baked sun shadow map (`<name>_shadow.dds` + `.tshadow`, `r_tworldShadows`) on the direct part
  only, same lookup as the other tworld paths. Without a shadow map it is 1.
* `occ`: without a `.tgi`, the vertex AO of `.tao` (strength `r_tworldAO`, default 0.6). With a `.tgi` (DevoGI sky +
  bounce light from `wow_work/tools/ja_map/devogi/wow_bake.py`), the baked light divided by the baked light of an
  open, upward surface, colour by colour (`r_tworldWoWGI` blends it in, default 1). The DevoGI bake contains the sky
  that reaches the surface as well as the bounces, so adding it to the viewer's ambient (as the viewer adds WMO vertex
  light) would count the sky twice; as a ratio it is 1 in the open, darker where the sky is hidden and tinted / raised
  where bounce light comes in. The reference is found at load (70th percentile of the luminance of upward-facing baked
  surfaces, per unit of the facing factor; printed as `the .tgi light of open upward surfaces is ...`), or set with
  `r_tworldWoWGIRef`.
* Materials whose first stage is `rgbGen identity` / `vertex` / `const` (wow.export writes these for its additive and
  modulating blends: glows, auras) are drawn unlit (`texture * tint`), as the viewer draws its unlit batches. Alpha-blended
  and cut-out materials (`rgbGen lightingDiffuse`) are lit like opaque ones. Blend states are unchanged.
* Water / lava (animation 1), foam (4), glow (5) and window panes (7) keep their tworld shading.
* No AgX, no source-light path (even with a `.tgi`), and the normal bloom stays on (`R_TWorldNoBloom` is false).
* The tworld distance haze (`r_tworldHaze`) is off in WoW mode; the `.twlight` fog replaces it: linear from start to
  end towards its colour (additive glows fade out).
* Models (players, NPCs, weapons) get the same light through `R_TWorldEntityLight`: direct colour and sun from the
  file, one ambient colour = 1/4 sky + 1/2 horizon + 1/4 ground (a body is mostly sides), scaled by the `.tgi` grid
  light around the model where there is one; the sun part is scaled by the shadow map's visibility as before.
* Colours carry `tr.identityLight` (the overbright scale's inverse), so the screen shows exactly texture x light.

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
| `r_tworldWoWGIRef` | 0 | `.tgi` luminance that counts as open sky; 0 = found at load |
| `r_tworldShadows`, `r_tworldAO` | 1, 0.6 | as before: sun shadow strength, vertex AO strength |

## Uniform slots (no layout change)

The TWorld block (set 0 binding 0, 12 vec4) is full, so WoW mode reuses slots that only the source-light path and the
four-nearest-lamps path use (both are off in WoW mode, and the shader's lamp loop returns early):
`lightColor[3].a = -1` on; `lightPos[2]` horizon + fog start; `lightPos[3]` ground + fog end; `lightColor[0].rgb` fog
colour; `lightColor[3].rgb` the `.tgi` reference colour; `lightPos[1].z` `.tgi` strength; `lightPos[0].w` identityLight.
The Entity block carries the sky ambient (`ambientLight`), direct (`directedLight`) and sun (`localLightOrigin`).
Per placement and material, `gi.a = -1` marks unlit materials (instance record, only in WoW mode).

### Optional: WMO materials

`wmo <shader>` lines (one per material, any number) mark building (WMO) materials. They get the viewer's WMO variant
(`calc_exterior_light` with precomputed light): the ambient times `mix(0.7, 1.1, 0.5 + 0.5 * max(N.L, 0))`, i.e.
0.9 facing away from the sun (or in a baked sun shadow) to 1.1 facing it. The viewer also adds the WMO's vertex
colours (MOCV) to the ambient; the cooked world has no vertex colours, so that part is missing (see open issues).
wow.export does not write these lines yet; `JATWorldBuilder` knows each material's kind and could.

## Results (2026-12-13)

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

## Open issues

* WMO vertex light (MOCV) is not in the cooked world. In the viewer a WMO group without MOCV gets white (+1 on the
  ambient), so such buildings (EotS's towers) are much brighter there than in the game.
* With `r_bloom 0` (a latched cvar; once a session sets it, `nicjk.cfg` keeps it) the cooked world drew about 1.35
  times as bright as with `r_bloom 1` while the sky got darker; the cause is outside the WoW path (the same DLL with
  `r_bloom 1` reproduces the earlier pictures exactly). Not investigated further.
* The shadow map is baked for the world header's sun; the `.twlight` sun must stay the same (a warning is printed).
  wow.export's sun (50 degrees, azimuth 45 in viewer axes) is not the viewer's own noon sun (straight overhead).
* The `.tgi` reference (70th percentile of upward surfaces) makes most surfaces somewhat darker than the open-sky
  ambient; on open maps (EotS) the bake reads darker than the viewer. `r_tworldWoWGI` / `r_tworldWoWGIRef` adjust it.
* The non-instanced path (`r_tworldInstancing 0`) is not WoW-lit.
