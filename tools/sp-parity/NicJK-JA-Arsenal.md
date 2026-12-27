# Academy loadouts, movement and speech

23 December 2026

The [camera audit](NicJK-JA-Camera-Progress.csv) reached **97 of 115** scripted camera starts with a completed pair and matching command order. Of those, 26 passed timing, animation and view checks once or more. Fifteen passed consistently. This combines multiple routes across 34 maps. The [42 scene records](NicJK-JA-Arsenal-Cameras.csv) include incomplete runs and show where timing or motion still differs.

## Mission equipment

The mission menu and server now allow four, six and eight primary weapons at the three Academy tiers. Both check shortcuts and submitted selections. The game and client share the Academy limits of 400 bolts, 10 rockets, 999 emplaced rounds, five mines and five detonation packs. Both modules restore their original limits when leaving the campaign.

I tested real menu transitions in visible clients using the male custom model and one `saber_sidious_hd` hilt. The pilot moves to checked approaches to trigger scripts, uses game inputs for fights and lets the scenes run. These are accelerated tests. Each row describes the inventory on arrival in the second map.

|Transition|Bolts|Power cells|Thermals|Result|
|---|---:|---:|---:|---|
|Yavin 2 to T1 Sour|0|300|10|Both arrived. SP completed the mission. NicJK died in the last encounter.|
|Academy 3 to T2 Rogue|400|300|10|Both returned to mission selection. Protect reached rank two in each.|
|Academy 6 to Taspir 1|400|300|10|Both reached Taspir 2. SP died during the duel on this attempt.|

All three comparisons had the same ammo in both clients. The NicJK shortcut tests rejected locked picks at tiers one and two. The initial single-saber style was fast in NicJK and medium in SP. That difference and the effect on combat need a separate check.

## Speech and motion

SP waits for the streamed voice to finish. Academy now accounts for the final 1,152-sample frame for tagged 44.1 kHz mono files which meet the streaming size threshold. The next script tick releases the voice task. An explicit silent cue finishes in one tick. The test separated clip length from the time an actor actually starts speaking.

- The [voice check](NicJK-JA-Arsenal-Voices.csv) compares 77 measured files with a larger comparison based on the stock audio metadata. Thirty-eight measured clips previously finished on the wrong 50 ms tick. All 77 now agree with the reference.
- Of 756 distinct character voice references, 752 could be checked against the stock English files. The four unresolved calls are in `kor1/upthere`, `kor1/sithwannabe`, `t1_fatal/spottheplayer2` and `t1_fatal/seccam_planted`. They are excluded from the timing counts.
- All 20 voice cues in the Yavin 1 sample matched start times and durations. Some students still differ in animation or framing. The T2 Rogue outro ran 28.6 seconds in each game with 537 of 537 view samples inside tolerance. Its voice starts differ by up to 150 ms.
- Academy NPCs now slow their backward step as in SP. Luke's initial backward speed went from about 33 to 24.6 units per second in the Academy 3 trace. The SP reference was 24.6. Movement and script waits still need work, including a 1.55 second difference in Vjun 2 scene 71.
- Academy rifle traces use the SP body hit location in the dodge decision. The checks cover eligibility, fallback hits and preservation of multiplayer behavior. A combat outcome can still differ from the SP run.

## Reproduction

Build the game, cgame and UI in Release. In a compiler environment, run `node tools/sp-parity/run-arsenal-checks.cjs . scratch-arsenal` from the checkout with a new scratch directory. All 18 checks passed with the Windows x64 compiler. These checks exercise extracted production functions. They do not measure rendered scene quality.
