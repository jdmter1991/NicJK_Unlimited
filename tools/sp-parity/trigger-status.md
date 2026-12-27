# NicJK campaign trigger audit

The paired sweep loaded all 34 campaign maps in both clients. Teleports test whether the original map logic can start a scene. Mission completion is tracked separately.

## Results

| Measure | First pass | With focused retries |
| --- | ---: | ---: |
| Floor or vehicle landings in both clients | 54 / 76 | 83 / 85 |
| Distinct script starts in OpenJK SP | 57 | 77 |
| Distinct script starts in NicJK | 53 | 77 |
| Same start in both clients on at least one paired attempt | 53 | 77 |
| Reached an ending in both clients at least once | 50 | 76 |
| Camera sequence matched at least once | 50 | 76 |
| Matched all recorded camera sequences | 50 | 69 |
| Within all measured limits at least once | 13 | 16 |
| Consistently within all measured limits | 13 | 16 |

The inventory has 115 exact camera ENABLE instructions. A scene can have several starts. 38 had no paired start. 39 still lack a matching completed camera sequence. 56,092 paired view samples were compared. No credit was added for an empty comparison, a landing by itself or a separate controlled opening.

The first route had 76 potential trigger sites. Later routes added nine prerequisite stops and changed their order where needed. A completed clip can be followed by player death or a different outcome later in the map. A retry never overwrites an earlier failure. The detailed table counts a matching sequence if it happened at least once in a single paired attempt. The interactive report also marks inconsistent repeats.

Destinations without normal floor or vehicle landings on both sides — t2_rogue #109, taspir2 #756. These stay on the normal retry list even when the air drop reaches the camera.

## Findings

- Both clients visited all 85 locations. Two required the optional airborne probe. Both started the Racto camera on T2_Rogue and the third Alora taunt on Taspir 2. Camera commands matched with timing drift of 0 ms and 300 ms respectively. The 114 main map attempts recorded no unexpected client exits or load timeouts. Player deaths and script stalls are listed separately in attempts.csv.
- The Yavin 2 remote-room location and droid spawn were needed before the training camera. Both clients reached the tier menu on the new route. All 67 outro camera commands matched within 50 ms. The droid sequence differed by up to 250 ms.
- The T2_Dpred retry reached the four starts that followed an early NicJK death on the original route. All four had matching commands within 50 ms.
- T2_Wedge expects beacon order 1, 4, 5, 2, 3, 6. Both clients played all six camera stages in that order. Repositioning the occupied speeder kept the T2_Trip player from snapping back to the original location.
- Academy 5 reached the next menu. The 37 camera commands, 14 voice cues and 15 animation requests matched in sequence per actor. The fade started 300 ms sooner in the accelerated NicJK run. Compare Luke, Kyle and the player at normal speed for head, floor and prop checks.
- The Taspir 2 Rosh confrontation reached camera release in both engines with 73 matching camera commands, 19 voice cues and 21 animation requests. Maximum camera timing drift was 50 ms. Dialogue choices and endings remain separate coverage.
- Vjun 3 still needs the last door unlocked during play. The activation chain requires a Reborn kill. The boss introduction and twin sequence remain unverified in this route.
- The initial T2_Rancor escape stalled in both clients. A shorter replay used switches 197 and 198 followed immediately by trigger 680. SP reported all four named jail 1 prisoners at camera entry. NicJK reported none of those four names and warned that all four ICARUS targets were invalid. Its escape camera started and stalled. Shortening the delay did not fix it. The next check is the NPC spawn and naming path for spec1_script.
- Landing inside the Hoth 3 comm-center volume recovered the scene in both clients. The camera timing drift reached 150 ms. The Vjun 2 compactor sequence matched within 50 ms. The T1_Sour Chewbacca scene and T2_Trip ending had animation-request differences despite matching camera timing.

## Hoth 2 timing experiment

The separate local timing patch lets the first timed blend of a mid-map camera use the preceding 50 ms frame after the join window. It does not change trigger activation or the campaign installations. The initial diagonal approach missed the NicJK switch. Repeating the test with a direct approach brought the maximum door-camera FOV error from 0.187° to 0.026°, with 56 of 56 samples within tolerance instead of 2. The opening also varied across runs, dropping from 758 to 596 of 781 views in range on the repeat. This needs a matched normal-speed regression test before adoption. The experimental observations are excluded from all totals above. The evidence folder hoth2-timing contains the trial patch, measurements and build hashes.

## Scope and reproducibility

Both visible clients ran one at a time with the male nicsithsidious_vanilla/default profile and a single saber_sidious_hd. The stock comparison used a temporary humanoid overlay. Original model archives, saber stances and jump configuration were preserved. The profile was checked from console output. A selected hilt does not guarantee its visibility or absence during a scene.

The requested speed was 6× at fixed 50 ms steps with timescale 1. Actual speed depended on workload. Fast SP used the simulated silent audio clock and a diagnostic fix for missing warning arguments. This run measures script requests, timing, and rendered camera samples. Review real audio, facial animation, skeletal poses, ground contacts, props, cuts and branch decisions separately at normal speed.

Camera matches require the same approach, actor names, commands, arguments and end type. An ending is a DISABLE, an identified handoff or a confirmed level change. A script can issue commands outside this interval. Limits are 100 ms of camera, voice or duration drift, 1 unit of position and 0.15° of pitch, yaw, roll or field of view. Views are compared every 50 ms starting at 250 ms with at least 90% of eligible samples. Near-cut frames within 150 ms are retained separately. The thresholds are diagnostic choices.

The earlier controlled camera fixture rendered 115 starts, including transitions. The short fixture can run without satisfying normal level prerequisites. The ordinary gameplay tests separately confirmed 9 of 34 exits, leaving 25 playable routes open. No teleport run counts toward that figure.

The baseline used the first 76 destinations. The telefollow and telelast tags record route corrections, including an occupied-vehicle probe, a revised order and interior approaches. Telecells adds named-actor logging for the prisoner comparison. Teledrop uses the optional airborne fallback on the remaining two volumes. Only the later tags include actor snapshots. The runner includes these refinements for future runs. The first-pass folder retains the original results.

## Map ledger

Destinations include the prerequisite steps. The numbered open starts correspond to the IDs in sites.csv. SP and NicJK count distinct starts in each engine. A value of 0 / 0 means the map has no planned physical stop.

| Map | Destinations in both | Sites | SP | NicJK | Both | Camera matched once | Missing match IDs |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | --- |
| yavin1 | 0 / 0 | 2 | 2 | 2 | 2 | 2 | — |
| yavin1b | 2 / 2 | 5 | 3 | 3 | 3 | 3 | 8, 9 |
| academy1 | 0 / 0 | 1 | 1 | 1 | 1 | 1 | — |
| yavin2 | 6 / 6 | 4 | 3 | 3 | 3 | 3 | 13 |
| academy2 | 0 / 0 | 1 | 1 | 1 | 1 | 1 | — |
| t1_fatal | 0 / 0 | 1 | 1 | 1 | 1 | 1 | — |
| t1_danger | 0 / 0 | 1 | 1 | 1 | 1 | 1 | — |
| t1_inter | 0 / 0 | 1 | 1 | 1 | 1 | 1 | — |
| t1_rail | 1 / 1 | 3 | 2 | 2 | 2 | 2 | 22 |
| t1_sour | 4 / 4 | 5 | 2 | 2 | 2 | 2 | 25, 26, 27 |
| t1_surprise | 2 / 2 | 3 | 2 | 2 | 2 | 2 | 30 |
| hoth2 | 1 / 1 | 2 | 2 | 2 | 2 | 2 | — |
| hoth3 | 4 / 4 | 3 | 2 | 2 | 2 | 2 | 33 |
| academy3 | 0 / 0 | 1 | 1 | 1 | 1 | 1 | — |
| t2_dpred | 7 / 7 | 10 | 6 | 6 | 6 | 6 | 38, 40, 44, 46 |
| t2_rancor | 5 / 5 | 6 | 6 | 6 | 6 | 5 | 48 |
| t2_rogue | 0 / 1 | 3 | 2 | 2 | 2 | 2 | 54 |
| t2_trip | 3 / 3 | 3 | 3 | 3 | 3 | 3 | — |
| t2_wedge | 6 / 6 | 7 | 7 | 7 | 7 | 7 | — |
| vjun1 | 2 / 2 | 5 | 4 | 4 | 4 | 4 | 70 |
| vjun2 | 2 / 2 | 5 | 2 | 2 | 2 | 2 | 71, 72, 73 |
| vjun3 | 3 / 3 | 2 | 0 | 0 | 0 | 0 | 3, 4 |
| academy4 | 0 / 0 | 1 | 1 | 1 | 1 | 1 | — |
| t3_bounty | 1 / 1 | 2 | 1 | 1 | 1 | 1 | 78 |
| t3_byss | 0 / 0 | 1 | 1 | 1 | 1 | 1 | — |
| t3_hevil | 10 / 10 | 4 | 4 | 4 | 4 | 4 | — |
| t3_rift | 7 / 7 | 1 | 0 | 0 | 0 | 0 | 84 |
| t3_stamp | 3 / 3 | 5 | 3 | 3 | 3 | 3 | 88, 89 |
| taspir1 | 3 / 3 | 3 | 3 | 3 | 3 | 3 | — |
| taspir2 | 7 / 8 | 12 | 6 | 6 | 6 | 6 | 96, 97, 98, 99, 103, 104 |
| academy5 | 0 / 0 | 1 | 1 | 1 | 1 | 1 | — |
| academy6 | 0 / 0 | 1 | 1 | 1 | 1 | 1 | — |
| kor1 | 2 / 2 | 3 | 1 | 1 | 1 | 1 | 106, 107 |
| kor2 | 2 / 2 | 7 | 1 | 1 | 1 | 1 | 109, 110, 112, 113, 114, 115 |

## Run the tool

Extract the speedrun runner and open TRIGGERS.md. The following PowerShell command selects both clients and all campaign maps using the local development builds.

~~~powershell
.\Run-SpeedCampaign.ps1 -WorkRoot ".\local-campaign" -Tag campaign -TeleportTriggers -Stock -FixSPWarning -Maps all -Speed 6
~~~
