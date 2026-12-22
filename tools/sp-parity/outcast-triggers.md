# NicJK · Outcast scene checks and Academy regression

22 December 2026 · Debug integration · local builds only

## Results

The visible clients ran at 5× on Normal with male nicsithsidious_vanilla/default, saber_sidious_hd and the shader pack. The configured profile retains the per-model animation file. These tests use scripted map entry and trigger visits. They skip intervening gameplay and do not establish full campaign or visual parity.

| Scene | Observed result |
| --- | --- |
| Starpad | Previously stopped at load. Both stock and configured profiles now load and visit both test points. The cockpit and panel remain inactive until the fuel and roof objectives run. No camera credit. |
| Starpad → Streets | Before the engine change, the second map reported a ROFF system error. The rebuilt client loaded both maps without that error. Streets ran camera sites 22, 23 and 19. The stationary player died after camera release. |
| Yavin Temple | Configured run reached the trigger and released the camera. |
| Yavin Trial | Luke previously hung at a talk gesture. Both profiles now reach the Streets exit at 129.275 game seconds. The raw log records camera disable on the exit tick. |
| Nar Shaddaa Hideout | Lando previously hung at the same gesture for over 400 game seconds. Both profiles completed the Lando and Reelo scenes and visited four test points. Only the configured run opened the jail and marked NS_HIDEOUT_OBJ2 complete. The cause of the difference is unconfirmed. |
| Bespin | Undercity and Streets reached gameplay. The player died on Platform. These were entry tests only. |
| Academy5 | The configured profile reached the saber menu. The comparison against recorded OpenJK SP passed 15 animation and 21 look-target checks. All three opening facings matched. Kyle stayed seated, with zero root travel. First measured poses were 75 ms later in NicJK. |

## Source changes

- Starpad worldspawn now resolves padinterior to ns_padinterior only on that Outcast campaign map. Both stock sound tables and Starpad's own local triggers use the latter name. The missing-sound validation is still active.
- ROFF playback now releases records belonging to the departing client or server before unloading unreferenced motions. A full restart frees all remaining playback records. Both game and client need rebuilding.
- Outcast dialogue keeps native numbered talk gestures when present. For missing clips on Academy rigs, the game selects an available talking pose and sets a finite timer derived from the stock Outcast clip. The originally requested pose can still differ visibly. No model or animation archive was replaced.

## Coverage and open issues

The Outcast planner reads 25 campaign BSPs, follows script references including SET_DEATHSCRIPT, and identifies 57 distinct camera starts in 56 scripts. It found 28 possible physical destinations. The CSV credits 8 unique commands from this batch only when a runtime marker and a camera enable agree on map, actor and timestamp. Multiple enables can share one camera interval. Blank rows have no runtime evidence in these runs.

The cross-campaign inventory lists 30 Academy and 7 Outcast entity hooks without an exact matching compiled script in the indexed archives after excluding recognized NPC behavior states. Some may be unused, legacy behavior names or invalid values. Direct references show static targeting only. No replacement scripts were invented. T1_Sour's falcon_obj has a trigger reference. Yavin Trial's floatdown runner has no direct target reference and floatup already moves to both tags. The previously measured T1_Sour position gap remains open.

In the CSV, starvan and starmd are earlier diagnostic runs. Motionvan is the rebuilt motion system replay. Talkvan and talkmd are the stock and configured gesture checks. A start can be observed even if that attempt later stalled.

## Repeating the checks from tools/sp-parity

Use separate output directories for Academy and Outcast. In a new Outcast directory generate route-raw.json with route-maps-jo.ps1 and scene-raw.json with scene-inputs-jo.ps1, passing each the local GameData folder and output path. Run route-plan-jo.cjs followed by trigger-plan.cjs against that directory. Use its site-lookup.h for both QA probe modules and its inputs.json for the visible trigger runner. Keep the two campaigns' site numbers separate.

Pass trigger-plan.json, an output CSV and matching run roots to jo-site-proof.cjs. Run test-jo-scenes.cjs with the Starpad-to-Streets run root followed by the Trial-to-Hideout run roots. Run audit-hooks.cjs with Academy and Outcast data directories followed by an output CSV. Keep raw BSPs, scripts and game archives local.
