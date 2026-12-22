# NicJK single-player campaign plan

22 December 2026 · Jedi Academy · Debug integration based on `afb559084`

## Camera results

Both visible clients rendered all **115 of 115 controlled camera starts**. The selected camera commands matched at 115 sites. Of 108 sites with a view, **105** met the position, rotation and field-of-view limits. The other 7 starts are six skip branches and a handoff to a second enable. They have no independent view. The normal entry check passed **24 of 28** maps. Full cinematic parity remains open.

The installed packs contain 1,011 compiled scripts and 2,683 camera operations. There are 110 scripts with camera starts, 73 camera helpers and five referenced camera path files. The shared Hoth 2 door script was missing from the old map-folder checklist. Six enables in the Wedge beacon script each have a separate ID.

The report combines successive runs at 1×. It uses the most recent paired measurements per map. OpenJK SP used a separate diagnostic module. NicJK used the stock humanoid overlay for controlled runs and both the configured MD and stock profiles for normal entries. Both used the male nicsithsidious_vanilla/default and a single saber_sidious_hd hilt. The tests did not edit the Steam installation.

## Changes and evidence

- A held Use button can activate a switch without immediately requesting a skip. The Hoth 2 switch replay produced the same 1,550 ms wait before using Hall_Entrance and 1,550 ms before camera disable in both engines. NicJK previously requested 100× speed and took 4,050 ms on the game clock. A separate press still skipped the opening.

- The first player’s arrival anchors the pre-render camera window. The startup offset follows SP’s observed first-session and map-change timings. A camera that starts after the window does not get the initial offset. Later timed blends use the preceding 50 ms SP tick. This approximates a variable render clock.

- The client keeps the active campaign camera and all players when reducing a large snapshot to 256 entities. It ranks other entities around the shot. On t3_stamp, the five controlled starts produced 62 rendered samples before this fix and 150 in the retest. All three missing views returned.

- Linear moves carry their destination and end time so a missing future snapshot no longer freezes a known move for a few milliseconds. The client limits this to one SP tick. A pending lens zoom can survive a rapid camera handoff.

- Rain flag 16 now shakes outdoor shots using the campaign player’s location. The client reuses vertical displacement for roll, as SP does. These maps mark indoor volumes. The test does not cover custom maps that mark only outdoor volumes.

The revised client retest covered t3_stamp, t2_wedge, taspir1, taspir2, kor1. The weather retest covered t1_rail. The other controlled rows are from the preceding build. The normal entry data comes from the earlier timing builds. The last game module change was the Use fix, tested separately with the Hoth 2 intro and switch. See runs.csv and switch.csv for module hashes. A full rerun on one final build remains outstanding.

## Before and after on normal map entries

| Map | Earlier peak position | Latest peak position | Earlier peak FOV | Latest peak FOV |
| --- | ---: | ---: | ---: | ---: |
| academy5 | 0 | 0 | 11.188° | 0.034° |
| academy2 | 54.577 | 0.007 | 0° | 0° |
| academy6 | 44.262 | 0.008 | 0° | 0° |
| hoth2 | 0 | 0 | 0° | 0° |
| t2_rogue | 55.439 | 0.009 | 0° | 0° |
| t2_trip | 6.398 | 0.008 | 0° | 0° |
| t2_wedge | 4607.882 | 19.207 | 0° | 0° |

## Remaining controlled differences

- `t1_rail/intro#2` measured 0.777 units, 0.718° on the largest rotation axis and 0° FOV difference.
- `t1_rail/power_off_cam#2` measured 0.778 units, 0.474° on the largest rotation axis and 0° FOV difference.
- `t2_wedge/playerspawn#0` measured 13.25 units, 0.082° on the largest rotation axis and 0° FOV difference.

## Remaining normal entry differences

- `t3_stamp` measured 1.124 units, 0.013° on the largest rotation axis and 0° FOV difference.
- `t2_wedge` measured 19.207 units, 9.728° on the largest rotation axis and 0° FOV difference.
- `t1_rail` measured 0.634 units, 0.548° on the largest rotation axis and 0° FOV difference.
- `t1_sour` measured 0 units, 2.204° on the largest rotation axis and 0° FOV difference.

The train has independent random shake in the two games. Its roll and vertical movement now agree within each engine. Strict frame comparisons still flag different samples. The Wedge path is sensitive to rendering time. Projecting the position difference onto SP’s travel direction gives a small lateral error and timing differences with opposite signs in the two tests. No timing shift is applied to the scores. The t1_sour camera follows two actors whose walking positions differ. The t3_stamp delayed move still shows about 12 ms of phase difference.

## Test scope

The paired camera harness copies original camera blocks from the local game into a disposable overlay, preserving the map, tag references and pre-enable positioning. It selects the opening pose and motion, condenses waits and suppresses other gameplay scripts. It does not replay the complete decision tree, actor choreography, dialogue, fades or subsequent shots. No game archive or compiled camera script is included in the evidence ZIP.

Controlled views use client camera time at SP enable and server camera time at NicJK enable. Normal entries use the server enable on both engines. Results use 50 ms samples from 250 to 1,400 ms and require at least 20 paired instants, position within one world unit and pitch, yaw, roll and horizontal field of view each within 0.15°. Gaps over 160 ms, hard cuts and interpolation across a timed motion endpoint are excluded. The short skip and handoff checks use a separate 250 to 400 ms window. Timing, branch access, sound, effects and a full journey through each level remain separate checks.

The previous route ledger recorded 41 paired observations from gameplay, script dispatches or accelerated surveys. This audit leaves that baseline separate. A controlled camera pass does not prove that the original gameplay trigger, later shots or cleanup work.

## Integration plan

| Step | Current evidence | Remaining work |
| --- | --- | --- |
| 1 · Campaign mode and spawning | Campaign mode, allied players and authored starts are implemented. Vjun3 used the authored first origin and yaw. Two bots spawned separately without telefrags. | Check start position, heading, ground contact and safe spread with human clients across the campaign, including named arrivals. |
| 2 · Checkpoints and respawn | Autosave triggers set checkpoints. The campaign handles party respawns and the script player. | Exercise death, leader changes, late joins, party recovery and crowded checkpoints on normal routes. |
| 3 · Mission transitions and menu | Mission selection, briefing, Force allocation, weapons and Academy saber lessons are implemented. Academy 5 to Byss preserved the recorded state for a host and two bots. | Check the natural tier exits, skipped missions, named targets, both story paths and the last intermission with separate clients. |
| 4 · Camera bridge | All 115 starts rendered in both test clients. 105 of 108 controlled opening views met the numeric limits. | Review the remaining time differences and compare every shot through exit. |
| 5 · ICARUS scripts | Scripted models, animation, speech, gaze, lighting, navigation and shader updates have targeted coverage. | Resolve remaining task, branch, timing and visual differences. Verify all casts and their actual on-screen poses. |
| 5b · Weapons | The player double inherits the chosen hilt. Scripted unequipping and Tavion’s left-hand scepter were observed in Vjun3. Saber shaders are staged from japro-assets in the test homes. | Check ignition, holstering, attachments, projectiles, effects, and damage per scene and weapon. |
| 6 · NPCs and AI | Rosh and the twins passed targeted healing and interruption checks. Cinematic point goals now use SP walking and running speeds. | Match navigation, turning and collision handling. Check boss encounters, mounted NPCs, E-Web operation and remaining classes through normal play. |
| 7 · Objectives and datapad | Objectives, the datapad display and mission failure handling are implemented. The dark-side objective selects the correct Korriban 1 encounter in isolation. | Verify objective state through failures, reloads, real transitions, late joins and both endings. |
| 8 · Cinematics | Selected cutscenes complete with the expected commands. Camera skip and credits support exist. Dissolve uses a fade approximation. | Compare facial deformation and lip sync, gaze, feet, lighting, sound, video playback, dissolve, skip cleanup and credits. |
| 9 · Map limits and regression | 34 maps and all camera instructions are indexed. The overloaded snapshot retest recovered three crane views. | Finish real trigger routes, co-op runs and the branch and finale checks. |
| 10 · Save and continue | Numbered saves and mission-start continuation across process restarts were tested. | Restore the mid-mission world and active script state, preserve human co-op identities, and retest branches and failures. |
| 11 · Jedi Outcast | Planned after the Jedi Academy integration. | Port and verify JO maps, entities, animations, scripts and combat behavior. |
