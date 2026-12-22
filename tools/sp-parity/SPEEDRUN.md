# Paired campaign speedrun

For teleporting around authored cutscene triggers, see [campaign trigger runs](TRIGGERS.md).

Run `Run-SpeedCampaign.ps1` from PowerShell 7 in an extracted folder. The defaults use the local source trees, Visual Studio 2022 x64 Release builds, the OpenJK SP reference, the Steam packs and the shared bench lock on this PC. Use Node.js 20 or newer and CMake. Set `-WorkRoot` to an isolated folder with enough space for the stock packs, test builds and traces. Keep the Steam install and normal game directories separate. Use the same test root when resuming.

```powershell
node .\test-speed.cjs
.\Run-SpeedCampaign.ps1 -WorkRoot ".\local-run" -PlanOnly
.\Run-SpeedCampaign.ps1 -WorkRoot ".\local-run" -Tag campaign -Maps all -Speed 6
.\Run-SpeedCampaign.ps1 -WorkRoot ".\local-run" -Tag yavin -Maps "yavin2,yavin1b" -Speed 6 -Stock
```

Quote comma-separated map lists when calling from PowerShell. A diagnostic replay with the isolated SP warning correction uses the following command.

```powershell
.\Run-SpeedCampaign.ps1 -WorkRoot ".\local-run" -Tag warning -Engine sp -Maps "t2_rancor,hoth3,yavin1b" -Speed 6 -FixSPWarning
```

A normal-speed check uses the reference executable and physical audio clock. The player input and exit probes stay active.

```powershell
.\Run-SpeedCampaign.ps1 -WorkRoot ".\local-run" -Tag normal -Maps "yavin2" -Speed 1
```

The existing NicJK Release build needs its original build logs and objects under `codemp/game`. Rebuild after changing NicJK. The two test game modules are linked from local objects with input and observation code in separate source copies. The OpenJK SP input module also includes the local camera and player trace points. Keep test modules out of Steam and other installations. The input file path is compiled into each test module. Build the probes again if you move the work directory. Use one launcher at a time for a work directory.

Both engines default to Normal in this runner. Choose Easy, Normal or Hard with `-Skill 0`, `-Skill 1` or `-Skill 2`. A probe reads back the active difficulty on each map. Check the saved attempts for the requested and observed values. Start a new tag if you change the difficulty or use a run from before this check was added.

## What runs

- One visible client runs at a time. Both use the male `nicsithsidious_vanilla/default` player and one `saber_sidious_hd` hilt. Scripted equipment changes still apply. The NicJK default stages the MD configuration and the shader pack. `-Stock` uses the stock humanoid overlay with the shader pack. The SP reference uses the stock skeleton.
- Each map starts separately using local `devmap` for the fixed simulation step. The runner sends movement, yaw, pitch, jump, crouch, attack and Use as player commands. Camera and menu frames receive empty controls. The original scripts decide when each shot, voice line and level transition happens. This mode does not teleport the player, grant invulnerability, fire map targets, invoke cutscene scripts directly or request skips.
- At speeds 2 through 6, the frame step is 50 ms and the frame cap is 20 times the chosen speed. Actual speed depends on load and frame rate. `timescale` stays at 1 because both games bypass voice waits at higher values. The fast SP executable clocks its mixer from client time and routes SDL output to a dummy device. Check actual sound, lips, animation timing and synchronization at normal speed. The original SP executable stays untouched. `-FixSPWarning` additionally supplies two missing strings to existing warning calls in a disposable copy of the SP sequencer.
- Route definitions in `speed-plan.cjs` use local BSP coordinates and entity numbers as destinations. Navigation points follow authored waypoint links where available. Connections across gaps are estimates. Steering tests collision in the live world. After 3.5 simulated seconds without progress an optional waypoint may be abandoned. The player continues from the same world position. Required goals remain in the queue.
- These are developing routes. Several paths need bespoke movement, better fighting, Force actions, vehicle controls, elevator timing or puzzle solutions. Some route definitions only reach an early encounter. A map marked blocked, route ended, dead, timed out or crashed is unfinished. The runner does not navigate a continuous campaign save, intermission choices or both endings. A campaign finale with credits needs a separate completion check.

## Reading the results

Open `<WorkRoot>/<Tag>/report/index.html`. The report lists each attempt, names the exit called by the game and distinguishes an abnormal process exit from a player death. Each engine has a separate log folder. A full command sequence on a completed story map can still have timing and pose differences.

- `pairs.csv` compares camera and voice commands in order, including actor names, with times relative to the first camera enable. Empty comparisons supply no evidence. Command mismatches can reflect different gameplay, branches or actors. Check `commands.csv` and per-actor animation requests before drawing conclusions.
- `attempts.csv` records timing, profile checks, outcomes and final positions. `movement.csv` and `actions.csv` record the route. An optional detour advances the plan without moving the character. It does not count as a reached waypoint.
- `milestones.csv` records script uses, signals, camera enables and disables, objectives, NPC movement goals and the Yavin 2 remote counter. The script clock can continue between maps. Compare relative intervals within a map. The enable-to-exit column uses the scripted level-change call on the same clock, when available.
- `messages.csv` includes process exits, timeouts and selected console diagnostics. A missing resource probe can be harmless if the game uses a fallback. Check the original compressed console traces before classifying a defect.
- An automatic mission restart can still lead to an exit later in the same attempt. An attempt with multiple player input loads or a scripted mission failure is excluded from verified exits. Its earlier commands and the later exit remain in the trace.
- `modules.csv` identifies staged modules. The NicJK executable runs from the selected build. The script starts a fresh client after a client exit and resumes with the next map. A real exit is counted only when the original level-change entity fires with the profile and clocks verified. That event does not certify the destination finished loading.

Create an empty file named `STOP` in the tag folder to stop that run. Remove that marker and repeat the same options with `-Resume` to retry the interrupted map. Keep the original plans, binaries, assets and profile. Pick a fresh tag for a different build or route.

To combine separate batches with disjoint map lists, run `node speed-report.cjs report first-run second-run`. Keep reruns of the same map in a separate report.
