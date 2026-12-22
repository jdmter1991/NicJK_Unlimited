# T2_Rancor hallway and squad movement

22 December 2026 · NicJK and OpenJK SP

I added a trace immediately before the game dispatches a multi-trigger's targets. The map's hallway trigger is entity 398 in the BSP. Its target is `t1111118380`. The two games assign different runtime entity numbers, so the comparison uses the target and the activator's script name.

## What actually happened

In the original NicJK replay, `npc_amb_conv2` triggered the hallway 10.975 seconds after control returned. It made four calls. At 11.200 seconds `npc_amb_conv1` made the first of four more calls. Both mercenaries targeted entity 375, the first cell's prisoner. Eight calls do not mean eight groups spawned. The first sampled reinforcement appeared at 11.050 seconds.

| Test | Hallway calls | Prisoners lost | Observed time | Stop |
|---|---:|---:|---:|---|
| OpenJK SP reference 1 | 0 | 4 | 35.20 s | Prisoner mission failed |
| NicJK before change | 8 | 1 | 38.00 s | Observation complete |
| OpenJK SP reference 2 | 0 | 3 | 38.35 s | Observation complete |
| NicJK trial, vanilla | 0 | 0 | 33.80 s | Player died |
| NicJK trial, MD | 0 | 0 | 36.95 s | Player died |

The first reference corrects a possible inference from earlier runs. SP can lose all four prisoners even when the hallway trigger never fires. The route leaves the player idle during the observation period. Finishing the observation does not mean finishing the mission.

## Scope and limits

The trial remains outside the game source and Release build. Although it reproduced the reference hallway behavior, both NicJK trials recorded zero prisoner hits and a player death. The MD trial recorded 76 rifle shots. The evidence includes the experimental diff for investigation only.

The trial applies the SP check for a visible, distant threat to campaign blaster users fighting other NPCs. It suppresses optional squad repositioning and interception when the opponent is alive, visible and at least 128 units away. It keeps existing orders for cover and retreat. It does not change player targeting, multiplayer, trigger flags, map assets, prisoner health or the saved AI setting. A compiled test checked the condition across 128 combinations. This is a partial port of squad behavior.

Both paired stock runs opened all six cameras in the same order and started the escape with four healthy, unarmed prisoners. The camera comparison still flags all six for review. The extra MD run is a NicJK-only repeat. All runs used verified Normal difficulty and the male NicSithSidious profile with the Sidious HD hilt. The clients were visible and used accelerated simulation.

The stock trial recorded 63 rifle shots directed at the same prisoner and no prisoner damage. The second SP reference distributed 70 shots across all four prisoners and recorded 38 damage events. Check target switching, shot direction and what the bolts hit next. The player death also requires investigation. These runs do not establish full gameplay or visual parity.

## Evidence

Open `index.html` for the two paired stock comparisons. The focused archive's `escort/gates.csv` lists the first activator and total calls per run. Use `escort/dispatches.csv` for every individual call and `escort/tracks.csv`, `escort/rifle.csv` and `escort/damage.csv` to compare movement, shots and hits. Timestamps are relative to the first gameplay sample after camera 48. The trace is enabled by the runner's `-TraceEscort` option and stays out of the Release game module.
