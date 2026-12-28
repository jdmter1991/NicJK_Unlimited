# NicJK combat and animation work, December 2026

This file tracks ROTS gameplay system integration, beginning at the shared December archive point. The recovery and bench paths below refer to the development workspace. Test inputs, game files and private captures are kept out of this checkout. This document supersedes the older JA replacement policy. Keep the existing gameplay systems independent. Technical corrections may proceed. Final per-slot art choices need the user's approval. No new selections are approved.

## Combined source checkpoint, 28 December

The `ROTS` archive now combines the JA campaign and combat branches with the opt-in Quake runtime. The default game remains JA. The separate Quake handoff is `3d8e31c41`, merged at `f2a1a4dba`. Its source and notices are under `codemp/quake`. Keep `NICJK_Q1_TEST_DRIVER` off in ordinary builds. Only an active Quake session owns a Quake spawn. The Academy campaign must still update its script player before firing targets. The campaign HUD, JA hilt state and temporary power stow take precedence over optional hilt repair.

In a local x64 Release build, the standalone simulator passed 24 cases on the hub and first two maps at all four skills. With the test driver off, two local clients and two companions filled all seats, acknowledged control and wrote a combined save on a listen server and on a dedicated server. Those two smoke tests cover joining and saving. Completing the campaign and restoring saves after network interruption require separate tests.

The combined combat tests cover campaign style masks, saved styles, power costs, hilt stow, restored hands and prediction. Run `tests/saber_styles/check_hilts.py` with the other style checks after any change to the hilt attachment path. In the campaign, a loaded mask of 6 allowed Fast and Medium only. Cycling in ordinary multiplayer still offered Strong, Desann and Tavion with an eligible hilt.

The native facing correction in `58b0dc966` advances the idle heading only if it still follows the prior facing. A directed turn keeps its requested destination. Two-client tests at zero and five percent packet loss exercise that distinction. Collision checks with separate body scales match the rendered offset. Check blend frames separately from steady poses.

The animation tooling includes a desktop review mode, packed playback, comparisons at shared cuts and an optional [blade intersection check](../../tools/rots/MOTION.md) on local inputs. An intersection can involve a cloak, a hand or the body. Review it in motion before changing a pose. The source branch contains no review packs, private game inputs or selected replacements.

## B6 and combined JA integration, 27 December

The working branch for integration is `ja-integrate` in the isolated checkout. The starting ROTS checkpoint is `194f88cb7`. It includes Desann/Tavion `e55a9caac` and SWTOR `a21714d6e`. The JA parity handoff is `e0ce88e59` with the camera and scripted defense follow-up, reproduced as source tree `2798225302b8b2f622e6693b07bedebc38e83547`. The subsequent scripted-movement handoff produced tree `9eb6089f4f5242903762fe595b7e4ec4a85e5ccc` and merged as `ad11c7cef`. The SP archive now points to `3aa4c01c4`, verified independently. It supersedes the older Wedge movement prototype. Keep the movement callbacks limited to their intended scripted actors. All art choices are pending.

The SWTOR audio and counter follow-up is published as `4662dd760` on the SWTOR base, integrated as `501cec5e9`. Preserve the explicit campaign weapon cleanup when an actor becomes unarmed. Exclude only temporarily hidden, equipped sabers from the general missing-model reset. Keep the counter facing adjustment immediately after the player angle calculation. Rebuild any local sound bank with the updated tools to pick up the corrected variants and levels.

The combined client draws the campaign hand before the four-argument holster path. Keep the campaign learned-style mask local to its loadout. `G_CampaignCycleStyle` handles a single hilt, including the pending change at the end of an attack. It preserves the multiplayer preference and excludes native fighters. A client with two hilts or a staff goes through its normal path. The campaign camera uses the existing broadcast entity and transmitted angles. There are no additional player state fields. The camera follow-up addresses framing. Arrival at a trigger and the order of its signals still need separate comparisons.

### Movement and selection

The separate review packs use the JA base and a per-moveset suffix. The per-model rule controls timing. Keep the original root velocity and levitation in JA attacks. Native ROTS continues to use its own gameplay rules and movement. A shared saber slot can affect two styles. In particular, Strong and Desann use the same kata. Independent gameplay choices need an explicit additional slot and prediction test.

The private review starts from fitted sequences. It preserves starts, legal turns and recoveries, including bottom exits and direct reversals. In a split single-saber take, keep adjacent samples consecutive. In a constructed bridge, share the exact boundary pose. The two cases have different continuity tests. The dual guard uses the character's own ready stance as its lead and solves the other grip. The staff has a separate lowered guard. The Strong jump and landing are separate, with the original JA launch. Anakin's Fury is a Strong leap proposal. A separate combo takes the Tavion slot. No approved override table has been installed.

There are 1,828 candidate slots and 1,048 explicit routes across ten movesets. Each has a Kyle comparison. Yoda and Grievous need additional human fits, giving 2,130 distinct slots in twelve skeleton files. In the first corrected pass, peak knee twist relative to the hinge dropped from 172.0 to 6.7 degrees in the 60 non-DFA jump clips. In the twelve DFA recoveries it dropped from 146.2 to 8.1. These are measurements of packed keys, separate from gameplay and skin tests.

### Repeating the technical checks

From `tools/rots`, use `python -m unittest discover tests`. The [motion tools](../../tools/rots/MOTION.md) take local inputs. They measure isolated peaks, the velocity entering and leaving a turn, and the actual weighted mesh at each joint. First compare the same body on each version, then compare the original model and Kyle. Use film and actual bolt traces to check whether a blade clears the floor, hits the body or slides away from the support hand. A lower peak alone cannot show whether a movement looks natural.

For an isolated build use the usual x64 Release targets including the client, dedicated server, both game modules, UI and supported renderers. Exercise `tests/saber_styles/check_campaign.py` with the existing restore, motion and power checks. The combined source passed the 168 immediate and 168 queued campaign cases, the existing style suites, and both normal and sanitizer SWTOR builds. The updated campaign passed 40 compiled checks and 17 script tests, including the JA-only air and jump controls. Both Release gameplay modules built at `513428ebf`. The x64 client and dedicated builds also passed. The renderer and UI builds remain pending. All 300 SWTOR effects tests passed with the compiled tool and the local fixture. The campaign equipment and temporarily hidden hilt test passed 512 states, 120 hidden frames and a single restoration. The camera and native collision checks need live combined runs before promotion.

The local data suite passed 457 tests. The `d77c188ae` exporter and packed sampler use the original seven words for each bone. All seven viewer and export checks passed separately after adding the exporter. The JA reference and three initial candidate banks produced the same bytes across 30,944 frames as the review exporter. The JS sampler matched the Ghoul2 Python reference for all 2,523 sampled poses and weapon coordinates on the first paired model. Use `export_packed.py` for local numeric comparisons. Do not include any model, source animation or generated bank in a source commit.

Compare compressed keyframes and intermediate render times. For example, one turn peaked at 175 degrees of elbow bend in the keys and 178.5 between two frames at 195.5 ms. Test with both fractional and whole frames when a change moves the arm or transfers the weapon between directions. Verify the unchanged first and last samples and the actual playback clock. Keep review captures, generated packs, telemetry and local test binaries outside version control.

## Recovery

* Work in `integration_src` on `integration-rots-swtor`. Initial HEAD `47c018ec2c31c4053f661d26077bf69331380770` matches the locally recorded origin/ROTS and origin/NicJK_Unlimited. Index, tracked and untracked status clean at capture. `rots_src` is older at `8b87f075d`, `rots_base` at `afb559084`. The main checkout's local branch is older too. The separate `NicJK_Debug` SP worktree contains edits including shared movement, animation, client and saber files. Leave it alone.
* `build/dfa/recovery-47c018ec2/before.zip` is a CRC-checked snapshot of 481 source, test, documentation and local reference entries. The sidecars record original SHA-256 values, status, history and installed pack hashes. Original assets and Steam files remain in place. Never extract the archive over an active worktree. Compare the individual file with its hash first and merge only the intended changes.
* Source authorities in this repository are Raven's multiplayer dump `14cea1563`, pre-integration NicJK `afb559084`, then `47c018ec2`. Local references include `rots_work/tmp/openjk_ref`, `Jedi Academy clean/GameData/base/assets[0-3].pk3`, the Xbox extraction under `Star Wars - Episode III - Revenge of the Sith (USA) XBOX to JA/rots-iso`, `rots_work/ref/swrots_pc`, `research/runtime2`, `out/npc_moves6/program.json` and `out/dat4/rots.dat`. Keep source game assets local.
* Steam's loose per-model configuration matches the archived MD file byte for byte. It differs from the checked-in config. Installed packs include 25 MD GLA files, 14 JA ROTS libraries, 9 native ROTS rigs, NicJK and SWTOR. The saved model is nicsithsidious_vanilla on the NicJK humanoid. The installed saber_sidious_hd definition has no jump override. A model's name alone cannot identify its rules or loaded GLA.
* Earlier tests in reports 12, 15, 16 and 18 cover native replays, root channels, bot fights and SWTOR powers. A successful SWTOR Leap test does not verify BaseJKA DFA. Known issues include original replay mismatches, especially paired interactions, and differences between hit volumes. Recheck against the current build.

## Technical checkpoint

In Raven's bg_saber.c and both NicJK revisions the normal strong launch assigns forward 300 and vertical 280. The medium flip assigns 150 and 400 with vanilla settings. The command handler schedules distinct dual and staff impulses. Fast crouching lunge stays grounded. Check overrides, Force, movement and the server's actual trajectory. The new PM_RootMotion explicitly clears velocity on selected tracks, including some force leaps. Native fighter PM_RotsMove has a separate dispatch. Stock, NicJK and MD packs lack these root tracks. Verification in progress.

Use the shared rots_work/tools/bench_lock.py protocol for builds and games. Temporary builds, logs and isolated source copies are in ignored build/dfa. Do not copy test hooks into production or release archives. Keep tests isolated from Steam and existing animation sets. Source checkpoints go to the `ROTS` archive branch, pending a separate merge decision.

## Movement and asset checkpoint

* Production edit in `codemp/game/bg_pmove.c`. JA now declines sidecar motion during saber moves, timed specials and rolls in the shared server and prediction path. Removed the destructive velocity clear before the airborne fallback. Native ROTS and JK2 still return before this code. Manual block, throw and damage rules are unchanged. Recheck against the real map traces before treating launch or damage as verified.
* The 47c018ec2 code deliberately replaced even the strong launch on three JA exports (Obi-Wan, Serra on human proportions, Yoda on human proportions). All fourteen ship lunge tracks. The same sidecars can add a step from a normal start, cut, return or kata. Stock, ordinary MD and NicJK do not carry these root tracks. Check the actual mapping before explaining a symptom on a particular model.
* Run under `tools/rots`, where BASE is a clean GameData/base folder and MOD is the saved NicJK input. `python -m rots_core.restore_specials BASE MOD/zz_rots_humanoids.pk3 OUT/zzz_ja_specials_v1.pk3` writes only per-folder animation and event tables and a JSON comparison outside the archive. 57 spans x 14 sets verified on all non-cape bones including blade tags. 221 changed entries restored. The existing cape work changes two tail bones in five sets. Overlay is for this exact input only. Keep the companion JSON with the pack and remove only the overlay for rollback. No installed files changed.
* `python -m rots_core.audit_md BASE MOD/zz_md_humanoids.pk3 MOD/per-model-anims-config.cfg OUT/md` produced 43,370 rows including extra and absent slots across 25 sets, of which 23 share the human hierarchy. Recompression tolerance is documented in that module. `python -m rots_core.inventory EXTRACTED rots_work/out/npc_moves6/program.json OUT/library --cache CACHE` reads gameplay class slots, bindings and actual motion. Check coverage.json for non-body clips and exceptions.
* Release build of unmodified local game/client and prior baseline succeeded. Tests in `tests/rots` passed 406 generated and 128 local cases with v12 data. Archive, isolated map and recovery work are in `build/dfa`. Shared machine, wait in the established bench queue. Adjacent SP, Desann/Tavion and SWTOR work is separate. No merge or deployment. No artistic choices made, approved or rejected yet.

## Motion and timing checkpoint

* 2,273 source clips decoded. 1,524 have a measurable weapon track. The 10,630 class and sequence slots in gameplay.csv include three unresolved and 30 ambiguous bindings. Keep the exceptions visible. Do not select by basename alone. 802 MD slot poses differ beyond the stated recompression tolerance. Only fourteen are major changes to ordinary numbered directionals.
* The opt-in fit in ja.py, ja_clips.py and ja_arms.py uses the rest skeleton and local saber attachments. It keeps both shoulder roots on the rib cage and allows a free hand to release. Use `python -m rots_core.ja_audit EXTRACTED BASE OUT/library/clips.csv OUT/arms --cache CACHE`. Of 375 body/clip pairs, 374 yielded 26,646 measured ticks, including 5,737 supported-grip ticks. The remaining pairing cannot bind to that body. Keep it out of this build.
* Use `python -m rots_core.ja_rank EXTRACTED BASE OUT/arms OUT/rank --cache CACHE --styles 25134` for candidates. ja_select.py fits the chosen passage to the stock frame count, retaining unchanged leg and endpoint data. Offline comparison covered 314 shortlisted cuts. This is a technical shortlist only. Review yellow first, then Tavion. No change to production JA mapping. No approval or rejection recorded.
* Native ROTS. w_saber.c used the view yaw against a target whose body can face a different direction. g_rots.c aimed the server body at a future whole pose and restricted it to one frame. It now uses the same interpolated yaw and source time as the snapshot in bg_pmove_rots.c. sv_world.cpp already uses the networked body yaw on players. No change to the 60 Hz native rules or hit clock. Check live and mixed fights.
* bg_rots_body.c/.h and cg_rots.c now share a fractional rig lookup. 4,574 of 5,917 native rig entries have a short final interval missing from the installed export. The native_ends.py development overlay checks every previously encoded pose before accepting a new sample. The original exporter keeps its defaults. Run `python -m rots_core.native_ends EXTRACTED MOD/zz_rots_anims.pk3 OUT/ne --cache CACHE` then the same command with `--pack OUT/zzz_native_ends_v1.pk3`. Run and verify before release. Leave all stock, JA ROTS, native, MD and SWTOR inputs intact.

## First game and review checkpoint

* Reproduction on a local dedicated mp/duel1 server. A Kyle bot with clean attacks, g_rootMotion 1, pmove_fixed 1, pmove_msec 8 and sv_fps 40 starts the strong forward DFA from (1036.47522, 420, 24.12736). In build/dfa/runs/b0 the converted Obi-Wan set at 47c018ec2 launched at (300, 0, 280). Eight milliseconds later it had (0, 0, -6), touched the ground at 80 ms, then followed the sidecar. Translation to the second landing was 94.443 u. In p0 (prior), s0 (integrated stock) and firstfixed (corrected Obi-Wan) the second sample was (300, 0, 274), one continuous 760 ms flight, 54.6352 u rise and 228.0183 u to landing, ready at 2336 ms. These are configuration-specific measurements. The latter two runs timed out later in unrelated test cases. Rerunning. The vanilla retail x86 program could not be created here (Windows error 623). Compare clean reference modules separately.
* In smoke3 the local Vulkan player reproduced the same error. Matched command samples agree from launch to landing. Setup teleports are discontinuities, never include a later case's teleport in the timing or error measurement. For the per-slice saber traces in blade.csv compare every sample, not just the last at a time. The converted ready stance affects the initial blend. After the blend the corrected strong cut was much closer to stock, with a residual that needs isolation. No damage claim yet.
* Native endpoint check passed on Yoda and human rigs. Assembled a private development variant with ja_library.py, ja_review.py and web/select.html, select.js using the existing scene.py and View. Run `python -m rots_core.ja_review EXTRACTED BASE MOD OUT/rank OUT/select --cache CACHE`. Current files in build/dfa/select. Experimental only. JS smoke checks passed on all 35 slots and three playback modes in a disposable local browser. Decision round-trip tests use dummy choices outside the user catalog. No choices are approved. Preserve the 21,376-frame vanilla prefix, nine additional NicJK bindings, 4,401 SWTOR cast frames, guard, ledges and original events. The optional prefix is assembled from the installed packs after verifying the named frames and stock prefix. No auto activation.


## 2026-12-26 00:54 UTC · In-game comparison and sampling correction

* D below means the private `build/dfa` directory. Only its temporary game copies contain the input and CSV probes. Keep all probes out of the release DLLs. `D/ninja.py` builds via VS 2022 and Ninja, `D/probe.py` instruments copies, `D/reference_build.py` stages a matching OpenJK MP source copy. `D/ded.py`, `D/matrix.py`, `D/game.py`, `D/play2.py`, `D/directions.py` drive isolated home directories with networking off. All builds/games go through the project's shared bench_lock. Version and configuration are in each run's launch.json, settings.cfg and qconsole.log. Rerun with new directory names.
* Clean assets from Jedi Academy, OpenJK MP reference open0, NicJK before integration p0, clean-skeleton integrated stockfull, converted Obi-Wan b0, repair obifull, experimental stock-base fdev. 40 server Hz and 8 ms fixed movement. `python case_evidence.py open0 p0 b0 stockfull obifull` resolves engine enums by name before comparing. The OpenJK reference sets up at a different x origin, so compare relative displacement. The red start is (300,0,280), the next step (300,0,274). Rise 54.6352, 760 ms to ground, 228.0183 to landing, 2336 ms to ready. The original integrated converted set instead emitted (0,0,-6) on step two. The repair agrees with p0 on each command for the first 11 flight drills and with the OpenJK relative path within 0.006 units. Medium gives 150 forward, 400 up, 109.0032 rise, 1072 ms to ground and 1952 ms recovery from start. The lunge stays on the ground. Do not equate time spent tracing a blade with time spent damaging an opponent.
* Vulkan listen player jumpfx2, converted set. Six attacks completed including the staff backflip. All matched predicted samples agreed with the server at the captured precision, with setup warps excluded. The initial stationary bot fixture triggers the nav recovery watchdog during yellow left-to-right and in some chain tests. Exclude those contaminated samples. For input-only bots, 247458175 clears the BOTF_NAV bit while retaining the other installed defaults. Leave live bots alone. cutbase tested all seven directions and chaining on both Medium and Tavion with player commands and valid recovery.
* Config-only optional ready pose experiment ready1 reduced red opening blade base/tip deviation from 62.52 to 1.59 units. Remaining differences during interpolation and some staff / side-flip sweeps still need isolation. Stock-prefix experimental rig fdev matched all sampled red and medium segments in those drills. Approval remains empty. Preview auto-framing now fits all subjects to one camera for an entire move. UI and headless gallery tests passed for all 35 slots including flow and combo, checked projection of every sampled tip and hilt in the cut gallery.
* Native data correction. `native_audit.py` measures 60 Hz toe and weapon motion against old and new packs with the original horizontal root reapplied once. The alleged missing run_loop tick on the human rig is an identical packed pose, so adding it does **not** by itself improve stride. At this checkpoint only `yoda/yoda_atk_so2` differed among the six complete rigs tested. Verify all rigs and keep only changed data. Use `python -m rots_core.native_audit EXTRACTED PACK OUT/ne OUT/foot --cache CACHE`. Isolate movement and interpolation in live tests as well. Never replace playback by an arbitrary global speed multiplier.



## Recovery, renderer and fixture checkpoint · Dec 26

* Between keys, existing all-joint interpolation changes a stock blade too. The readyplain1 diagnostic restored unmodified prefix sampling. Nine of ten early drills now agree with the prior server to 0.0001 units at the busiest blade probes. One left cartwheel still deviated by 28.6596 units after touching down. readyplainoff removed the last discrepancy. Guard BG_G2LegsTurn against a split where a special jump is still finishing. Verify with g_rootMotion=1.
* restore_specials.py --exact-ja checks ready and special poses including three equivalent NicJK names. Preserve independent guard, extended Force moves, tail data, all appended poses, per-model bindings and native rigs. A separate PK3 carries the original compressed GLA with only playback flags changed. Keep the smaller earlier config-only option for comparison. No live pack changed.
* Optional G2BONEFLAG_TURNFROM uses bit 0x200 and a suffix base in the high 16 bits. g2_bonemix.h and mdx_format.h, all four tr_ghoul2.cpp paths, ghoul2.py and ja_library.py share the boundary. Stock assets and native 0x100 rigs have the old path. In the 1.1 development set the original JA, NicJK and SWTOR prefix uses stock interpolation. Only appended upper-body tracks use spherical joint interpolation. Example from catalog.json, Dooku se2 on A1_TR_BL, shoulder-to-wrist segment drift between packed poses dropped from 4.5562 to 0.0192. Compile the engine with the renderer change before comparing live data.
* First Windows browser QA on review 1.1 passed local save, import and export, rejected candidate, narrow layout, all 35 cut/flow/chain views, in-frame bounds and WebGL checks. Review ID f950be584fcfce3842523a1be9cdc80b3cef92771979e05619175f1bca29d2c2. This ID can change before delivery. Nothing selected by the user.
* Do not use the contact* pilot as a clean damage baseline. Two active AI planners could change weapons or holster between our inputs and a previous target could overlap the next reset. The controlled paired* test gives the two bots neutral planner input in private builds, unlinks stale reset positions and issues the attack via user commands. Compare hit onset and endpoint geometry, keep dice rolls separate.
* Recorded run commands in hero0 and hero1 show brief zero inputs. Check the real keyboard duration and the view clock in a private lab build. Investigate held-direction dash and block+jump. Compare scripted tests without rots place as well as deterministic resets. Rebuilds and corrections around setup are not net drift measurements.



## 2026-12-26 01:53 UTC · Scope controls and input evidence

* With the anti-stuck navigation option off in the scripted bot harness, open0 (OpenJK MP reference), guardprior (pre-integration), controlja (corrected, stock) and devguard (experimental JA) matched across all 20 attack drills. No differing velocity, saber state, legs, torso, timer, button, Force, airtime or recovery outcomes. Position deltas under .01 u after alignment. Actual player input on the installed Sidious MD configuration with HD saber (sidold) on the integrated pre-fix code at pmove_fixed 0 already launched the strong attack for 724 ms and the medium flip for 1045 ms. Fast lunge travelled on the floor. Starting the attack before jumping did not select a DFA. Do not blanket-diagnose stock, MD or NicJK as subject to the ROTS sidecar bug.
* Rebuilt the packed JA arm audit. 374 eligible clips, 26,646 ticks including 5,737 two-handed. Primary anchor error at most .0288 u and support grip .0494 u. Original weapon axis after packing within .019 degrees. Anakin atk_sse4_hitnoimpale has no applicable body in that particular retargeting sample. Index all 2,273 source poses separately. inventory.py can now use --runs research/runtime2/runs for the original recorded combo edges. Source state and attack windows distinguish actual attack links from filename cues. Ambiguous basenames use explicit .ban body bindings.
* Private release perfA/perfB with 24 bots on mp/ffa3 at sv_fps 40, 1,280 samples each, server means 6.003 / 5.766 ms, p95 12 / 11 ms. Non-identical bot matches and a shared workstation. These are pilot observations, not a speedup claim. Both predate the optional joint suffix and guard alias corrections.
* In the original .dat with the compiled replay driver the old Force Speed synthetic stick 1110011 only reached ForceRun in 135 of 315 supported held-direction trials. 01011 and 01110011 reached it in all 315 each, Yoda_ForceRun included. Ten classes, seven hold lengths, five directions. Grievous does not offer ForceRun. Verify idle and walk before setting the final pattern. Also isolate native guard display vs JA points (ps.userInt3 is shared) and real command timing. No user mapping approved. No patch from other sessions merged.



## 2026-12-26 02:27 UTC · Native inputs, replay scope and reference viewer

* On the native player, key0 logged six lost held axes at a zero millisecond interval. Consecutive commands then met the script's flick condition during a held run. hero0 contains an unintended ForceRun during +forward. The crouch/jump combination also cancelled both axes. With the original rules data, a neutral, tap, neutral, held sequence (16 ticks, full-stick taps at indices 1 and 3 onward) enters ForceRun in all 144 additional idle, walking and running tests for supported classes. The Grievous branch stays unchanged. Production client/cl_input.cpp and game/bg_pmove_rots.c,h have input fixes. cgame/cg_rots.c realigns yaw prediction at a teleport. These still need the new lab build, live replications and network checks.
* Native guard shares a visual indication with JA manual block. Isolate point drain, HUD, lock entry and reactions in game/g_rots.c, game/g_local.h, game/w_saber*.c and cgame/cg_draw.c. The new JA contact test disables bot navigation and stale commands. Exclude pairedRef which lost both control bots to sv_timeout before the last cases. Use pairedFull and a longer private timeout. Pilot contact cases before this fixture are unsuitable for quantitative comparisons.
* All 1,807 SWROTS recordings ran through tests/rots/replay.py using CSV input. The Python 3.12 import fallback silently skips precise .raw.zst sidecars. 1,014 had no differences reported on the CSV pass. Re-run with Python 3.15 including compression.zstd before diagnosing divergence. Do not equate the pass count to fidelity.
* tools/rots/rots_core/md_preview.py and web/md.* now use the same local scene, mesh and web/saber.js drawing code as ja_review. The comparison covers 802 changed poses plus 66 timing or loop changes from audit_md. Includes full seven-direction Galen staff and Yoda Tavion references and five changed specials. UI checks pending. No user mapping changes or deployed files.


## 2026-12-26 07:48 UTC · Reference contact, mixed guard and input

* The active source remains integration_src on integration-rots-swtor, base 47c018ec2. All generated test state lives in build/dfa. No Steam changes or deployments. JA campaign work, SWTOR work and the Desann/Tavion combat patch in the main checkout are separate. Do not copy entire shared files across those branches. Compare callback call sites and both native dispatches in w_saber.c first. The experiments below do not need those other patches.
* OpenJK stock on the four clean JA packs vs stock on the corrected engine, identical paired controls in 52/52 runs for move, legs, torso, first damage, damage sequence, contact sequence, total, peak, launch and ready. Use runs/pairedFull and pairedStock, contact.csv. In pairedOld the old converted Obi strong leap missed the targets at 318 and 292 units. In pairedObi both land at the correct first time (992 and 920 ms). An extra late one-point touch remains in some cases. Compare all contacts and target motion before claiming perfect parity on the converted pack. Intentionally new JA swing geometry must be evaluated for contact differences too. Neither the old converted pack nor the development library is an ordinary JA control.
* Input test keyFast had 62 dropped forward samples out of 513, 12 of 73 lateral and 2 of 14 jump. keyFastAfter on the second build had none of these drops in matching samples. It no longer fired ForceRun during a normal forward hold. It did enter on the speed command. In keyRealAfter, 678 distinct acknowledgements, no packed mismatches and no position differences over 0.1. In keyAfter the crouch/jump action reached the wire, and 41 isolated yaw disagreements remained, down from 198 in key0. Compare first, not final, measurements for each acknowledgement.
* Test fixture mixedPre at 42 units went from native parry at full health to 790. Corrections in prod2 avoid leaking JA block points and broken animations but mixedExact had a third parry followed immediately by 250 damage. A native guard flag can drop during the reaction itself. The current source traces successful blade parries by actor, saber move, torso clip, flip bit and countdown within the pre-existing 300 ms limit. No repeated JA point deductions on the native side. Re-test on third and production. networkTwo was a successful private 127.0.0.1 connection only. Reject attack data from a client with BUTTON_TALK set by a menu.
* Python 3.15 plus --input raw processed all 1,807 precise sidecars without read errors. 1,213 had no actor differences, 1,135 also had no event markers. 345 of 370 move_ cases were clean. See replays/raw-*.json. Investigate the reproducible 0.83-unit landing difference on steered jumps. Do not rewrite captured data. Verify each toe pair on Grievous separately from humanoids.
* In select2/mesh.csv, 606 combinations include six JA models for each of 101 views. Nine legacy attacks have an intersection at a sampled point. The Brute alternative jedib_atk_fo on BOTH_A4__L__R intersects all six models. Exclude it from selection. The stock and six initial recommendation groups recorded no intersections in this test. No choices approved. Review export must continue to distinguish approval from demonstration.


## 2026-12-26 08:28 UTC · Motion evidence and review safety

* Stage A and B changes remain local in integration_src. No Stage C decisions. The scratch directory is build/dfa. Do not copy the checkout's sample mappings over the 47 MD bindings on disk. No Steam changes, no reservation of jcinfo2 bits and no SP edits. Treat the independent JA, Desann / Tavion and SWTOR checkouts as separate. Their patches are not part of this work. W/tools/bench_lock.py is still the shared protocol with its 20-second turn gap.
* Current inventory inputs and commands are in build/dfa/index-notes.md. See library3, md3 and lookup4. All 2,273 clips decoded, 10,627 of 10,630 class slots resolved. Thirty references needed body disambiguation, three absent clips and 21 files with extra unmapped channels stay flagged. 43,370 MD rows cover 25 sets. Treat the 868 differences in motion or timing as reference evidence. The two sets changing every direction of a style are Galen staff and Yoda Tavion.
* The selective browser and catalog use separate, testable playback code. The local manifest must match its original catalog digest. tools/rots/tests/test_selective.py has 11 passing checks. ja_paths.py samples 5,613 tip and grip positions in the first 101 takes. Two proposed yellow cuts lost a contact in the first encounter matrix. Check with a distinct model pose every frame. The current generator disables the Brute's horizontal Desann take, and places Mace first for testing. Regenerate after path review, do not approve select2.
* The dash stimulus for RunF was tested as synthetic pad inputs in dash2.json and dash3.json. Thirteen supported classes, four directions and four starting states, 52 of 208 old, 208 of 208 revised, no change to physical double taps. GBG_RunF and Grievous_RunF are the only unconditional replacements of RunF in the v12 program and did not enter ForceRun for any tested stimulus. New input code consults the substitution table once per shortcut. Rebuild before claiming in-game results.
* Private air control experiment ground1 holds the first landed position at 30.4784 on both C reference paths for move_jump_steer_000. Compare the full raw set before promoting. The first local two-player cue trial had a truncated final line while the client was writing its key buffer. The fixture now checks complete lines only. Retry and include guard release plus open controls. No result from a menu or incomplete session counts as a gameplay pass.


## Flight and contact checkpoint · 26 December

* Recheck the extracted command package with `python tests/rots/check_ja.py build/dfa/reportA/evidence`. The table reads raw movement, initial impulses and all primary blade segments. Matched 21 drills (20 attacks and one control jump), 4,191 command samples per run. guardprior is the pre-integration comparator, open0 the OpenJK clean MP comparator, guardold the failing integrated remap, exactStock and exact0/1/2 the stock, Obi, Serra and Yoda corrected paths. exactPal is a preserved MD animation control. Maximum relative error 0.00525 units for OpenJK, zero for all corrected vs guardprior. All 4,726 blade segments for the ten special cases agree within 0.00014 on each corrected converted set. MD retains its own authored strike.
* Exclude exactDev. Its old test passed the literal alias dev, which the game could not register. The script now expands this to ja_select_v1. Per-run capture in build/dfa/evidence/configurations.csv ties remaps to the engine's actual registration. Distinguish cutV2 / cutExtra (development) from cutCorrect (converted Obi), cutbase / cutOriginal (stock) and cutLegacy (47c018ec2 converted Obi). The five style trials matched the expected seven attack IDs and chain per style and 6,737 predicted samples on development. Exclude any next setviewpos during analysis, even an under-55-unit move. The earlier 2,262 count per yellow + Tavion set included idle time beyond weapon readiness. The corrected count is 2,114.
* In pairedFull and pairedStock all 52 placements matched on move, legs, torso, damage, hits and recovery with a 100 ms engine advance. pairedOld missed red at 318 and 292 units, pairedObi recovered both contacts at 992 and 920 ms. Totals can vary by one point. Use the independent 25 ms pass for decisions about close approaches. Do not equate the legacy contact profile with SP damage or a generic hitbox. Keep the JA manual block, JA-derived hybrid and independent JK2 systems separate.
* The directional preview now computes transitionMove routes for each pair and uses the full AFLAG_FINISH clock on returns. The new measured source timing tables are in build/dfa/clock3. The audit covers 19,964 bindings on 14 converted JA sets. The MD report distinguishes weapon draw/holster changes from actual starts. Current library3 / md4 / lookup5 data supersede earlier drafts.
* No SP paths, user settings or other sessions' roots were edited. None of the ROTS changes use jcinfo2 bits 5, 6 or 7. A context overlap in w_saber.c and g_cvar.c with unrelated Desann/Tavion work should be resolved only at an explicitly requested integration.


## Candidate fitting and native references · 26 December

* Selective 1.2 keeps the original motion keys at both boundaries. Solve the torso relative to the source hips or the JA stance, blend the elbow pole and grip toward the matching JA hand, and spread roll into the forearm without moving the palm or attachment. Trials in build/dfa/balance4 reduced a 151° torso excursion in the blue Dooku diagonal to about 61° and the worst Obi right wrist gap from 79° to about 14° (distance to the closest wrist rotation from 35 JA cuts). The review computes joint, blade and seam errors again after packing. Run ja_mesh on each new catalog. Do not select the Brute A4 left-to-right pass, which cut the body on all six models in 1.1. No creative choices approved.
* Run tests/rots/replay.py with --input raw and Python with compression.zstd for precision. An optional --facing starts at the signed heading from the initial raw character matrix. The two back-facing actors had opposite signs of a tiny lateral component in the reference, both rounded to zero in CSV. Preserve the side of exact 180° with the nearest distinct binary32 value on the indicated side. No angle or tolerance change in gameplay. The nine pair_Anakin and pair_Yoda block_*_back recordings now turn the recorded way. Seven then match all the way through. block_Xrun_back and block_XXX_back first diverge at ticks 53 and 78 in Block1_React_Left. Save per-fighter results with --report. Do not mix these counts with the 1,807 unchanged-input comparison.
* Keep the thrown primary blade on the existing deflection path, and the off-hand blade on the in-hand path. Skip writing a JA posing state on a native fighter whose own rule table has met a throw. Await mixed tests, including no guard and rear hits. The native saber entity is intentionally non-solid. Combat contacts use the attack volumes and the rules of the victim. Do not add a generic paired lock to simultaneous blows.

## 2026-12-26 10:27 UTC · Gait, review and recovery

* The installed converted Brute had six locomotion aliases with no step cues. Its source prefix jedib was interpreted at human size, with a neutral hip at 39.69132 units versus 33.07610. Kyle's rendered sole stayed over six units above the ground in the imported run and first walk. tools/rots/rots_core/ja.py now resolves it to jdbrute_b. ja_gait.py fits floor support from heel and ball and uses the same physical absolute event frames for forward and reverse aliases. The engine converts relative keys to absolute frames, regardless of playback direction. Keep old cues scaled if no support measurement is possible. The small pilot had one left and one right strike per range. Full audit and game pace checks are pending. ja_step_overlay.py creates a separate patch and checks pose, range and movement invariants. It changes no Steam files.
* ja_select.py version 1.4 guides only the blade axis and wrist target by measured, per-passage amounts. The source prop roll and unsupported left hand are independent. Compare the lower-right yellow rise from anakin_atk_sse2 or mace_atk_sfo, and the opposite descent from mace_atk_fo or dooku_atk_fe. The rises still need a visual return check. None approved.
* ja_review.py runs ja_mesh.py on Kyle, Jedi, Luke, Tavion, Desann and Reborn before creating its catalog, trial pack and preview. Any study touching the model triangles between 4 and 40 units from the bolt is ineligible. A failed trial stays available for inspection. Feeding all 606 prior checks to this filter blocked the old BOTH_A4__L__R jedib_atk_fo on all six models. No automatic substitution of another choice. New review must be generated from matching inputs before final decisions. test_selective.py passes 23 checks. test_gait.py passes six.
* tests/rots/test_replay_inputs.py exercises half turns, raw-only and mixed input coverage, XOR record chaining, bounds and truncation. Five passed on Python with compression.zstd. Earlier Python passed three and skipped two explicitly. Repeat with python -m unittest test_replay_inputs from tests/rots.
* build/dfa/recovery-note/verify.py plus sha256.json and poses.json verify both private archives without extraction. Pass the original recovery-47c018ec2 directory as argument. All 481 originals and six render files plus the extra manifest verified. --assets separately validates the large external inputs. See Integration audit.md beside the verifier.


## 2026-12-26 11:03 UTC · Native motion and live checks

* In build/dfa/foot2 the original native library covers 1,114 rig and motion pairs, 62,170 source ticks and 460 different clips. The audit includes both toe pairs on Grievous. Sparse 30 Hz poses match the original at stored samples, but three inputs lose vertical detail at odd ticks where a separate translation curve bends. Obi's in-air clip has a discrepancy of 0.416 game units. native_ends.py --curves restores full-rate keys only on affected bindings and requires identical pre-existing packed samples. The Yoda SO2 endpoint remains a separate correction. Native sampling uses BG_RotsRigFrame on server and client. Never install a sparse-end overlay without matching engine and modules.
* In tests/rots/live_root.py compare the actual root samples with the script's horizontal travel on the same grounded, unblended interval. Five tests cover direction, a second application and other errors. Look at transitions, wall stops and intentional release separately. In a straight Anakin run at model scale 0.85, 35 samples gave 149.784 game units/s against 149.786 expected. The vertical offset followed 24 times (model scale minus one). The corresponding scale 1.0 trial gave 176.221 against 176.219. Speed and pose phase are separate checks. Client prediction and contact probes continue.
* A diagnostic build in build/dfa/ground1-bin drops the last horizontal air-control step when the landing has already taken over. At steering speed 50 the recording stops 0.833 units earlier than the merged simulation. Five Anakin and Obi-Wan steering cases line up in the diagnostic build. Wait for comparison against the full raw input set before promotion.
* A background client can set BUTTON_TALK even with all menus closed. cl_chatBubbleUnfocused defaults to 1. The loopback harness sets it to 0 in private configs and requires fresh command rows from both clients. Exclude networkTwo, wirePre, wireTest and wireOld from gameplay claims. A positive control must actually reach the server.
* ja_review_notes.py produces an ordered guide, proposals and all 245 two-cut routes from the exact selected catalog. Test catalogs and development packs remain private until their generation, geometry, playback and gameplay checks are complete. No decisions recorded by the user yet.



## 2026-12-26 11:27 UTC · Rejected trials and new controls

* Reject the first air-control experiment ground1. The first 240 jump-related cases exposed 65 previously matching movement regressions. The five standing-steer improvements cannot justify changing running landings. In raw data, JumpU_C has flag 46 and the controller clears with zero remaining velocity at tick 70. JumpToRun lacks that flag and carries the old velocity past tick 110 into the next picture. The narrower ground2 experiment requires the actual move change and the per-tick destination. Neither experimental edit is in production.
* Mixed combat evidence is in tests/rots/mixed_probe.py. Activity on both sides and an unprotected target are required. mixedPre loses health behind an active guard, parryThird lacked input and parryOff and parryRescue on lab_third skipped damage even on open targets. Disqualify lab_third and lab_fourth for mixed defense and thrown-blade evidence. A failed native parry was consuming the damage branch. w_saber.c and w_saber_jk2.c now let a failed check continue to their normal damage, while excluding a second automatic JA guard.
* parryRescue also showed that a defender facing away parried at yaw zero and turned only after the reaction. Use the source of the swing for the side as Blow_Side does for a native primary blade. Keep the actual impact position for effects. BG_RotsCanParry shares location rules with BG_RotsStruck and reads the last body position with current flags and yaw. Ground and airborne coverage differ, as in the original. Check_Parry in tests/rots/duel.c exercises 361 headings in four states plus no body, death and release. guard5 is queued to test both fixes with open, held, release and rear conditions.
* All 72 existing keyboard cases in guard-keys.csv received real commands. With both manual guard switches on, alt became BUTTON_BLOCK. With them off the saber actually flew. Simultaneous attack and alt when trained for throws briefly predicted a kata during the server's throw. The same mismatch is in clean MP and the old integrated engine. Do not treat this as a ROTS regression. Forcing the throw skill to zero in the isolated kata control produced three stock kata moves. In nearStaff the clean server selected all eight ground and air kicks, the spin and the staff kata.
* style_probe.py examines real start, cut, return and transition timing. A moving JA blade is traced by old-to-new segments. Use the end of the first segment for the current emitter and the end of the final segment for the current tip. Exclude shortened or partial groups from 40-unit pose measurements. Keep all segments for collision evidence. The revised return timers match all 20 uninterrupted directional trials in pairedTRef. The other two branch into deflection and parry. Full style verification continues.
* The standalone MD viewer opens 868 pairs from 542 pose streams. All 14 changed directions were rendered and inspected from front, side and three-quarter views. The gallery driver itself needs the Directional attack filter cleared before it can iterate through the specials. A full retest is queued.



### 26 Dec 11:49 UTC – Timing and input controls

* D/select3 was generated on the stock JA prefix. The preview has 35 attack panels, 31 candidate passages, 245 chaining choices and 606 clip/model geometry checks. Only the private development pack contains the 17 test cuts. No artistic choices are approved. D/clock4 has all 19,964 installed timing records, 370 source phase keys for the 31 cuts, and the neutral-entry exercise of 1,577 script actions (1,530 transitioned, 46 entered a different move, one reached the observation bound). The catalog, UI, art and engineering eligibility still need final review.
* At 25 ms per update the 52 OJ MP vs restored stock trials in pairedTRef/pairedTBase agree on all eleven live measurements, including first damage, total damage, actual move, flight and recovery. Each had 31 damaging cases. First ordinary stand-in run confirmed the native flag off for Anakin, Yoda and Grievous with g_rotsCombat 0. In three profiles the medium input landed in the preceding red return with 9–33 ms left. Recheck using longer gaps.
* The first Brute run really travels at 250 u/s and walks at 91 u/s. The step overlay refused to guess alternating support on a shallow Chancellor strafe. Revised detector requires both feet to rise and clear their low zones, permitting two distinct floor biases in slow shuffles. All eight tests pass. Regenerate and repeat the live control.
* duelsA is invalid. The team cooldown kept entity 0 in the fight and JA blocked some blows intended for the other NPC. The corrected harness waits past the cooldown and disallows unrelated targets. Do not compare the contaminated run to the reference.
* The first v2 native rebuild restored the three non-linear lift curves (four rig and clip pairs). It also revealed a 13.003 u interior toe error on yoda/yoda_atk_so2, absent from the narrower foot2 locomotion scan. The source really has interior joints on the omitted ticks. Added detection of intermediate rotation/position keys independent of the gameplay origin, retaining the existing sparse samples. All five new conversion tests pass. Check D/footall against the full corpus and D/footjoints against the revised bindings. Use no unverified v2 pack for deployment.



### 26 Dec 12:10 UTC – Confirmed timings and reach

* Rules rebuilt after the facing and mixed-guard changes. All 406 generated and 128 local-data checks passed. All 29 Python gameplay analyzer tests pass on Python 3.15. The live guard check is still required. D/lablib/guard5 contains both the native open-target fallthrough and front-sector fixes. Private game diagnostics include per-tick root commands in step.csv.
* keyFourth recorded 1,816 held control samples with no drops and the intended force dash. Of 1,822 distinct acknowledgements, only one had a state-word mismatch and none had a position delta over .1. All 64 visual disagreements in 5,299 samples were within 90 ms of explicit test resets. The active blade comparison includes 40 matching, unblended, lit samples. Median authored-axis error .995°, 95th 3.12°. Separately compare active collision sweeps and the visible blade. The early capsule changes size and uses the next radius over each straight sweep. Do not equate glow length with reach.
* The native 64-case landing trial recovers five previously mismatched jump paths with no new failures. The full raw recording check must finish before promoting that patch. First two-client control wirePre2 connected two loopback players and logged attacks, mutual damage and blocks, including two successful parries. The follow-up loss and mixed-mode comparisons are queued.
* pairedT3 uses the isolated v1.4 trial library. Of 52 cases 30 deal damage vs 31 in pairedTBase, 11 totals differ. In trial 36, yellow BOTH_A2_BL_TR at +440 ms, the tip drops from 65.3 to 58.3 forward and the hit disappears. Trial 28 has a different parry after a yellow overhead. No movement or damage policy change is justified. D/reachF.py tests a common-hilt placement respecting both arms. D/gripdeck.py and gripbuild.py exercise the new reaches only in isolated options F and M against stock and trial3. Hold the upward take for correction pending live checks.
* OpenJK dual and staff shots finished. nearKObi matches all three JA kata clocks. In kataPrevious and kataReference, sample kataT026 is visibly inverted and airborne in the older Yoda binding despite both gameplay origins staying grounded. D/clock4 separates joint timings, transitions, bounce and deflection rates and all native entry windows. ja_review_notes --timing reads matching script measurements without modifying the catalog ID. D/armview is a controlled comparison of the old and new arm solver on the very same motions.



### 26 Dec 12:31 UTC – Native coverage and standing contacts

* Completed 52 more paired 25 ms trials on exact Obi-Wan. The 19 aerial, lunge and movement controls at the beginning of pairedTObi retained all hit/miss decisions, first damage times and recovery against pairedTBase. Cases 0, 1, 4 and 5 still have a one-point total difference. Several regular cuts on this old converted rig change contact, as expected from the different motions. Do not equate special parity with parity of those old cuts. Additional forward, rear, guard and interruption targets are in pairedArcRef and its follow-ups.
* Native Anakin, against solo_Anakin/move_run on 35 matched unblended samples each, scales .85, 1 and 1.18. Observed 149.78443, 176.22065 and 207.94234 u/s respectively. Source expected 149.78630, 176.21918 and 207.93863. Max aligned distance errors .00942, .01035 and .01017, all phase errors zero. These are sizeSmall, sizeRegular and sizeLarge in the isolated runs directory. D/strides.py now requires the actual display rig or a unique class-to-body binding when clips are shared.
* The complete D/footall pass of native_audit on the intermediate curve overlay checked 5,237 multi-tick non-cloak rig/clip pairs and 388,569 source ticks. It found 45 combinations on 19 distinct paths with a grip error above .05 units. The highest was 40.36 on the four-handed body. Some animation auxiliary slots are attached to a different wrist or the root for a handoff, even with no odd source keys. Reconstructing the arc under the default wrist misses that motion. Added a per-grip test in native_ends.weapon_detail, separate from slot zero. Rebuilt 70 keys of grapple/anakin_atk_se5_grvsgr on the human rig and reproduced every original tick, while retaining all 36 existing keys. Full comparison of the new pack remains pending. Added axis and common 40-unit marker checks to native_audit. Seven sampling/geometry tests passed.
* Discard duelsA and duelsB where the camera player remained a possible target. D/pairplay.py now validates participant sets. D/guardlab.py has an isolated stride instrument for actual G2 foot bolts and sound event positions. D/steps was still pending when gaitNew ran, so that directory has no valid capture. Gait pilots must check the actual overlay in the run home.


### 26 Dec 13:01 UTC – Sampling and prediction checkpoints

* D/natjoints/zzz_native_joints_v3.pk3 is the isolated native trial. SHA256 16dce46b5b8745a004e6804593837cd04b403f2934ced7103c7bcf00ad51c8b7. Its nine rigs add 2,532 frames over the supplied 223,039. Only 50 clip bindings across 22 paths are resampled. The converter checks every existing sparse pose before admitting the full-rate track. The merged old plus edited audit gives worst toe .025108 and grip .042980 units over 388,569 source ticks. A fresh full audit also covering blade axes, plus engine checks, is pending. Do not deploy the earlier endpoint or curve trials.
* Moved rig frame, sampling step and rate to shared inline helpers in bg_rots_body.h. Both interpolated poses and layer blends now honor per-clip density. Guard a missing clip number at spawn on both sides. tests/rots/duel.c exercises legacy, endpoint and dense clip clocks at four sampling steps, including backwards playback. Rebuild still pending for this change.
* tests/rots/prediction_probe.py keeps the first client comparison of a command and labels placement windows separately. Four unit checks passed. In the listen tests, keyFourth matches 1,511/1,511 first comparisons outside scripted placements and keyRealAfter 678/678 uninterrupted. In the two-client wireNow session with an earlier build, the two clients matched 836/873 and 820/918. Of the differences, 31 and 90 were yaw only. Measured origin error at matched command times peaked near 20 units on impacts. These are measurements, not a clean multiplayer pass. Inspect D/prediction and use the newer scaled and mixed runs as they finish.
* An interim read-only A2/A5 reach viewer is in D/select3. Trial 36 at a 25 ms update still loses contact in BOTH_A2_BL_TR. Compare the isolated F and M packs with Blade and damage logs before choosing any new parameters. No artistic selection has been made.

### 26 Dec 13:16 UTC – Independent trace check and review tool

* The new D/select3/Reach study.html is a read-only A2/A5 comparison. First-look checks in an offline browser passed on wide and narrow windows, including the warning on A2_BL_TR. Fixed hidden form labels in the review template. No artistic approval is recorded.
* The original paired controller calls TerminateProcess on the private dedicated host after the end signal. D/damages.h explicitly flushes each health callback. D/probe.py previously buffered W_Saber contacts, so the last contact block could be absent even if the last line had a newline. A trial ends after the reliable portion of that stream in 46 of the 416 rows in the first 100 ms schedule. Another 52 are on the other JK2 code path. Do not equate any of these missing traces with a miss. Existing movement, input and health events have separate logging. New tests/rots/check_damage.py rechecked all 416 damage summaries against raw events and eight independent sets of start times. Updated the evidence package with the raw data, explicit flags and the second verifier. Rechecked both verifiers from the extracted package.
* New D/contacts.h and D/probe.py flush on positive contact, and all streams before the end marker. tests/rots/impact_probe.py requires that receipt and matches raw contacts and damage to recorded offsets. It distinguishes touches after recovery, including positive damage after a swing, without discarding them. D/burst.py is an isolated comparison of the 25 ms step with and without Com_Frame's timedemo wall wait. Keep the 40 Hz simulation clock, 8 ms player steps, offline server. Reject a result if earlier damage, launch, setup or timing changed. Use its own library and hashes. Do not reuse the previous contact DLLs for these checks.
* tests/rots/foot_probe.py evaluates flat, low support windows in world space with the displayed foot tags and the side of any sound callbacks. These are moving tag positions, not exact sole geometry. Six synthetic tests passed for that probe and six for the contact intervals. Actual display traces from the private stride instrument remain pending.


## Public archive checkpoint, 26 December

The first set of follow-up commits descends from `47c018ec2` on `ROTS`. Keep the JA movement change, native rules, renderer, generators and checkers separately reviewable. The default branch remains a separate integration decision. Fixtures, source game data, compiled binaries, generated media, selection records and PK3s stay in the local lab. No feedback choice, live model assignment or release pack is implied by these commits.

* The JA movement correction alone protects the launch. Existing converted model packs may still show their old motion. For a visual baseline, use the local special-restoration tool on copies of the matching inputs. The exact option also restores stock interpolation on the older prefix. Keep the matching engine for suffix interpolation.
* Native guard, directional input and fractional posing are under continued verification. Mixed guard tests must exercise exposed and rear targets too. The full-rate sample generator is opt-in. No rule change from the experimental air-control replay is included. Body scale alignment and short-range contact checks remain open.
* Run `python -m unittest discover -s tests` from `tools/rots` with NumPy available and a short writable temporary path. A long temp path interfered with path-dependent pack and local preview tests. This run found 347 tests, 318 passed and 29 require local inputs set through `ROTS_GAME` and `ROTS_JA_BASE`. A separate fixture run is queued. One test caught reversed non-loop landing cues. Their playback order is restored, independently of shared gait cycles. From the repository root, `python -m unittest discover -s tests/rots` passed 48 tests with Python 3.15 including raw replay checks.
* The `tests/rots` probes read locally captured data. Keep the source branch free of console hooks, per-tick logging and test-only input overrides. Development overlays and candidate builders remain separate from normal launch and packaging. Use the existing manual review gate before creating any approved library.

## Recorded JA blade positions, 26 December

The first five styles use the same local Kyle model and the stock single_1 saber in the motion viewer. The emitter calculation in `tools/rots/rots_core/ja_emitter.py` follows the posed right-hand triangle, grip mesh, *blade1 and the MP axis exchange. A 54th transform draws the hilt only in the browser. The exported GLA still has 53 bones. Initial direction searches use the hand proxy. The reviewed distances and triangle checks now use the full 40-unit blade measured from the emitter. Older viewer bundles keep the original measurement convention.

To overlay a physical test, generate the normal review and a matched pair of isolated server runs. Keep the two Kyle remap files, the active development PK3 and the output of `tests/rots/style_probe.py`. From `tools/rots`, use the following commands with the corresponding local folders. Rebuild the style report with the current catalog whenever the animation or the target setup changes.

```text
python -m rots_core.ja_contacts BASE REVIEW RUNS --compare STYLE_REPORT STOCK_RUN STUDY_RUN
python -m rots_core.ja_review_notes REVIEW --timing TIMING
```

The optional contact layer checks the source, binding, packed stroke hash, duration, sample shape and damage receipts. Only identical setups share a row. A missing measurement has its own label. A first hit jumps to the damage time minus the opening move. An amber line indicates a measured sample within 16 ms. It may differ from the blue preview, which has no live torso aiming, attack blend or server pose history. Damage remains the result of the original engine traces.

In the 1.4 study there were 21 examples across 14 measured slots, 16 with a matching study and five with only the stock control. The lower-left to upper-right yellow cut (`BOTH_A2_BL_TR`) is on hold. At 56 forward and 11 right the stock tip reached 64.9 forward at 440 ms and the trial reached 57.9. JA did 24 total damage, the experiment did zero. The test scripts use the original attack window. All choices remain pending.

The two matched captures yielded 452 complete pose samples. At least 150 ms after the first observed server sample of each cut, the previous 25 ms server frame gave a closer fit than the current one. At that common phase, changing from the hand proxy to the emitter reduced median tip error from 7.94 to 5.39 units in stock and from 7.13 to 5.54 in the trial. The first 150 ms differ considerably. Do not shift damage timing to make the curves line up.

Local verification covered six contact tests, five emitter tests with the JA base path set and 24 selective tests. The two-style read-only preview loads and seeks the two 12-sample paths, switches test setups, enters a combination, and fits a 430-pixel viewport. Regenerate the full five-style motion and mesh results before inviting selections.

## Selective tool 1.5, 26 December

The first target is the lost lower-left to upper-right yellow contact. The two revised takes are still experimental. In the first reach test the Obi-Wan shoulder and wrist aligned so closely that the elbow became almost straight. In this slot both JA and the fitted source retain a bend. The new option limits shoulder-to-wrist reach independently for each arm at every key to the longer of those two references. It preserves the lengths of both links, accommodates a released support hand and allows a full extension where the input poses call for one. The fit also uses the actual stock point relative to the grip to weight the forward correction. Two exact packed keys at each end preserve the entry and exit tangent. Short takes with fewer than ten keys reject that option.

* `BOTH_A2_BL_TR` now studies `mace_atk_sfe` 22–39 first and `obi_atk_fl` 14–32 second. All three fit controls and the original source digest are in the candidate record. This version invalidates older decision files. No user choices have been applied. The remaining candidates await a wider pass.
* On the common 299 ms clock Mace reached 65.4 units at mid-stroke and Obi-Wan reached 60.2. The earlier failed version reached 57.5. Pose distances at a fixed phase cannot predict a hit. Require the physical fixture before clearing either candidate. Both revised poses kept at least 40 degrees of right elbow bend. Their first and last two keys, pelvis and legs remain stock. Direct regeneration from the extracted sources matched the two independently sampled packed arrays byte for byte. With the new options off, both previous poses regenerate exactly as well.
* `ja_mesh.py` now checks both directions of triangle edge crossings between the actual hilt and the skinned model. The hand surfaces are intentionally excluded. Non-arm crossings block a choice, and arm contact is reported separately because even a stock handle can meet armor. This test excludes coplanar contact and full enclosure. Both studies cleared the blade test on Kyle, Jedi, Luke, Tavion, Desann and Reborn. Only Desann had arm contact with the grip, at 23 of the 61 samples in JA, three in the revised Obi-Wan study and none in the Mace study.
* Run the focused tests `test_selective.py`, `test_contacts.py`, `test_emitter.py`, `test_hilt.py` and `test_bend.py` in tools/rots/tests. With the local JA source available these covered 44 cases. These checks cover isolated pose fitting and its review evidence. Continue with the development-only PK3 and the close, side, centered, distant and missed targets. Keep the shot, damage and movement rules unchanged.

### Mixed defense in a live listen game

The first corrected body-contact run, guard5check, passed all twelve scenes with manual block on. The isolated server used mp/duel1, 40 Hz, 8 ms fixed movement, ordinary Kyle and a native Anakin. The screenshots are sampled every 68 wait commands while the native log runs at 60 Hz. Do not equate capture index, display time and damage tick.

* Before the fix a held medium guard lost 210 of 1,000 native health and a strong guard lost 460 after the parry response. Both lost zero in the corrected run. An open medium target lost 740, an open strong target 660 and a defender with guard turned away 310. In the release control guard stopped at native tick 39 and health first fell on tick 65. The intermediate that suppressed unguarded damage fails the open control.
* Against three light and two heavy native blows the JA manual guard previously charged only one of each. The corrected run matched three and two separate server debits. A repeated trace is not a new strike. Verify opponent ID, time, actual point decrease and distinct swing tokens. Ordinary passive JA defense can work with no block button.
* The side drill requires both inputs but may miss. It did miss here. The trade and interruption controls require a native hit reaction. These tests do not establish perfectly aligned blade surfaces, mixed saber locks or parity in every mode.

For the private captures, run `python tests/rots/mixed_probe.py guard5check --require --complete` from the directory above the runs, adjusting the path to the script. `mixed_report.py mixedPre parryRescue guard5check comparison.html` generates the offline comparison, including the rejected intermediate. The raw traces and images stay outside Git. The evidence package was extracted and compared against all 32 summary rows and 54 original photographs. Tests for the other saber rules, throwing and scale continue separately.


## Grip and transition check for the development library

In the version 1.5 trials, adjusting forward reach preserved elbow bend but still let a blade leave the side of a palm. The new comparison measures the hilt direction in the frame of the primary hand against the closest of the 35 original JA cuts. In 1.6 the selected trials blend toward the matching JA grip, then solve the arm with the corresponding forearm plane. Blade aim, hilt position and arm lengths stay constrained. A measured grip correction is optional per candidate. The fit table records it along with the spine, aim, reach, elbow and boundary settings. Reports now include the change in blade-tip velocity at both ends of a cut. Both the compressed poses and the new settings are part of each review's identity.

In the individual packed-pose trials, the worst grip discrepancy on the right-to-left Strong cut from `mace_atk_fl` fell from 47.5 to 5.1 degrees. The blade-tip RMS distance from JA was 4.81 game units. The Anakin rising Medium cut `BOTH_A2_BR_TL` reached 1.84 degrees of grip discrepancy. Direct conversions reproduced the two saved pilot motions byte for byte. The two candidate clips for that rising cut showed no hilt or blade crossings on the six test bodies. Arm and bracer contact is recorded separately from hits to the torso, head or legs. The Strong cut still grazed the Desann bracer at 7 of 33 samples, compared with 11 for the JA control.

These are isolated trials. The other rising Medium cut, `BOTH_A2_BL_TR`, missed a real target in version 1.4. A favorable projected reach cannot clear this case. Recheck it against the same target in the game and keep the old capture for comparison. No vote, production binding, combat reach or damage rule changes with this checkpoint.


## Second-cut rules and timing

The original 35 contact trials plus 35 follow-up requests ran in OpenJK MP with stock assets at 40 server frames per second, 25 ms per engine frame and 8 ms per movement increment. The first comparison matched 64 paths and 64 clocks. The six remaining requests were all in Strong. In each, a second input was present, but `PM_SaberKataDone` returned to stance because the next cut did not carry momentum through the end quadrant. No production move selection changed.

The review now uses the 135 to 215 degree window on the second stroke of a fresh Strong pair. All 49 angles were checked against both `saberMoveTransitionAngle` tables, including the Q_B row and the authored 215 values. Among the 245 possible second inputs in five styles, 30 Strong requests should return to ready, 24 should connect directly and 191 should use an intermediate animation. These expectations concern ordinary JA play on foot. Interruption, longer chains, vehicles and JK2 rules have their own checks. The right-to-left Strong cut followed by another right-to-left cut counts as two only if the second active move actually starts.

Replaying the reported paths against the updated preview gave 70 matching animation lists and 70 matching lists of initial timers. Each of the 35 follow-up requests is visible on the first attack at least four times with 66 ms or less remaining. The engine accepted 29. These are the initial stock results. The 245 live pairs remain to be tested. `tests/rots/style_probe.py --grid` checks the larger schedule against the recorded second request, actual attack buttons, movement direction, recovery, transition and timer sequence.


## Movement, held commands and native hit geometry

The command comparison reads contiguous held key pairs on each unopposed axis in the native client. Check the game commands after `CL_CreateCmd`. A regular 1,837-axis replay lost six before the fix and zero after. At uncapped speed the same 600 holds lost 76 before and none after. In the regular pair, 27 simultaneous down and up requests produced no block plus jump before and all 27 after. The isolated controller sweep covers four directions and four starting histories. Across 13 supported classes, `1110011` entered a Force Run action in 52 of 208 inputs. The revised pattern `0101111111111111` did so in 208. The other 32 requests were the two classes with special RunF substitutes, which do not offer that branch. Use `input_probe.py` for the two sets of captures.

`run_probe.py` aligns the 35 independent RunF pictures on source ticks 26 through 94 with the previous completed floor sample and current action phase at 60 Hz. In the affected earlier listen run, a steady press entered ForceRun and traveled an extra 111.51 units. A second baseline already matched. The repaired 85%, 100% and 118% measurements gave 149.78, 176.22 and 207.94 u/s, with phase error zero and maximum travel difference under 0.011 u. This was an intermittent input issue. The source root scaling was correct. One 2,974-interval scripted test recorded 1,398 unconstrained animation-only steps. Server displacement differed from the intended vector by at most 0.00014 u. This comparison does not imply zero sliding under all soles.

On a private server, the two clients using the 5% simulated drop setting showed a largest gap of 31.03 and 22.18 u between local player state at display time and server position at the same command. Anakin was still idle during a server hit reaction and Obi-Wan was still guarding during a parry reaction. Largest first-acknowledgement position errors were 2.64 and 19.99 u. Different body sizes, build and server rate also varied. The measurements describe transient discrepancies. They cannot isolate the effect of loss. The single-client control matched all 1,657 play acknowledgements and 4,967 displayed samples. Treat short windows around forced placement separately. See `prediction_probe.py`.

The isolated Anakin capture used the game's fallback hilt. Of 41 active samples, 10 landed on collision ticks and 23 had two active neighbors. The per-endpoint probe now separates sideways offset, axial overrun and distance outside the rounded capsule. A fast sweep's estimated chord, including scripted width and length, left the visible tip up to 18.11 u outside. This measurement is independent of the discrete victim test. Preserve the authored capsule. Remeasure with the configured Plasma hilt before making a comparison for the installed model.


## Two development packs per review

A review can test both proposed cuts against the same JA control. Run the existing
`python -m rots_core.ja_review` command with `--alternatives` in a fresh directory.
The primary pack still takes the first study only if eligible. The second pack
under `alternatives/` contains eligible second choices only. Neither pack is
a selection manifest. Use one pack at a time in a separate test directory.
An excluded or absent choice retains the stock motion. The primary export,
the second export and the decision file have separate paths.

Use `tests/rots/style_probe.py` on captures with the same input sequence and
test geometry. Pass `--compare REPORT CONTROL PRIMARY` and
`--compare REPORT CONTROL SECOND` in one call to `rots_core.ja_contacts`.
The review joins the recorded traces by slot, control run, trial, position,
weapon and defense. It requires the complete control capture to agree.
A first hit and a recorded blade pose can come from different server times.
Damage is the observed result of the encounter, including idle contact, and
the preview never substitutes it for a precise collision point.

The retargeting viewer decoded all 6,300 samples of 35 paired comparisons.
The comparison reader reproduced the previous 14-slot run and retained 21
encounters when that same report was supplied twice. The missed yellow
rising cut still reads 24 versus 0 damage in that earlier build. Direct live
comparison of the new alternate packs is pending. No candidate has been
approved or installed. Separate stock runs against the OpenJK MP comparison
also agreed on all 28 additional rear, side and timing cases at a 25 ms step.


## Follow-up coverage, overhead fit and gait checks

The report now checks the 245 individual requests, including all 30 fresh
Strong inputs that return to ready. The remaining requests take 191 bridges
and 24 direct links. A check for 30 direct links had survived from the
earlier catalog that incorrectly let every Strong pair chain. The revised
report ran on all 35 slots and wrote 46 proposal or stock rows. Both the
conversion suite with local game data (397 tests) and the combat analysis
suite (74 tests with the paired scene work in the development checkout)
passed. The conversion run includes the eight new route and garment tests,
six alternate pack checks and eight stride checks.

The Reborn waist flap touches the pommel at sample 36 of the yellow overhead.
JA and both proposals have the exact same 53 matrices, hilt and emitter at
that authored key. The report retains this garment contact. Only that kind
of exact stock repeat on a key is exempt from the body test. A changed
matrix, another surface, an interpolated crossing or a blade crossing still
blocks the candidate. The earlier red Vader study touched the same garment
at nine changed samples. The revised pose uses 0.50 wrist and 0.80 forward
guidance. On all six bodies the new study had no blade or non-arm hilt
crossings. Desann still has forearm contact, also seen on stock. The
largest reach shortfall fell from 8.81 to 7.08 units and the tip RMS
difference from 4.26 to 3.34. These are geometry observations. The live
outcome remains unconfirmed. Keep testing both candidates and the JA control.

For converted locomotion, keep the supplied landing cues during the large
Yoda leaps after verifying actual support at the cues. The alternating foot
search is for walking and running cycles. Apply reversal to authored
non-gait events as before. Full overlay validation is a separate step.

The optional native Grievous stride study is available from the conversion
directory. Supply the original extracted files, the matched v3 native joint
archive and the supplied character model archive. Use an empty output
directory. Only `--experiment` requests a new PK3.

```text
python -m rots_core.native_stride EXTRACTED JOINTS_PK3 MODELS_PK3 OUTPUT --cache CACHE
```

The corrected cycle changes 11 of 21 keys, only at the two hip, knee and
ankle chains. Actual packed keys must match the source before fitting.
Both ends, times and root travel remain unchanged. Over 40 intervals at 60 Hz
the summed horizontal displacement of the same low foot material on both
feet fell from 89.05 to 14.94 units at the 0.5-unit cutoff. This includes
intervals moved above the threshold. It is not a reduction in root motion.
The viewer permits inspection of raw distances as well as floor height.
The peak ankle target shift is 1.85 units or less, and the maximum measured
ankle packing error is below 0.012. The exporter rejects other clips and
skeletons. No change was applied to the installed native pack.

The server profiling reader now matches each numbered frame and all eight
timing columns to the CSV, including negative renderer contributions.
An SVPROF line with the words “per frame” is a summary. Rechecking the
earlier 16 matches gave 19,920 identical frames. The first detailed 24-bot
run also has 1,040 matched frames and six distinct profile windows.

## Timing, close contact and player prediction

An instrumented 40 Hz two-client match used a JA player and a native
fighter. The Strong DFA followed the 300 forward / 280 up launch with
300 / 274. First and final client passes matched all 292 server commands
through recovery for position, velocity, ground entity, saber move, style,
weapon time and torso animation. The player landed **on the other fighter**
at 385 ms. The attack returned to ready at 2337 ms. Use the clear-floor
run for the unobstructed 760 ms flight.

The legs disagreed on six commands on first prediction and four after
replay, all during the return, from +1510 through +1576 ms. These are
left/right foot-height poses while supported on player 1. The existing
PM_FootSlopeTrace implementation has identical tokens in the pre-integration,
current and OpenJK comparisons. This observation alone does not establish
the cause. Preserve the stance-on-slopes feature pending a controlled
comparison. The native player agreed on 910 of 913 acknowledgements
during play. Six of 1,600 displayed samples used another clip and the
largest position error was 2.888 units.

Run `tests/rots/duel_flight.py SERVER CLIENT OUTPUT --actor 0` on these
Pmove traces. Actor 1 can also be inspected. The CSV includes all first
and last fields, including leg IDs. Adding `--exact` makes any missing
or different command fail. The mixed sample deliberately fails this
strict check. The normal report does not count missing samples as matches.

The adjacent single-saber control set covered 16 keyboard cases. Late
Medium and crouched Strong each had one 8 ms difference in the wait
before attack input. Both match from the actual attack command to ready
at 1248 and 2248 ms. With saber throw trained, both attack keys invoke
the pull/throw path. Under a separate loadout with throw untrained,
the three actual katas on the restored Obi binding matched the MP
reference. Travel, in game units, and time to ready follow.

| Kata | Old conversion | Restored | MP reference | Timer in all three |
| --- | ---: | ---: | ---: | ---: |
| Fast | 5.017 | 0 | 0 | 2800 ms |
| Medium | 74.912 | 192.417 | 192.417 | 2752 ms |
| Strong | 202.063 | 98.197 | 98.197 | 2400 ms |

The 70-trial five-style baseline and the independent reference now match
on every observed move path, clock and damage record. Of the 35 follow-up
inputs, 29 entered another cut. Six Strong requests returned to ready as
required. Do not count the incomplete first 245-pair attempt. Its offline
bot timeout was shorter than the simulated schedule.

In the 52-case 25 ms contact series, the older development pack with
digest prefix `b7aa2629d5` lost three damaging contacts against stock
(trials 23, 25 and 36). Pack `1eca931d3d` recovered 23 and 25. Trial 36
is still the required live check on the later lower-left rising cuts.
The independent timing control for the 18-case rising-cut test matched
all 18 between the wall-clock and accelerated runs at the same simulated
step. The original source tables and user decisions have not changed.

## Paired motion audit

The supplied conversion test for the simple `*_gb.bnm` naming convention
accepts a match rate over 90%. The measured result is 36 of 39. For
each fourth tick it compares the leading partner marker to the reacting
body's first bone, using the Anakin rig on both sides. The medians above
one source unit are Grievous saber-lock break (15.856), Dooku knockdown
(3.759) and Dooku launch (2.886). These are source-pose diagnostics.

* With the original bindings at every tick, the Grievous lead marker
  matches the standard human reaction to a median 0.391 units. The marker
  from the Grievous reaction matches the human lead to 0.048. Comparing
  two Grievous roles is a different check. No Grievous-specific break
  appeared among the indexed original lock-break recordings.
* Offsetting Dooku's two reacting poses by two ticks reduces the full-rate
  median to 0.316 and 0.203. All six original Dooku captures instead show
  both slots at equal frame numbers throughout 758 overlapping ticks.
  Read the pair_Dooku X, XX, Y, YY, behind and blocked grab trials.
  Do not change the animation clock on this evidence.
* Keep these findings separate from the live scene failures. The 36
  two-actor A2 and C scenarios do not play either Dooku throw or a
  Grievous-specific break. Do not equate a threshold test with exact
  paired placement. When reproducing the Dooku knockdown check the grab
  handoff first. At tick 61 the recorded victim is still in Grab_GR,
  while the replay has already entered the next sequence. At tick 92
  the victim's heading differs by about 30 degrees. This remains open.

## Directional input checks and damage receipts

The 70-trial checks now require every exposed cut and follow-up exactly
once, the opening direction, defender commands and both actual paths and
clocks. The 245-pair grid uses the same checks. Every follow-up needs a
real second input, even when Strong must return to ready. The 70 cases
passed on both the independent MP reference and the current JA baseline.
The optional `style_probe.py --targets` check expects each eligible slot
at seven exposed locations, followed by auto defense, block and an attack.
It verifies the defender's recorded commands against the expected inputs. Interrupted attacks are possible in those last three tests.

The single-stroke review includes a per-target comparison. It joins
only captured motions with matching frame bytes, blade, test location,
equipment and guard setup. The first ready command starts a separate
interval for incidental damage. A late point cannot turn a missed attack
into a success. Missing recovery stays unknown. The CSV output from
`rots_core.ja_contacts` is `damage-by-take.csv`. The table and chart are
evidence beside the decision manifest. They never select a replacement.

The earlier 14-slot comparison has 21 eligible control cases and 16
matching development takes. Fifteen preserve the hit-or-miss outcome and
one loses damage. This is coverage of the available samples, not equal
damage. In two exposed rising-cut tests the old candidate dealt 10 versus
35 at 448 ms and zero versus 24 at 440 ms. The latter is trial 36.
The revised table opened and selected both layouts in the offline
viewer. All 14 slot views fit a 390-pixel viewport. All 81 probe tests
and the eight contact-overlay unit tests passed.

This branch does not allocate player EF2_NOT_USED_1 or any new wire
fields. Check the per-frame JA style restrictions when combining it
with the separate Desann/Tavion branch. Native fighter style is a
placeholder and its saber state must remain under native control.


## Focused review of Yellow and Tavion

The development viewer can switch between six JA bodies with identical right-hand attachment geometry. Switching preserves the camera, selected take, animation phase and decisions. The preview stores no modified game assets in the checkout.

After generating the main review and its server traces, run this from tools/rots. Use the same primary and alternate captures as ja_contacts, and use the styles.csv produced by style_probe with --targets.

```
python -m rots_core.ja_focus REVIEW REPORT/styles.csv FOCUS CONTROL PRIMARY ALTERNATIVE
```

Open the focused HTML locally. Retain its own catalog and exported choices together. The catalog hash is deliberately different from the five-style review. Rejected and pending takes cannot be imported as approvals. The guard here is a review filter. It never changes combat rules. Each selectable take must preserve hit or miss in all ten measured layouts. Damage and timing are separate checks. Trial rows include interrupted attacks even when fewer than two complete samples prevent drawing a blade trace.

In the first pass, 170 target layouts ran on each of three builds. Of 510 trials, 431 followed the expected route and timing. For Yellow and Tavion the focused report compares 16 takes across 160 encounters. Seven takes in four slots preserved the ten binary outcomes. Nine need work, including two unguarded misses on Tavion left to right. These observations apply to the measured layouts. They are not a claim of identical collision on every model.


## JA_AnimForge and independent playback

The latest direction supersedes the earlier requirement to fit every candidate into a JA cut timer. Preserve an uncut source and its original speed by default. JA timing is an optional comparison. Longer proposals may remain longer. Keep decisions per destination moveset, independent of style and donor. Use [JA_AnimForge](JA_AnimForge.md) for the picker, conversion and decision workflow. Earlier constrained studies are available as explicit excerpts. Their hit comparisons are not evidence of full donor gameplay.

In the first portable shortlist 31 fitted takes refer to 26 full sources. Across those 2,139 ticks both full-motion panes reached the final source frame. The JA start, cut and recovery timers matched each of 431 uninterrupted trial records. A live playback check verified separate loops and pausing only one pane. Export and import preserved the same slot on two separate destinations with different decisions. The new duration belongs to the proposal. Movement, blade activation, recovery and hit windows need a fresh in-game test for each accepted full move.


### B6 full-library review

JA_AnimForge now exposes 37 action groups, including the seven saber stances and the additional neutral guard. The five directional single-saber parries are also guard positions for Fast, Medium, Strong, Desann and Tavion. Dual and Staff use their own groups. A single physical slot has one choice per moveset even when it appears under several headings. Search All JA slots and All actions for the unfiltered catalogue.

The local export contains 1,426 JA targets and 2,273 source motions. Of these sources, 1,580 have complete JA previews. The remaining 693 support side-by-side reference only. The picker keeps all 17 destination profiles separate. The model rules use existing folders such as _humanoid_rots_obi for the rots_humanoid_obiwan profile. The Assets build packs assets/japro into japro-assets.pk3. Moving approved libraries there requires individual gameplay checks, compatible tags, verified model rules, release clearance and a rollback path. The source checkpoint ships no game data.
