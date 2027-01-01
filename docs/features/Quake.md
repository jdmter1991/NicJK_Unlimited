# Optional Quake campaign

NicJK starts in Jedi Academy mode. Quake requires both a converted map with a `q1_` name and an explicit `g_quakeSession` of `solo`, `coop`, `dm` or `tdm`. Other maps continue to use normal JA rules.

## Play locally

1. Use MapForge with your own game files to generate compatible campaign packs. Keep the converted maps, model and sound banks, navigation data and game logic together in your local `nicjk` folder. This repository does not supply game content.
2. Open the console while disconnected and enter `quake_listCampaigns` or `quake_listMaps`. If nothing appears, check the installed packs.
3. Enter `quake_menu` and choose a campaign. Select Jedi Academy rules for the saber and Force powers. Classic and Hybrid rules are also available.
4. To host co-op, choose the seat count and companion fill in the menu. Each player needs matching local packs.

To disable the session, enter `set g_quakeSession off` before loading a new map. Keep saves and profiles local. The loopback test driver is disabled in standard builds.
