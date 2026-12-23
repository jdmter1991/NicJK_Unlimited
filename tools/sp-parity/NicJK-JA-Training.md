# Academy training, combat and scene comparisons

23 December 2026

## What the camera audit establishes

The [campaign record](NicJK-JA-Camera-Progress.csv) covers all 34 Academy maps. **96 of 115** scripted camera starts have at least one pair of completed runs with matching command order. Of those, **24** passed the full timing and view checks at least once and **15** passed consistently. Each start is tracked by the script and instruction that enabled the camera. The total combines multiple replays. A teleported approach, a skipped scene, a protected fight and a complete unassisted playthrough are different tests. Only ordinary paired trigger replays count toward these totals.

The latest [Vjun III comparison](NicJK-JA-Training-Cameras.csv) reached the boss intro and the ending in both games on easy difficulty. Both clients used the male player profile, the same custom single saber and a 5× replay speed with the normal scene timeline intact.

| Vjun III | Intro | Ending |
| --- | ---: | ---: |
| Camera commands | 57 | 127 |
| Voice cues | 9 | 15 |
| Scripted animation assignments | 8 | 17 |
| Duration in each engine | 64.10 s | 99.25 s |
| Largest voice cue difference | 0 ms | 100 ms |
| View samples within limits | 1,205 / 1,205 | 1,791 / 1,797 |

The two scripts matched command order and animation assignments. The ending still needs six view samples checked, with a peak yaw difference of 0.493 degrees and a peak field-of-view difference of 0.413 degrees. Actor poses, lips and effects need visual review as well. The run went through the normal boss trigger. An earlier approach started the scene while the pilot was still fighting a staff user. A separate replay of that early path is needed.

## Mission handoffs

The [menu checks](NicJK-JA-Training-Menus.csv) record four single-client replays. The test build drew each page and sent input through the game's menu key handler. It verified the server's committed choice and checked the equipment on arrival. It did not issue a replacement map command. Each chosen mission returned to mission selection.

| First map | Player choice | Reached | Result |
| --- | --- | --- | --- |
| Yavin II | First mission tier | T1 Sour | 4 camera starts, 73 health |
| Academy 3 | Learn a style | T2 Rogue | 3 camera starts, 66 health |
| Academy 5 | Keep a custom single hilt | T3 Bounty | Both animation configurations reached the ending with 100 health |

For a compatible custom single blade, the Academy 5 construction page offers **Equipped**. The preview loads the current model, checks the blade attachment and keeps the configured color. The server independently checks eligibility. A second saber, multiple blades, a forbidden single style, a previous campaign hilt override or a stock numbered single hilt leaves the numbered choices in place. Staff and dual construction still require numbered hilts. Existing saves already represent a configured saber with zero hilt and color fields.

In these first four replays the selected concussion rifle received 300 metal bolts. Academy's stock menu grants 400. The rows retain that discrepancy. The successful bounty runs also predate the separate rifle dodge correction. Their results describe the menu handoffs on the tested build. Co-op readiness, restarts and the complete campaign still require separate verification.

## Other changes and evidence

- Health and shield pickups now give the Academy amounts, cap shields at the player's maximum and consume the normal pickup once. Vjun III recorded successive shield totals of 50, 75 and 100.
- Healing uses the Academy cost, intervals and interruption rules. The client attaches the healing effect to the chest. Protect uses a single activation cost and rank-specific mitigation before armor. Tests include taking damage with Protect active.
- Player concussion shots use the Academy damage values. Force lightning handles absorption and the assassin droid shield interaction. A separate test reached the droid with 25 registered hits.
- Named breakable objects respect the intended attacker. The Tanaab chase still has a navigation issue. This change alone does not establish a successful final crane sequence.
- A saber damage trace is due at most once per 50 ms for an Academy actor. All blades share that decision. Pose updates and missile checks continue on intermediate frames. Across Vjun III, Taspir II and T2 Rogue the probe recorded 16,352 due checks after the first 100 ms with no interval below 50 ms. The direct T2 Rogue replay died, while the equipped menu route finished.
- Scripted gesture lengths use the active animation data. In the Academy 1 comparison, 34 talk gesture completions took 1,450 ms each. Individual randomly selected gestures can differ. This timing check does not verify every animation visually.

## Reproduce the source checks

From a shell with Node and a C++17 compiler available, run `node tools/sp-parity/run-training-checks.cjs . <fresh-directory>` from the checkout root. On Windows, use a Visual Studio developer shell. The runner compiles extracted production functions with assertions enabled and leaves the generated test files in the chosen directory. The checks include non-campaign controls, transitions between saber forms and independent blade clocks. They do not launch the game.

The public source package excludes game assets, player models, local recordings and raw logs.
