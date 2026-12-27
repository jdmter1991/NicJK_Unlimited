# Campaign trigger runs

The teleport mode uses the campaigns installed on this PC. It opens one visible local game client at a time, first OpenJK SP and then NicJK. It keeps the original mission scripts, hands control back to ICARUS for cinematics, and records the exact camera starts that actually execute. The regular movement and combat runner is still available by omitting `-TeleportTriggers`.

## Start a run

Use an extracted folder, PowerShell 7, Node.js 20 or newer, Visual Studio 2022 x64 with C++ tools and CMake. The launcher defaults to the local game and build trees. See [the build notes](SPEEDRUN.md) for path options. Keep the work directory separate from the Steam install. Allow several GB for the stock files and instrumented builds. NicJK needs the original client and game Release objects and compiler logs. All game modules and asset copies stay local.

```powershell
$workRoot = Join-Path $PWD 'campaign-local'
$opts = @{ WorkRoot=$workRoot; TeleportTriggers=$true; Stock=$true; FixSPWarning=$true; Speed=6 }
.\Run-SpeedCampaign.ps1 @opts -PlanOnly
node .\test-triggers.cjs $workRoot
.\Run-SpeedCampaign.ps1 @opts -Tag sweep -Maps all
```

Open `campaign-local\sweep\report\index.html` after the pass. Expand a script to see the observations and the first differing measurements. The plan includes all 34 maps even if a run selects fewer. Maps with no physical destination still get a fresh map load and time to run automatic scenes.

The runner requests male `nicsithsidious_vanilla/default`, a single `saber_sidious_hd` and no second saber. The archive and profile checks are separate from visibility. Scripts control whether an actor actually equips or shows the hilt. `-Stock` selects the isolated vanilla humanoid comparison for NicJK. Omit it for the configured model animations. The probe never rewrites the model archive or its per-model configuration.

At speed 6 the launcher requests 50 ms simulation steps at up to 120 frames per second. Actual speed varies with scene load. The timescale stays at 1 so the games still wait for dialogue. Fast SP uses the silent simulation audio clock. `-FixSPWarning` supplies missing arguments to two SP warning calls in the isolated build. Omit it to reproduce the original diagnostic failure. Use a fresh tag with `-Speed 1` and the reference audio clock for visual and sound checks.

## Verify the difficulty

Use `-Skill 0` for Easy, `-Skill 1` for Normal (the default), or `-Skill 2` for Hard. Each game reads its own difficulty setting back after the map loads. See `requestedSkill` and `skill` in the attempt records. Use a fresh tag for a different difficulty. Older records without a reading can show camera coverage. Only confirmed pairs at equal difficulty count toward the difficulty checks.

The plan has 115 camera sites and 87 physical destinations. Some destinations are prerequisites. On Yavin 1B the runner tries to cut the fallen tree and defeat the howlers before the puzzle. On Yavin 2 it stays for the saber droid fight after the cutscene at trigger 126. A visit, a combat timeout and a camera start are separate events. The probe never increments the mission counter or forces a camera to play.

The following short routes isolate the two fights. The runner allows up to 60 seconds of game time for the howlers and 105 seconds for the droid. The `SPEED_DUEL` records in the step log identify a living opponent and its health every two seconds. Look for script sites 8 and 13 after the respective encounters. Player death or a timeout leaves the camera unverified.

~~~powershell
.\Run-SpeedCampaign.ps1 @opts -Tag howlcheck -Maps yavin1b -TriggerIds "329,21,43"
.\Run-SpeedCampaign.ps1 @opts -Tag duelcheck -Maps yavin2 -TriggerIds "136,73,649,126,121"
~~~

## Check the prisoner escape

Run the short route and the full switch sequence on the same build. The short route isolates the first group. The full route visits the remaining switches before approaching the escape area.

~~~powershell
.\Run-SpeedCampaign.ps1 @opts -Tag cells -Maps t2_rancor -TriggerIds "197,198,680"
.\Run-SpeedCampaign.ps1 @opts -Tag switches -Maps t2_rancor
node .\test-prisoners.cjs "$workRoot\cells" "$workRoot\switches"
node .\test-mission-failure.cjs
~~~

The test checks the four named prisoners at trigger 680, each with full health and no weapon. It compares camera order and commands through the ending. It prints the later route outcome separately. Timing, movement and survival after the cutscene still need review.

For a longer observation after the final trigger, run the following command.

~~~powershell
.\Run-SpeedCampaign.ps1 @opts -Tag escort -Maps t2_rancor -Skill 1 -TraceEscort
~~~

Open `escort\report\escort` under the work root. The CSVs show actor samples, shots, prisoner damage, script commands and outcomes. Times in tracks, rifle and damage are relative to the first gameplay sample after camera site 48. In `hallway.csv`, the first mercenary sample beyond the trigger's near Y boundary and the first reinforcement sample help locate the encounter. Neither sample proves which actor touched the trigger. Compare the 20-second count before comparing totals. Blank counts mean the trace ended too early. The probe does not make the prisoners invulnerable.

The controller ends an attempt when ICARUS sets SET_MISSIONFAILED or NicJK announces that it is restarting that map. The next map starts in a fresh client. Check the mission-failed entries in attempts.csv and the reason in messages.csv. The player can still have full health when the mission fails.

The escort build also logs the actual activator immediately before each multi-trigger calls its targets. In `gates.csv`, the hallway is identified by its BSP target `t1111118380` (map entity 398). Runtime entity numbers vary by engine. A blank first call with zero calls means the trigger never fired after the escape during the recorded window. Older logs without dispatch records show unknown. Use `dispatches.csv` to see all calls, including any before camera handback. An actor standing near the trigger is insufficient evidence of activation.

## Inspect impacts and player damage

After an escort run, use the following command in the extracted runner folder.

~~~powershell
node .\impact-report.cjs "$workRoot\escort\report\impacts" "$workRoot\escort"
node .\test-impacts.cjs
~~~

`impacts.csv` joins each NPC rifle launch to its first observed collision using the missile entity slot. A new launch replaces a pending match for the same slot. Unobserved shots have no recorded first contact before reuse or the end of the log. Horizontal and height offsets project the original shot to the target's horizontal location at launch. They do not predict later movement or prove that damage was applied. Compare with the escort damage table. The `wounds.csv` file lists damage to the local player. Remaining health is the subtraction before the game's death handling. Use a fresh build with the impact hooks. Historical logs without them cannot show where the shots landed.

## Focus a run

The IDs in `destinations.csv` are local BSP entity numbers. They are separate from the numbered camera starts in `sites.csv`. Supply a quoted list to run specific destinations in that order. Include the prerequisite IDs if needed. A different order can lead to different mission state.

```powershell
.\Run-SpeedCampaign.ps1 @opts -Tag door -Maps hoth2 -TriggerIds "277"
.\Run-SpeedCampaign.ps1 @opts -Tag alora -Maps hoth3 -TriggerIds "572,1324,1267,1337"
.\Run-SpeedCampaign.ps1 @opts -Tag inside -Maps hoth3 -TriggerIds "572,1324" -InsideTriggers
.\Run-SpeedCampaign.ps1 @opts -Tag drop -Maps t2_rogue -TriggerIds "109" -AllowDrop
.\Run-SpeedCampaign.ps1 @opts -Tag retry -RetryFrom "$workRoot\sweep\report\unreached.json"
node .\trigger-report.cjs "$workRoot\combined" "$workRoot\sweep" "$workRoot\retry"
```

The retry command selects destinations lacking a landing on one or both clients. It uses the current plan's order and geometry. If the selection is empty the launcher returns immediately, so omit the retry directory from the report command. Use `-TriggerIds` to investigate triggers that the player reached but that did not start a scene. Add `-InsideTriggers` to favor a safe interior position for selected touch volumes. Ordinary interaction rules remain in force for switches and breakables. Omit the selection switches on resume. Retain the same map names, script inventory, profile and builds when comparing observations.

To display a separate controlled opening test, append `--controlled "path\to\comparison.json"` to the report command. The inventory must match by map and script instruction. This only adds a reference under each expandable row. It cannot change the measured results.

Use `-AllowDrop` only for isolated trigger tests. It permits an airborne start if a touch volume has no walkable approach. The probe checks the player hull and nearby NPCs and leaves gravity active. The player can fall or die. Air drops are reported separately and never count as floor landings.

Create an empty `STOP` file under the active tag folder to end the run after the current control check. Remove only that file before resuming with the same options and `-Resume`. For a filtered run, use the same map list printed at launch and omit `-TriggerIds`, `-InsideTriggers`, `-AllowDrop` and `-RetryFrom` on resume. The original inputs are stored inside the tag folder. The runner uses a shared bench lock and opens visible windows only for the clients.

## What the probe measures

- The plan indexes 115 distinct camera ENABLE instructions. A script can contain several starts. The planner walks BSP target chains and compiled ICARUS links. It identifies 76 candidate destinations plus nine earlier stops for actor spawns, a location test and an encounter. This graph is a hypothesis about reachability.
- A local table maps script content fingerprint, length and block offset to the script and instruction. Ambiguous static keys stop planning. The run must log the site alongside the actual ENABLE with the same actor and timestamp. Unexpected markers remain unresolved.
- The player approaches a collision-checked location near each trigger. The probe uses ordinary movement, Use, attacks or the occupied vehicle as appropriate. It checks for nearby NPCs and tries an interior fallback for some volumes. It never directly calls a target, sets a mission variable, skips a cinematic or forces an NPC to die. An AABB overlap can be outside an irregular brush. A button request does not prove that the interaction succeeded.
- The player stops driving during a cinematic. A stalled camera, player death, client failure, native exit or timeout can end the attempt before all points run. In particular, a normal level change may leave redundant triggers untouched. An immediate displacement of over 400 units before an overlap or scene is flagged where a follow-up frame is available.
- Each segment runs from ENABLE up to DISABLE, an identified handoff, or an observed level exit. Camera commands before ENABLE and after DISABLE fall outside the segment. An interrupted segment is never a successful comparison. Results pair by run, map, exact script instruction and occurrence. The recorded approach is a time window and does not prove causation.
- The camera list check compares normalized actor names, instructions and parameters in order, as well as ending and approach. The tighter review compares voice requests, ordered animation requests per actor, timing and sampled views. It requires a verified player profile and clock. Empty optional voice and animation streams supply no additional evidence.
- Flags use 100 ms of camera, voice or duration drift, 1 unit of position, and 0.15 degrees of pitch, yaw, roll or FOV. The view clocks use the server time on each ENABLE and wrap angular differences. Linear interpolation runs every 50 ms after 250 ms, without extrapolation or spanning gaps above 160 ms. A 150 ms guard around instantaneous camera cuts preserves those raw frames separately. At least 90 percent of eligible samples and one actual comparison are required. The limits are screening choices. They cannot establish visual identity.

## Files

| File | Contents |
| --- | --- |
| `sites.csv` and `audit.json` | All starts, outcomes and retry history |
| `destinations.csv` and `approaches.csv` | Entity IDs, intended locations, landings, overlap, button and later camera IDs |
| `observations.csv` and `pairs.csv` | Start and ending evidence, command counts, timing and view differences |
| `commands.csv` | Camera, voice and animation requests relative to each ENABLE |
| `actors.csv` and `cast.csv` | Named NPCs, health, weapon ID and origin on approach, camera entry and departure when the actor probe is present |
| `camera-samples.csv` and `camera-cuts.csv` | Paired measurements and raw near-cut views |
| `attempts.csv` and `messages.csv` | Per-map stops, clock checks, game warnings and detected process problems |
| `unreached.json` | Input for a selective retry |

Some scenes require kills, NPC navigation, vehicles, story choices, consecutive map state or alternate skip paths. Review missing scenes in their actual mission context. A teleport pass supplies no evidence that normal gameplay can finish that mission. Use the regular [speedrun](SPEEDRUN.md) for that test.
