# NicJK campaign checks · 22 December 2026

## Jedi Academy

OpenJK SP routes distant moves via the navigation graph. In T1_Sour, NicJK let the second player double cut across open ground. For grounded cinematic NPCs walking to scripted points at least 500 units away, NicJK now tries a waypoint route first. If routing fails, a clear direct path remains available.

| T1_Sour player double 2 | End position error in game units | Travel measured by the comparison tool |
| --- | ---: | ---: |
| Recorded OpenJK SP | 0 | 478.46 |
| Previous NicJK stock | 213.92 | 624.17 |
| Previous NicJK configured MD | 220.47 | 631.87 |
| Rebuilt NicJK stock | 35.06 | 472.19 |
| Rebuilt NicJK configured MD | 36.83 | 470.27 |

Both visible runs completed two camera intervals and one targeted trigger. The remaining distance matters. These samples cover the opening and one trigger, with no claim of full mission or frame parity. The log still flags missing scripts/falcon_obj.IBI. No matching file was found in the mounted archives.

A standalone stock Academy5 run passed the 15 animation and 21 look-target cue checks and reached the saber menu. Luke, the player and Kyle matched opening facing to the displayed precision. First measured poses were 75 ms later in NicJK. Kyle stayed seated with zero root travel and 26.80 units of hand travel against 26.47 in SP. Luke and the player both walked out. The earlier chained run mixed map-relative render times with cumulative script timestamps, so it was excluded from the pose comparison.

## Jedi Outcast

Valley dropped the client when PLAY_ROFF copied a yaw of −165 into the movement direction field. Saved loop transforms now live on the server entity. The 0–7 validation remains intact. Rebuild all game objects together after the entity layout change.

The stock and configured MD runs each recorded the selected male nicsithsidious_vanilla/default double with saber_sidious_hd, three spin_bob commands, the force fountain stop animation command and the scripted exit to yavin_temple. Both had two camera starts and transitioned directly to the next map without a camera disable. This tests script progress. Rotation on screen and exact timing still need independent JO reference footage.

| Additional stock checks | Observed outcome |
| --- | --- |
| Artus Detention | Camera released at 9.45 seconds. The stationary player first lost health after release and died around 25 seconds. |
| Artus Topside | Opening camera started and stopped. |
| Yavin Temple | Reached gameplay with no opening camera detected. |
| Yavin Trial | Reached gameplay with no opening camera detected. Entity t26 references yavin_trial/floatdown. The mounted archives contain floatup and floater, with no matching floatdown script. |

## Repeating the checks

Use visible 5× Normal runs with 50 ms server steps and the selected male character and hilt. Keep the two animation profiles in separate run folders. Use double-scan.cjs with double-roles.json, an output directory, the OpenJK SP run directory and the NicJK run directory. Pass the resulting CSV and the Valley run directory to test-cinematic-paths.cjs. Its thresholds catch the previous large shortcut. They allow residual position differences. For Academy5, start a fresh client so the scripted cue and render timestamps share a clock.
