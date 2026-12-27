# T2_Rancor rifle aim and player damage

On 22 December 2026 I applied the tested campaign changes to the NicJK debug tree and rebuilt the x64 Release game module. The build finished with zero warnings and zero errors. I left the Steam installation unchanged.

## What changed

NicJK could treat a zero pitch command as missing input and restore an earlier aim angle. During the first trial a Gran fired high and a mercenary fired low. All 80 shots aimed at the prisoners hit level geometry. The change in `NPC.c` retains a zero command when the campaign blaster user's desired pitch and angle offset agree and the shooter has an enemy.

The change in `NPC_AI_Stormtrooper.c` keeps the earlier squad trial's firing-position check. Campaign rifle users facing a living, visible NPC at least 128 units away can keep their position instead of starting discretionary repositioning or interception. This check targets NPC opponents. The pitch correction also applies when the shooter targets the player. Both changes leave multiplayer outside the new logic.

## One SP reference and three NicJK runs

| Run | Intended first contacts / shots | Prisoner damage events | Prisoners lost | Observed after camera |
|---|---:|---:|---:|---:|
| OpenJK SP | 36 / 82 | 36 | 3 | 38.35 s |
| NicJK squad change alone | 0 / 80 | 0 | 0 | 38.35 s |
| NicJK with pitch correction, vanilla | 27 / 87 | 26 | 2 | 33.80 s |
| NicJK with pitch correction, MD | 21 / 71 | 22 | 2 | 28.20 s |

These are individual accelerated replays at verified Normal difficulty. All used male NicSithSidious with the single Sidious HD hilt. Both corrected runs used the same instrumented game code. The MD run used the configured humanoid archive. The tests compared each NicJK run with the same OpenJK SP replay. They did not control random AI decisions. A first collision can hit another actor or fail to apply damage, so the two counts can differ.

All four runs recorded zero hallway trigger calls after the escape. All six camera command sequences matched in each comparison. The camera views still need review. The visible tests used isolated instrumented builds. The two edited AI files matched the test sources byte for byte. The Release build omits the trace hooks.

## What remains

The rancor dealt 1,100 damage to the stationary player in each NicJK run, at 37.725, 32.125 and 26.625 seconds respectively. The reference recorded no player damage during its observation. Compare the grab, animation timing, release and damage checks next. The route leaves the player idle after control returns, so this does not establish that the same deaths occur in normal play.

The first NicJK log saw death near the observation cutoff. Its original status in `outcomes.csv` says `route-end`. The wound record and subsequent negative health establish a lethal hit. The updated runner gives death priority at that boundary. Regression tests cover this case, projectile slot reuse, missing impacts and first collisions.

In the evidence archive, `impacts.csv` joins launch and collision events. `wounds.csv` records player damage, `damage.csv` records prisoner damage, `gates.csv` records trigger counts and `camera-check.csv` lists the camera comparisons. Time offsets start at the first gameplay sample after camera 48.
