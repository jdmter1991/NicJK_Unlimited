# Native SWTOR effects (SWTORFX)

NicJK plays the effects of *Star Wars: The Old Republic* from their own definitions. An effect is not turned into a Jedi Academy `.efx`: its
events, movers, transformers, emitters, particles, lightning and models run in the engine as the source describes them.

The repository holds code only. The effects come out of the user's own SWTOR installation, and packages made from it must not be published.

## Parts

| Where | What |
|---|---|
| `tools/swtorfx` | Reads the archives and the source formats, compiles effects, makes packages (Python) |
| `codemp/swtorfx` | The core: graph, events, movements, particles, lightning, models. No engine headers (C++) |
| `codemp/client/cl_swtorfx.cpp` | The engine module: files, clock, units, drawing, console commands |
| `codemp/cgame/cg_swtorfx.c` | Finds SWTOR bones on JA figures, attaches effects to entities, `fx_swtor_runner` |

## Making a package

```
set PYTHONPATH=tools
python -m swtorfx.pack "<SWTOR>\Assets" swtorfx_mine.pk3 mine dark_blast=art/fx/fxspec/worlddesign/exp/seasons/01/ep_06/valkorian_dark_blast.fxspec
```

An effect is given by its path, with `name=` in front for a short name, or `path@file` when it is a loose file on the disk. The packer follows
everything the effect needs. It lists what is missing or cannot be used; without such lines the package is complete.

Sounds need `--studio <Durasteel Studio folder>`: they are in Wwise's own Vorbis form, and the decoder is the one in the user's Studio. Its code
is not part of this repository. Without it the package is silent, and the packer says so.

A package contains:

| File | Content |
|---|---|
| `swtorfx/<key>.swfx` | a compiled effect. `<key>` is the hash of the path that the SWTOR archives use themselves |
| `swtorfx/<key>.fxspec` | the same effect as the game has it, only with `--source` |
| `swtorfx/<key>.prt` | a particle definition, unchanged |
| `swtorfx/<key>.swmdl` | a model: its triangles and the layers of its materials |
| `swtorfx/t/<image>.png` | a texture with the particle's hue ramp, or a layer of a model's material |
| `swtorfx/<key>.snd` | a sound event: whether it goes on, and its files |
| `swtorfx/s/*.wav` | its variants, or one seamless loop |
| `shaders/swtorfx_<name>.shader` | one material per texture, ramp, blend mode and glow |
| `swtorfx/<name>.index`, `swtorfx/<name>.json` | the effects by path; the origin, hashes and remarks |
| `ext_data/swtorfx.cfg` | the short names, `name "path"` |

## Using it

| Command | |
|---|---|
| `fx_swtor_runner <effect> [self\|point\|carry] [speed]` | plays an effect: from yourself to what the player looks at, at that point, or carried there. Needs cheats or a demo |
| `fx_swtor_runner stop` | ends all that it started, the way the effects themselves end |
| `fx_swtor_runner bones` | where the bones that they ask for are on the figure: units forwards, left and up from its ground point |
| `swtorfx_list [text]` | the installed effects |
| `swtorfx_info [effect]` | what plays now, or the parts of one effect |
| `swtorfx_reload` | forgets what was loaded |

| Cvar | Default | |
|---|---|---|
| `cg_swtorFX` | 1 | native effects on or off |
| `cg_swtorFXQuality` | 2 | 0 = fewer particles, no fading between flipbook cells |
| `cl_swtorfxStrict` | 0 | 1 = an effect with missing or unsupported parts is refused and the reason is printed |
| `cl_swtorfxSource` | 0 | 1 = plays the `.fxspec` instead of the compiled `.swfx` when both are there |

`carry` is for effects that have no way of their own, such as a missile that the game's own projectile system carries. The way is then
supplied by the preview, and the command says so. It is not the movement of the original.

## Units and axes

One SWTOR unit is taken as 310 JA units. SWTOR has y up, and its figures look along z with x to their left. A point `(x, y, z)` there is
`310 * (x, -z, y)` here.

## Where an effect starts

Each part names its own place: a bone of the caster or the target with an offset and a turn, another part, or the place where it began. Force
Lightning's four beams start at the thumbs and index fingers of both hands and end at the target's `vfx_aim01`; Force Barrier is the caster's
ground point, 0.125 units up. `cg_swtorfx.c` finds these bones on JA's skeleton with offsets measured from the base poses of SWTOR's eight body
types. `bip01`, `root` and `FxRoot` lie at the ground point in SWTOR as well.

A choice of ours, not SWTOR data: a figure has no bones of a weapon, so `fx_saber` is its weapon hand and `fx_clash` its `vfx_aim01`.

## What is known and what is assumed

Read from the data or from the game's shaders:

- Events, delays, owners and conditions; stops come before starts at the same moment.
- The hue ramp is looked up by the brightness of the texture (0.33, 0.34, 0.33), then multiplied with the particle's colour. The alpha is the texture's.
- `RowSize` counts the flipbook's cells across and `ColumnSize` the rows. `AnimationSpeed` is the time of one cell.
- An arc runs along the height of its texture, and the columns of a "4x1" texture are its animation. `_fxTextureTileDist` is a distance: over the
  7,739 arcs of the archive it grows with the arc's width.
- The start and the range of a lightning's hue ramp and the width of its envelope are curves over time: 1,911 of 2,082 such starts have a time of
  their own, while curves over the length hardly ever do. So a beam flickers as a whole and is bright right from the hand.
- A ribbon (`DoTrail`) lies across its texture: the left side is the old end, and the two `TrailVertex` points are its edges in the
  particle's own directions. Colours 1 and 2 belong to the old end, 3 and 4 to the particle.
- A ribbon is always added (source alpha, one) and has no hue ramp, whatever its particle does. The archive's 845 ribbons fit no other rule:
  66 of the 76 whose particle covers what is behind it have a picture on black without alpha, the four particles that blend with zero and
  zero all carry a bright ribbon, 27 of the 283 that ignore the alpha have a picture that exists only in the alpha, and 31 of 256 ramps would
  make a coloured bar.
- A 2x2 sheet is chosen from by `TextureNumber`: 1 top left, 2 bottom left, 4 top right, 8 bottom right; a sum means any of them. 0 is the
  whole picture.
- `AnimatedTintColor` and `TrailLengthModifier` colour and shorten a ribbon over the life of its particle.
- A transformer moves, turns and scales a part in the space of what it hangs on: from start to target, or by an offset on top.
  `_trRepeatCount` counts passes, every other one runs back with `_trReverse`, and what it did stays.
- An attacher hangs a part on another one, on the caster or the target; on `NOTHING` it stays where it is at that moment.
- A model's bounds, coordinates and materials. The formulas of the `AnimatedUV` and `AnimatedVFX` materials are in `tools/swtorfx/model.py`; they
  come from the client's own shaders, with the table of its seven blend modes.
- A sound event is a tree of sounds, containers and layers. Volumes, pitches, orders and cross-fades are taken from it.
- A projector (`FXPROJECTOR`) throws up to two pictures along its z axis onto what lies in its box: the map, the caster, the target, characters
  around it or the effect's own models. `_fxScale` is the full width of the box. The picture fades within the last quarter to each side of it, and
  with the angle between the surface and the axis (`_fxFalloffAngleStart`, `_fxFalloffAngleStop`) and between the surface and the eye (`_fxFresnelFacing`,
  `_fxFresnelEdge`). Of its two turns only `_fxAttachRotation` counts. The two pictures are added, multiplied or laid over each other.
- `CUBE` lays its picture on from three sides at once, weighted by the squares of the surface's normal, and fades where a surface looks towards the
  middle of the box. `STATICCUBE` does the same in the figure's rest pose, so that the picture moves with the skin, and covers the body on all sides;
  `STATICCUBE_PLANAR` has a flat second picture. `UVSPACE` lays it on like the figure's own pictures.
- A mover starts at `_fxStartLoc`, flies at `_fxSpeed` to `_fxTargetName` and reports the arrival.

Assumed, because the data does not settle it. These are values in `Tuning` or plain rules in `swfx_particle.cpp`:

- 1 unit is 10 metres, which matters for `MinParticlesPerMeter`.
- An emitter with frequency 0 emits at each of its updates: 60, 30, 20 or 10 per second by `UpdateRate`.
- The strength of gravity and drag; `Trajectory` as a speed and `Motion` as an offset.
- A `LifeSpan` of 0 or nothing means that an emitter runs until it is stopped.
- `_fxTimeOut` ends a group only when nothing listens to it and it is not the editor's default of 10 seconds.
- The shape of lightning between its control points. They stand `_fxCPointSpacing` apart and travel towards the target with
  `_fxCPointTravelDistPerSec`. An arc to something that flies away gets more of them as it grows. What `_fxCPointSimulationInfluence` does is
  not known: it is 0 in about 1,950 of the 2,770 arcs whose points travel.
- `_fxEnvelopeLength` is the length after which a curve over an arc's length begins again, when that curve repeats. One that runs once is
  stretched over the whole arc.
- `Size2D` counts from the middle of a picture to its edge, and so do `UPivotOffset` and `VPivotOffset`: -1 stands a picture on its lower edge.
  SWTOR's shockwaves "10m", "20m" and "40m" (`standard_aoe_dust_impact_*`) have rings with sizes of 0.6, 1.25 and 2.3. Only as half widths do
  these rings (at 0.65 to 0.75 of the picture) come near those lengths and go round the dust that the same effects scatter over 0.75, 1.5
  and 3 units.
- A projector falls on surfaces that face against its z axis, and one with a falloff of 90 degrees or more on all of those. How the client
  blends the result is set while it runs and is not in the files: here the strength counts once, in the alpha.
- The size of a `STATICCUBE` picture: once per half the box in the rest pose, as with the other shapes. The client's shader multiplies by a scale
  whose value is set while it runs.
- A ribbon goes on fading for `TrailDecay` seconds after its particle has died.
- A part takes over the scale of what it hangs on, as far as `_fxOffsetScaleInfluence` and `_fxParticleScaleInfluence` let it. Particles that
  do not hang on their emitter keep the scale from their birth.
- The path of an arc is a parabola, with `_fxArcSize` as its height at half the way.
- Additive models add their colour without regard to alpha: none of the 126 additive `AnimatedVFX` materials changes only its alpha, while
  blended ones often do.
- A sound with a `Stop_` event is cut when its part stops. The original fades it out.
- A random order of sounds is mixed once and is the same at every repeat. Distance curves are JA's.

## Compared with SWTOR's own pictures

The Dark Force Blast (`cine_vfx_dark_force_blast`) was compared with the cutscene in which Valkorion kills Marr. The hand, the way down to the
target's feet, the colours, the time of flight and the light on the ground agree. It needs the engine's glow to come close
(`r_DynamicGlow 1` with `r_fbo 1`); the glow is off by default. The white middle of our impact is about 1.5 figures in radius, SWTOR's about 1.1.

A Sorcerer's lightning in play shows arcs as ours: together at the hand, up to about a metre apart on the way, some of them curling back.
Barriers enclose the whole body there as well.

## Not done yet

The engine names these when an effect uses them, and strict mode refuses the effect:

- Followers. No Force power has them: they belong to ships, squads and companions.
- `CYLINDER` projectors (4 in effects of Force users) are taken as flat ones.
- Models: distortion, projections other than the coordinates of the model, more than 8,000 triangles. Layers that move apart multiply or hide
  each other at the vertices instead of at each pixel. The packer names each case. Models with bones keep the pose they were saved in.
- Soft particles, distortion, noise (`P(n)<...>`) and `~SINE` values.
- Moving hue ramps of lightning: only their brightness follows.
- `DepthBias`, `BlurFactor` and the fading by camera distance are read but not used.

How projectors are drawn: the engine cuts the map's surfaces out of the box, and for bodies it lets the renderer pose the figure once more on the
processor and takes its triangles (the finest level of detail with up to 6,000). Both are lit at their vertices.

- On the map only flat brush faces and patches take a picture, as with JA's own marks. Triangle meshes do with `r_marksOnTriangleMeshes 1`.
- On bodies only the caster and the target are known: effects that shine on everybody around them reach just these two. A picture is as sharp as
  the figure's triangles are small, and weapons and other models hung on the figure take none. One's own body has none in first person, vehicles never.
- Two multiplied pictures: one is drawn, the other is looked up at the vertices in a copy of 32 by 32 cells.
- A `UVSPACE` picture follows the coordinates of the JA figure, which are laid out in another way than those of SWTOR's bodies.

All three renderers draw through the polygon interface, so effects are not sorted against glass or water.

## Tests

```
set PYTHONPATH=tools
set SWFX_TOOL=<swfx_tool.exe, built from codemp/swtorfx/*.cpp>
python -m unittest discover -s tools/swtorfx/tests
```

`SWTORFX_FIXTURE` names a private folder with the Dark Blast fixture; without it those tests are skipped. `swfx_tool` also compiles
(`compile`), prints the events of an effect (`trace`), what it would draw (`draw`) and what a model file holds (`model`).

`python -m swtorfx.preview <swfx_tool> <unpacked package> <effect> out.png times=0.1,0.5` draws those particles, ribbons and arcs without the game. It is a
quick check of an effect's look, not of the engine. It leaves models out.
