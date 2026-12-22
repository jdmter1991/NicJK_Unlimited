# Academy combat trigger replay

22 December 2026 · NicJK debug and OpenJK SP

## T1_Sour

The visible clients ran at requested 5× speed with 50 ms steps and difficulty 1. Both NicJK runs used male `nicsithsidious_vanilla/default`, single `saber_sidious_hd` and japro-assets. One used stock humanoid animations and the other used the configured MD overrides. Both were compared to the same OpenJK recording.

The runner visits map triggers, approaches live enemies on traced ground and fights with player inputs. It waits for the delayed ambush after the first group dies. The map handles damage, death targets and camera starts. This tests the trigger chains with travel shortcuts. It does not establish an uninterrupted campaign playthrough.

| Scene | SP duration | NicJK stock | NicJK MD | Remaining difference |
|---|---:|---:|---:|---|
| Intro | 92.60 s | 92.30 s | 92.30 s | Dialogue, camera timing and framing |
| Midgame | 31.25 s | 31.25 s | 31.25 s | Framing |
| Locked door | 11.20 s | 11.20 s | 11.20 s | Chewbacca's concurrent crouch loop |
| Ending | 55.90 s | 55.70 s | 55.75 s | Dialogue, camera timing and framing |

All four normal-route sequences matched through camera disable in both configurations and reached mission selection. The alternate intro skip remains unverified. In each locked-door comparison all 210 paired views matched, with zero measured camera and voice timing differences. The camera script itself issues no Chewbacca animation instructions. The separate actor activity remains flagged. Both engines reported a missing `scripts/falcon_obj.IBI`.

The first three lines in the ending match. Kyle's `07kyk009` starts at 18,600 ms in SP and 18,550 ms in both NicJK runs. By `07kyk012` the leads are 200 ms and 150 ms. OpenJK checks voice volume for task completion, while NicJK estimates the end using file duration and frame rounding. The timing cause still needs a controlled test.

The bundle includes `tools/sp-parity/test-counter-replay.cjs`. Pass it the focused two-comparison audit JSON and three trace directories in SP, stock NicJK and MD NicJK order. It checks sequence coverage, the locked-door samples, voice order and mission exit and prints each dialogue offset. Raw game files and client logs are excluded.

## T1_Surprise

Trigger 730 spawned the R5 unit. Approaching from the front and sending Use started the droid script. Moving the player out of the way and fighting the lower-deck guards still left the OpenJK droid at (1796, 5436, 392) after the script assigned `droid_goal1` at (2280, 5440, 392). The script waits for this waypoint before opening the door and spawning the six enemies that feed the ending counter. After 25.6 seconds with that goal, NicJK was at (1809.3, 5418.6, 392.1). Neither engine reached the waypoint. See the [R5 trace](NicJK-JA-R5-Trace.csv). The next comparison needs the droid's collision trace, active goal and movement commands, plus a check for prerequisites skipped by the route.

An earlier OpenJK launch exited during startup with code -1073741816. The retry loaded the map. The failed launch and its unpaired retry are excluded from the ledger. The stock and MD comparisons use the existing SP trace and are kept separate from the cumulative stock route counts.
