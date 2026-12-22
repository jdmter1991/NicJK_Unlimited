# Jedi Outcast and Jedi Academy in NicJK

Open **Campaigns** from the main menu or Create Server. The tabs separate 34 Academy maps from 25 Outcast maps. A dimmed mission has no accessible BSP. The map list uses the stock campaigns and English labels. It does not import miscellaneous multiplayer, bonus or custom maps. Selecting a mission starts a fresh campaign map in gametype 5. This is separate from ongoing story transitions.

The menu works from the rebuilt UI module without replacing the Steam menu archives. During the visible UI tests, a temporary instrumented UI module sent clicks through the normal menu handlers. The Academy path launched yavin1, and the Outcast path launched kejim_post. Both reported gametype 5, male and saber_sidious_hd.

## Selected character

Outcast scripts address the player as kyle. On stock Outcast maps the live script player now answers to that name and NPC_Kyle doubles use the campaign player model, skin and saber selection. Academy keeps its separate Kyle NPC. A fresh map clears the previous session's saved model, while story transitions retain it. Existing recorded dialogue and prerendered movies still depict or voice their original characters.

## In-game checks

The test tree mounted the installed Academy game and 0-assets0, 0-assets1, 0-assets2 and 0-assets5 archives. The visible clients used male nicsithsidious_vanilla/default with saber_sidious_hd. Tests used both stock and per-model MD animations for the cinematic doubles. The profile is selected through the existing character settings.

- Kejim Outpost originally stalled after the script could not resolve kyle. The corrected camera released on both profiles. Both recorded 688 samples of the selected double.
- Kejim Base loaded to gameplay in the earlier MD run. No opening camera was detected. Its later scenes remain untested.
- Artus Mine crashed after the intro when a train triggered a mover with no activator. Campaign trains now pass the train as OpenJK SP does, and the race-specific branch checks the activator before accessing its client. Both animation profiles completed the opening and ran for another 13.65 seconds of gameplay without the crash.
- The installed Artus data references scripts/artus_mine/anger_rad.IBI, which is absent. A similarly named script exists. No substitution was made without verifying the intended behavior.

The evidence package includes filtered traces, menu selections and a Node regression check. These are opening tests with no traversal goals. Full playthroughs and an independent Outcast SP reference comparison remain open. No Steam installation files were changed.
