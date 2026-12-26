# Desann and Tavion integration checks

The game uses the single-saber preference in `sess.saberLevel`. A valid cycle records that choice when the player makes it, including during an attack. Temporary limits affect the active, base and drawn stances without replacing the saved choice. Holocron rank changes, Siege class masks and the native JK2 limit use the same validation.

## Standalone restore test

From the repository root, run `python tests/saber_styles/check_restore.py` with a C compiler on the path. On Windows, use a Visual Studio developer shell. Set `CC` to an executable path to choose a compiler.

The test builds the game's clamp, hilt validation, single-saber rules and restore functions in a temporary directory. A separate bitmask calculation checks 2,523,136 combinations of rank, preferred style, hilt bans, server settings, class masks and combat system. The test also checks pending changes, staff and dual configurations and a return to the saved preference. It does not exercise the engine, networking or combat.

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
5. Check the stock Strong jump attack before and after the change. Desann's forward jump slash and Tavion's two flip finishes must not change its takeoff.
6. Test a bot configured through the existing bot definition or personality. Use the optional `saberstyle` key in a bot definition for an explicit starting preference. Verify the bot can choose another legal style and retain that decision through death.

The public integration keeps the branch's existing optional general SP attack controls and independent ROTS dispatch. It does not add a preference CVar or change the player-state layout.
