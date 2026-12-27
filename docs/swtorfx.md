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

`icon:<file name>=<icon name>` among the effects adds a picture for the menu of the expanded Force powers, for example
`icon:swtor_force_lightning=sithsorcerer`. The file name is the id of the power, or the last part of its `icon` key.
`@tools/swtorfx/power_icons.txt` adds the icons of all powers that the game has: the ones that SWTOR's own records name.
`sound:<event>` adds a sound event that no effect names but the record of a power (the lines `sound` of its visual), with the effect that plays such
a one, `audio_ability_general_dummy`. `@tools/swtorfx/power_sounds.txt` has those of all powers. Sounds need `--sounds`.

With `--sounds` the package has the sounds of its effects. They are in Wwise's own form of Vorbis; `vorbis.py` decodes them. Without it the package
is silent, and the packer says so.

### The whole package in one step

```
cd tools
python -m swtorfx.build "<SWTOR folder>" "<GameData>/nicjk/zz_swtorfx_all.pk3" --ja "<GameData>/base" --nicjk "<GameData>/nicjk/japro-assets.pk3"
python -m swtorfx.build "<SWTOR folder>" --sets "<package with skeletons>" --out "<new.pk3>"
```

The first makes every effect, sound and icon of the Force powers and puts SWTOR's cast animations behind the frames of `_humanoid` and
`_humanoid_nicjk`. The second adds the same animations to the skeletons `_humanoid_*` of another package. Nothing but the installation of SWTOR, Python 3.9
or later, numpy, Pillow and, before Python 3.14, zstandard is needed. The package has to be loaded after `japro-assets.pk3`, which has these skeletons
too: in the folder `nicjk` its name takes care of that.

`power_effects.txt`, `power_icons.txt` and `power_sounds.txt` list what the powers use, `cast_clips.txt` the animations. Each bone of the game turns with
one bone of SWTOR's body `bms` and hangs on its neighbour; `cast_bones.txt` has the numbers, which were measured on finished animations. A cast goes the
way that it goes in SWTOR, with the feet on the floor. For a saber move, slow ways and part of a leap's height are left out, because the game moves the
fighter itself. The projectile of the cutscenes (`DarkForceBlastProjectile`) is not in the archives: the tool makes it from
`si_ball_lightning_projectile_01`, which differs in four values.

Two stances of `_humanoid_nicjk` are SWTOR's as well (frames 22438 - 22463 and 22469 - 22492). They are written into the same frames, so the skeleton in the
repository does not need to have them.

A package contains:

| File | Content |
|---|---|
| `swtorfx/<key>.swfx` | a compiled effect. `<key>` is the hash of the path that the SWTOR archives use themselves |
| `swtorfx/<key>.fxspec` | the same effect as the game has it, only with `--source` |
| `swtorfx/<key>.prt` | a particle definition, unchanged |
| `swtorfx/<key>.swmdl` | a model: its triangles and the layers of its materials. Version 2 when a layer has a second material (bent, or solid and added) |
| `swtorfx/t/<image>.png` | a texture with the particle's hue ramp, a layer of a model's material, or the noise that bends one (x in red, y in green) |
| `gfx/expforce/<file name>.png` | the picture of a power, 64 by 64 |
| `swtorfx/<key>.snd` | a sound event: whether it goes on, and its files |
| `swtorfx/s/*.wav` | its variants, or one seamless loop |
| `shaders/swtorfx_<name>.shader` | one material per texture, ramp, blend mode and glow, and a second one where it is soft or bent, see below |
| `swtorfx/<name>.index`, `swtorfx/<name>.json` | the effects by path; the origin, hashes and remarks |
| `ext_data/swtorfx.cfg` | the short names, `name "path"` |

## Using it

| Command | |
|---|---|
| `fx_swtor_runner <effect> [self\|point\|carry] [speed] [name=value ...]` | plays an effect: from yourself to what the player looks at, at that point, or carried there. What has a `=` is a value for it, see below. Needs cheats or a demo |
| `fx_swtor_runner stop` | ends all that it started, the way the effects themselves end |
| `fx_swtor_runner anchors` | shows current saber bases, axes and availability of requested blade attachments in a developer map or demo |
| `fx_swtor_runner bones` | where the bones that they ask for are on the figure: units forwards, left and up from its ground point |
| `swtorfx_list [text]` | the installed effects |
| `swtorfx_info [effect]` | what plays now, what the last view cost and what was left out of it, how long the processor took for it on average since the last call, or the parts of one effect |
| `swtorfx_info --missing` | list every distinct missing FXSpec on this map. Normal play prints the first three paths and one reminder. Developer and strict modes print all paths as they are found. |
| `swtorfx_reload` | forgets what was loaded |

| Cvar | Default | |
|---|---|---|
| `cg_swtorFX` | 1 | native effects on or off, also in the middle of a map. 0 ends what plays at once, and so does `cg_noFX 5` |
| `cg_swtorFXQuality` | 3 | 0 to 4, see below. 2 is what there was before soft particles and bent textures |
| `cl_swtorfxStrict` | 0 | 1 = an effect with missing or unsupported parts is refused and the reason is printed |
| `cl_swtorfxSource` | 0 | 1 = plays the `.fxspec` instead of the compiled `.swfx` when both are there |

`carry` is for effects that have no way of their own, such as a missile that the game's own projectile system carries. The way is then
supplied by the preview, and the command says so. It is not the movement of the original.

## Player status icons

With expanded Force powers enabled, the server sends your active effects to your client. A successful instant
attack alone has no timer. A lingering impact or a culled projection cannot change what the HUD shows.
Use **Status Icons**, **Status Layout** and **Status Icon Size** in the Force settings. To return to the
horizontal rows on the left after trying another layout, enter `reset cg_swtorStatusLayout`.

| Cvar | Default | Values |
|---|---:|---|
| `cg_swtorStatus` | 3 | 0 off, 1 benefits, 2 harmful effects, 3 both |
| `cg_swtorStatusLayout` | 0 | 0 left rows, 1 left columns, 2 near health |
| `cg_swtorStatusSize` | 22 | Square side in virtual HUD units, 14 to 42 |
| `cg_swtorStatusGap` | 4 | Space between icons, 2 to 14 |
| `cg_swtorStatusWrap` | 6 | Maximum icons in a row or column, subject to screen fit |
| `cg_swtorStatusX`, `cg_swtorStatusY` | 0 | Offsets in virtual HUD coordinates |
| `cg_swtorStatusAlpha` | 1 | Opacity from 0 to 1 |
| `cg_swtorStatusDetail` | 7 | Add 1 for time, 2 for the duration bar, 4 for remaining hits |

A separate group, a warm rim and an exclamation mark identify harmful effects. The normal ability icon cache
uses the configured icon, the power's network name, then the existing two-letter fallback when the art is absent.
A charge number counts remaining hits for a ward or mend. A held channel with no fixed end has no countdown.
Simultaneous uncharged benefits from the same cast with matching timers share one icon. Independent applications
keep their own slots. The Force selection HUD still handles ability cooldowns.

Clients advertise `TAYSTJK_CGFLAG_XFSTATUS` along with expanded Force support. The reliable `xfstatus`
command contains zero or more groups of five decimal integers. Each group gives the status slot, power number,
start time, end time and remaining hits. Times use the server clock in milliseconds. The last slot represents
a channel and only that slot can have a zero end time. A complete valid command replaces the local list.
The server sends the initial state and then changed lists at most once per 100 ms. Empty updates clear the list.
The client derives expiry locally and keeps a map and player specific cache for renderer restarts.
No target list, spectator information or new snapshot fields are required.

## Loading effects

During map loading the last weapon name gives way to a count such as `SWTOR  26 / 154`.
This identifies the power being registered in the server list. Powers share effects and
vary in size, so the count cannot predict the time left. The client refreshes this text
between entries, at most once every 400 ms. It keeps the loading screen closed when a
server changes its list during play.

With `cl_swtorfxReadAhead 1` (default), a client that spends at least 8 ms on the
first 64 successful effect file loads may read the packed effect directory sequentially
once, during map loading. This helps when thousands of small, scattered reads are slow.
The operating system can cache the data. The game uses a temporary 2 MiB buffer, discards
each block and still registers all assets through its regular filesystem. This adds I/O
and can pause the counter during the pass. It can cost more on some systems, especially
when only a subset of the pack is needed.

Loose overrides of the sampled member, small packs, interleaved folders and ranges above
384 MiB skip the pass. Set `cl_swtorfxReadAhead 0` before loading a map to disable it.
With `developer 1`, the console prints the number of KiB read ahead and elapsed milliseconds
when the pass reads data. Effect quality, ability availability and network formats are unchanged.

## Quality and cost

| `cg_swtorFXQuality` | 0 | 1 | 2 | 3 | 4 |
|---|---|---|---|---|---|
| Particles of one effect, at which sprites are no longer born | 512 | 1500 | 4096 | 4096 | 4096 |
| Births of sprites that are kept | 1/2 | 3/4 | all | all | all |
| Quads in a view, at which sprites and ribbons end | 3000 | 6000 | 12000 | 12000 | 14000 |
| Sprites, ribbons and lights are seen up to (JA units; they fade over the last 500) | 3000 | 5000 | any distance | any distance | any distance |
| Lights, the nearest ones | 0 | 4 | 8 | 8 | 12 |
| Ribbons, fading between flipbook cells | no | yes | yes | yes | yes |
| Triangles of a figure that a projector shines on | 1500 | 3000 | 6000 | 6000 | 6000 |
| Times that light brighter than 1 is laid on | 1 | 2 | 4 | 4 | 4 |
| Soft particles, bent textures, where the renderer has them | no | no | no | yes | yes |

- The numbers for 0, 1 and 4 are ours and not measured yet.
- Some parts are cues that an attack is read by, and no level leaves any of them out: projectors (rings and circles on the ground), arcs, models,
  sounds, and emitters that never have more than 4 particles at once (flashes, glows, icons). The same goes for particles that are models or start an
  effect, and for sprites that carry an emitter: Force Storm's lightning strikes hang on sprites that are not seen themselves. Such particles are
  born until the effect has 4,096.
- All effects together have at most 14,000 quads and triangles in one view and 28,000 in all views of a frame. The renderers keep 32,000. Only this ends
  cues as well. They are drawn first; of the rest the nearest are drawn.
- With fewer births, those that are left look and move as they do with all, and the first one of an emitter is always among them. Where an emitter
  comes up to its `MaxActiveEmissions`, others may be the ones that are left.
- A new level counts at once for all that is drawn, and for the number of particles from the next effect on.
- `CG_SwtorFx_Share` says how much of the room is for the looks of the game's own Force powers, and how far away they are shown.

### Diagnosing projection failures

Body projectors use a private `PoseHeap` for Ghoul2 collision transforms. A visible surface at a coarser LOD
may have zero vertices. Ghoul2 treats a null allocation as exhaustion even in that case. The allocator now returns
an aligned sentinel for an empty request and records only nonempty surfaces as geometry. Each ordinary vertex
uses five floats for position and texture coordinates. Scratch blocks survive a reset for reuse, while the
recorded pieces and byte count start over. The server and renderer heap sizes are unchanged.

Use `developer 1` and `swtorfx_info` before and after repeated body projections. The first empty-surface note
identifies the model and effect. Compare the single-pose high water mark with the per-frame totals.
The creation and retirement counts should balance after stopping effects and allowing their tails to finish.
A rigid effect mesh uses the sampled transform. It does not instantiate a new skeletal model. Mesh reservations
now account for visible triangles and layers before projection work. A busy view can still reach the limits above.

## Units and axes

One SWTOR unit is taken as 310 JA units. SWTOR has y up, and its figures look along z with x to their left. A point `(x, y, z)` there is
`310 * (x, -z, y)` here.

## Where an effect starts

Each part names its own place: a bone of the caster or the target with an offset and a turn, another part, or the place where it began. Force
Lightning's four beams start at the thumbs and index fingers of both hands and end at the target's `vfx_aim01`; Force Barrier is the caster's
ground point, 0.125 units up. `cg_swtorfx.c` finds these bones on JA's skeleton with offsets measured from the base poses of SWTOR's eight body
types. `bip01` and `FxRoot` lie at the ground point in SWTOR as well; `root` does not, it is where the pelvis is (1.12 to 1.31 m up in the eight
bodies).

The flight in `cine_vfx_dark_force_blast` ends at the target's `bip01`, in the cutscene the ground point of a stand-in. Its arcs stray up to 0.76 m
from their line, so on level ground half of them run below the floor. `target_ground` gives such an effect another place for the target's ground
point: `param projectile target_ground "vfx_aim01"` in a power, `<alias> "<path>" target_ground=vfx_aim01` in `ext_data/swtorfx.cfg`, or
`target_ground=vfx_aim01` behind `fx_swtor_runner <effect>`. `vfx_aim01` is the point that SWTOR's abilities aim at. That
the cinematic Dark Blast ends there is a deliberate difference from its file, and so is the hand: `param projectile caster_hand "left"` takes the
caster's hand places of an effect from the other hand (hand, wrist and fingers), here because the cast animation stretches out the left one.

A choice of ours, not SWTOR data: a figure has no bones of a weapon. `fx_saber` (and `_01`) is where the game draws the first blade of its saber in this frame: the emitter, with y along the blade, as on SWTOR's own sabers; `fx_saber_02` is the second blade of a staff, else the saber in the left hand. While no blade is drawn they are a fixed place on the hand. `fx_clash` is its `vfx_aim01`.

## What is known and what is assumed

Read from the data or from the game's shaders:

- Events, delays, owners and conditions; stops come before starts at the same moment.
- The hue ramp is looked up by the brightness of the texture (0.33, 0.34, 0.33), then multiplied with the particle's colour. The alpha is the texture's.
- `RowSize` counts the flipbook's cells across and `ColumnSize` the rows. `AnimationSpeed` is the time of one cell.
- A soft particle fades where it comes near what stands behind it: by `(distance / length) ^ SoftParticle_Sharpness`, along the line of sight. With
  `ONE ONE` the colour fades, with `SRCALPHA INVSRCALPHA` the alpha, with `SRCALPHA ONE` both. From 15 to 19 units away (4,650 to 5,890 JA units) this
  goes back to nothing.
- `DistortionEnable` of an `AnimatedVFX` material bends its layers: a noise (`RotationMap1`: x in its alpha, y in its green) with a movement of its own
  shifts each layer's coordinates by up to the strength in `Layer<n>TintDistortionStrength`, after the layer's own movement.
- An arc runs along the height of its texture, and the columns of a "4x1" texture are its animation. `_fxTextureTileDist` is a distance: over the
  7,739 arcs of the archive it grows with the arc's width.
- `_fxLightningLengthColorRampStart` and `_fxLightningLengthColorRange` say where on the arc its colour over the length begins and how much of it that takes:
  place = (t - start) / range. Both are curves over time (1,911 of 2,082 starts have a time of their own). So the light runs out along an arc, in Force
  Lightning from the fingers to the target every 0.4 s, and Volt Rush throws three bolts of 0.25 s one after the other. It shows in the ends of the colour:
  where the start begins a length before the arc, the end of the colour is dark in 94% (72% where nothing moves), and where it moves on past the middle its
  beginning is dark in 84% (62%). Of the 41 texts whose start comes back to where it was, 48% are dark at the first and the last moment; read the other way
  round (place = start + t * range) only 4% would be. Pulls and the ends of a cast have starts that move back.
- A positive `_fxUVScrollRate` moves the picture from the beginning of the arc to its end. Life steals run from the target to the caster with a positive one,
  pulls (`jc_force_pull_whisps`, `gravity_gun_channel`) from the caster to the target with a negative one; and rising starts have a positive one 165 times
  against 20, falling ones a negative one 23 times against 13.
- The width of an envelope is a curve over time too.
- A ribbon (`DoTrail`) lies across its texture: the left side is the old end, and the two `TrailVertex` points are its edges in the
  particle's own directions. Colours 1 and 2 belong to the old end, 3 and 4 to the particle.
- A ribbon is always added (source alpha, one) and has no hue ramp, whatever its particle does. The archive's 845 ribbons fit no other rule:
  66 of the 76 whose particle covers what is behind it have a picture on black without alpha, the four particles that blend with zero and
  zero all carry a bright ribbon, 27 of the 283 that ignore the alpha have a picture that exists only in the alpha, and 31 of 256 ramps would
  make a coloured bar.
- A 2x2 sheet is chosen from by `TextureNumber`: 1 top left, 2 bottom left, 4 top right, 8 bottom right; a sum means any of them. 0 is the
  whole picture.
- `AnimatedTintColor` and `TrailLengthModifier` colour and shorten a ribbon over the life of its particle. Its `TrailDecay` is random in 33 of the
  845 and a curve in 22, at least one of its edge points is random or a curve in 164, and one of its colours is a curve in 31.
- `_fxTrailDecayModifier` of a part makes the ribbons of its particles longer or shorter. The archive has values up to 200.
- A particle with `DoChildEmitter` names an emitter in its `EmitSpec`. 122 particles do. 82 of them fly by a `Trajectory`, and some are
  invisible: they only carry it.
- A transformer moves, turns and scales a part in the space of what it hangs on: from start to target, or by an offset on top.
  `_trRepeatCount` counts passes, every other one runs back with `_trReverse`, and what it did stays.
- A part that is attached has `_fxAttachPosition` and `_fxAttachRotation`. One that is not begins at `_fxStartLoc` with `_fxStartLocOffset` and is turned by
  `_fxRotation`; where that is zero the other field of the pair counts. It shows in Force Quake, whose rocks fly along the z axis of an emitter without an
  attachment that `_fxRotation` turns up, and in 132 emitters that hang on a part and have both, because the first one does nothing for them. In 51 of
  the 617 unattached emitters with an `_fxRotation` the two differ, and there `_fxAttachRotation` would send ice and sparks into the ground.
- An attacher hangs a part on another one, on the caster or the target; on `NOTHING` it stays where it is at that moment.
- `_fxRotateWithArc` of an arc turns the part with its z axis along the way (238 of the 318 arcs): grenades, missiles, bombers that dive. That it is
  the z axis is inferred from the bombers, whose models look along z and hang on such a part without a turn of their own; that the part keeps its
  last direction when the arc is over, is assumed.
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
- `_fxFacing` turns a part with its z axis to `_fxTargetName`. When caster and target are the same figure it does nothing. That is inferred from the two instant
  heals, which their abilities allow only on oneself: the lights hang on a part at the feet that faces the target's chest, and a transformer named
  `mov_particles_spin_move_up` turns them around it. Facing one's own chest from below would lay that circle on its side.

Assumed, because the data does not settle it. These are values in `Tuning` or plain rules in `swfx_particle.cpp`:

- 1 unit is 10 metres, which matters for `MinParticlesPerMeter`.
- The particles of a point or an ellipsoid fly away from its middle, through the place where they begin; without a radius they go all ways. So the
  particles of a flat radius stay in its plane, and those of a line on it (340 emitters with a speed have such a radius). The archive fits nothing else: the four
  meshes with a flat radius and no other motion are waves on the ground (Force Quake, Force Slam), flat sheets of fog would sink into the floor, and
  the 26 rings that pull in (`chunks_in`, `dust_in`, `pulse_ring`) would never close.
- `AlignToTrajectory` (2,249 pictures and 265 of the 896 meshes): the y axis points where the particle flies and the -z axis away from the ground. A picture that
  faces the camera turns around that way. That it is y shows in the blaster bolts and lasers, which are long along y and fly along z, and in the
  pieces of the shields that break, which stand 0.065 out along y. That -z is up shows in the wave of Force Quake, the wisps of Force Valor and the 1.2 m
  high field of a portable cover, which would lie below the floor otherwise. x is then to the side, and Force Speed uses that: the axis of its cone is x, and its
  way is random in the plane across the run but never towards +x, so the cone always opens ahead, turned about the run at random. `InitialRotation3D` and `DeltaRotation3D` turn it before that, so it spins about its way.
  A ribbon and what a particle carries are not turned by it: 27 ribbons have their edges only along y and would have no width.
- An emitter emits once at each of its updates at most: 60, 30, 20 or 10 per second by `UpdateRate`; one with frequency 0 at each. That a shorter
  `EmitFrequency` (about 1,800 of them, down to 0.001) does not make up for the time between two updates is inferred from `MaxActiveEmissions`: where the
  artists set it, 444 slower emitters have half of it alive at a time (median), 194 of these have 1.2 times as many this way and 4 times as many the other
  way; one cloud with room for 8,000 would want 70,000.
- The strength of gravity and drag; `Trajectory` as a speed.
- `Motion` is a speed as well, on top of the others, and drag does not take it. 256 particles have a constant one, among them "falling dust" with
  (0,-0.5,0) and no other speed, which would not fall if it were an offset. Fish and butterflies look where they fly and have next to nothing but a
  `Motion` for it. As an offset the sparks of Focused Burst and Raging Burst would jump by 1.7 units (some 500 of the game) within 0.1 s.
- `InitialRotation3D` (degrees) and `DeltaRotation3D` (radians per second) of an emitter or a dummy turn the part itself, and what hangs on it turns
  along. 905 files have one of them. Many are dummies that emit nothing and carry other parts beside their middle, and templates called `rot157` and
  `rot628` hold 1.57 and 6.28. An emitter that emits gives `InitialRotation3D` to its particles instead, but it does spin: 140 of them have a spin,
  among them at least 54 whose particles always face the camera, where nothing else could turn. Emitters that a particle carries or another
  emitter emits spin as well; 4 of the 140 are only ever started in that way.
- `DeltaRotationUseLocalSpace`: true spins a part about its axes as `InitialRotation3D` left them, false about those of its place, after
  `_fxAttachRotation`. So it reads, and the cores of projectiles that are attached lying down spin about the right axis with it.
- A random turn or spin is chosen anew each time the part starts. The scale of a part follows its turned axes.
- The emitter of a `DoChildEmitter` particle starts at the birth of the particle, goes where it goes, turns with it and stops at its death.
- A `Motion` moves all that belongs to a particle: its picture, its ribbon and what it carries. 88 of the 845 ribbons belong to a particle with one,
  16 of them with "swirl" in their names, and in 37 the particle itself cannot be seen (black and added, or without alpha), so there a
  `Motion` of the picture alone would do nothing. 5 of the 122 particles that carry an emitter have one too.
- An effect that a particle starts has the place of that particle for its caster and for its target. Only when something in it goes from the one to
  the other (an arc, a mover, a way between two places: 74 of the 631 such effects) does it keep the target of the effect around it. 33 of the other
  557 put something on the target: explosions, impacts, lightning strikes. Force Storm scatters its strikes over a radius of 0.8, which would be of
  no use if every bolt hit the one target, and `sc_death_explode_light` hangs its fire on the caster and its light on the target. Whether the client
  has such a rule is not known. Bones named inside such an effect are not looked for.
- That place goes on with the particle until it dies: with its emitter where the file links the two (`LinkChildren`, 486 of the 793 emitters that emit
  effects), or by its own speed. Afterwards the effect ends where the particle was.
- A random `TrailDecay`, edge or colour of a ribbon is chosen once for each particle, and each field by itself: in 27 files both edges have the same
  random text, which would leave no width if they shared a number. The colours run over the life of the particle. The edges do too, and each piece
  keeps the width that it had when it was laid; it is not known whether they run along the ribbon instead.
- A `LifeSpan` of 0 or nothing means that an emitter runs until it is stopped.
- `RunUp` (862 emitters): the effect begins as if the emitter had been running for as long as one of its particles lives. That time lies before its own
  `LifeSpan`, and an emission falls on the beginning itself. 50 of them have a `LifeSpan` that is no longer than the life of their particles, such as the
  trails of the life steals (0.1 and 1 second): counted from the run-up they would be over before the effect begins. 130 emit no more often than one
  particle lives, among them muzzle flashes and things called `initial_flash_runup`: without an emission at the beginning nothing would be seen of them.
  With a frequency that is random (119 of them) or changes, the last emission of the run-up can miss the beginning by part of an interval.
- The curves of such an emitter (velocity, frequency, size of the shape) begin after the run-up when it has a `LifeSpan`, for they run over that; the
  run-up has their first value. Without a `LifeSpan` they have been running along with the emitter. One emitter of the archive is of the first kind
  (`fx_oss_egg_empowered_core_impact`), 11 are of the second, such as dripping water that begins fast and settles.
- The particles that count for `MaxActiveEmissions` are those alive at the moment of the emission. So an emitter with one particle at a time that emits as
  often as that particle lives shows it without a gap.
- The length over which a soft particle fades: `SoftParticle_MaxDepth` times 20 units, so 6,200 JA units for 1 and 186 for the usual 0.03. The shader
  multiplies its own number by 20 units; that the client hands it the one of the file as it stands is inferred. Without the 20 it would look natural
  too, so a picture of SWTOR has to settle it. It is one constant, `SOFT_LENGTH` in `pack.py`.
- Our own addition: smoke, dust, fog, steam, clouds and mist (by the name of the picture) that are not soft in their file and always face the
  viewer get a soft edge of 25 JA units, and glows that are added to the picture and reach 0.4 of a unit or more to each side one of 50. SWTOR lets the floor cut them off in a straight line. Everything else follows its file.
- `DepthBias` (16,946 particles, 42% of them other than 1): a picture is drawn that many times nearer to the viewer, at the same size on the screen. It
  is 1,000 in the pictures that white or black out the whole view, 150 to 425 in lens flares, more than 1 in most flares, hits and heat, and 0.01 to 0.4
  in the moon, the planets and the galaxy behind everything. So above 1 means nearer, and values such as 1.02 and 0.95 would do nothing as a distance. That the
  size stays is assumed. Most hits and glows begin inside a hand or a body, which would hide their middle. The renderer moves a picture by at most two
  metres, which is our own limit: one that is far away would show through a wall.
- `_fxTimeOut` ends a group only when nothing listens to it and it is not the editor's default of 10 seconds. One that a caller gives is never the default.
- The shape of lightning between its control points. They stand `_fxCPointSpacing` apart and travel towards the target with
  `_fxCPointTravelDistPerSec`. An arc to something that flies away gets more of them as it grows. What `_fxCPointSimulationInfluence` does is
  not known: it is 0 in about 1,950 of the 2,770 arcs whose points travel.
- The colour of an arc over time (`_fxLightningDynamicColor`) runs on from the start of the arc. With `_fxResetDynamicColorAtCPointRegenerate` it begins anew
  with every new set of control points, so the arc flashes each time it takes another way: 256 of the 681 arcs with it have a colour that runs once in
  0.25 s and would be dark for ever after the first flash.
- When an effect is stopped, all that listens to its main part hears it at once. A delay of the main part's own stop (`ONFXSTOP` and a time, 168 of 23,158
  effects) keeps the effect in being for that long, for parts that listen to nothing or begin with the stop. It shows in `electric_tick`, where the sound
  of switching off starts with the stop and the main part has the second that it takes; and in 23 of the 34 effects where other parts linger too, both
  delays are the same (the vents of a gun, 3 seconds): counted one after the other they would be twice as long. 818 effects have such parts without it.
- An arc has at least 17 points along it, however far apart `_fxTessellationDist` puts them (often 0.4 or 0.5 on arcs of 0.2 units). Its colour and width
  are read at these points, and many arcs are dark at both ends: with two or three points nothing of them was to be seen (Thundering Blast's hands).
- The curves that run along an arc (`_fxLightningLengthColor`, `_fxEnvelopeShape`, `_fxLightningShape`) go over its whole length; a duration behind them,
  as in `[...]L;.25`, is left over from the editor and counts for nothing.
- A mover that hangs on the side it flies to (`_fxAttachTo` and `_fxTargetName` lead to the same) goes along with it: what a projectile carries stays
  with it, even when its own mover is slower (Disturbance: 2 inside a projectile of 4). A mover that hangs on nothing runs after its goal.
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
- A ribbon goes on fading for `TrailDecay` seconds after its particle has died. No ribbon is longer than 10 seconds here, with
  `_fxTrailDecayModifier` too (`TrailLengthModifier` is a factor on top of that), and it has no more than about 100 pieces.
- The colour of the caster's weapon: see below.
- A part takes over the scale of what it hangs on, as far as `_fxOffsetScaleInfluence` and `_fxParticleScaleInfluence` let it. Particles that
  do not hang on their emitter keep the scale from their birth.
- The path of an arc is a parabola, with `_fxArcSize` as its height at half the way.
- Models as particles (896 of the archive), from what their files have in common: a `DiffuseColor` that is black at every key is no tint, only its alpha
  counts (93 of them, among them rings, swirls and rocks); any other one tints. When the material has no `AlphaMode`, a particle with `SRCALPHA` or `ONE`
  over `ONE` is added to what is behind it and takes no light of the map; every other pair leaves it solid, because ships, fish and rocks carry pairs
  that would make them vanish. A material with an `AlphaMode` keeps it. The model's file marks the layers that have a second, additive material (`_a`).
- Additive models add their colour without regard to alpha: none of the 126 additive `AnimatedVFX` materials changes only its alpha, while
  blended ones often do.
- A sound with a `Stop_` event is cut when its part stops. The original fades it out.
- A random order of sounds is mixed once and is the same at every repeat. Distance curves are JA's.

## Values for an effect

An ability of SWTOR hands values to its effect: how long it takes, how wide its circle is, which bone it hangs on. The effect says itself what a value
is for: a table in each of its parts (`_fxStartIF`) leads from names to fields. There are two kinds of names in it, and `CG_SwtorFx_Param` takes both:

- `@fxTimeOut`, `@AttachBone` ...: the value takes the place of the field that the table names. Read from the data: 2,252 parts give their scale
  a name in this way and 2,584 their bone.
- A plain name, such as `WEAPONCOLOR` or `ROCK`: a condition. The part starts only when the value is the one in the table.

The rules for the first kind (inferred, unless something else is said):

- The values go into a copy of the effect before its first moment, so that everything sees them: delays, timers, the choice of the bones, movers.
  An effect that gets none runs from the original, and one whose values lead nowhere as well.
- `_fxCheckDynData` false takes a part's whole table away, for both kinds.
- The letters of a name count as they are written. The last of several values with the same name wins.
- Blanks, ends of lines and commas at the end of a value are cut: records of abilities have `fx_saber\r\n` and `(0.5,0.5,0.5),`. A bone may be a
  list, `chest,vfx_chest,root`: the first that the figure has.
- A name that leads to no field is skipped (146 effects have such names), and so is a value for a time that is not one. An empty value changes nothing.
- A value can set any field with text or numbers, the delays, `_fxTimeOut`, `_fxFireRate` and the kind of a timer (`_fxTimerType`; no effect of the
  archive has a name for that one). A value that would lead to another part, an event or the part's own name is not used. The archive has names only
  for the last of these, in 25 places; what the client does with them is not known.
- A time-out that is given always counts, also one of 10 seconds: only in a file does that number stand for the editor's default.
- An effect that a particle starts gets none of the values, only `WEAPONCOLOR`.

One name is ours: `@quiet`, with any value, plays the effect without its sounds.

`swfx_tool draw` and `trace` take the values as they stand, `"@fxStartDelay=0:00:00"`, and `bone=vfx_chest:0,1.3,0` puts a bone somewhere on both figures.

## The colour of the weapon

Conditions of effects and 21 particles depend on the colour of the caster's weapon. The effect's parameter `WEAPONCOLOR` names it: `RED`, `ORANGE`,
`YELLOW`, `GREEN`, `BLUE`, `PURPLE` or `WHITE`. These are the values that the conditions ask for. Without the parameter, or with another word, nothing changes.

A particle with `UseWeaponColor` has a colour for each of them (`WeaponColor_Red` and so on). How the client uses it is not known. Our own rule: the
weapon's colour takes the place of the particle's colour and of its ribbon's colours, as bright as the largest channel of the colour it replaces;
the alpha stays. Multiplying would make `jk_ripost_flash_01`, which is dark blue, almost black for a red blade; replacing alone would lose its fade to
black. A colour that is left empty (often white) changes nothing. In 9 of the 21 the hue ramp still multiplies the result. An effect that
a particle starts gets the parameter as well (our choice). The pictures for each colour (`SpecifyTexturePerWeaponColor`) are not used.

`swfx_tool draw`, the preview and `fx_swtor_runner` take it as `WEAPONCOLOR=RED`.

## Compared with SWTOR's own pictures

The Dark Force Blast (`cine_vfx_dark_force_blast`) was compared with the cutscene in which Valkorion kills Marr. The hand, the way down to the
target's feet, the colours, the time of flight and the light on the ground agree. It needs the engine's glow to come close
(`r_DynamicGlow 1`, the default, with `r_fbo 1`; see below). The white middle of our impact is about 1.5 figures in radius, SWTOR's about 1.1.

Lightsabers and effects have separate glow settings in rd-vulkan and rd-rend2:

| cvar | default | what |
|---|---|---|
| `r_DynamicGlow`, `r_DynamicGlowIntensity` | `1`, `1.13` | effects, lamps and all else but the lightsabers |
| `r_DynamicGlowSabers`, `r_DynamicGlowSabersIntensity` | `0`, `1.13` | lightsabers only: all shaders with "saber" in their names, and what is drawn as a blade's glow. Off, as NicJK always had it |

In rd-vulkan they need a `vid_restart`. With both on and different strengths rd-vulkan draws the glow in two rounds. The bloom (`r_bloom`) works on the
finished picture and stays common to both. In the OpenGL renderer `r_DynamicGlow` is still the glow of everything, sabers too. Its default strength of 0.65 is too weak for these two: a config saved with it needs `r_DynamicGlowIntensity 1.13`.

A Sorcerer's lightning in play shows arcs as ours: together at the hand, up to about a metre apart on the way, some of them curling back.
Barriers enclose the whole body there as well.

## Not done yet

The engine names these when an effect uses them, and strict mode refuses the effect:

- Followers. No Force power has them: they belong to ships, squads and companions.
- `CYLINDER` projectors (4 in effects of Force users) are taken as flat ones.
- Models: projections other than the coordinates of the model, more than 8,000 triangles. Layers that move apart multiply or hide
  each other at the vertices instead of at each pixel. The packer names each case. Models with bones keep the pose they were saved in.
- Bent textures: noise that is not laid on by the model's coordinates (`TextureProjectionModes` other than 1), the noise of the edge's colour, and layers
  that stand still but bend in different ways. The packer names these. A layer that acts on another one at the vertices does so unbent.
- Materials of the kind `Distortion`, which bend the picture behind them (16 in the game, none on a Force power). Noise (`P(n)<...>`) and `~SINE` values.
- Size by the whole effect (`_fxUseGroupScale`) and by the body type (`_fxUseBodyTypeScale`): nothing hands the engine such a size, everything counts as 1.
- `_fxAttachRelative` (3.5% of the parts, mostly in cutscenes) is not read, because it is not known what it changes. In the powers it stands on parts whose
  place follows from their other fields.
- Lights are points of light: cones (`_fxLightType` `SPOT`), pictures over their range (`_fxRampMap`) and the choice of what they light
  (`_fxDoCaster`, `_fxDoTarget`, `_fxDoCharacters`, `_fxDoGranny`, `_fxDoHeightmaps`) are not read. `_fxAmbientColor` of models is not read either.
- `_fxUseHue` and `_fxUseExternalHue` take the hue of the colour crystal in the weapon that the effect belongs to. No power has one to give.
- `BlurFactor` and the fading by camera distance are read but not used. Attractors are not read: the unit of their strength is not known.
- `LinkChildren` of a particle that carries an emitter is ignored (8 of the 122 have it, all of them beams); the one of the emitter itself counts.

Soft particles and bent textures are the work of the renderer at each pixel. The Vulkan one does both. rd-rend2 does the soft ones, but not with
multisampling (`r_ext_multisample` above 0), in mirrors and portals or in menus; there they stay hard, as in rd-vanilla. The packer writes a second material beside the
plain one, `<material>_s<depth>_<sharpness>` with the line `q3map_nicSoft <JA units> <sharpness>` or `<material>_w` with
`q3map_nicWarp <noise> <strength> <movement of the texture> <movement of the noise>`. A movement is ten numbers: tile, offset, pivot (two each), angle,
turn a second (radians), scroll a second (two). Every renderer skips a word that begins with `q3map` and that it does not know. The engine asks for the
second material only when the renderer says in `r_nicFxCaps` that it can do it (1 = soft, 2 = bent, 4 = dissolving), and takes the plain one when a package has no other.
Arcs, ribbons and projectors have no soft material.

Particles that dissolve (`TextureName2`, `AlphaTestReference`, `AlphaThresholdRange`; 45 of the archive have all that it takes): a pixel is gone where the
red of the second picture is below the reference, which runs over the life, and comes in over the range above it. Without a range the edge is hard. Their
second material is `<material>_e<picture>_<range in 1000ths>` with the line `q3map_nicErode <picture> <range> <columns> <rows>`; the reference comes with
the vertices, as pairs of whole pictures added to the first texture coordinate. rd-vulkan and rd-rend2 do it; elsewhere such a particle fades as a whole.
One that is soft as well is only soft. A range that changes over the life counts as at birth.

Old packages work with this engine, but new ones need it: many of their models are of version 2, and an engine that knows only version 1 refuses those
as "not a model of this version". Install the engine before the packages, or both together.

How projectors are drawn: the engine cuts the map's surfaces out of the box, and for bodies it lets the renderer pose the figure once more on the
processor and takes its triangles (the finest level of detail with up to 6,000, or fewer with a lower quality). Both are lit at their vertices.

- The pieces of the map are kept until the projector moves. One that only turns about its own axis, on a part that spins, gets a box that holds it at
  every angle, so that they need not be cut anew in every frame.
- On the map only flat brush faces and patches take a picture, as with JA's own marks. Triangle meshes do with `r_marksOnTriangleMeshes 1`.
- A map with a cooked world (`.tworld`) has no such faces in its `.bsp`. Where the box holds none, the picture is laid on the solid triangles of the
  map's shared collision (`.theight`, `.tcol`), up to 4,096 in a box. Where these are not the ones that are seen, it lies above or below the ground.
- `swtorfx_info` tells how many projections the last view had and on how many pieces of the map they lie.
- On bodies only the caster and the target are known: effects that shine on everybody around them reach just these two. A picture is as sharp as
  the figure's triangles are small, and weapons and other models hung on the figure take none. One's own body has none in first person, vehicles never.
- A picture brighter than one can be is laid on in up to four layers. Room for the particles, arcs and models of the view is kept free first (at most half);
  where the rest does not hold all layers, the figure gets fewer of them.
- Two multiplied pictures: one is drawn, the other is looked up at the vertices in a copy of 32 by 32 cells.
- A `UVSPACE` picture follows the coordinates of the JA figure, which are laid out in another way than those of SWTOR's bodies.

All three renderers draw through the polygon interface, so effects are not sorted against glass or water.

## Regression checks for the game integration

Run `python tests/swtor/check.py` from the repository root with a C++17 compiler available. On Windows,
use a Visual Studio developer prompt. Set `CXX` to a compiler executable to override the default. The optional
`--asan` flag requires AddressSanitizer. The tests compile the actual allocator, status sender, parser, layout and
effect file loader with a small stand-in for the engine. The file loader uses a test clock to check
the automatic threshold, disabled and in-game cases, missing files and the one-attempt limit.
Use `--unsigned-char` to check platforms where plain `char` cannot hold the -1 marker for an
unshaded vertex. The projection test checks the submitted triangle, texture coordinates, colour,
layer budget and change of facing between draws. The tests need no game data and do not measure
disk or graphics performance.

For a separate in-game check, install your own effect package and use a developer map with a model that has
an empty visible surface at the selected LOD. One tested combination uses `nicsithsidious_vanilla/default`,
`cg_swtorFXQuality 1` and repeated `fx_swtor_runner sorcerer_heal self`. Inspect the counters, stop with
`fx_swtor_runner stop` and wait for the remaining particles. For HUD checks, use a player with Kinetic Ward,
compare `expforce states` against the icon, take a hit, refresh the ward, then let it expire. Check a resisted
attack and confirm the absence of a harmful icon. Test another player with an older client separately.

## Tests

```
set PYTHONPATH=tools
set SWFX_TOOL=<swfx_tool.exe, built from codemp/swtorfx/*.cpp>
python -m unittest discover -s tools/swtorfx/tests
```

`SWTORFX_FIXTURE` names a private folder with the Dark Blast fixture; without it those tests are skipped. `swfx_tool` also compiles
(`compile`), prints the events of an effect (`trace`), what it would draw (`draw`, with `share=0.5 most=512` for a lower quality, and `all=3` for every moment as a line of JSON, as the workspace uses it) and what a model file holds (`model`).

`python -m swtorfx.preview <swfx_tool> <unpacked package> <effect> out.png times=0.1,0.5` draws those particles, ribbons and arcs without the game. It is a
quick check of an effect's look, not of the engine. It leaves models out.

## Where NicJK departs from the files

- `NICJK_AIM <units>` (a `param` of a visual): a cutscene sends its bolts to places at a fixed distance ahead of the caster. With this value they go to the target,
  at most that far beside it, and a bolt that stands out from the caster turns towards the target (within 35 degrees) and ends there. Used by Dark Side Barrage.
- `NICJK_BACK 1`: the arcs from the caster to the target run from the target back to the caster. Power Drain and Devour Force are the only two of the drains whose
  files run the other way; all drains go to the caster.
- Both count for the further effects (`also`) of the same moment too.
- `_fxLightningRandomWidthPercent` is rolled at the bends of an arc and blended between them. That is inferred: nothing in the files says how often it is rolled,
  but at each point of a `_fxTessellationDist` of 0.001 it shears the picture.
- The textures of the models move by the effect system's clock. (`refdef.time` is still 0 when the effects are drawn: until 24 December 2026 every moving
  model texture stood still because of that.)

## Sources

Nothing of these is in the repository unless it says so. What a file of the game contains was read from the game's own files.

| Source | Licence | Used for |
|---|---|---|
| Star Wars: The Old Republic (BioWare, Broadsword, Electronic Arts, Lucasfilm) | commercial | the user's own installation is read; no file of it is in the repository |
| [Jedipedia, SWTOR database](https://swtor.jedipedia.net/en) | website | reference for abilities, their records and effects; no data copied |
| [ww2ogg](https://github.com/hcs64/ww2ogg), Adam Gashlin and Xiph.org | BSD 3-clause | **in the repository**: its library of codebooks, with the licence, in `tools/swtorfx/ww2ogg`; its description of what Wwise leaves out of a stream |
| [Vorbis I specification](https://xiph.org/vorbis/doc/Vorbis_I_spec.html), Xiph.org | public specification | the decoder `vorbis.py` was written from it |
| [lookup3](https://burtleburtle.net/bob/c/lookup3.c), Bob Jenkins | public domain | the hash that SWTOR's archives use for paths |
| [SWTOR Slicers](https://github.com/SWTOR-Slicers) | GPL-3.0 for the Blender add-on | facts about the layout of the older animation files; no code |
| PugTools / GomLib | none given | facts about records of the game, checked against its files; no code, no lists |
| Durasteel Studio, Mauii | private, all rights reserved | was run by its user to make the animations that `cast_bones.txt` was measured on, and as a check for sounds; no code, and it is not needed |
| [Python](https://www.python.org), [NumPy](https://numpy.org), [Pillow](https://python-pillow.org), [zstandard](https://github.com/indygreg/python-zstandard) | PSF, BSD, MIT-CMU, BSD | the tools run on them |
