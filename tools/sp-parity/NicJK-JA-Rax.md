# Jedi Academy • Rax encounters and campaign combat

23 December 2026

**88 of 115** scripted camera sequences across 34 maps have now matched their camera commands through an observed ending. The [campaign ledger](NicJK-JA-Camera-Progress.csv) has 19 sequences within limits at least once and 16 consistently within limits. The ledger contains 149,370 paired view samples. It preserves failed attempts and uses the same camera tolerances as the preceding review.

## T2_Dpred

All nine ordinary camera sequences on this map have now matched at least once. The tenth is the [separate intro skip](NicJK-Empty-Skips.csv). Three scene starts were newly reached in this work.

| Scene | Both engines | View comparison |
| --- | --- | --- |
| [Retreat by approaching the door](NicJK-Rax-Normal.csv) | Six commands, 6,400 ms | All 122 samples passed on normal. Some other runs exceeded the limits. |
| [Retreat after blaster damage](NicJK-Rax-Fight.csv) | Six commands, 6,400 ms | All positions and rotations matched. One of 121 samples differed by 0.236 degrees in field of view. |
| [Rax’s defeat with stock humanoid animations](NicJK-Rax-Finale-Stock.csv) | Seven camera commands, one voice cue and two animation assignments, 13,100 ms | All 248 views were identical. |
| [Rax’s defeat with the model’s own animations](NicJK-Rax-Finale.csv) | Same sequence and timing | All 249 views were identical. |

The two finale pairs ended at `+ingameMissionSelect` with 100 health on both sides. A matching exit request verifies the handoff target. The mission menu itself needs a separate interaction check. The visible clients used the male nicsithsidious_vanilla profile with saber_sidious_hd when equipped. Inputs pick up the blaster and ammunition, move through map triggers and fire using normal controls. These are accelerated encounter tests. Uninterrupted playthroughs are still outstanding.

## Changes and evidence

* The [baseline](NicJK-Rax-Shots.csv) logged two scripted concussion shots 100 ms apart with 75 direct damage in NicJK. OpenJK logged one shot with 15 direct damage on easy. The campaign now uses the NPC accuracy cone, projectile settings and shot spacing from OpenJK. [Live projectile measurements](NicJK-Rax-Skill.csv) matched one scripted shot, speed 3,000, splash damage 50, radius 300 and direct damage 15, 30 and 50 on easy, normal and hard. The alternate beam settings have compiled test coverage only.
* The campaign player’s shields absorb a full hit above half capacity, then absorb 40 percent rounded up, with SP’s one-point exception. Blaster impacts use the model hit surface and apply the location multiplier after shields. Concussion blasts no longer receive a headshot bonus. The [normal](NicJK-Rax-Normal.csv) and [hard](NicJK-Rax-Hard.csv) retreat tests still ended in NicJK player deaths under stormtrooper fire after camera disable. OpenJK survived those routes. Enemy acquisition and hit distributions need further work.
* The [original ambush camera](NicJK-Rax-Retreat.csv) jumped when an unwrapped pitch near −363 degrees returned to a positive angle near 356 degrees. Campaign cameras now reduce the full delta before interpolating between snapshots. The [stock repeat](NicJK-Rax-Pan.csv) peaked at 0.02 degrees of pitch error at site 39, with 1.665 game units of position error still under review. Camera shake, movement timing and the other shots in the encounter remain separate checks.

## Reproduction

In the parity tools directory, pass `-TeleportTriggers -Maps t2_dpred -RaxRoute finale` to `Run-SpeedCampaign.ps1` with the normal build paths and a fresh tag. Choose `fight` or `retreat` for the two alternatives. Use `-Stock` for stock humanoid animations. The route generator checks the local map entities and keeps the original script inventory. The combat diagnostics are confined to the replay builds.

The compiled tests `test-campaign-pan.cjs`, `test-campaign-rifle.cjs` and `test-campaign-armor.cjs` each take a source checkout and an unused output .cpp path. Compile and run with assertions enabled. The trigger, escort, intro-skip and zoom-stop regression tests also passed.
