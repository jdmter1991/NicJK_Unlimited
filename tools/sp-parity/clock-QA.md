# NicJK campaign cutscene checks

21 December 2026 · Debug worktree · Base commit `afb559084`

## What changed

- Kyle’s first Vjun3 double now renders at its grounded position. The previous renderer put him back at the script mark of 4031 after physics settled him at 4024.02. The floor trace reads 4000.12. There are no map-specific height offsets. The actual foot markers and screenshots are in the evidence archive.
- Campaign spawn damage now observes SP’s contents checks. A solid actor can no longer kill a non-solid double just because their bounding boxes overlap. The existing co-op player protection remains. The new checks fixed Kyle on Academy3 and the Jaden double on T2 Wedge. Both previously displayed death animations while ICARUS was issuing live poses.
- Campaign NPC movement now uses the actor’s own collision mask. The solid and non-solid script transitions update body collision, including deferred solidification. This removed a second, roughly four-unit lift on Academy3. The normal player movement path is unchanged.
- Non-vehicle campaign NPCs use SP ground acceleration. The multiplayer walk-input cap previously scaled their authored walking speeds down again. During a camera sequence, a scripted waypoint now uses SP’s center-distance or point-inside-bounds test. Luke’s first Academy3 walk took 11.50 seconds in the initial comparison, 3.60 after correction and 4.00 in SP. His second walk took 3.10 seconds against 3.55.
- Camera-time ICARUS updates follow SP’s 50 ms cadence. The usual 40 Hz NicJK server and camera interpolation remain active. Skip and gameplay retain their normal scheduling. Voiced task completion accounts for one tick after the clip duration rounds up. SP observes actual mixer completion. NicJK estimates it on the server.
- Developer trace mode records animation track changes as well as periodic samples, with per-foot ground traces during cinematic poses. This caught a nine-frame insert in Vjun1 that the previous sampler missed.

## Complete normal-speed comparisons

The comparison pairs camera, voice, selected animation, pose, navigation, look, face and equipment commands per actor and occurrence. Times are relative to camera enable. A matching command list does not certify every frame, expression, sound or branch.

| Scene | Commands paired | Changed or missing | SP duration | NicJK duration | Largest cue offset |
| --- | ---: | ---: | ---: | ---: | ---: |
| Academy3 | 104 | 0 | 78.05 s | 77.50 s | 900 ms |
| Academy5 | 109 | 0 | 87.30 s | 87.20 s | 100 ms |
| Vjun3 ending | 199 | 0 | 99.25 s | 99.25 s | 100 ms |

All 17 Academy3, 15 Academy5 and 17 Vjun3 ending animation assignments appeared in NicJK’s sampled client tracks. The Academy3 peak timing difference was 13.2 seconds before the walking fixes. The Vjun3 ending was exercised by invoking its runner directly. The filtered comparison excludes just the unrelated opening lines 19jak001, 19kyk002 and 19jak003 if they play concurrently on that route. It does not validate winning the fight. The final landing trace contains 152 foot samples in total. Foot bolts are reference points on the model. The screenshots show the mesh contact.

## Campaign sweep

The script reads BSP entities, trigger brush bounds and compiled ICARUS commands from the installed base packs. It indexed **34 maps, 109 map-specific scripts with 114 camera starts, 73 camera helpers and one shared camera script**. T2 Wedge contains six possible starts in its beacon script. Yavin1b shares Yavin1’s script folder. The corrected planner checks actual map bindings.

Both clients loaded all 34 maps across the sweep and retries. **30 of the 114 map-specific starts were independently identified in both clients**. That count includes partial scenes. It leaves 84 starts without paired evidence. The first 109 scheduled checkpoints per client mix map launches, candidate triggers and setup requirements. Their number is coincidentally the same as the number of camera scripts.

The rapid survey ran at 4× with a seven-second screen time budget per checkpoint. Both engines bypass voice waits at that speed. Use the normal-speed comparisons for timing. The runner travels with devmap and selected trigger or script-runner commands. It does not play all combat, objectives, level transitions or alternate endings. Some scenes require actors and state from earlier gameplay. Attempts blocked by that state remain unverified.

Several forced starts exited OpenJK SP during discovery. The runner now checks for an active camera, blocks unprepared actors, waits for NicJK to become active and can resume at a checkpoint. Delaying verbose tracing allowed SP to load T2 Rancor, but missed its initial camera enable. The fast T3 Stamp run exited after entering the scene. A normal-speed retry reached the camera and timed out during the skip. The runner now suppresses further screenshot requests during a skip. That last controller adjustment was syntax-checked only. The normal-speed Academy2 reference stopped progressing after Luke’s first line. NicJK reached camera disable there. None of those references counts as a full timing pass. Random student waits, adjacent dialogue and different prior triggers can create apparent diffs. The T1 Sour locked-door check matched after aligning the preceding route.

## Files and reproduction

- `NicJK-Cutscene-Runner.zip` contains a PowerShell entry point, read-only map and script scanners, the visible two-client driver, comparison tools and instructions. It uses local user-owned game data. Start with one map at normal speed. The survey is for locating issues.
- `NicJK-Cutscene-Review.html` opens offline. It includes the SP and NicJK captures, a comparison switch and a searchable map inventory.
- `NicJK-SP-clock-evidence.zip` contains filtered logs, representative screenshots, per-cue CSVs, build hashes and checks. The `runs/tour1` directory is the initial survey. `runs/recheck` contains selected reruns. `runs/kyle3`, `walktest`, `stride` and `arrival` preserve successive Academy3 tests. `arrival` is the final Academy3 and Academy5 build. The initial survey used an earlier route plan. The corrected inventory is included alongside original attempt records.
- From the extracted evidence directory, run `node proof-clock.cjs`, `node verify-floor.cjs final-vj.log` and `node route-compare.cjs runs/tour1`. The updated full Vjun3 checker requires a separate complete boss playthrough including healing. The directly invoked ending does not satisfy those inputs.
- `NicJK-SP-clock.patch` is cumulative from the base commit and supersedes earlier campaign patches. Do not layer it over the existing debug edits. Both x64 Release modules built. The forward application reproduced 59 source files, reverse validation and whitespace checks passed, and original backups for the 57 tracked files were checked against their digests.

Tests used visible, isolated, local clients with male `nicsithsidious_vanilla/default`. The sweep used stock humanoid animations. The installed model, MD packages and per-model saber stance and flip overrides were left intact. This pass did not revalidate every MD variant or co-op branch. No Steam deployment, model export, commit or push was made. Map export remained paused.

