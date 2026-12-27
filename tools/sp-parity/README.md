# NicJK campaign cutscene runner

## Teleport to cutscene triggers

Use the [trigger run instructions](TRIGGERS.md) to visit campaign triggers, compare exact script starts, and retry missed destinations in either client.

## Accelerated gameplay

Use the [campaign speedrun instructions](SPEEDRUN.md) to play with movement, combat and original cutscenes. The scene and camera tools below use different test methods.

Run with PowerShell 7 and Node.js. Extract this folder first. The default `-GameData` is the standard Steam location. Set `-OpenJK` and `-NicJK` to the folders containing the two Windows clients. The script looks for a probe under `tools/sp-parity/probe/reference` and the multiplayer build under `build/Release` if no other location is supplied. Use the same `-Bench` file for every session on this machine. The directory must exist. Without an explicit path the runner looks for an existing `bench.lock` in its folder and then in its parent directories. Planning with `-PlanOnly` needs the data files only.

For repeated checks, set these variables in the current PowerShell session after adjusting the example paths. Explicit command arguments take precedence.

```powershell
$env:NICJK_QA_OPENJK = (Resolve-Path .\probe\reference).Path
$env:NICJK_QA_NICJK = (Resolve-Path ..\..\build\Release).Path
$env:NICJK_QA_BENCH = (Resolve-Path ..\..\..\bench.lock).Path
```

## Audit the camera starts

Build a separate OpenJK SP probe with `Build-SPProbe.ps1`. Its player and camera source copies add trace output. Point `-OpenJK` at the resulting reference folder. Run `node camera-tests.cjs` to check the comparison logic.

```powershell
.\Run-CutsceneCheck.ps1 -WorkRoot ".\controlled" -OpenJK ".\probe\reference" -Maps all -Mode audit -Speed 1
.\Run-CutsceneCheck.ps1 -WorkRoot ".\native" -OpenJK ".\probe\reference" -Maps all -Mode opening -Speed 1 -UseModelConfig
```

Use fresh working directories outside the game installation. Both modes show one client at a time. Use the same binaries for a resumed run. The temporary PK3 in audit mode suppresses gameplay and supplies local ICARUS test scripts. Keep that archive out of normal game folders and distribution packages.

The audit enumerates all camera operations in the supplied base archives. It checks every ENABLE by script and zero-based instruction number, including shared map bindings, and stops if any start is missing or counted twice. It replays the original camera blocks for the opening pose and selected motion on the original map. The fixture retains pre-positioning and uses helper shots when a setup script hands over control. It condenses waits, omits actors, dialogue, fades, shake and follow targets, and ends each sample with a synthetic disable. Skip and handoff sites only test the transition. A successful sample does not certify the full scene or its gameplay trigger.

The opening mode runs the original map scripts without this overlay. It compares early frames relative to server ENABLE. A map that needs gameplay may have no automatic view. The harness limits itself to the first few seconds. Script and input timing can vary on different machines.

The 28 normal entries in the audit used the following order. Run the separate switch test with `-Mode survey -Maps hoth2 -Speed 1`. It skips the intro, teleports to the wall switch and presses Use.

```text
academy5,academy2,t3_stamp,academy6,hoth2,t2_rogue,t2_trip,t2_wedge,t2_dpred,t1_inter,t1_surprise,t1_fatal,t2_rancor,academy4,kor1,yavin1,yavin1b,academy1,t1_danger,t1_rail,t1_sour,academy3,vjun1,t3_bounty,t3_byss,t3_hevil,taspir1,taspir2
```

The comparator excludes sample pairs across an instantaneous cut in normal entries or the endpoint of a controlled timed command. The raw traces retain the original samples.

The controlled comparison uses the SP client clock at ENABLE and the NicJK server camera clock. From 250 through 1400 ms it interpolates samples every 50 ms, never across a gap over 160 ms. A measured view needs at least 20 paired instants, matching commands and equipment, at most 1 world unit of position error and 0.15 degrees per axis and horizontal field of view. These are QA thresholds. They do not prove frame identity. Inspect the CSV files for the exact errors and `starts.json` for the camera instructions selected.

## Start a comparison

The test character is male `nicsithsidious_vanilla/default`. Both games use the single `saber_sidious_hd` hilt and the red blade defined by its saber file. Keep `zzzsaber_sidious_hd.pk3` in `GameData\base\ja_Prequels`. The runner verifies the isolated copy and checks the primary and secondary selections on each map. Start a fresh tag for the first run with this profile. Scripted unequipping and other characters' loadouts still apply.

From the extracted folder, use a dedicated work directory with room for a copy of the four base packs, the player skin, captures and logs. A normal-speed test of one map takes a few minutes.

```powershell
.\Run-CutsceneCheck.ps1 -WorkRoot ".\work" -Maps academy3
.\Run-CutsceneCheck.ps1 -WorkRoot ".\work" -Maps all -Mode survey -Speed 4
.\Run-CutsceneCheck.ps1 -WorkRoot ".\work" -Maps "vjun3,academy5" -Mode route -Speed 1
.\Run-CutsceneCheck.ps1 -WorkRoot ".\work" -Maps "t3_stamp,taspir2" -Mode conveyors -Speed 1 -UseModelConfig
.\Run-CutsceneCheck.ps1 -WorkRoot ".\work" -Maps kor1 -Mode dark -Speed 1
.\Run-CutsceneCheck.ps1 -WorkRoot ".\work" -Maps kor1 -Mode door -Speed 1
```

- **door** continues after the verified dark-side opening on Korriban 1. It teleports through three spawn volumes and uses the original counter twice in place of destroying the two locks. It requires six distinct enemies in cinematic behavior, the camera, the open signal, the scripted 500 ms door movement and the fade signal in order. It does not check the combat route, breakable damage or a real transition from Taspir 2.
- **dark** tests the Korriban 1 opening after the dark-side choice. NicJK loads the campaign choice. OpenJK SP clears objectives on a fresh connection, so the driver runs the original `taspir2/setdark` command before `kor1/intro` decides. Both clients must log the player choosing `DSencounter` and that encounter enabling its camera. This tests the branch in isolation. Transfer from an actual Taspir 2 playthrough still needs verification.
- **route** opens each map, watches the entry, and visits eligible extra triggers in the same client. Vjun3 at normal speed uses the recorded last-door approach for the boss intro. For a boss ending it can activate the script runner directly. That path does not validate winning the fight.
- **entry** watches the map start only. It also works for a quick check of a specific spawn.
- **conveyors** plays the intro at normal speed and moves the spectator viewpoint to the factory belts on T3 Stamp or to the squad trigger and belt on Taspir 2. This tests brush rendering after a teleport. An observation marked sampled only records that the observation period finished.
- **survey** spends up to seven seconds per camera checkpoint. When another checkpoint follows it may press Use to skip and continue. Both games bypass voice waits at speeds above 1. Treat accelerated results as coverage evidence only.
- **PlanOnly** builds the inventory without starting a client. The default map for playback is Academy3. Map names use the BSP names, including `t2_dpred`.

The driver uses separate homes, visible 1280 × 720 windows, male `nicsithsidious_vanilla/default` and the selected animation profile. It copies the local test modules into each run. The installed model, remaps, game settings and save files remain untouched. Only one game runs at once. The existing map-export process is independent.

## Stop and resume

Give a long run a fixed tag with `-Tag campaign1`. To stop, create an empty file named `STOP` in the tag directory under the work root. To resume, rename that file, then run the same command with `-Resume`. The current checkpoint may restart. Resume requires the original modules, order, mode and speed. For a changed build start a new tag. An isolated client that exits or stops loading is logged. Review the preceding checkpoint too if it exited before the next marker.

## Read the report

Look in the tag’s `report` directory. Each side has its own `attempts.jsonl`, `step-N.log` files and screenshots. Match by map and requested scene because step numbers can change between plans.

| File | What to check |
| --- | --- |
| `camera-sites.csv` | Every mapped camera enable, the binding or candidate command and outstanding actor requirements. An identified script is evidence of entry, never proof that every shot matched. |
| `helper-scripts.csv` | Scripts with camera controls but no enable, plus the shared camera script. Dispatch logging varies by engine. |
| `routes.csv` | Compare map, requested scene, settings, outcomes and counts on both sides. A scene must finish without a skip on both sides at 1× to receive a timing score. |
| `differences.csv` | Mismatched command values and missing or extra commands by actor, command and occurrence. It also lists matched cues more than 100 ms apart on eligible runs. Check random student waits, adjacent dialogue and alternate branches first. |
| `movement-intervals.csv` | For completed normal-speed takes, compares each matched interval from a navigation goal through a named wait to the same actor’s next set command. A positive value means NicJK took longer. Intervals include script scheduling. Only uninterrupted sequences with the same goal, wait and following assignment qualify. |
| `pose-review.csv` | Animation IDs actually sampled by NicJK between assignments. Read the corresponding CAMPFRAME data for bone frame numbers. A matching ID alone does not establish correct body position, lighting or expression. |
| `diagnostics.csv` | Script, target and asset warnings. Check the original logs to distinguish shared stock warnings from mod errors. |

A route marked **needs setup** has unresolved actor or story prerequisites. Forcing a late runner on a fresh map can end the reference client. Some branches need a prepared save or a played sequence. The tool does not invent an ending choice, finish combat, or award objectives. Map changes between checkpoints use devmap, so the survey does not test campaign inventory carryover.

## Recheck captured logs

```powershell
node .\route-compare.cjs .\work\campaign1
node .\route-poses.cjs .\work\campaign1
```

For a single complete camera sequence, `compare-scene.cjs` accepts an SP log, NicJK log, output CSV and maximum offset in milliseconds. Use a single gender and story branch on both sides. Retain the run data locally. Its game packs, raw extracted script data and saves are outside the evidence archive.


On the tested OpenJK build, the T2 Rancor intro can exit if verbose diagnostics are enabled during actor creation. The runner enables tracing after that load and marks the capture as late. It cannot provide a full timing score for that checkpoint.

## Checking camera paths and headings

Both NicJK profiles copy japro-assets.pk3 from GameData\nicjk for saber shaders. That pack also replaces the humanoid. The default profile restores the original humanoid GLA, animation table and animation events from assets1.pk3 in an isolated higher-priority pack. SHA-256 checks verify the three entries. To compare the custom profile, repeat the same route with a fresh tag and `-UseModelConfig`. This copies the local per-model animation configuration and zz_md_humanoids.pk3 into the isolated NicJK profile. OpenJK SP stays on stock animations. Both clients use the same male player model.

The plan checks the referenced camera files and frame headers in the four retail archives and writes camera-assets.csv. The runtime report includes camera-paths.csv for failures and sampled camera travel, camera-transitions.csv for handoffs and skips, and heading-review.csv for the first four sampled yaw values after a scripted turn. A moving camera still needs a visual comparison. Small differences can arise from interpolation. The heading check stops on a new yaw, view or navigation command.

The controller can take a follow-up touch trigger after a complete normal-speed intro if it sees the required NPC enter the follow-leader state and target the player after the camera closes. This evidence expires on a map reload. Keep the report with each run. Skips, interrupted loads, unresolved overlaps and late starts cannot qualify for full timing comparisons.

## Reviewing actor animation and lighting

The runner calls route-actors.cjs after the NicJK pass. To repeat the analysis, run `node route-actors.cjs path/to/run`. It reads step logs in emission order. Older captures may lack eye, voice or lighting records.

| Report | Interpretation |
|---|---|
| actors.csv | World-space hand and root travel, recorded eyelid commands and readable talking poses for each actor. A planted root is normal for some seated and standing animations. |
| speech.csv | Voiced face-bone samples between speech cues for the same actor within the camera sequence. This shows animation activity, without proving exact lip synchronization. |
| lighting.csv | Each SET_MORELIGHT command and the one-bit NPC snapshot state observed on the client. A transition can take a frame. |
| equipment.csv | Settled NicJK samples for WP_NONE and scripted blade changes. Unarmed checks require weapon zero and two empty weapon slots. Blade checks include holster state and the three sampled blade lengths. The first 400 ms of a switch are omitted. An attached hand prop such as Tavion’s scepter is separate. |
| clocks.csv | Time difference between the ICARUS session and renderer per camera step. The server logs map time on camera enable at g_ICARUSDebug 5. The runner retains the original qconsole and converts script times in the step log to map time. Repeat older multi-map checks if a clock mismatch is reported. |
| hilts.csv | Hilt selections from both clients, plus NicJK saber model paths and attachment counts for the local player and named NPC_Player doubles. A scripted unarmed scene can have no attachment samples. |
| shader-review.csv | Each scripted conveyor change, followed by the client state and shader clock when the brush is rendered. A brush outside the view may have no observation. |
| actor-cues.csv | Counts and largest timing difference for matching commands by camera and actor. Background characters stay in the overall totals. |
| gaze.csv | Target IDs and median absolute differences between eye direction and the line to the other actor's eyes. Samples are paired within 125 ms after 600 ms to settle. The review thresholds are 35 degrees yaw and 30 degrees pitch. |

Review large angles alongside the SP shot. The head and neck have limited travel. A character can face away from a speaker while the script still assigns them as a look target. Check the same moment in both captures before changing any pose.

### Korriban 1 light-side opening

The requested branch can differ from the script selected after a level load. Check both identified script columns in `routes.csv` for `kor1/encounter1_l`. Run `node verify-kor1-light.cjs <SP-step.log> <NicJK-step.log>` with the actual step paths. The check rejects a dark or mixed opening and requires the third Jedi voice cue, the fade signal, removal of the double and camera shutdown in order. It prints milliseconds since camera start. Use the timing eligibility column to exclude incomplete or accelerated takes.

### Measuring actors against the OpenJK renderer

The optional probe records existing SP eye, hand, frame and orientation data during camera playback. It builds a separate game DLL from a local OpenJK source checkout. The installer leaves the source checkout and game files untouched. Use the same architecture and compatible engine and game sources. The Windows build uses Visual Studio 2022, CMake and Node.js.

```powershell
.\Build-SPProbe.ps1 -Source $OpenJKSource -OpenJK $OpenJKClient -Destination .\probe
.\Run-CutsceneCheck.ps1 -WorkRoot .\check -OpenJK .\probe\reference -Tag academy -Mode entry -Maps academy5 -Speed 1
$sp = '.\check\academy\sp\step-0.log'
$nic = '.\check\academy\nic\step-0.log'
$out = '.\check\academy\report'
node compare-actor-paths.cjs $sp $nic "$out\actor-paths.csv"
node verify-academy5.cjs $sp $nic "$out\placement.csv"
node compare-clip-entry.cjs $sp $nic $out
```

Check the route timing eligibility and hilt reports first. Use a fresh tag with `-UseModelConfig` for the MD profile. The analysis accepts one complete camera per log. It matches actor names and assignment order, then pairs measurements within 75 ms of the same time since the command. The first 600 ms of each look are evaluated separately. Absolute yaw to target measures how far the actor looks away from the other character's eyes. The side-by-side angle difference measures parity with SP. A scripted sideways glance can have a large value for the first measure and a small value for the second.

The Academy 5 checks distinguish changes of animation ID from repeated assignments. Clip delay runs from the script command to the first recorded match on both tracks. It excludes the first pose and same-ID restarts. The pivot report samples Luke's eye heading every 50 ms over the common part of the turn, interpolating along the shortest arc between measured poses up to 175 ms apart. The eye and hand positions come from animated markers. These measurements do not check the final rendered pixels or individual lip shapes.
