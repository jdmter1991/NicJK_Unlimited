# Academy boss health and Taspir2 choices

## Campaign fix

NicJK now uses OpenJK's difficulty adjustment for eligible Academy bosses. Map-provided health still wins. Reborn, Shadowtrooper and Jedi classes remain exempt. The special formula rounds up 75%, 100% or 125% of configured health on easy, normal or hard. Other NPCs and multiplayer retain their previous calculation.

The names checked by the reference are tavion_sith_sword, tavion_scepter, kyle_boss, alora_dual and alora_boss. Stock scepter Tavion is CLASS_REBORN and remains exempt. No stock alora_boss definition was found in the four installed Academy archives. The change follows the reference if a definition is present.

| Dual-saber Alora | Old NicJK calculation | Corrected NicJK | OpenJK |
|---|---:|---:|---:|
| Easy | 500 | 375 | 375 |
| Normal | 625 | 500 | 500 |
| Hard | 750 | 625 | 625 |

Easy and normal were observed in both visible clients on Taspir2, including six dual-saber Alora spawns per engine in each baseline run. Hard was verified by compiled comparison only. The test extracts the health blocks from both engines and compares 2,016 cases, including class exemptions, override precedence and multiplayer behavior. The easy NicJK client used the MD configuration and the normal pair used stock humanoids. Difficulty and animation effects cannot be separated from that comparison.

## Route evidence

The T1_Surprise stock repeat met all 366 view checks with a peak positional difference of 0.153 units. An earlier stock run missed two samples, so this scene remains under review. Vjun1 trigger 128 links to common/elevator for gun_elev. This was verified from the map and script data only.

On Vjun3, trigger 582 spawns a Reborn whose death must advance unlocklastdoor. Both runners died before clearing the fight, including a retry on easy with a Force Speed input. Neither the boss intro nor the ending is credited from these attempts.

On Taspir2 the light route waits for the choice prompt and holsters the saber. The two clients reached site 99 and disabled the camera after 50,950 ms. Camera command drift was zero and voice drift peaked at 50 ms. Of 929 sampled views, 912 were within limits. The first difference occurred at 46,150 ms. The easy MD run started while the controller was being updated, so the two engines took different routes. Its health data was checked separately and its camera results were excluded from the cumulative comparison.

The opt-in dark route approaches npc_rosh3 after the confrontation and attacks with ordinary controls. Both clients played site 98 for 66,000 ms with zero camera or dialogue timing drift. Of 1,209 views, 1,084 met the limits. The first difference was at 250 ms, and the peak position delta was 0.775 units. NicJK's player died 11,750 ms after camera disable. This verifies the choice scene only. Neither route completed the following Alora fight or the mission ending.

## Reproduction

The updated trigger probes log QA_SPAWN_HP after NPC health scaling. For accelerated Taspir2 trigger runs, leave NICJK_QA_ROSH_CHOICE unset for light or set it to dark for the attack route. Use matching engine settings and fresh run directories. Pass the directories to test-taspir-replay.cjs to compare the raw logs. The archived easy mixed-route attempt is excluded. To compare the health code directly, pass OpenJK NPC_spawn.cpp, NicJK NPC_spawn.c and a fresh scratch .cpp path to test-boss-health.cjs, then compile the output with MSVC and run it.

The gameplay change is in codemp/game/NPC_spawn.c. Testing used isolated game DLLs. The Steam installation was left unchanged.
