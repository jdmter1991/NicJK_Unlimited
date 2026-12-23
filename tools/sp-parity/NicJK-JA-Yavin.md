# Jedi Academy mission routes and the Yavin handoffs

23 December 2026

**Both clients reached the mission-selection request after Yavin II.** Each run used one visible client, a fresh Yavin I (part B) start, the stock humanoid overlay, a male player profile, one Sidious HD saber and skill 0. The driver took normal damage. It used the real triggers and combat inputs without skipping the nine cutscenes.

| Stage | OpenJK SP | NicJK | Check |
| --- | ---: | ---: | --- |
| Yavin I, part B | 100 HP | 78 HP | Both loaded Academy I |
| Academy I | 100 HP | 100 HP | Both loaded Yavin II |
| Yavin II | 100 HP | 100 HP | Both requested `+ingameGotoTier` |

The [transition record](NicJK-JA-Yavin-Transitions.csv) checks the source map's exit, the destination's load in the same process, the profile, the difficulty and the game clocks. The first map has no incoming transition. The last event is a menu request. Menu navigation and the next mission still need their own checks. The route teleports to campaign triggers and uses combat inputs, so it leaves normal traversal, puzzle solving and co-op progression to separate tests.

## Gameplay changes

- The Academy saber droid can hurt the player during the striking part of each of its four attack animations. The timing test compared 294,735 states with the local OpenJK SP reference. The live droid trace recorded 48 inactive samples, six at attack power 1 and six at power 2. A previous attempt ended at the droid.
- Academy saber hits use the SP limits for the attacker, victim and difficulty. The cheat-protected `g_saberDamageCapping` defaults to 1. Disabling it or enabling realistic saber combat bypasses Academy capping. Multiplayer and the existing Outcast rules retain their own paths.
- Timed Academy camera movement now accounts for the SP client's interpolation delay. The midpoint is 6 ms after the preceding 50 ms tick. This applies to ongoing timed motion. The initial camera command, skips and gameplay keep their own clocks.

## Camera results

The [34-map audit](NicJK-JA-Camera-Progress.csv) includes **94 of 115** scripted camera starts with a completed pair and matching camera instruction order at least once. **23** passed the full timing and view limits at least once. **15** passed consistently across the recorded comparisons. The audit retains earlier failed attempts and uses individual ICARUS sites, including alternate paths. These counts do not measure a percentage of the campaign completed.

The [camera comparisons](NicJK-JA-Yavin-Cameras.csv) include the nine Yavin sequence pairs, four Vjun II sites, one Rift ending and two additional Academy timing checks. Only the Yavin II ending passed every check in the linked run. The training event took 800 ms longer in NicJK. The Academy I introduction ended 450 ms early and had two fewer background animation assignments.

The Rift ending had all nine commands in order and the same 12,500 ms duration. The camera change raised the sample count within tolerance from 61 to 236 of 244. The largest remaining difference was 10.808 world units at a motion boundary. Vjun II site 75 improved from 484 to 501 of 505. Academy III still finished 650 ms early and fell from 1,353 to 1,322 samples within tolerance out of 1,442 in the additional comparison. Dialogue timing remains under investigation.

The [separate Vjun I control-room skip](NicJK-JA-Control-Skip.csv) used the model configuration. Both runs took the skip input at 3,000 ms, dispatched the alternate script in the same tick and returned with a saber. Camera commands, voice order and animation assignments matched. NicJK sent the client voice-stop event. It returned 650 ms earlier than SP. This alternate path stays separate from ordinary camera coverage.

## Running a linked check

From the parity runner directory, set the game and build paths to local installations. Use a fresh tag for each linked run. Supply a working directory with space for extracted test data and isolated builds.

```powershell
.\Run-SpeedCampaign.ps1 -WorkRoot $workRoot -GameData $gameData `
  -SPSource $spSource -OpenJK $spBin -NicSource $nicSource -NicBuild $nicBuild `
  -Bench $sharedLock -Tag yavin-linked -Engine both -Speed 5 -Skill 0 `
  -Maps 'yavin1b,academy1,yavin2' -Stock -TeleportTriggers -MissionRoute -FollowTransitions
```

The optional `-MissionRoute` switch checks entity IDs, classes, locations and targets against the installed maps. It adds encounter inputs on 11 campaign maps. `-FollowTransitions` follows a specified series of distinct maps using the game's own level changes. The runner records a death, failed load or missing exit as a failure to complete that route. It does not start the next map manually to fill the gap. The `report/transitions.json` file records each handoff separately.

The accelerated SP replay client skips SDL joystick enumeration when joystick support is disabled. This avoids a startup failure seen before the first frame. The audio and input adjustments apply only to the isolated replay executable. Enabled joysticks keep the original input path.

## Regression checks

The JS checks cover mission-route validation, linked success and failures, trigger pairing, speed reports and skip handling. Run `test-mission-route.cjs` with the directory containing the extracted plans. Run `test-campaign-chain.cjs`, `test-speed.cjs`, `test-triggers.cjs` and `test-skips.cjs` with Node. The native source tests `test-campaign-droid.cjs`, `test-campaign-saber.cjs` and `test-blend.cjs` generate C++ checks. Their file headers list the required arguments. Compile and run them with assertions enabled.

Game files, custom models, local recordings and raw traces are excluded from the public source package.
