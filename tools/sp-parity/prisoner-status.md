# NicJK campaign replay · T2_Rancor and Academy 5

22 December 2026 · NicJK development worktree based on afb559084 · OpenJK SP reference

## What changed

The first callback for a switch could start another ICARUS command. That command reused the shared request buffer while NicJK was still searching for entities with the original target name. On the first cell switch the name changed from `spec1_script` to `H`. The next four prisoner spawners never ran. NicJK now copies the complete use request before dispatch. The target survives nested calls. The general callback change affects any script issuing this command.

Campaign prisoner spawns now use the OpenJK elder flag and the unarmed defaults for elder and prisoner NPCs. Explicit NPC types and the rifle and pistol flags retain precedence. Other game modes keep their existing loadout rules.

Before the change the short replay opened four cameras and closed three. On the fixed stock route four named prisoners were present at trigger 680 in each client, all at 100 health with weapon 0. Both clients closed the escape scene. All six T2_Rancor starts ran in order on the longer route. This resolves the original camera stall.

## Paired replays

The counts are camera, voice and animation commands captured between the executed camera start and its ending. Each row represents one paired attempt. The final column describes the route after the camera, with SP first.

| Test | Camera | SP counts | NicJK counts | SP / NicJK duration | Peak camera timing difference | Camera list | Route stop |
| --- | --- | --- | --- | --- | --- | --- | --- |
| Stock short | Escape | 17/3/3 | 17/3/4 | 27650 / 27550 ms | 100 ms | matched | route-end / mission-failed |
| Stock full | Escape | 17/3/3 | 17/3/3 | 27650 / 27550 ms | 100 ms | matched | route-end / mission-failed |
| Stock full | Academy 5 | 37/14/15 | 37/14/15 | 87500 / 87200 ms | 300 ms | matched | exit-trigger / exit-trigger |
| MD full | Escape | 17/3/3 | 17/3/3 | 27650 / 27550 ms | 100 ms | matched | route-end / route-end |
| MD full | Academy 5 | 37/14/15 | 37/14/15 | 87500 / 87200 ms | 300 ms | matched | exit-trigger / exit-trigger |

The full stock route reached camera IDs 47, 49, 50, 51, 52 and 48. The escape ran for 27.65 seconds in SP and 27.55 seconds in NicJK. The sampled camera positions differed by up to 17.76 game units and yaw by up to 2.022 degrees. The short route recorded an extra animation request for the third prisoner. Its BOTH_CIN_5 started before the camera in SP and after it in NicJK.

On the stock Academy 5 retry both clients requested 37 camera commands, 14 voice cues and 15 animations and reached the saber menu. NicJK finished 300 ms earlier. The accelerated checks do not certify rendered poses, character gaze, lip movement, saber attachment or sound playback.

## Remaining issues

- **Prisoner survival** remains unresolved. In both fixed stock replays NicJK fired MISSIONFAILED_PRISONERS after the camera ended. SP reached the end of the scripted route. The MD replay recorded three prisoner deaths in NicJK and reached the route stop before any scripted failure. The runs have different observation times and bypass normal combat. Compare attacker, damage, path and escort events on a combat run before changing prisoner AI.
- **Yavin 2** reached the tier transition in both clients. Camera 14 still differed by up to 850 ms and NicJK recorded an extra voice cue. Both Hoth 2 camera sequences matched. Both Hoth 3 runs ended in player death, with an additional camera seen on NicJK.
- **Attempt accounting** now stops for a scripted mission failure or restart even when the player is alive. Before this correction an automatic restart doubled one diagnostic count. That run is kept only in the diagnostic extracts. The longer load window allows up to three minutes while a client continues writing output, with a 65-second silence limit. The earlier Academy 5 SP timeout and NicJK Rancor timeout remain visible in the evidence.

## Coverage and reproducibility

The campaign ledger now has **77 of 115 camera starts** with a matching sequence through an ending in both clients at least once. This was 76 before the prisoner fix. 38 starts still need paired observations. 16 met every measured limit at least once, and 15 did so consistently across the recorded attempts.

The cumulative report includes the earlier 34-map sweep and these five focused maps. It contains multiple builds and preserves one-sided attempts and earlier stalls. 63 starts matched on every recorded attempt. Failed loads and one-sided observations lower this number. This run adds no normal gameplay completion.

The visible clients ran one at a time at a requested 6× speed. The player was male nicsithsidious_vanilla/default with one saber_sidious_hd and no secondary hilt. Stock tests used the vanilla humanoid overlay. The MD test kept the installed per-model configuration. The QA modules sampled the inputs, cameras and actors. The SP probe uses a corrected diagnostic message for missing affect targets. Both engines warned about early references to prisoner targets.

The evidence archive includes the focused report, diagnostic extracts, source and binary hashes, actor samples and the cumulative ledger. See TRIGGERS.md in the runner for the two switch orders. The incremental source patch is relative to snapshot 994f50489fb1f8b4c9d15337617282db69de9c43. The integration bundle includes the changes already.
