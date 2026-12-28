# Checking a JA humanoid for abrupt motion

Run `check_motion.py` from `tools/rots` with Python and NumPy. Use a single local PK3 or a folder containing `_humanoid.gla` and `animation.cfg`. The library must mark the start of the appended JA frames with the Ghoul2 interpolation flag on every bone. This leaves stock and shared motion outside the editor.

```sh
python check_motion.py local.pk3 peaks.csv
python check_motion.py local.pk3 jump.csv --only BOTH_JUMPATTACK6
python check_motion.py local.pk3 compare.csv --arms BOTH_JUMPATTACK6 --air BOTH_JUMPATTACK6 --candidate edited.gla
```

By default the command only writes a new CSV. Repeat `--only` to narrow the report. Repeat either editing flag to choose multiple slots. Each selected motion must have its own range of appended frames. The command refuses overlapping ranges, names that refer to stock frames and files that already exist. Keep the candidate separate for comparison. No files are installed.

## Reading the CSV

- `first` is the first frame in playback order. `peak_key` is the GLA frame at the end of the fastest interval for that bone. Negative playback rates run backwards.
- `step` measures peak joint rotation in degrees over 17 ms. `change` measures the largest change of angular velocity over the same period. Both account for the configured interval in whole milliseconds. They do not measure changes to the game clock from Force Speed or other rules.
- `flex` measures knee flexion relative to the bind thigh and shin. `twist` measures the angular distance from a forward hinge at that flexion. They help locate a shin turning sideways. A crouch can fold much more deeply than a running step.
- `bend` is the maximum elbow, knee or wrist angle in degrees, with zero at full extension. `bend_ms` is its time from the first displayed key. These checks include the midpoint of each interval. Two reasonable keys can hide an almost completely folded elbow between them.
- `length_error` is the greatest difference in model units between the displayed segment length and its bind length. The value is on the bone at the start of the segment.
- `tag_step` and `tag_shift` report the rotation in degrees and the movement in model units of the weapon tag relative to the hand, normalized to 17 ms. The position is the tag's bind pivot. Check the actual model surface and blade in game for grip clearance. An inactive hand can have an unused tag.
- Each edited slot has source and candidate rows. Start with the peak frame, then watch the entire move from the side and front. Compare both hilts through the preceding turn and following return. Check floor contact, reach and weapon timing in game.

## What changes

`--arms` adjusts upper and lower arm roll and the skin helpers. It compensates at the wrist to hold the palm in place. It rejects changes that move the quantized palm too far or transfer a sharp turn to the wrist. The tool will leave a problematic pose alone when this constraint cannot be met. A different motion path or a grip solve may still be necessary.

`--air` is for jump attacks. It corrects a knee that turns away from the hinge and softens large local hip, knee and ankle steps. Use it on the airborne portion of the move. Keep ground contacts and deep planted crouches under manual review.

The candidate preserves the original bind skeleton, flags, clip lengths, root motion, first and last poses, and unselected frame ranges. The command reopens the serialized GLA to verify the packed data. It does not choose any replacement animation or change the attack mechanics. A lower peak alone cannot establish that the choreography looks right.

## From one attack into the next

Use `check_chains.py` on a local humanoid to measure joins that a clip-by-clip audit cannot see.

```sh
python check_chains.py local.pk3 turn.csv --chain BOTH_A6_BR_TL BOTH_T6_TL_TR BOTH_A6_TR_BL
python check_chains.py local.pk3 joins.csv --routes Chains.csv --character trial
```

Repeat `--chain` for several paths. A route sheet uses one row per ordered pair of attacks and their connecting turn. For example, the following row expands to the three slots in the first command and the separate start and return for each cut.

```csv
Character,Style,First attack,Follow up,Turn
trial,6,BR_TL,TR_BL,BOTH_T6_TL_TR
```

You can also give full `BOTH_` names in the attack columns. These are taken literally. Use `--turns-only` to skip inferring starts and returns from directions. Run the check separately for each model with its own skeleton. When testing a partial replacement, supply the slots that play after fallback.

Each distinct join is measured once. The tool reads the outgoing last key and incoming first key in playback order. It reports parent-space rotation gaps in degrees, model-space wrist, elbow and foot displacements in game units, and the change in signed angular velocity on either side in degrees per 17 ms. A one-key hold has no measurable velocity. The weapon tag results are for the tag bones. Actual hilt attachment and blade clearance also depend on the mesh, saber definition and in-game blending.

Use `--exact` only for paths authored to share one packed pose. It preserves the report and returns a failing exit status for a different key. Two adjacent samples split from one continuous take are expected to differ. Many original JA clips also rely on the game's normal blend. A zero gap can still have an abrupt change of direction, so check the speed change and inspect the clip on both sides.

## Measuring the skinned mesh

Use a local `model.glm` that was made for this exact skeleton and bind pose. The tool checks the bone count. Equal counts cannot establish a matching bind pose. Compare the same player, level of detail and motion before and after a change.

```sh
python check_skin.py local.pk3 model.glm joints.csv
python check_skin.py original model.glm jump.csv --only BOTH_JUMPATTACK6 --lod 0
```

With no options the report covers the appended slots. Repeat `--only` to include specific moves, including stock controls. Each side of the body has rows for the elbow, wrist, knee and ankle where measurable. Each row samples edges that cross a change in skin weights near the joint. The tool excludes bolt surfaces, hidden surfaces, caps, edges shorter than 0.38 units and edges with negligible changes in weights. It applies the full linear blend of the vertex weights. It cannot infer surface overrides from a skin file.

- A ratio of 1 is the edge length in the bind pose. The two tails are the worst lower and upper five percent bounds in any one frame. `compressed_pct` and `stretched_pct` count edge samples below 0.55 and above 1.45 across the entire clip.
- `change95` tracks sudden deformation. It is the largest upper five percent bound on the absolute change of length ratio per 17 ms. `change_key` is the GLA key at the end of that interval. `peak_surface` and `edge` locate the fastest individual edge at that moment.
- Use these numbers to locate an area for inspection. A tiny seam or an intentional fold can produce a large ratio. Check the image on the original body and a second model, in motion, before accepting a change.

## Playback at the packed frame rate

To inspect clip data offline, run these commands from `tools/rots` with a local JA library. Each command creates a new file.

```text
python export_packed.py path/to/control.pk3 control.json BOTH_A2_T__B_
python export_packed.py path/to/take.pk3 take.json BOTH_A2_T__B_
python -m unittest discover -s tests -p test_packed_viewer.py
```

The exporter groups aliases that share the same frames. It preserves all seven 16-bit words on each bone. Use separate files for matrix interpolation and joint interpolation. The exporter checks both ends of each interval and every bone. A slot spanning a change of interpolation mode cannot be represented by one bank.

For a local viewer, import `unpackPlanes` and `poseAt` from `rots_core/web/packed.mjs`. For example, with `bank` set to the parsed JSON object, `slot` a name from animation.cfg and `elapsed` the local playback time in milliseconds, use the following browser code.

```js
const bytes = Uint8Array.from(atob(bank.data), c => c.charCodeAt(0));
const stream = new Blob([bytes]).stream().pipeThrough(new DecompressionStream('deflate'));
const planes = new Uint8Array(await new Response(stream).arrayBuffer());
bank.words = unpackPlanes(planes, bank.frames, bank.links.length);
const step = bank.keys[slot][2];
const matrices = poseAt(bank, slot, elapsed / step);
```

The reader respects reverse playback and clamps the sample to the slot. There are 12 values per bone in source order. The hash covers the expanded little-endian words. Use the same body, bind pose and blade attachment surfaces as the game. Keep model data, animation banks and any local review captures outside Git. These samples represent the authored pose. The game also applies world movement, aim, torso and leg blending and gameplay events. Verify those in a live run.

For a full sequence, build one `track` per slot and call `joinTracks` on the ordered list. If the last key of one part is the first of the next, the viewer samples that pose once. When a single take has been split between consecutive samples, provide a predicate identifying those two tracks. The sampler interpolates between the end of one part and the first key of the next in that case. Unrelated slots keep their full duration. Use `clipAt` with elapsed time and pass the resulting clip's `next` field as the fourth argument to `poseAt` when sampling manually.

## Checking blade contact with the character

Use the player mesh and the held hilt GLM from the same local setup used for playback. Supply slots that play with the selected weapon. The commands create new reports and leave the inputs untouched.

```sh
python check_blades.py local.pk3 player.glm single.glm hand.csv --mode single --only BOTH_A1_SPECIAL
python check_blades.py local.pk3 player.glm single.glm dual.csv --mode dual --offhand second.glm --only BOTH_JUMPATTACK6
python check_blades.py local.pk3 player.glm staff.glm staff.csv --mode staff --only BOTH_BUTTERFLY_FR1 --only BOTH_BUTTERFLY_FL1 --divisions 4
```

The check uses the posed hand attachment triangles and the rigid hilt's `*blade1` emitter. Dual uses both hands. Staff also uses `*blade2` on the right hilt. Default reach is 40 game units for a single or dual blade and 32 for staff. Use `--length` for another uniform blade length and `--scale 0.5` for a half-height player. The player and hilt scale together. The blade reach stays in game units.

By default the scanner tests the keys and the pose halfway between each pair. A row with a blank sample marks a blade that cleared the mesh at every sampled time. Contact rows include time in playback order, the fractional GLA key, distance from the emitter, surface, triangle and the bone with the largest combined weight. Count distinct slot, blade and sample combinations to avoid counting both sides of clothing or both faces along an edge as separate contact times.

This is a finite segment test against weighted triangles at the selected level of detail. It excludes attachment tags, caps and surfaces marked off in the GLM. It cannot infer runtime skin overrides. Clothing can register a crossing. Blade glow, hilt geometry, world collision and transitions driven by player input need separate in-game checks.
