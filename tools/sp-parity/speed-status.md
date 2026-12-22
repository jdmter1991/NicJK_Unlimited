# NicJK and OpenJK SP campaign speedrun

22 December 2026 · Local QA · NicJK Debug based on `afb559084`

## Scope and first pass

Both clients attempted each of the 34 campaign maps once. **Eight maps reached matching exit targets on this pass.** All 26 playable routes were incomplete on the first pass. The retests below keep the first results intact.

| First pass | Verified exit | Blocked | Player died | Route ended | Client crashed |
|---|---:|---:|---:|---:|---:|
| OpenJK SP | 8 | 15 | 9 | 0 | 2 |
| NicJK | 8 | 20 | 5 | 1 | 0 |

The game invoked its original level-change target on `yavin1`, `academy1` through `academy6` and `t1_inter`. Each client issued the same 374 camera commands and 125 voice cues on these eight maps, including the actor, order and parameters. The largest timing differences were 700 ms for cameras and 750 ms for voice cues on Academy 2. Six of these maps had different animation requests from one or more actors. This comparison measures script traffic. Faces, gaze, animation playback and audio synchronization require a separate render and sound check.

Across all 34 maps, 26 had matching nonempty camera sequences over the observed portion and 23 had matching nonempty voice sequences. Different paths, combat and death effects can change these counts. On `t1_rail` the extra SP fade followed the player's death.

## Fixes and replays

- **Warning crashes** — OpenJK SP exited with `0xC0000005` on Hoth 3 at the E-Web trigger and in the T2 Rancor fake-player spawn. The ICARUS warning expected a target string that the caller omitted. NicJK now distinguishes literal targets from variable lookups and supplies a safe target string. A disposable SP build with the warning arguments supplied ran past both failures and reported `first_eweb_troop` and `script_camTarget1` as missing. Rancor played the 13-command opening. The targets still need review. The original SP source and installation were left intact.
- **Yavin 2** — Returning the actor's current location from the campaign script getter restored Kyle's room scene. Before the fix NicJK issued zero of the 11 camera commands. Both clients now issued all 11, including disable at 10.4 seconds, with zero relative timing difference. The first training drone used a neutral MP seeker definition. The campaign spawner now selects the stock `remote_sp` definition. The drone reached the script goal and acquired the player in the retest.
- **Vjun 2** — The location fix restored the compactor shake. Two stale movement commands each deducted 1,000 ms from Kyle's new cinematic pose. Campaign NPCs in scripted cinematic animations now cap each such update at 200 ms, following SP. Their scripted holds use the first-to-last frame interval. Explicit script holds still take precedence. The early fade improved from 1,500–1,550 ms early to 0–50 ms late in two replays. The final sampled jump frame rose from 341 to 371. SP reached 372. The paired replay matched all 10 camera commands with a peak difference of 125 ms at the shake. The route later failed near the compactor.
- **Academy 5** — The follow-up replay reached the saber menu in both clients. All 37 camera commands, 14 voice cues and the per-actor animation requests matched. Peak camera drift was 300 ms. The command log cannot establish whether Luke's head or the player's pose was correct throughout.

## Latest playable routes

With later trials included, **9 of 34 maps have a clean exit in each engine**, including one playable mission. **25 playable maps remain incomplete.** Eight exits were paired on the first pass. On the final `yavin1b` route, NicJK and the SP diagnostic build both reached `academy1` through the full outro without a restart.

The SP reference initially crashed at `yavin1/getDown`. The same warning correction exposed the missing `cultist_01` target and allowed the scene to run. Both clients issued the same 192 camera commands. Timing varied by up to 100 ms from the latest camera enable, or 19.1 seconds from the first enable when including gameplay. All 42 animation requests matched within each actor's sequence. The global order differed. SP played Rosh's `01rop013.mp3` twice more, accounting for 41 versus 39 voice cues. Combat and travel varied between attempts.

On `yavin2` a drone with no death animation was removed before its script could launch the next one. NicJK now keeps the NPC available to finish its script and starts the death behavior once. Both engines recorded five launches, five movement goals, five defeated remotes and the two follow-up calls in the same order. Both reached the Force-jump lesson and fell into the ravine.

## How to read the run

The clients ran sequentially in visible windows under the shared lock. Each map started independently. Normal player commands controlled movement, view, jump, crouch, attack and Use. The runner released controls for cutscenes and menus. It did not teleport, grant invulnerability, request skips or invoke scripted targets. Each exit requires a recorded in-game target and confirmed profile and clock settings. The destination itself is not played through by that exit check.

The target was 6× using 50 ms simulation steps with a 120 fps cap. Actual throughput depended on scene cost and loading. Both engines kept `timescale 1` to preserve scripted dialogue waits. Accelerated SP used a separate executable with a silent simulation-clock mixer. The first pass measured 2,531 seconds of sampled SP simulation in 624 seconds of attempt time and 2,899 seconds of NicJK simulation in 911 seconds. These include loading and exclude launcher overhead.

The requested profile was male `nicsithsidious_vanilla/default` with `saber_sidious_hd` and no second hilt. Story scripts retained control of equipment. All 34 NicJK and 33 SP attempts confirmed the profile from the console. The SP Rancor crash preceded the first sample. The retest confirmed the profile. The eight story maps used stock humanoids. NicJK's first playable pass used the MD configuration and the shader pack. Focused replays used the stock animation overlay. The original per-model configuration was preserved.

## Evidence and remaining work

The archive separates `race-report` for the first 68 attempts, `crash-report` for the SP warning diagnostic, `yavin-report` and `lesson-report` for the location and wait changes, `compactor-report` and `timed-report` for animation timing, and `combat-report` and `remote-report` for training and route development. The Vjun 2 CSVs retain the sampled frames, movement timer observations and relative cue times. The recorded script clock can continue between maps while the physics clock restarts. Exit intervals use only the script clock. Missing measurements stay blank.

A blocked route can be a navigation failure, a combat problem or a script waiting for an unmet condition. The next work is to complete the remaining routes, handle Force powers, vehicles and puzzles, follow the mission menus and both ending choices, and confirm the remaining visual and sound differences at ordinary speed. The earlier 115 controlled camera starts are separate evidence and do not count as gameplay completions.

The later jump, bank, east, bridge, cross, walk, walkfix and ambush reports contain individual route trials. The death report covers the NicJK death-script correction. The 17 matched training events in `yavin2-training.csv` compare the SP jump trial with the corrected NicJK death trial. The corresponding 13 voice cues matched in order with up to 9,075 ms of drift from first camera enable, including time spent fighting. A missing side in a one-engine diagnostic means that engine was outside that trial.

The Yavin 1B comparison in `finish-report` uses the uninterrupted runs from `raceambush` and `racefinalnic`. The earlier clean `raceremote` trial had 37 NicJK voice cues. The `racewalkfix` NicJK trial also reached the next map, but Rosh died and the game automatically reloaded the mission along the way. That attempt is excluded from clean completions. The route remains sensitive to combat and jump timing.

See `SPEEDRUN.md` in the runner for launch options, the stop marker, resume and normal-speed checks.
