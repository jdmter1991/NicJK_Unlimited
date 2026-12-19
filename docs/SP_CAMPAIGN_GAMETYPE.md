# SP campaigns as a NicJK multiplayer game mode

Status: plan accepted 2026-12-19 (user: "add them as a separate game mode like FFA, TFFA etc are, OJP-style, but with
all SP functions"). Step 1 in progress.

An earlier attempt (a native "SP host" running the original SP engine code inside nicjk.exe) was removed from
NicJK on 2026-12-19 at the user's request; it is kept only as reference on the local branch
`reference/sp-host-attempt` (not pushed). The original SP game code to port from is OpenJK's `code/` and `codeJK2/`,
read from `E:\jedi academy modding archive\OpenJK-Rend2-tworld-support` - it is not copied into NicJK.

## The mode

- Gametype slot 5, `GT_SINGLE_PLAYER`, shown as **Campaign** (aliases `sp`, `coop`, `campaign`). Slot 5 is kept so no
  `>= GT_TEAM` comparison and no arena / UI type bit moves.
- Runs in the normal NicJK MP engine, game, cgame and UI modules: listen server or dedicated server, 1 or more
  players (co-op). Every existing NicJK feature (renderers, saber systems, bots, limits) stays.
- Cvars (`g_campaign*`): `g_campaign` (`ja` / `jo`), `g_campaignSkill` (the SP `g_spskill`), `g_campaignPersist`,
  `g_campaignLives`, `g_campaignSkipCutscenes`, `g_campaignLeader` (who is ICARUS's "player").

## Reference sources

| Source | Use |
|---|---|
| `code/game`, `code/cgame` in OpenJK-Rend2-tworld-support (JA SP) | the behaviour to match: ICARUS `Q3_Interface.cpp`, `g_camera` / `cg_camera.cpp`, entities, NPC AI, objectives, transitions (`G_ChangeMap`, `Player_RestoreFromPrevLevel`) |
| `codeJK2/game` there | the same for JO |
| OJP (`E:\jedi academy modding archive\OJP-src`, GPLv2) | the MP-side design: checkpoint spawns, script "player" target, camera PVS mirror, `cg_camera` port, SP entity and AI ports; not its own gameplay systems |
| JACoop (`JACoop-src`) | co-op semantics in SP scripts (checkpoints, pit rescue) |

Study notes (debug worktree, not in the repo): `debug-session/unified-sp/audit_ojp.md`, `audit_saber.md` (JA_SP / JO_SP
saber systems), `audit_jacoop.md` (JACoop quality-of-life features).

## Steps

| # | Step | Done when |
|---|---|---|
| 1 | Gametype plumbing: name and aliases, no warmup / fraglimit, all players allies, SP spawn points and spawn sequence, level change keeps the mode | a JA SP map loads as gametype 5 and players spawn at its start |
| 2 | Checkpoints and respawn: `target_autosave` as checkpoint spawn, ICARUS "player" = the leader, lives | dying respawns at the last checkpoint |
| 3 | Transitions with persistence: per-player SP `playersave` (weapons, ammo, Force, health), `spawntarget`, hubs, `+menu` briefing | t1_sour -> next map keeps the loadout |
| 4 | ICARUS camera bridge in the engine (`I_Camera*` -> game), `CS_CAMERA`, full `cg_camera` (roll, track, distance, paths), server PVS mirror | stock `.IBI` cutscenes play |
| 5 | ICARUS completion: the ~85 `NOT SUPPORTED IN MP` commands | every Q3_ command of the SP game exists |
| 6 | Missing SP entities and NPC classes / AI (Animal, AssassinDroid, BobaFett, Civilian, HazardTrooper, RocketTrooper, SaberDroid, SandCreature, Tusken), `g_entities[0]` audit | every entity of every JA map spawns |
| 7 | Objectives and datapad (server table, cgame / UI), mission status and failure | objectives show as in SP |
| 8 | Cinematics: in-game RoQ, skip, fades, dissolve, credits | the intro and ending play |
| 9 | Limits for SP maps (`MAX_FX` 64 -> 128+, `MAX_SOUNDS` 256 -> 380+) and a play-through of every JA map | the JA campaign plays start to end |
| 10 | Campaign save / continue (map, checkpoint, players' state, cvars) | save and continue |
| 11 | JO campaign (`g_campaign jo`: JO entities, animations, ICARUS data, JK2 saber/movement code already in NicJK) | the JO campaign plays start to end |

## Step 1 as built

(filled in as it lands)
