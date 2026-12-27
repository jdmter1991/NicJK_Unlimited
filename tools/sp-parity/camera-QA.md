# Camera paths and NPC headings

## Source and test profiles

The campaign loader now resolves camera paths relative to scripts/, including nested names. It keeps compatibility with explicitly prefixed and legacy paths. The original implementation treated any slash as a fully qualified name. The campaign SET_ANGLES handler now updates AI yaw as OpenJK SP does, including its enemy check. Non-client entities update their linked and trajectory angles.

Both NicJK test profiles stage the installed japro-assets.pk3 locally for saber effects. The configured profile also uses zz_md_humanoids.pk3 and per-model-anims-config.cfg. The stock profile overlays the three original humanoid files from assets1.pk3 with SHA-256 verification. The game confirmed that the ROTS saber shader is loaded from japro-assets.pk3 and the stock skeleton and animation table come from the overlay. OpenJK SP uses retail data with the same male nicsithsidious_vanilla player. These are isolated runs. The installed model, settings, game files and original Git branch are unchanged.

## Results from visible clients

- T1 Sour previously showed an empty room during the saber shot. The trace recorded 95 stationary lens samples and no client samples for BOTH_CIN_12. The configured run now shows the blade and the actor. Camera travel from the first retained sample reached 134 units. The player, Chewbacca and Jawa reached all five requested headings during the intro. The configured run observed all 28 requested animations across the three triggered sequences. The real player's later 225-degree heading lacks samples.
- The configured saber is blue and the SP reference saber is yellow. Framing and lighting differ. The run did not change the player's chosen color or scale. The midgame trigger fired only after the follower setup appeared in the live log. The locked-door sequence used its script runner. The finale still needs its cast and mission state.
- The T2 Wedge and Taspir2 introductions both ran their camera paths on NicJK. The Vjun2 and Kor1 file headers passed the inventory check. Their playback remains unverified.
- A full normal-speed T1 Sour intro comparison found 143 equal commands with a maximum offset of 50 ms among those equal commands. The four remaining differences were R5 navigation cues. A second completed SP reference waited longer on dialogue and showed divergent timing. One other SP attempt stalled on a Kyle voice wait. The midgame and locked-door traces also show differences, including Chewbacca's crouch cycle. Treat these runs as evidence for investigation.
- Combined coverage now identifies 35 of 114 camera starts in both engines, up from 30. The five additions are the Sour intro and midgame, the Dpredicament intro, and Vjun1's control room setup and handoff. This total includes partial and accelerated runs. It measures identification only. Skips, overlaps, interrupted runs and late starts are excluded from full timing comparisons.

The backup includes source, test tools and results summaries. Obtain the retail packs and player assets separately. Run test-camera.cjs to verify the report logic and use Run-CutsceneCheck.ps1 for visible comparisons.
