# NicJK campaign replay and NPC weapons

22 December 2026 · Jedi Academy · Debug integration

## What changed

The campaign's ground NPCs now use SP blaster velocity, damage and aim rules. At Normal difficulty, the first paired run measured 2,300 units per second and 10 base damage in NicJK against 1,150 and 12 in OpenJK SP. The updated NicJK probes measured 1,150 and 12. Primary and alternate bowcaster fire now use 12, 24 or 36 base damage per NPC bolt on Easy, Normal or Hard. The charged spread, velocity range, flight and bounce behavior follow the reference. Damage applied after a hit still varies.

The change is in `codemp/game/g_weapon.c`. The new code checks for a campaign NPC with a client and excludes vehicles. The player, ordinary multiplayer, map shooters and the user's animation overrides retain their existing handling. NicJK still uses its own damage categories and hit-location modifiers. This test covers weapon behavior before impact separately from the damage a prisoner actually takes.

## How to read the runs

The nine earlier trigger batches covered 67 attempts per engine. Their final configs all saved `g_spskill 0` for SP and `g_npcspskill 1` for NicJK. The two earlier movement batches covered another 34 attempts per engine with the same saved settings. Those records lack per-map readbacks. Keep their camera observations, but do not rely on them for same-difficulty combat comparisons.

The updated runner selects Normal by default. It records each engine's effective setting after map load, rejects mismatches during comparison and keeps historical coverage separate. The new tests used male `nicsithsidious_vanilla/default` with a single `saber_sidious_hd`, the corrected character archive, and `japro-assets` in NicJK. Each run opened a visible local client. The probe used a fixed 50 ms simulation step, accelerated playback and the SP simulation audio clock. It measured script, camera and game events. Audio quality, facial motion and body alignment still need normal-speed visual checks.

## T2_Rancor

The route visits switches 198, 199, 789 and 197, then the escape area at 680. The probe checks the four named prisoners, the executed camera instructions and the first gameplay sample after camera 48. It observes roughly 38 seconds unless the mission ends sooner. No one protects the prisoners after camera control returns. A route end only means the observation finished.

| Pair | SP deaths at 20 s / end | NicJK deaths at 20 s / end | SP observed | NicJK observed |
|---|---|---|---|---|
| Current difficulty, before weapon changes (`equalstock`) | 0 / 2 | 1 / 4 | 38.35 s | 30.30 s |
| Rifle only (`aimstock`) | 0 / 3 | 3 / 4 | 38.00 s | 22.25 s |
| Rifle and bowcaster, stock (`bowstock`) | 1 / 3 | 0 / 4 | 38.00 s | 32.05 s |
| Rifle and bowcaster, MD (`bowmd`) | 0 / 2 | 2 / 4 | 38.00 s | 26.45 s |

Each row uses a new SP reference replay. Only NicJK changes between stock and MD. These are individual runs with varying AI behavior. Four NicJK mission failures and zero SP mission failures show a reproducible problem in this route. The differences between individual rows do not establish whether either animation setup improves survival.

The paired runs covered camera sites 47, 49, 50, 51, 52 and 48 in that order. The escape started with four healthy, unarmed prisoners. The camera order alone does not establish a visual match.

The first two NicJK runs recorded six bowcaster hits each at 42–65 applied damage. With both fixes and stock animations, 14 bowcaster hits landed at 20–31 each. The four prisoners survived the first 20 seconds, then all died by 29.95 seconds. Correcting individual shots did not solve the mission failure.

The hallway trigger at entity 398 can spawn a Gran and a Weequay. In the first two NicJK runs, a mercenary reached the hallway boundary and the second Weequay appeared in the same 350 ms sampling interval. Those SP runs showed no such crossing. The script's earlier removal of the first Weequay worked. An additional NicJK-only test with `g_npcSmart 0` still saw reinforcements, this time with repeater damage from a Trandoshan. Three prisoners died in that test. The default AI setting remains unchanged. Log the actual activator and compare enemy acquisition, chase goals and repeater behavior next.

## Campaign camera coverage

The revised Yavin 2 route reached Kyle's post-droid camera, site 13, in both games in `duelretry`. Each executed 12 camera commands, five voice cues and one animation request. The sequence lasted 23.45 seconds in OpenJK SP and 23.35 seconds in NicJK. The largest command offset was 100 ms and the largest voice offset was 50 ms. Only 253 of 461 paired views met every view tolerance. The largest position difference was 4.465 units, with up to 0.626° of pitch and 0.884° of yaw difference. This counts as matching commands, with a visual discrepancy still open.

On Yavin 1B, OpenJK SP played the puzzle camera at site 8 after the tree and two howlers. NicJK left one howler alive in the first attempt and died in the longer retry. On Vjun 3 both players died near the last door before the boss camera. The two Yavin 2 tier transitions came from trigger runs and do not increase the count of nine maps with verified gameplay exits.

The campaign ledger now has 78 of 115 sites with matching camera sequences through an ending at least once, up from 77. Of the 37 remaining sites, 36 have no trigger observation and one was seen only in SP. Across the cumulative sample, 16 sites met every measured limit at least once and 15 did so consistently. The 10 new paired attempts per engine covered four maps at verified Normal difficulty. They matched 13 camera sequences and none of those 13 passed every measured limit. An additional NicJK-only test with the AI setting off is listed separately in the escort data.

The two Yavin retries extended combat without changing the level scripts. The runner now waits up to 60 seconds for the howlers and 105 seconds for the saber droid. The earlier attempts remain in the data. A failed fight can leave a camera unobserved, which does not establish a script defect.

## Verification

The deterministic weapon fixture compiled the relevant functions from both local source trees with test replacements for random values, aiming and projectile creation. It passed 504 rifle comparisons, 1,764 bowcaster comparisons and three control cases. These checks cover branching, shot parameters and spread before world physics. Separate runner tests cover difficulty selection and readback, resume checks, actor sampling, mission failures, camera pairing, route inventory and report filters.

The Force setting is `g_forceBothSides`. The campaign enables mixed light and dark powers regardless of its saved value. A prior multiplayer test recorded Heal and Lightning together with `g_forceBothSides 1`.

The NicJK x64 Release game module built with zero warnings and zero errors. The isolated test module and the probe rebuilt from the edited source used identical instrumented weapon source. The visible tests used the instrumented builds. The Steam installation was left unchanged in this pass.

In the focused evidence archive, open `index.html` to review both clients. Use `pairs.csv` for the camera comparison, `fights.csv` for the Yavin and Vjun 3 attempts, and `escort/hallway.csv` for the prisoner comparison. In `fights.csv`, the destination on a camera row is the most recent attempted destination. The previous frame timestamp is an approximation. The original spot checks and the cumulative ledger cover different sets of attempts.
