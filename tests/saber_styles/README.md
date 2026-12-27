# Desann and Tavion integration checks

The game uses the single-saber preference in `sess.saberLevel`. A valid cycle records that choice when the player makes it, including during an attack. Temporary limits affect the active, base and drawn stances without replacing the saved choice. Holocron rank changes, Siege class masks and the native JK2 limit use the same validation.

## Campaign handoff

Run `python tests/saber_styles/check_campaign.py` with the same compiler environment. Academy single-hilt loadouts cycle the learned Fast, Medium and Strong styles. A pending switch is checked against the current hilt before it takes effect. The saved multiplayer preference stays separate. The test exercises immediate and queued changes, cancellation, a changed hilt, ROTS, dual and staff.

## Campaign and Force power equipment

Run `python tests/saber_styles/check_hilts.py` from the repository root with a C compiler on the path. The test compiles the client’s actual weapon cleanup and hilt visibility code. It covers two separate owners, temporarily hidden sabers during a cast, hilt restoration, a genuine equipment change, and unarmed NPCs in and out of campaign cutscenes.

## Standalone restore test

From the repository root, run `python tests/saber_styles/check_restore.py` with a C compiler on the path. On Windows, use a Visual Studio developer shell. Set `CC` to an executable path to choose a compiler.

The test builds the game's clamp, hilt validation, single-saber rules and restore functions in a temporary directory. A separate bitmask calculation checks 2,523,136 combinations of rank, preferred style, hilt bans, server settings, class masks and combat system. The test also checks pending changes, staff and dual configurations, forced stances, race exemptions, all three Tribes classes, rank loss and a return to the saved preference. When ROTS is present, the test changes JA rules during a ROTS fight and checks the stance on return to JA. It does not exercise the engine, networking or combat.

## Transition, timing and gravity checks

Run `python tests/saber_styles/check_motion.py` from the same directory. It compiles the actual transition and hold functions with the current move data. It checks all seven starts, all 49 ordered cut pairs and all 56 deflection-to-cut pairs. A stub models the open chain and the capped repeat. The timing cases vary frame count, positive and negative frame intervals, playback speed, and the hold-less flag. A separate check compiles the game's slow-fall decision with a small movement fixture. It covers the seven saber styles, grounded and airborne states, stock wall runs, incompatible modes, equipment limits, vehicle use, landing after an animation change, monster grabs, airborne kicks and NPC slots. These tests do not simulate a full movement step, network prediction or combat.

Pass `--openjk <source-directory>` to also compare the 162 shared JA move definitions and the 8 by 8 transition table against a local OpenJK SP checkout. The comparison allows the two existing tighter vehicle blocks. It skips the extra Yoda move and branch-specific extensions after the JA reflection moves.

## Animation power comparison

Run `python tests/saber_styles/check_power.py --openjk <source-directory>` with a trusted local OpenJK tree. The test compiles both power functions, checks Desann and Tavion with both blade-hit settings at every millisecond of each clip, and includes alternate moves available through hilt overrides. It uses both NicJK humanoid timing tables. It checks power and window boundaries separately from trace geometry, hit points or the choice of which move to start.

## Build the HUD add-on

On Windows, run the following command from a PowerShell prompt in the repository root. Supply the path to your copy of the original game archive.

```powershell
.\tools\saber_styles\Build-StyleHud.ps1 -Assets1 '<GameData>\base\assets1.pk3' -OutputFile '.\zz_nicjk_styles.pk3'
```

The script uses the two stock saber icons, this checkout's NicJK art and its shader definitions. It leaves the source files untouched and requires a new output file. Place the resulting PK3 in the test mod directory beside the normal NicJK assets. Use the same client, game and cgame revision. Rebuild the add-on if those shader files change.

## In-game checks

1. On a private JA server with a compatible single saber, use `saberAttackCycle` to select Desann. Perform a cut, die and respawn ten times. Check the stance, first cut and purple Medium-derived icon each time. Repeat with Tavion and the cyan Fast-derived icon. Try `cg_hudFiles` values 0 through 4. The simple HUD uses colored names.
2. Repeat on the hybrid JA/JK2 profile and a listen server. Test manual blocking where the server enables it. Compare another player's view during the cuts.
3. Switch during a swing and die before it finishes. The newly requested style should be ready after the normal spawn draw. Repeat with each of the three original single styles as the destination.
4. Equip dual sabers, a staff and a hilt that forbids the saved stance. Confirm that restrictions apply. Reequip the compatible hilt and check that the saved choice returns. Native JK2 keeps three ordinary styles.
5. Check the stock Strong jump attack before and after the change. Desann's forward jump slash and Tavion's two flip finishes must not change its takeoff. On level ground, check that Desann and Tavion have half gravity during their aerial specials. Medium and Strong retain ordinary gravity. Disable cartwheels and check that airborne left and right attacks retain their usual cut directions.
6. Test a bot configured through the existing bot definition or personality. Use the optional `saberstyle` key in a bot definition for an explicit starting preference. Verify the bot can choose another legal style and retain that decision through death.

The public integration keeps the branch's existing optional general SP attack controls and independent ROTS dispatch. It does not add a preference CVar or change the player-state layout.

## Conditional kicks and model scale

Use a compatible single hilt with `throwable 0` and kicks enabled. With alternate attack available, check forward, backward and both side kicks on the ground and in the air. Release the key between kicks. Holding it from idle should start just one kick. Repeat with `noKicks 1` and with a normal throwable hilt to check that neither enables this route. Keep the active server's manual guard binding.

On a scaled player, compare the attachment at the hand and the end of the held blade with the rendered blade at rest and during a cut. Repeat with a 100% model. Check a normal style and the separately simulated thrown saber as controls.
