# Academy encounter replays and camera timing

23 December 2026

A timed move, pan, zoom or fade starting as a mid-level camera turns on now uses the preceding 50 ms tick in NicJK. OpenJK stamps these blends with its last rendered client time. The old guard waited for a later script tick and missed the first blend. Map startup keeps its existing clock. Instant cuts, ROFF playback, script dispatch and character animation timing are unchanged.

## Measurements

Visible 5× replays used the stock humanoid overlay, male `nicsithsidious_vanilla/default`, `saber_sidious_hd` and difficulty 0. Both engines used invulnerability, trigger relocation and combat inputs. The scripts selected and started the cameras. The replays did not directly kill bosses or force a level exit. These are isolated encounter checks. They do not establish normal combat balance, uninterrupted campaign completion or visual parity for every actor. They are excluded from the normal 85/115 camera ledger.

| Camera | Before | Updated | Result |
| --- | ---: | ---: | --- |
| Taspir II, light choice | 928/928 | 928/928 | Both lasted 50.95 s |
| Taspir II, light ending | 699/699 | 699/699 | Both triggered kor1 after 37.10 s |
| Taspir II, dark choice | 1,084/1,209 | 1,209/1,209 | Peak yaw difference fell from 0.161° to 0.087° |
| Taspir II, dark ending | 813/813 | 813/813 | Both triggered kor1 after 43.85 s |
| Vjun III, boss intro | 1,013/1,206 | 1,206/1,206 | Peak FOV difference fell from 0.281° to 0.033° |
| Vjun III, outro | 1,716/1,796 | 1,796/1,797 | Both triggered academy5. One FOV sample exceeded tolerance |

Each fraction counts comparable view samples within one position unit and 0.15° on each angle and FOV. Counts vary with camera duration and the samples available around cuts. The reports also compare camera commands, actor assignments, voice cues and timing. A passing camera comparison does not certify facial motion, equipment or beam direction.

The remaining Vjun III discrepancy occurred at 86.25 seconds, near the end of the scepter's 1,050 ms zoom. The interpolated FOV was 60.404° in OpenJK and 60.097° in NicJK. Recheck at native speed before changing the endpoint. Taspir II still has framing differences at sites 93, 94, 95, 101 and 102. Site 100 did not fire on these routes.

## Reproduction

Rebuild the game module with the camera change. Rebuild the SP trigger probe so its light choice uses the one-shot input read by the console loop. An appended console command could wait behind the repeating input script.

Use `Run-SpeedCampaign.ps1` with a fresh tag for each run, `-TeleportTriggers -Stock -Skill 0 -Speed 5 -Engine both` and either `-Maps taspir2` or `-Maps vjun3`. Set `NICJK_QA_PROTECT=1` only for these encounter checks. Set `NICJK_QA_ROSH_CHOICE` to `light` or `dark` on Taspir II. Clear both environment variables afterwards. The ordinary trigger report rejects marked protected runs. To compare separate captures, run `node compare-protected.cjs SP_RUN NICJK_RUN FRESH.csv`. The checker verifies actual protection in the logs, map, input route, difficulty, camera sites, profile and encounter order. The Taspir II check requires the corresponding ending and exit to kor1.

The compiled clock assertions cover fresh and continued map loads, the first active blend, missing player, camera off and skipping. The trigger and speed report tests passed. A blocked choice run was rejected. The normal coverage report rejected a marked protected run.
