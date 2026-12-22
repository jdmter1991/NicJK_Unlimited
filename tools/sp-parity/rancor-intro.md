# T2_Rancor opening · player double

The player appeared in the ledge shot in OpenJK SP. The original NicJK capture showed an empty ledge even though the game was playing BOTH_CIN_1 on npc_fakePlayerIntro. The double had fallen down the shaft. Its greatest measured displacement from OpenJK was 1,098.58 game units.

## Change in NPC_Begin

Campaign player doubles now use the SP horizontal collision bounds of ±16. After G_CheckInSolid resolves the floor, the server carries that position into the client movement state and entity origin, as SP does. A probe recorded the corrected spawn at (-873, 1036, 1724.361). The first MP movement update then displaced it by 4.51 units, even with no movement input. Skipping the initial 100 ms knockback timer for these doubles removed that slide. Ordinary clients, other NPC classes and multiplayer retain their spawn behavior. Scripted movement stays enabled.

## Checks

Visible local clients ran the opening at 3× with 50 ms steps on Normal. The profile was male nicsithsidious_vanilla/default with saber_sidious_hd. The stock run used vanilla animations. The MD run used the custom per-model settings. Each replay ran through camera release and the first trigger goal. The comparison uses the actor origin throughout the camera, including the stationary root of the animated jump.

| Capture | Samples | Maximum offset from SP |
| --- | ---: | ---: |
| OpenJK SP | 210 | 0 |
| NicJK before | 211 | 1098.58 |
| NicJK vanilla | 211 | 0.04 |
| NicJK MD | 211 | 0.04 |

NicJK reports one decimal place and SP reports two. The observed Z values of 1724.4 and 1724.36 agree at the shared precision. The checks cover camera duration, animation assignment, rendered animation, removal and position. Review the saved frames separately for visibility, shading and pose. Lighting differences remain visible. This pass does not certify every animation frame, other levels or the later prisoner encounter.

Run test-rancor-intro.cjs with Node and pass the SP capture directory followed by each NicJK capture directory. Each directory should contain one compressed raw log from a single-map trigger run with actor traces. The old capture and the intermediate sliding build both failed the position check. The Release build completed with three existing enum conversion warnings in NPC_spawn.c.
