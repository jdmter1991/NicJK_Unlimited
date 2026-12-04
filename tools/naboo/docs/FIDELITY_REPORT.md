# Naboo Theed: Blender source against the game map (audit of 2 December 2026)

Reference: `Naboo_Theed.blend` (the only scene the pipeline reads; `NabooPalace_05_packed.blend` is not used, the
palace interior is in the main scene). Nothing in the source file or the source textures was changed.
Code: commit `cd816144c` on `naboo-theed` (pushed to the private backup). Not merged to the public fork, no new
beta built, Steam untouched.

## 1. Causes found

| Problem | Stage where it first appears | Cause | Class |
|---|---|---|---|
| Colour tints with straight edges (paving, palace stairs, courtyard) | renderer shader, fed by the sky-occlusion bake | each tile and object has a "how enclosed" value; the shader darkened and browned from zero (`occ * occ`), so every outdoor tile got its own cast | conversion error |
| Terrain deformation | cook (`cook_v1.py`), also collision terrain | every terrain square split along the opposite diagonal from Blender's mesh | conversion error |
| Shaded walls greyer than the source | renderer shader | one cool ambient colour for all faces; in the source shaded walls get 62 % warm bounce light | lighting model difference, now set from measurement |
| Object displacement | none found | positions, rotation and scale match | n/a |
| Texture colour | none found | game textures equal the source pixels | n/a |

## 2. Measurements

### Terrain
- Blender terrain vertices against the exported grid: 0 difference (2,362,369 vertices).
- Surface height at cell centres, game against Blender, 4,718,592 triangles:

| | mean | 99th percentile | worst | cells over 5 cm | cells over 25 cm |
|---|---|---|---|---|---|
| before | 1.53 cm | 26.5 cm | 6.47 m | 5.43 % | 1.09 % |
| after | 0 | 0 | 0 | 0 | 0 |

- Terrain normals differ from Blender's by 0.42 degrees on average (0.83 % of vertices over 5 degrees). Not changed.
- Distant detail levels simplify the terrain: from about 420 m the mean error is 0.10 m (95 % under 0.39 m), which is
  under one pixel at that distance. Legitimate engine difference, not changed.

### Objects (17,117 mesh objects in Blender)
- 16,719 drawn. Position error at most 0.016 units (0.4 mm), rotation and scale error 0.
- 398 not drawn: 385 use materials that are transparent in the source itself (light-bake proxies, "virtual texture
  only" pieces, 9 distant smoke columns); 2 doors are game entities that open; 11 use the source's grey placeholder
  material (10 banner cables, 1 flower pot). Blender shows those 11 in grey, the game drops them: intentional port
  choice, could be drawn grey.
- Geometry of 737 distinct meshes compared: 707 have the same triangle count; 19 lose only triangles of transparent
  materials; the rest are glow and glass parts moved to separate draws, and two foliage meshes replaced by
  simplified versions (HangingRoofFlowers 1,277 to 70 triangles, FlowerVines_Trellis 1,336 to 1,056).
- 100 further meshes are merged into combined meshes by the cook and were not compared one to one (not verified).
- Texture coordinates: 601 of 734 meshes are a plain copy of a Blender UV layer; the others are that layer scaled
  per material as the source material's mapping node says. 644 of 692 such material groups confirmed numerically,
  48 not confirmed by the automatic test (not verified).
- Normals: 718 of 735 meshes within 0.5 degrees on average.

### Textures (2,122 game textures)
- 2,119 of 2,120 texture PNGs are pixel-identical to the image exported from the .blend.
- Compression to the game format changes colour by 0.59 of 255 on average, with a mean shift of 0.13. Only the
  ground detail packs shift more (up to 2.5). Cut-out textures have their alpha raised on purpose.

### Light in the source scene (Cycles passes, 21 cameras, 2.5 million pixels)
| Surface | sky light R/G, B/G | bounce light R/G, B/G | share of bounce |
|---|---|---|---|
| ground in shade | 0.74, 1.47 | 1.23, 0.82 | 29 % |
| wall in shade | 0.77, 1.43 | 1.27, 0.83 | 62 % |
| underside | 1.05, 1.19 | 1.24, 0.82 | 56 % |

The game's ambient colour already matched shaded ground. Walls and undersides now get the measured warm share.
The scene's view transform is AgX; the game has no such tone curve, so brightness and saturation of sunlit
surfaces still differ.

## 3. Corrections

| File | Change | How to undo |
|---|---|---|
| `rd-vulkan/shaders/glsl/tworld/tworld.vert`, `.frag` | interior lighting starts at occlusion 0.80; ambient colour by facing | revert the commit; old renderer kept as `devgame_naboo/rd_beta7_renderer.dll` |
| `tools/bake_sky_occlusion.py` | placements outside the interior boxes capped at 0.78 | config `sky_occlusion.outdoor_cap` |
| `tools/cook_v1.py` | terrain cells split along the source's diagonal (`dump/meshes/terrain_near_diag.npy`) | config `terrain_source_diagonals: false` |
| `tools/build_collision_terrain.py` | same diagonal for collision | revert the commit |

Old world and collision files are kept as `export/audit/naboo_theed_before_diag.tworld` and `.bsp`.

## 4. Visual comparisons (game before, game now, Blender, same cameras)
- `court_three_0.jpg`, `court_three_1.jpg`, `court_four_0.jpg`: palace courtyard and stairs.
- `tint_three_0.jpg` to `tint_three_2.jpg`: paving tile corners in the city.
- `map_three_0.jpg` to `map_three_2.jpg`: 12 spawn points across the map.
- `palace_pairs.jpg`: palace interior before and after (difference at most 2.6 of 255).

## 5. Duracrete
Read from its source (version 1.0.0). It is the q3map2 map compiler made faster, with maps and BSP files past 2 GB,
repeatable output, plus `lodtool` and `studiotools` for the author's own exports. It compiles `.map` brushes into a
BSP. Naboo's drawn world does not go through a BSP compile (it is the cooked `.tworld`), and none of the three causes
above sit in a stage Duracrete replaces. It was therefore not integrated and no asset test was run.

## 6. Remaining differences and limits
- Bounce light varies from place to place in the source (strong next to sunlit ground). The game uses one measured
  average, so some shaded walls are still less warm than Blender. Matching it needs the source's bounce light baked
  per vertex.
- Sun shadows: at least one spot near the west edge (camera 7 of the map set) is in building shadow in Blender and
  sunlit in the game. Cause not investigated. The sun shadow bake was also not redone after the terrain fix.
- Ground: the game rebuilds the terrain material from a 12.5 cm colour map plus tiling detail layers; fine borders
  between materials are softer than in Blender.
- Not in the game by design: smoke columns, string lights on trees, fountain spouts as in the source.
- 2 of the 12 map cameras did not line up with the Blender camera and were left out of the judgement.

## 7. Not verified
- Scattered foliage placement (geometry-node scatter) against Blender.
- The 100 merged meshes and the 48 material groups named above.
- Far backdrop scenery.
- Play test with bots on the rebuilt map; the floor check gives 94.82 % (94.88 % before).
- Whether the in-game result is acceptable to the map owner: no new beta has been built.

## 8. Source light (added later on 2 December)

The first round left the game about 28 / 255 brighter than Blender: shaded places got as much sky light as open
ground, and walls only an average of the source's warm bounce. The map is now lit the source's own way.

### What is measured from the Blender scene
| Quantity | How | Result |
|---|---|---|
| Sky light by direction | a mirror ball under the scene's world, sun hidden | 64 x 32 map; its integral equals a diffuse ball's light to 1 % |
| Sun | a diffuse ball with the scene's sun | 1.59, 1.40, 1.31 (irradiance / pi) |
| Tone curve (AgX) | a ramp and random colours pushed through the scene's display settings | shader formula within 0.9 / 255 on greys, 1.2 / 255 on moderately saturated colours |
| Light passes at 21 cameras | Cycles diffuse direct / indirect, position, normal | used to check the bake |

### The bake (`tools/bake_vertex_gi.cpp`, 12 to 14 minutes on this PC)
Rays from every vertex of meshes placed once (5.1 million vertices: terrain, buildings) and from sample points of
every other placement (74,961). Rays that leave pick up the sky map; rays that hit pick up the surface's colour
times the sun (if the sun reaches the hit point), the sky light there, and a second bounce. Leaves block rays in
proportion to the opaque share of their texture. Result per vertex / placement: `maps/naboo_theed.tgi` (56.7 MB).

Check against Cycles at 70,481 matched surface points (light in shade, irradiance / pi):

| | Cycles R G B | Bake R G B (with the gain below) |
|---|---|---|
| ground | 0.192 0.218 0.279 | 0.175 0.216 0.294 |
| walls | 0.142 0.135 0.147 | 0.138 0.136 0.149 |

Sky light alone is within 1 to 13 % of Cycles. The baked bounce came to 0.63 to 0.70 of Cycles' indirect light
(Cycles follows more bounces and reflective highlights), so the bake applies a gain of 1.25 to the bounce part.
That gain is a calibration, stated in `tools/bake_gi_inputs.py`.

By-product: a check of surface colours. Terrain colour in the game equals Cycles' diffuse colour to within 0 to 7 %.

### The renderer (`r_tworldSourceLight`, default 1; 0 = the lighting of section 3)
Outdoors: baked light + the source sun where the shadow map lets it through, textures decoded to linear light,
the scene's tone curve at the end. Player models take their ambient light from the bake around them.
Unchanged: the palace interior (the source scene is black in there, its lamps are off in the daylight setup; the
game keeps its own interior lighting, an intentional port change), water, glow, window panes, lamps.

### Game against Blender, same cameras (mean difference of 32 x 18 block averages, 0 to 255)
| Camera set | before today | tint fix only | source light |
|---|---|---|---|
| palace courtyard (9) | 23.6 | 34.6 | 22.4 |
| spawn points across the map (12) | 26.3 | 29.4 | 25.5 |
| paving tile corners (12) | 27.8 | 32.5 | 26.8 |

Part of what remains is camera offset and things only one side shows (smoke, string lights, crates). The game is
still about 10 / 255 brighter than Blender on average.
Sheets: `src_court_0.jpg`, `src_map_0.jpg`, `src_map_7.jpg`, `src_tint_2.jpg`, `src_palace3.jpg`.

### Still different
- Shaded paving is a little bluer than in Blender (sky part of the bake up to 11 % high in blue, bounce on ground
  9 % low in red).
- Some light stone trim reads whiter than Blender's cream.
- The palace entrance doors are models with their own lighting and stay brighter than the dark portico around them.

## 9. Beta 10 round (3 and 4 December 2026)

Method: game screenshots from the game's true camera positions (the game camera settles about 76 units in front
of the requested spot; `tools/audit_shots.sh` records `viewpos`, `tools/cams_from_viewpos.py` builds the Blender
cameras), compared on all pixels.

| Measure | Result |
|---|---|
| 12 map views, final picture | mean difference 9.3 of 255, every view 7 to 11 |
| Canal balustrade in the sun | 146/130/117 in Blender, 145/129/116 in the game |
| Palace backdrop towers 19 / 16 / 15 / 18, surface colour | 0.99 / 0.95 / 0.97 / 1.07 of Blender (were 0.93 / 0.83 / 1.10 / 1.13) |
| Canal foundations (5), surface colour | 0.98 to 1.03 of Blender (were 0.75 to 0.90) |
| Water, 234,000 pixels in 10 canal views | Blender 68/85/89, game 59/78/82 |
| Plants in the final picture | within about 6 of 255 per channel |
| Leaf and plant tints | 176 of 178 already as the source formula; the other two corrected |
| Textures | 2,116 of 2,123 identical to the source's, the rest intended |
| Missing geometry, 140 views | none solid; the source's FX cards and far backdrop pieces only |

Causes fixed this round: backdrop trees drawn as camera-facing cards that cast nothing; plants not blocking
light; no leaf translucency; no fog; five normal maps the source reads as sRGB; fine shadow map over the centre
only; far objects welded without their materials (baked maps four times too dense); the palace towers' second-UV
shading map replaced by its average; tiling-layer bakes up to 12 % off the formula's mean.

Kept differences (decisions): lamps and bulb strings as clear glass with a filament; canal water over the
source's dry stretches; tree canopies cut out by their texture at close range (the source draws solid cards);
far terrain plants one in four (frame rate: all of them cost 4 to 23 % and about 450 MB of video memory);
FX left out for now; palace interior keeps the game's lighting.

Still different: the source's water mirrors buildings and clouds; the shadow band under the balustrade's
handrail is weaker; dirt decals are flat brown; building windows are dark panes; deep shade is about 5 of 255
too blue; three top-down courtyard references are not redone.

Frame rate at 1080p with 31 bots (positions 0 to 4, then three indoors): beta 9 world 111 / 77 / 99 / 129 / 87
and 161 to 178; beta 10 104 / 69 / 88 / 114 / 74 and 158 to 175. Video memory 6.7 GB in use on the card during
the run (0.6 GB of it other programs).
