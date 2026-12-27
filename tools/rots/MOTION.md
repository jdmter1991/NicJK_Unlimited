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
- Each edited slot has source and candidate rows. Start with the peak frame, then watch the entire move from the side and front. Compare both hilts through the preceding turn and following return. Check floor contact, reach and weapon timing in game.

## What changes

`--arms` adjusts upper and lower arm roll and the skin helpers. It compensates at the wrist to hold the palm in place. It rejects changes that move the quantized palm too far or transfer a sharp turn to the wrist. The tool will leave a problematic pose alone when this constraint cannot be met. A different motion path or a grip solve may still be necessary.

`--air` is for jump attacks. It corrects a knee that turns away from the hinge and softens large local hip, knee and ankle steps. Use it on the airborne portion of the move. Keep ground contacts and deep planted crouches under manual review.

The candidate preserves the original bind skeleton, flags, clip lengths, root motion, first and last poses, and unselected frame ranges. The command reopens the serialized GLA to verify the packed data. It does not choose any replacement animation or change the attack mechanics. A lower peak alone cannot establish that the choreography looks right.
