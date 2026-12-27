# Campaign navigation and Sidious hilt tests

## What changed

T3 Stamp previously stopped at the first movement of the cultist named sneaker. The game received the goal sneaker_pos2 and the NPC stayed near (288, 164). OpenJK SP registers waypoint_navgoal as a graph point. NicJK kept only the tag. The campaign now resolves incoming and outgoing named links after spawning the regular waypoints. Goals without an authored link stay out of the MP pathfinder. Campaign maps use separate _sp1.nav files so the game can rebuild the graph without replacing an old multiplayer cache. This is a partial port of SP navigation. Automatic SP connections and full route cost equivalence still need review.

On script command SET_DISABLE_SHADER_ANIM, the server sends the disabled state using the existing userInt2 snapshot bit. The campaign client sets shaderTime to the current time on general models and movers while disabled. Clearing the state restores the world clock. Scripted frame selection remains independent.

Cinematic NPC_Player doubles now inherit the campaign player's saber selection. A local game can use the configured hilt before a client joins. A campaign transition keeps the previous player's saber names for early spawns. The script still controls weapon visibility and blade activation. These tests entered maps with devmap and did not verify remote players, reconnects or saved campaign transitions.

## Test profile

Each new run stages the Steam copy of zzzsaber_sidious_hd.pk3 from base/ja_Prequels in the isolated game folder. The runner selects saber_sidious_hd, an empty second hand, and the red blade from the hilt definition. Both clients use the male nicsithsidious_vanilla/default. OpenJK SP uses retail animations. The two NicJK profiles use either the configured MD humanoids with the local overrides or verified original animation files. Both use the installed japro-assets.pk3. The game files in Steam were left alone.

- Player pack SHA-256 AB0898F09CDEBAA92C88F32CECD3540ED0BA86F9144B67D9210BA828A9B1AAAD
- Hilt pack SHA-256 8908AA0A9C7073470CD5539D2029AC9CE684DE47405274717F8566CC2F37C57C
- Saber shader pack SHA-256 5ECB05B46794732D43FD8F44C8EFC2E03EA7FF1C554FFF70E518FD60750E5228

## Visible playback at normal speed

The T3 Stamp opening previously stalled after 22 of 108 compared cues. The fixed build completed the sequence. In both NicJK runs, all 108 cues matched OpenJK with a maximum offset of 600 ms. The delay started during the player's first walk to fp_pos1. Both engines warned about the missing no_react script. The handoff to gameplay remains a separate test. Two look targets lacked eye samples and the player's look toward the moving cultist needs review.

The Taspir 2 opening matched all 70 cues in both NicJK runs with zero measured offset. In the two openings the client showed all eight animation assignments and facial activity during all 12 voice cues. Each NicJK run reported the requested hilt attached to fake_player_s in 131 of 131 samples and npc_introPlayer1 in 128 of 128. For the playable character the hilt was attached in all 100 samples per run. OpenJK SP reported the expected selection and file path. Only NicJK records the resolved model and weapon attachment on every sampled actor.

The separate conveyor test teleports after each opening. At T3 Stamp the two frozen belts were visible in separate views. At Taspir 2 all four belts switched between stopped and running and all 16 state changes per NicJK run reached the renderer. The reference ran the gauntlet script but stopped logging its progress at the first clay1 movement wait. This does not establish SP timing for the belts.

## Other campaign coverage

The earlier Yavin 1 and T3 Byss reference pass predates the new hilt profile. Both parts of Yavin 1 ran. All 92 camera commands there matched at the same relative time. All 14 Byss camera cues matched within 50 ms. Differences remain in student animation loops and droid navigation. The comparison can now recognize two distinct camera tag origins in order within one take, rejecting a pair shared with another scene.

Cumulative coverage is 38 of 114 camera starts identified on both engines. This includes earlier partial and accelerated recordings. Only completed normal-speed scenes qualify for timing comparison. The count excludes conveyor probes. Use the runner README to repeat the checks. The comparison gallery uses periodic screenshots, so the two frames can show different moments in the same shot.
