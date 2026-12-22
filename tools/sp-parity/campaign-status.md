# NicJK single-player campaign plan

21 December 2026 · Jedi Academy · Debug integration based on `afb559084`

**Current work spans steps 4–6, 8 and 9.** Campaign play, mission selection and mission-start saves are available. The comparison work is checking the original script decisions, camera timing, actor movement, equipment and effects in the game. A full single-player and co-op playthrough remains open.

**39 of 114 camera starts** have been identified in both engines across 29 of 34 maps. The inventory includes 109 scripts. There are 75 starts left to identify in both engines. Some of the 39 are accelerated or partial recordings. Only completed, normal-speed takes qualify for cue timing. Visual matching, natural mission progression and co-op each need their own checks. See `speed-coverage.csv` for the individual starts.

## Where each step stands

| Step | Current evidence | Remaining work |
| --- | --- | --- |
| 1 · Campaign mode and spawning | Campaign mode, allied players and authored starts are implemented. Vjun3 used the authored first origin and yaw. Two bots spawned separately without telefrags. | Check start position, heading, ground contact and safe spread with human clients across the campaign, including named arrivals. |
| 2 · Checkpoints and respawn | Autosave triggers set checkpoints. The campaign handles party respawns and the script player. | Exercise death, leader changes, late joins, party recovery and crowded checkpoints on normal routes. |
| 3 · Mission transitions and menu | Mission selection, briefing, Force allocation, weapons and Academy saber lessons are implemented. Academy 5 to Byss preserved the recorded state for a host and two bots. | Check the natural tier exits, skipped missions, named targets, both story paths and the last intermission with separate clients. |
| 4 · Camera bridge | Camera commands, paths and script-relative timing work in tested scenes. The runner compares each take against OpenJK SP. | Check remaining paths and triggers, camera placement, visibility, framing and skips. |
| 5 · ICARUS scripts | Scripted models, animation, speech, gaze, lighting, navigation and shader updates have targeted coverage. | Resolve remaining task, branch, timing and visual differences. Verify all casts and their actual on-screen poses. |
| 5b · Weapons | The player double inherits the chosen hilt. Scripted unequipping and Tavion’s left-hand scepter were observed in Vjun3. Saber shaders are staged from japro-assets in the test homes. | Check ignition, holstering, attachments, projectiles, effects, and damage per scene and weapon. |
| 6 · NPCs and AI | Rosh and the twins passed targeted healing and interruption checks. Cinematic point goals now use SP walking and running speeds. | Match navigation, turning and collision handling. Check boss encounters, mounted NPCs, E-Web operation and remaining classes through normal play. |
| 7 · Objectives and datapad | Objectives, the datapad display and mission failure handling are implemented. The dark-side objective selects the correct Korriban 1 encounter in isolation. | Verify objective state through failures, reloads, real transitions, late joins and both endings. |
| 8 · Cinematics | Selected cutscenes complete with the expected commands. Camera skip and credits support exist. Dissolve uses a fade approximation. | Compare facial deformation and lip sync, gaze, feet, lighting, sound, video playback, dissolve, skip cleanup and credits. |
| 9 · Map limits and regression | 34 maps inventoried. Paired coverage and scene-specific checks are underway. | Identify the other 75 starts, finish partial takes at 1× and play all routes normally. Include the train, Wedge, the crane and both finales. |
| 10 · Save and continue | Numbered saves and mission-start continuation across process restarts were tested. | Restore the mid-mission world and active script state, preserve human co-op identities, and retest branches and failures. |
| 11 · Jedi Outcast | Planned after the Jedi Academy integration. | Port and verify JO maps, entities, animations, scripts and combat behavior. |

## Current comparison

| Opening | Matched cues | Largest difference at 1× | Interpretation |
| --- | ---: | ---: | --- |
| T3 Stamp | 108 / 108 | 150 ms | Previous maximum 600 ms. Both engines still report a missing `no_react.IBI`. |
| Taspir 2 | 70 / 70 | 0 ms | The intro completes. Conveyor timing after the later gauntlet trigger still needs an SP reference. |
| Korriban 1, dark side | 24 / 24 | 0 ms | The player selects DSencounter and that actor enables the camera in each engine. |

Timing is measured relative to camera enable. The comparison counts matching commands per actor and occurrence. It cannot certify frame-by-frame animation or rendered camera positions. The T3 Stamp and Taspir 2 checks reuse the normal-speed OpenJK recordings with the same model and hilt. Korriban uses a fresh reference.

The movement change is in `codemp/game/g_active.c`. Cinematic NPCs moving to scripted point goals pick the authored walk or run speed and slow within four goal radii. The code excludes player-controlled actors, climbing, active flight, ordinary multiplayer and combat movement. It does not insert map-specific waits. The two legs of the T3 Stamp action still differ from OpenJK. The runner now records these separately in movement-intervals.csv, using the goal, the named wait and the next assignment for that actor. This measurement includes script scheduling.

| Interval | OpenJK SP | Earlier NicJK | Stock | Configured MD |
| --- | ---: | ---: | ---: | ---: |
| Walk to fp_pos1, then look left | 1,750 ms | 2,350 ms | 1,900 ms | 1,900 ms |
| Run to sneaker_pos2, then press the button | 3,450 ms | 2,800 ms | 3,200 ms | 3,150 ms |

Both profiles give a maximum cue offset of 150 ms relative to camera enable. The run takes 250–300 ms less than in SP and partly offsets the delayed walk. The stock Korriban capture preceded the movement change. The configured Korriban capture used the final build. That opening has no scripted point moves. It calls for an unarmed player double.

The Korriban check starts NicJK with the saved dark-side choice. A fresh OpenJK connection resets objectives, so the test applies the original one-command `taspir2/setdark` script before `kor1/intro` decides. It requires the choice and camera owner in the log. This leaves the actual Taspir 2 to Korriban transition unverified.

## Priority checks

1. Trace the T3 Stamp walk and run separately. Compare the route around the obstacle, move completion and the first frame of the following action.
2. Repeat the Vjun3 boss intro against OpenJK using the normal approach. The earlier targeted test saw both beams meet Rosh, one kneel and one rise, stable sampled positions, the unarmed player and Tavion’s scepter. Check lip sync and Kyle’s feet throughout the shot. Verify Academy 5 head direction and seated motion against the reference as well.
3. Exercise the actual Taspir 2 choice and both Korriban routes through the ending. Check persistence after a save, reload and skip. Verify the extra Korriban 1 door camera and all seven Korriban 2 starts.
4. Finish the remaining map routes and rerun them with a second human, including the menu, checkpoints, boss logic and final credits.

## Reproduction

Use the paired runner in a separate test directory. Both visible clients use male `nicsithsidious_vanilla/default` with `saber_sidious_hd`, red blade and no second hilt. Scripted weapon removal still applies. The configured NicJK run keeps the MD humanoids and the player's stance and flip mappings. The stock comparison uses the original humanoid animation data in isolation. These runs leave the Steam installation unchanged.

```powershell
.\Run-CutsceneCheck.ps1 -WorkRoot ".\work" -Maps "t3_stamp,taspir2" -Mode entry -Speed 1
.\Run-CutsceneCheck.ps1 -WorkRoot ".\work" -Maps "t3_stamp,taspir2" -Mode entry -Speed 1 -UseModelConfig
.\Run-CutsceneCheck.ps1 -WorkRoot ".\work" -Maps kor1 -Mode dark -Speed 1
.\Run-CutsceneCheck.ps1 -WorkRoot ".\work" -Maps kor1 -Mode dark -Speed 1 -UseModelConfig
```

The cumulative patch applies once to a clean checkout of the original revision. The debug tree already has these changes. The Git bundle contains source and verification tools. Game assets, profiles and captures stay out of the bundle.
