# Jedi Academy campaign checks

This branch is in progress. A matching list of camera commands alone does not establish that the scene looks or sounds the same.

## What this checkpoint covers

The JA campaign now preserves living NPCs when a sound tracker slot is reused. Scripted health changes keep their assigned performance through the end of the scene. The player double follows weapon changes unless a script has selected a weapon, including empty hands. A local solo movie holds gameplay while its playback clock continues to run.

The source checks cover these rules and the camera, combat, spawn and mission transitions below. A paired dark ending kept Rosh in `BOTH_CIN_35` and Tavion in `BOTH_CIN_26` through their scripted scenes. The light ending and the movie hold also reached credits in earlier tests. Repeat both endings after changes to actor lifetimes or sound tracking.

Across the accumulated JA tests, 107 of 115 indexed camera starts had an uninterrupted pair with matching commands. Six additional starts belong to skip paths. The final Tanaab crane scene still needs a matching uninterrupted run. The alternate Vjun2 pipe script has a named runner but no known stock activation. Only 35 starts met all measured limits at least once, with 15 meeting them in every recorded occurrence. These historical results span several builds.

The pose report records changes on the same tick as an animation request. It keeps short or absent samples unverified even if another assignment, an actor removal or the end of the camera explains the missing frame.

## Local checks

From the repository root in an x64 Visual Studio developer shell, supply a new scratch directory and the game source directory from the OpenJK SP reference checkout.

```powershell
node tools/sp-parity/run-checkpoint-checks.cjs . $Scratch cl.exe $SPGame
```

This compiles small tests using the actual game, client game and server functions. The optional fourth argument enables the SP spawn, camera shake and actor health comparisons. Leave assertions enabled. Use a separate Release build when testing the game itself.

## Visible runs

Follow [the trigger instructions](TRIGGERS.md) to prepare the runner and game files. Use the same input plan, player profile, skill, branch and time step in both engines. Run one client at a time in a fresh home directory. The configured NicJK test keeps the per-model animation file. The stock test overrides the three humanoid animation files included by the shader pack. Both require the player and saber archives installed locally.

For the final missions, pass `-Maps 'academy6,taspir1,taspir2,kor1,kor2' -TeleportTriggers -FollowTransitions` to `Run-SpeedCampaign.ps1`. The QA variable `NICJK_QA_ROSH_CHOICE` selects `dark` or the default light route. A five-map run must validate the arrivals, branch-specific cameras, credit handoff and client exit. A clean process exit during the duel fails this check.

Use separate folders for the SP and NicJK recordings. The destination folders for pairing and reporting must be new.

```powershell
node tools/sp-parity/pair-campaign.cjs $SPRun $NicRun $PairedRun
node tools/sp-parity/trigger-report.cjs $Report $PairedRun
node tools/sp-parity/check-endings.cjs $EndingCsv $SPRun sp $NicRun nic
```

The report keeps failed and incomplete attempts. Pairing with `--partial` is for diagnosis of a shared prefix. It cannot certify an ending. A different trigger, an unobserved actor, and a missing camera sample each require follow-up. Skip inputs are checked separately from uninterrupted playback.

## What to inspect

- On Vjun II, Kyle should finish the second jump before the fade. Check the time of the fade as well as the height of the landing.
- At Taspir II, the player double should follow the selected saber style and obey explicit weapon changes. On the dark route, Rosh must retain his assigned animation after the health command.
- At Korriban II, the first boss must survive sound changes. Her later scripted pose must persist until ICARUS removes or replaces the actor.
- Movie checks must show no movement, script progress or map transition inside the local playback hold. A second human or a dedicated server must not be paused by one client.
- Camera comparisons use the original time bases. Keep the rendered view and the pre-shake measurement separate. The optional `compare-base-views.cjs` diagnostic requires two recordings with the extra pre-shake camera trace enabled. It cannot replace the rendered result.
