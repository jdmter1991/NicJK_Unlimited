# Academy skip paths, zoom endpoints and explosion shake

23 December 2026

## Skip timing

The NicJK server previously multiplied its 25 ms tick by the cinematic timescale. At 100×, the next script update could jump 2,500 ms. During a campaign skip, the server now uses 50 ms simulation steps. The existing time scaling still advances elapsed time. The ordinary server and hibernation paths are unchanged. Rebuild the executable for this fix and the cgame DLL for the camera change.

Trigger replays pressed Use once during the opening. The table shows simulated milliseconds from the button to the alternate camera, followed by the time from camera enable to disable. These are game clock measurements and do not measure how long a viewer waited.

| Map and site | Original NicJK | Updated NicJK | OpenJK SP |
| --- | ---: | ---: | ---: |
| t1_rail 22 | 2500 + 0 | 50 + 0 | 50 + 0 |
| t1_sour 27 | 2500 + 0 | 50 + 0 | 50 + 0 |
| t2_dpred 46 | 0 + 0 | 0 + 0 | 0 + 0 |
| taspir2 103 | 5000 + 10000 | 150 + 5150 | 150 + 5150 |
| taspir2 104 | 5000 + 10000 | 150 + 5150 | 150 + 5150 |

All five paired skips matched the camera commands, voice order and animation assignments through camera disable. Both clients returned control. Early Taspir II previously differed on voice and animation commands. Its native-speed repeat also passed with NicJK's model-specific animation configuration. The player was male nicsithsidious_vanilla with saber_sidious_hd throughout. The accelerated skip runs used the stock humanoid overlay.

On t2_dpred the script sets the player weapon to NONE. NicJK reports NONE just after the camera ends, then selects MELEE. OpenJK remains on NONE. This needs an inventory and input check. A transition pass does not certify subsequent gameplay.

## Vjun III

The old comparison drew a straight line between two SP samples spanning a completed zoom. At 86,250 ms in the accelerated outro it reported 60.404° although the recorded SP zoom had already reached 60°. The checker now uses an endpoint only when the explicit starting value and duration, SP client clock, and observed samples agree. It keeps the original measured frames, sample grid, gap limit and tolerances. The archived accelerated run before the shake change passed 1,797 of 1,797 views with this correction.

At native speed both engines triggered academy5. The intro passed 1,197 of 1,197 views. The outro passed 1,638 of 1,658 comparable samples. Another 140 of 1,798 eligible samples lacked close enough frames to compare. Three differences occurred during the explosion and 17 during the scepter zoom. The SP zoom began 62 ms ahead of its command timestamp, compared with NicJK's 50 ms. The camera commands and overall outro duration matched. This native run preceded the shake fix.

NicJK used to apply local effect shake after building the script camera axes and frustum. The campaign camera now applies one shake before building those axes, taking the latest local effect or scripted shake. The instrumented saber explosion produced six shake updates over a 346 ms effect. Its accelerated outro had 1,791 of 1,797 views within limits. Random shake offsets and zoom timing remain under review. The final combined build with the custom model configuration reached academy5 and passed 1,206 of 1,206 intro views and 1,792 of 1,796 outro views. The four remaining differences were angular. The accelerated run cannot resolve the native-speed zoom difference.

These encounter checks used invulnerability and trigger relocation. The native SP probe advanced past the initial Reborn after a timeout with 1 HP last observed. The updated runner flags such timeouts. Neither protected combat nor intro skips count toward the normal 85/115 matched sequence ledger.

## Repeat the checks

Use a fresh tag with Run-SpeedCampaign.ps1 and -TeleportTriggers -Engine both -Stock -Skill 0 -Speed 5. Set NICJK_QA_INTRO_SKIP to early for the map list t1_rail,t1_sour,t2_dpred,taspir2 or late for taspir2 alone. Clear the variable after testing. Keep NICJK_QA_PROTECT unset for skip runs. For a real-time test use -Speed 1. Omit -Stock for the model configuration. Run compare-skips.cjs with a fresh CSV path followed by paired capture folders. Separate reference and test folders may be given as a single quoted argument with a vertical bar between their paths.

The speed, camera, trigger, zoom endpoint and skip checker tests passed, including negative cases. The compiled timing checks cover the actual frame selection and shake code with stubbed engine state. The visible game tests used instrumented builds outside Steam.
