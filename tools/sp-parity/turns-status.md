# NicJK single-player campaign plan

21 December 2026 · Jedi Academy · Debug integration based on `afb559084`

**Current work spans steps 4–6, 8 and 9.** Campaign play, mission selection and mission-start saves are available. The comparison work is checking the original script decisions, camera timing, actor movement, equipment and effects in the game. A full single-player and co-op playthrough remains open.

**41 of 114 camera starts** have been identified in both engines across 29 of 34 maps. The inventory includes 109 scripts. There are 73 starts left to identify in both engines. Some of the 41 are accelerated or partial recordings. Only completed, normal-speed takes qualify for cue timing. Visual matching, natural mission progression and co-op each need their own checks. See `motion-coverage.csv` for the individual starts.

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
| 9 · Map limits and regression | 34 maps inventoried. Paired coverage and scene-specific checks are underway. | Identify the other 73 starts, finish partial takes at 1× and play all routes normally. Include the train, Wedge, the crane and both finales. |
| 10 · Save and continue | Numbered saves and mission-start continuation across process restarts were tested. | Restore the mid-mission world and active script state, preserve human co-op identities, and retest branches and failures. |
| 11 · Jedi Outcast | Planned after the Jedi Academy integration. | Port and verify JO maps, entities, animations, scripts and combat behavior. |

## Academy 5 actor comparison

Both current profiles reproduced all 115 camera, animation, speech and other compared script commands at normal speed. The largest timing difference was 50 ms. All 15 animation assignments appeared in the client. All 14 spoken lines had voiced face samples. Luke, Kyle and the player had the scripted lighting flag and no held weapon in the settled samples. None of these checks alone establishes visual parity.

| NicJK build | Jaden eye gap | Kyle eye gap | Kyle hand travel | New clip delay | Luke mean yaw error | Luke peak yaw error |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Original stock | 39.84 | 41.27 | 50.31 | 38.8 ms | 10.17° | 20.33° |
| Current stock | 0.07 | 0.14 | 26.31 | 7.4 ms | 4.85° | 7.66° |
| Current MD | 0.07 | 0.14 | 26.04 | 3 ms | 4.71° | 12.65° |

Eye gap is the distance from the OpenJK eye marker at the first recorded pose, in game units. OpenJK's first sample was 150 ms after camera enable. The final NicJK runs first recorded at 250 ms and 252 ms. The root positions were already close. The multiplayer angle filter started the seated actors at 63° and Luke at −63°. The updated camera actors start at 90° and −90°, matching SP. Kyle’s root stayed fixed throughout the shot. His maximum right-hand displacement in SP was 26.20 units.

The client uses animated eyes and interpolated body rotation during cinematic turns. The server now publishes each accepted cinematic animation track when the script assigns it. The client also starts continuing forward cinematic clips one 50 ms SP tick into playback. This approximates the clock used by OpenJK for an actor already on screen. The opening pose, reverse playback and resumed animations retain their original start behavior. The ten new clip IDs are measured from script assignment to the first recorded matching frame. The first three poses and two same-ID restarts are excluded from that timing statistic.

Luke's exit turn is measured over 23 common points from 200 to 1300 ms into BOTH_CIN_17. These are interpolated eye headings at 50 ms intervals. The current runs reduced the angular error but did not eliminate it. The four settled looks Luke directs at the other actors differed from the SP median angle to target by at most 1.07° with stock animations and 0.97° with MD. Seventeen of eighteen look assignments have paired samples. One player look is immediately cleared. The seated sideways looks around 44° and the final over-the-shoulder look around 97° also occur in SP.

The opening zoom, framing, subtitles, lighting and some hand trajectories still differ. The timed screenshots were taken independently. The final recorded player travel was 289.37 units with stock animations and 289.68 with MD, compared with 282.20 in SP. Sampling and walking timing both affect this measurement. One additional SP take stalled at Kyle's first dialogue wait and was excluded. The paired comparison used a complete OpenJK run with diagnostic output added to a separate game DLL. The stock and configured recordings both used male nicsithsidious_vanilla/default and saber_sidious_hd. The configured run retained the four stance mappings, flip and landing.

### Korriban 1 after the map change

The latest MD client changed from Academy 5 to Korriban 1 using the test route. The runner corrected a 88,750 ms offset between the session and map clocks. A fresh SP take completed the light-side opening. Both clients selected the same encounter and ran all 43 cues, with a maximum offset of 50 ms. Both reached the third voice line at 17,850 ms and shut down the camera at 21,950 ms. The eleven animation assignments and five talking poses were observed. The earlier dark-side and door results below come from the preceding build. This test did not simulate the story handoff from Taspir 2.

## Normal-speed comparison results

| Script | Matching cues | Peak difference | How it was reached |
| --- | ---: | ---: | --- |
| Academy 5 opening | 115 / 115 | 50 ms | Natural map entry on both animation profiles. |
| Vjun3 boss intro | 86 / 86 | 50 ms | The test moves to the last door and runs the original unlock script. The trigger starts the intro. |
| Vjun3 ending | 209 / 209 | 100 ms | The test activates the original ending runner directly after the intro. |
| Korriban 1 dark-side opening | 24 / 24 | 0 ms | Both engines select the dark-side encounter from the supplied story choice. |
| Korriban 1 light-side opening | 43 / 43 | 50 ms | Both engines played the full light-side opening in a fresh paired test. |
| Korriban 1 exit door | 7 / 7 | 0 ms | The test crosses the three spawn triggers and fires the two inputs to the original counter. |
| T3 Stamp intro | 108 / 108 | 150 ms | Natural map entry. Both engines warn about missing no_react.IBI. |
| Taspir 2 intro, preceding build | 70 / 70 | 0 ms | Natural map entry. The later conveyor gauntlet still needs a complete timing reference. |

The peak is the maximum absolute difference relative to camera enable, across matched commands in the reported takes. Camera commands alone do not measure foot contact, the final image or audio quality. The SP reference is the local OpenJK SP client with the original game data. T3 Stamp reuses a recording made with the same model and hilt.

### Vjun3 on the preceding build

The stock NicJK run completed both scenes with the same cue sequence as OpenJK. Individual cues differed by up to 100 ms. The game rendered all eight assigned clips in the first scene and 17 in the second. All 24 speech cues had face animation samples. Rosh’s root stayed fixed across 127 samples of the intro. Voice-driven animation was observed, with lip sync still subject to visual review.

The player double had empty weapon slots during the opening. The ending starts with the Sidious hilt and a retracted blade, ignites it later and then removes the weapon. In the stock capture all 125 settled unarmed intro samples were clean. There were 303 settled blade-off samples followed by 14 blade-on samples, with a maximum length of 40 units. Tavion holds the scepter in her left hand as a separate prop. Both Kyle foot markers were within 0.75 game units of the floor over the last 800 ms of his run-in clip.

The configured MD pass also rendered all 25 assigned clips, showed face animation on all 24 speech cues and passed all ten sampled equipment windows. Rosh’s root stayed fixed across 128 intro samples. Kyle’s foot markers stayed within 0.79 game units of the floor over the same final 800 ms. The four stance mappings and the flip and landing overrides loaded in the configured run.

The earlier combat checks saw both beams meet Rosh, one kneel and one rise under controlled damage. This run covers the two cinematics. Winning the fight normally, the handoff from combat, co-op and the full sequence of facial expressions remain open. The comparison gallery uses nearby frames captured every few seconds with stock humanoid animations. Lighting, framing, subtitles and some pose phases still differ.

### Earlier Korriban 1 branch tests

The dark-side test uses the saved objective in NicJK. OpenJK resets that objective on a new connection, so the runner applies the original Taspir 2 choice script before the intro decides. The door check requires six distinct enemies in cinematic behavior, the door opening signal, a 500 ms move to the authored end position, the fade signal and the end of the camera. All were present in both logs. The test substitutes counter activations for actually destroying the two locks.

One light-side OpenJK run stopped at the third Jedi dialogue wait. Two other reference launches closed before map readiness. These runs are excluded from timing. An earlier normal-speed SP recording requested the dark branch, but the game chose LSencounter and ran kor1/encounter1_L. The completed light-side comparison retains that request in routes.csv and records the actual script for both engines. In both takes, the third voice line starts at 17,850 ms, the Jedi signals the fade at 21,750 ms and the camera closes at 21,950 ms. The NicJK recording shows all eleven assigned clips and face activity on five voice lines. The player double tracked the Jedi, with median absolute errors of 15.6° yaw and 6.7° pitch. Too few early frames were available to judge the Jedi’s initial heading.

The dark-side pair reached both cameras in a fresh run. The real Taspir 2 transition, both endings and destroying the locks through gameplay still require testing.

### T3 Stamp on the preceding build

| Interval | OpenJK SP | Earlier NicJK | Stock | Configured MD |
| --- | ---: | ---: | ---: | ---: |
| Walk to fp_pos1, then look left | 1,750 ms | 2,350 ms | 1,900 ms | 1,850 ms |
| Run to sneaker_pos2, then press the button | 3,450 ms | 2,800 ms | 3,200 ms | 3,200 ms |

The route now keeps the movement direction independent of an actor’s gaze. A blocked actor already at the fallback point requests a new route. Both animation profiles showed a stop and resumption at the next turn toward sneaker_pos4, without the earlier backward run. A 150 ms maximum cue offset still hides a 250 ms difference in the run interval because the preceding walk was late. The interval includes the named script wait and the next assignment, including scheduling.

### Comparing multiple maps

ICARUS logs use the running server session clock. Rendered poses use the current map clock. The runner now records both at camera enable, preserves the raw console output and adjusts script timestamps in the comparison copy. The final MD test measured a zero offset on Vjun3 and a 176,650 ms offset on Korriban 1 in the same client. Earlier multi-map runs with incompatible clocks are excluded from time-based actor checks. The equipment report allows 400 ms for a switch to settle and leaves a row unverified if no sample remains. Hilt selection and separate hand props are independent checks.

## Next campaign checks

1. Trace the remaining action intervals, check the Korriban choice through the Taspir 2 handoff and play the Vjun3 fight into its ending.
2. Measure the opening camera zoom in both engines. Recheck Luke’s turn, the player exit, hand motion, lighting and lip sync in Academy 5. Compare T3 Stamp crane branches, Taspir 2 choices and the seven Korriban 2 starts.
3. Exercise natural transitions, the train and Wedge, the final credits, co-op spacing, late joins, mission selection, checkpoint recovery and reloads with a second human.
4. Finish the remaining JA routes and the outstanding NPC, weapon and effect work before the separate JO campaign pass.

## Reproduction

The visible clients use male `nicsithsidious_vanilla/default`, the single `saber_sidious_hd` hilt and its red blade. The configured NicJK test keeps the MD humanoids and the player's stance and flip mappings. The comparison uses a separate stock humanoid profile. Both use the staged saber shader pack. Scripted unequipping remains effective.

```powershell
.\Run-CutsceneCheck.ps1 -WorkRoot ".\work" -Maps vjun3 -Mode route -Speed 1
.\Run-CutsceneCheck.ps1 -WorkRoot ".\work" -Maps "vjun3,kor1" -Mode route -Speed 1 -UseModelConfig
.\Run-CutsceneCheck.ps1 -WorkRoot ".\work" -Maps kor1 -Mode door -Speed 1
.\Run-CutsceneCheck.ps1 -WorkRoot ".\work" -Maps t3_stamp -Mode entry -Speed 1
.\Run-CutsceneCheck.ps1 -WorkRoot ".\work" -Maps t3_stamp -Mode entry -Speed 1 -UseModelConfig
```

Use the optional Build-SPProbe.ps1 and the paired pose checks in the runner README to repeat the actor comparison. The cumulative patch applies once to a clean checkout of the original revision. The debug tree already has these changes. The Git bundle contains source and verification tools. Game assets, profiles and captures stay out of the bundle.
