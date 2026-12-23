# Jedi Academy route checks and Racto crash

23 December 2026

These comparisons use visible 5× clients, difficulty 0, male `nicsithsidious_vanilla/default` and the single `saber_sidious_hd` hilt. Both engines use the same trigger approach list. The probe relocates the player and sends gameplay inputs. Neither engine receives player protection, a forced boss kill, a scripted camera call from the probe or a forced exit. Reaching a level-change trigger tests the exit request. Loading the next level with the carried state is a separate check.

## Results

Across the 34 Academy maps, 92 of 115 camera sites now have a matching command sequence through a recorded ending. Twenty-two passed all measured limits at least once. Fifteen retained that rating across the recorded attempts. The sample set includes failed and incomplete attempts. Separate skip tests and protected encounters do not increase these counts. This tracks scripted commands and sampled timing and views. It cannot certify facial motion, poses, props or every pixel of a frame.

Vjun III also reached Academy 5 in an unprotected NicJK replay with 94 health. The corresponding OpenJK player died at the Reborn before the boss introduction. Neither Vjun III scene receives paired credit from that attempt.

For the four Vjun II reflectors and the two Rift stones, the ledger now groups identical BSP objects under the same interaction label. Each object was checked against its class, position and bounds. The individual input records retain the original use key, Force Push or Force Pull attempts.

The [paired measurements](NicJK-JA-Route-Checks.csv) include camera commands, voice cues, assigned animations, game time and rendered views. The [site ledger](NicJK-JA-Camera-Progress.csv) retains earlier attempts as well. A command match still needs review when view or timing measurements exceed the limits.

| Scene | Result | Remaining checks |
| --- | --- | --- |
| Yavin jungle finale, site 9 | 135 commands, 23 voices and 35 animation assignments in both games. Both requested Academy 1 at the end of a 121.5 s scene. | 2,184 of 2,256 views passed after the zoom fix. The largest position difference was 1.632 units. |
| Hoth III finale, site 33 | Both clients won the Alora fight and requested Academy 3. All 313 views passed over 17.1 s. | One of the 557 samples in the preceding scene missed a limit. |
| Vjun II finale, site 72 | All four reflectors were approached in the same order. Both games reached Vjun III from the last reflector. All 19 commands, five voices and three animation assignments matched over 27.45 s. | 505 of 508 views passed. NicJK lost health on earlier ledges. |
| Tanaab second crane, site 88 | All 68 views passed. Six commands, 3.7 s in each client. | The third switch needs the mutant rancor in the capture area. |
| Academy 5 intro, site 1 | All 37 commands, 14 voices and 15 animation assignments matched. Both requested the saber menu. | NicJK finished 300 ms earlier. The peak lens difference was 0.077 degrees. |
| Taspir II confrontation, site 102 | All 73 commands, 19 voices and 21 animation assignments matched. 1,668 of 1,670 views passed. | The player lost the later Alora fight in both engines. |

## Engine changes

The game now shares the stock Academy map list with the campaign selector. Fresh Academy `devmap` sessions initialize all 16 single-player Force ranks using OpenJK's `WP_InitForcePowers` values and clear the two team powers. The previous multiplayer setup could pull several Vjun II reflectors together. Checkpoints and transitions retain their saved ranks, and ordinary mission selection keeps its configured loadout until the scripts assign powers. The multiplayer minimum for Force Jump no longer overrides the opening script on Academy maps. In both clients the Yavin script zeroed the first 13 ranks and set offense, defense and throw to one. Academy 5 raised the neutral and saber ranks to three.

An instant lens command on the final tick of an active zoom now leaves the outstanding target in place for that frame. OpenJK did this in the Yavin finale when the 80 degree cut arrived 2,350 ms into a 2,400 ms zoom. The recorded field of view stayed at 60 degrees. The maximum difference fell from 20 degrees to 0.024 degrees. The later Academy 5 cut still switches to 50 degrees.

## Racto crash

A NicJK replay of `t2_rogue` stopped at game time 49,600 ms after the second cutscene. Matching the captured stack with a Release linker map and compiler source listing located the failed rank read in `ST_Commander`. An entity can remain in the squad after its NPC data has gone away. The old election could select its first entry before checking whether that entry still had NPC data.

Freeing an entity now detaches it from the squad before the slot is recycled. Squad refresh, commander selection and the stormtrooper AI validate live membership. Removing a stale entry cannot detach the replacement from a different group. The [replay log](NicJK-JA-Racto-Squad.csv) keeps the original failure, a baseline repeat and five runs of the fix. All five updated runs reached droid combat with both camera stops recorded. Three used the per-model animation configuration and two the stock humanoid overlay. Four ended in player deaths. The fifth reached the end of the input route with the player alive and the droids still active. The intermittent crash did not recur in those runs.

## Regression checks

The source tests `test-campaign-force.cjs`, `test-campaign-zoom.cjs`, `test-campaign-squad.cjs` and `test-unarmed.cjs` take a checkout root and a fresh C++ output path. The Force test also accepts an OpenJK checkout as a third argument to check all the reference ranks. Compile with assertions enabled and run the generated test binaries. These tests exercise the production functions with minimal fixtures. The camera ledger continues to track live outcomes separately.
