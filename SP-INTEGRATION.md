# NicJK single-player integration

The first commit preserves the exact source tree of NicJK_Unlimited afb5590846b1aff51f7f2aef948893c2308e1f01. The second adds 59 campaign changes and a [paired cutscene runner](tools/sp-parity/README.md). [Test results](tools/sp-parity/clock-QA.md) distinguish camera coverage from completed normal-speed comparisons.

Clone main for the complete integrated source. To transfer just the game changes onto the original source, run `git diff --binary $(git rev-list --max-parents=0 HEAD) HEAD --output=campaign.patch -- codemp` in the clone, then use git apply --check and git apply on that patch in a clean checkout of the original revision. The original game data and custom player pack must be provided separately. The runner accepts -GameData, -OpenJK, -NicJK and -Bench to override local paths. Never publish raw game data, saves, captures, or test profiles.

The [camera follow-up](tools/sp-parity/camera-QA.md) fixes script-relative camera paths and NPC headings. Run `node tools/sp-parity/test-camera.cjs` to check the reporting logic without starting a game. For real client runs use the runner instructions. Keep output outside this checkout.

The [Academy5 follow-up](tools/sp-parity/academy-light-QA.md) adds campaign actor lighting and checks facial animation, gaze targets and movement.

The [Navigation and hilt checks](tools/sp-parity/navigation-QA.md) report covers scripted navigation, moving belts, the Sidious test profile and the remaining discrepancies.

The [Campaign progress and movement checks](tools/sp-parity/campaign-status.md) report covers cinematic walking and running speeds, Korriban branch selection, the full plan and remaining tests.

The [Vjun3 and Korriban campaign checks](tools/sp-parity/motion-status.md) report covers cinematic routes, equipment, camera clock alignment and progress through the full plan.

The [Academy 5 and Korriban actor measurements](tools/sp-parity/turns-status.md) report covers script timing, body orientation and paired eye and hand positions and progress through the full plan.

The [camera start audit](tools/sp-parity/camera-status.md) covers 115 script instructions, controlled opening views and live map starts.

The [accelerated gameplay checks](tools/sp-parity/speed-status.md) separate real map exits, incomplete routes and process failures.

The [trigger runner](tools/sp-parity/TRIGGERS.md) and [comparison notes](tools/sp-parity/trigger-status.md) separate conditional camera starts from ordinary gameplay and the controlled fixtures.

The [prisoner escape replay](tools/sp-parity/prisoner-status.md) covers nested ICARUS targets, the escape cast and remaining gameplay failures. The cumulative trigger tables include the earlier failed attempts.

The [NPC blaster and campaign replay](tools/sp-parity/escort-status.md) compares runs with verified difficulty. See [the trigger guide](tools/sp-parity/TRIGGERS.md) for reproduction.

The [hallway comparison](tools/sp-parity/hall-status.md) records the actors that actually fired the T2_Rancor reinforcement trigger.

The [aim and movement replay](tools/sp-parity/impact-status.md) compares projectile contacts and player damage after the escape camera.
