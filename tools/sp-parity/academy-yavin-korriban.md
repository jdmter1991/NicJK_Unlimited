# Jedi Academy · Yavin 1B and Korriban 1

This pass used visible clients on Normal with male nicsithsidious_vanilla/default, saber_sidious_hd and the verified shader pack. The configured NicJK run retained the MD humanoids and per-model animation file. The OpenJK SP traces are the reference.

## Korriban 1 · exit door

The player reached both locks but left each at 10 health in NicJK. A diagnostic replay recorded 23 blade sweeps that started inside a damageable latch and none reaching damage application. OpenJK SP opened the door with the same approach.

The game module now uses the SP contact fraction for player-held sabers hitting saber-only func_breakable brushes in single-player mode. A sweep entirely inside counts in full, an exiting sweep counts half, and an entering sweep counts its remaining distance. It uses a lower rate outside attacks and transitions. It passes the resulting damage into the existing saber damage accumulator before multiplayer wound timers can discard the contact. No map or latch IDs are hardcoded in the game change. Actor damage, ordinary multiplayer and thrown saber traces keep their existing paths.

At 5×, both NicJK profiles triggered site 106 through normal saber swings. Both matched all six camera commands, one voice cue and the 2,750 ms duration through camera release. Position, pitch, yaw and roll matched in sampled frames. Peak field-of-view difference was 1.601°. At normal speed both clients released the camera after 2,750 ms. OpenJK SP triggered the shot on approach 519 and NicJK on 520. The strict comparison flags this as different approaches. An independent comparison of 49 samples of that same shot shows a peak field-of-view difference of 1.7° and matching positions and angles. This is diagnostic only. The separate opening encounter at site 108 passed the measured limits at normal speed.

## Yavin 1B · Rosh puzzle

The test player previously died fighting Howlers. The QA runner now aims low and moves laterally while swinging, using ordinary movement and attack input. The tree and two Howler deaths advance the original map counter. No scripted deaths, counter changes or direct camera calls were used.

At 5× both profiles reached site 8 and completed its nine camera commands and two voice cues. OpenJK SP took 7,500 ms and NicJK took 7,400 ms. Peak yaw difference was 1.334°. At 1× NicJK reached the puzzle and released the camera. One SP attempt lost Rosh and the next did not clear the fight before the route moved on. A paired 1× puzzle check remains open.

## Coverage

The 34-map ledger now shows 80 of 115 camera starts with a matching command sequence through an ending at least once, up from 78. Of those, 17 met all measured limits at least once and 15 did so consistently. The remaining 35 starts have no paired observations. These totals combine older builds and current tests. They are not a full replay of the current build.

A comparison at 5× pairs each NicJK animation profile with the same OpenJK SP reference recording. The focused report preserves both comparisons. The full ledger counts each script instruction only once and keeps earlier failures. It includes the stock 5× pair for each addition and the different-approach 1× door run. Its “At least one matching pair” column measures the command sequence through an ending. Matching a sequence does not establish exact framing, audio, animation or complete gameplay.

## Reproduction

The verified bundle contains the production change and QA runner sources. Use the existing Academy trigger plan with the Yavin 1B route of tree 329, Howler encounter 21 and Rosh trigger 43. The Korriban 1 route visits brushes 519 and 520. Build the disposable trigger probes with the Academy site lookup. For separately recorded clients, paired-fixtures.cjs accepts SP, NicJK and fresh comparison directories. Use trigger-report.cjs to generate the 5× focused report for both animation profiles, then run test-yavin-kor.cjs with its audit.json. The test checks command completion, reports the remaining camera differences and leaves visual review open.
