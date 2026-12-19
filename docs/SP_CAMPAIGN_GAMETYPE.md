# SP campaigns as a NicJK multiplayer game mode

Status: plan accepted 2026-12-19 (user: "add them as a separate game mode like FFA, TFFA etc are, OJP-style, but with
all SP functions"). Step 1 done, step 2 built, step 6 (NPCs) in progress.

The original SP game code to port from is OpenJK's `code/` and `codeJK2/`, read from
`E:\jedi academy modding archive\OpenJK-Rend2-tworld-support` - it is not copied into NicJK.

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
| 5 | The FULL ICARUS port (user, 2026-12-19): every SP Q3_ set / get / command (Q3_Interface.cpp), the SP-only set names, cameras, so every SP script runs exactly as in SP | every Q3_ command of the SP game exists and behaves as in SP |
| 5b | The SP weapons (user, 2026-12-19): WP_SCEPTER, WP_TUSKEN_RIFLE, WP_TUSKEN_STAFF, WP_NOGHRI_STICK, WP_JAWA, WP_ATST_MAIN / SIDE, WP_BOT_LASER, WP_TIE_FIGHTER, WP_RAPID_FIRE_CONC, SP's WP_BLASTER_PISTOL - game, cgame and effects | the SP scripts and NPC files arm everyone as in SP |
| 6 | ALL SP NPC classes and the logic they need (user, 2026-12-19): every SP AI file and function, the class-specific code in combat / saber / pmove / animation / Force, NPC stats keys, behaviour states and group AI; missing SP entities; including the class-specific boss logic (Rosh and the Kothos twins: `Rosh_BeingHealed`, `Rosh_TwinPresent`, `Rosh_TwinNearBy`, `Kothos_HealRosh`, `Kothos_PowerRosh` in AI_Jedi.cpp and their hooks in g_combat.cpp / wp_saber.cpp - only partly ported in OJP, where the vjun3 heal never triggered); also (Animal, AssassinDroid, BobaFett, Civilian, HazardTrooper, RocketTrooper, SaberDroid, SandCreature, Tusken), `g_entities[0]` audit | every entity of every JA map spawns |
| 7 | Objectives and datapad (server table, cgame / UI), mission status and failure | objectives show as in SP |
| 8 | Cinematics: in-game RoQ, skip, fades, dissolve, credits | the intro and ending play |
| 9 | Limits for SP maps (`MAX_FX` 64 -> 128+, `MAX_SOUNDS` 256 -> 380+) and a play-through of every JA map | the JA campaign plays start to end |
| 10 | Campaign save / continue (map, checkpoint, players' state, cvars) | save and continue |
| 11 | JO campaign (`g_campaign jo`: JO entities, animations, ICARUS data, JK2 saber/movement code already in NicJK) | the JO campaign plays start to end |

## Required tests

- **vjun3, the final fight** (user, 2026-12-19): when rosh_dark is at low health he becomes invulnerable and the Kothos
  twins heal him with their beams. It never triggered in OJP; it must work here.
- t1_sour from the start (the first test map), then every JA map in order (step 9).
- **Co-op** (user, 2026-12-19): several players must be able to join and play the full campaign together. Every ported
  SP piece works for any number of players - no "the player is entity 0" code, the scripts' "player" is the campaign
  script player (the others follow its scripted moves), cinematics, objectives, level changes, menus and saved loadouts
  for all of them. Each step is tested with at least two players (a second client or a bot).

## As built (2026-12-19)

Step 1 (gametype plumbing) - done, tested on t1_sour (the player spawns at the map start, the map's scripts run):
- gametype 5 shows as Campaign, aliases sp / coop / campaign; no frag, score or time limits and no warmup
- players join straight into the level (no spectating first, no force setup menu - g_session.c, w_force.c)
- `codemp/game/g_campaign.c`: SP spawn selection (the level change's spawn target, else an unnamed start; spawnflag 2
  drops to the floor; co-op players get a free spot beside the start), spawn-point targets fire once per map, the
  campaign level change (`target_level_change`: next map in the same mode, `g_campaignSpawnTarget`; `disconnect` ends
  the campaign; `+menu`: step 3)

Step 2 (checkpoints) - built: `target_autosave` = checkpoint (respawn there; spawnflag 1 brings the other players),
`target_secret` (sound and message; statistics in step 7).

Step 3 (transitions with persistence) - built, not yet played (g_campaign.c):
- SP's playersave per player: on a level change every player's health, armor, weapons, held weapon, ammo, holdables,
  Force powers known, Force levels and Force pool go into `g_campaignSave<client number>` (CVAR text, read and cleared
  by the next map; only after a campaign transition - a plain `map` starts afresh and also clears `tier_storyinfo` /
  `tiers_complete`, as SP's `map`). The first spawn on the next map restores it (SP's Player_RestoreFromPrevLevel);
  without KEEP_PREV (start spawnflag 1) health, armor (= max health) and Force are filled, as SP; NOWEAPON (64) takes
  the weapons. Sabers are MP's own setup (userinfo saber1 / saber2) and carry over by themselves.
- a new player (no save) gets SP's start: saber (STUN_BATON 32: stun baton) and MP's fists, no holdables, full health,
  armor 100 (0 at a KEEP_PREV start), his MP Force setup
- respawn: a dead player comes back with his snapshot - the last checkpoint (`target_autosave` snapshots every living
  player), else his state 2 s after his first spawn on the level (SP's reload); a dead player at the level change takes
  his snapshot along; a mission failure restarts the level with everyone's arrival state; a player who leaves frees his slot
- `target_level_change` keys as SP: `tier_storyinfo` (number or `++`) -> cvar on use, tier missions add themselves to
  `tiers_complete`, the tier victory / story sound (NO_STORYSOUND 2), `storyhead`, `saber_menu`, `weapon_menu`; HUB (1)
  is a plain transition (SP's loadtransition also saves the map - no MP savegames, no JA map uses it)
- `+menu`: SP opens its between-levels UI (`uimenu`): ingameMissionSelect / 1-3 / ingameGotoTier (briefing and mission
  select by `tier_storyinfo`, minus `tiers_complete`; 3 -> t1_inter, 5/11/17 also and 6/12/18 only academy2/4/6), then
  ingameForceSelect (+1 level on absorb / heal / mindtrick / protect / drain / grip / lightning / rage, max 3) and
  ingameWpnSelect (weapons and inventory cleared, saber + blaster pistol, up to two weapons and a throwable with SP's
  ammo); academy2/4/6 `+ingameWpnSelect` -> hoth2 / vjun1 / taspir1 (`weapon_menu`); academy3 `+saberstyleMenu` /
  academy5 `+saberMenu` -> tier 2 / 3 select. MP's UI has none of these screens, so the server runs them: players are
  held, the choices go to every console, `/mission <name|n>` (first pick wins, starts 10 s later, `/mission go` at once;
  none in 90 s: the first one), `/forcepoint <power>`, `/loadout <weapons..> [throwable]`, `/campaignmenu`; the picked
  mission's SP briefing string shows (BRIEFINGS_<MAP>). Not done: the menus' screens themselves (a UI port, OJP-style),
  SP's saber style / second saber choice (MP's saber setup instead)
- test: `g_gametype 5; devmap t1_sour`, give weapons / Force (`give all`), finish the level (or noclip to the trigger
  of its level change, targetname `end_level`), pick with `/mission t1_surprise`, `/forcepoint heal`, `/loadout repeater thermal`;
  on t1_surprise the loadout and Force are as picked, health / armor as SP's start (no KEEP_PREV); die before a checkpoint
  -> the same state again

Step 6 (NPCs) - started:
- the 10 SP classes base JKA MP lacked (appended to class_t, no existing value moves), the 13 SP NPCAI flags
  (NPCAI_WALKING moved to 0x00080000: SP's value is MP's NPCAI_CUSTOM_GRAVITY), FORCE_POWERS_ROSH_FROM_TWINS
- the 16 missing SP NPC spawn functions (NPC_spawn.c) and SP's per-type defaults (Kothos twins, Rosh, hazard
  troopers, Rax, heavy melee, boss / sub-boss characters)
- Rosh and the Kothos twins (NPC_AI_Jedi.c): Rosh_BeingHealed / TwinPresent / TwinNearBy, Kothos_HealRosh (beam,
  heal, invincibility), the twins' retreat and Force attacks, Rosh kneeling while undying; hooks: the undying death
  script rule in G_Damage (all SP bosses; Rosh waits while a twin lives), no knockdown while healed, a twin's death
  takes Rosh's twin powers and undying away, Rosh's twin powers only near a twin (WP_ForcePowerUsable);
  `client->invincibleTime` stands in for SP's PW_INVINCIBLE
- the full SP breakable model (`g_breakable.c`: pain, death with chunks / damage model / explosion, use, throw,
  gravity, all spawnflags, the TIE models) replacing MP's stub - breakables now break in every game mode -
  plus misc_exploding_crate and misc_gas_tank

ICARUS (step 5) - started:
- the 53 SP set names MP lacked are in the set table (they were silently ignored); bodies follow
- fixes: the FORCE_*_LEVEL / SABER_THROW / DEFENSE / OFFENSE map (MP's force order differs from SP's, SABER_THROW set
  Rage), SET_SABERACTIVE (was inverted, now switches to the saber first), Q3_Set copies its strings (the engine's
  shared buffer is overwritten by nested script calls), Q3_SetWeapon no longer crashes on SP-only weapons
- task completion: voice lines (length read from the .mp3 / .wav), animation hold times and ROFF moves now finish their
  ICARUS tasks (they never did in MP, so waiting scripts hung)
- the script "player" is one campaign player (g_campaign.c); SP's `runscript` server command
- vjun3 (noclip to the boss door, unlock, door trigger): the boss intro runs - scripts, cinematic animations, dialogue,
  the player moved to the intro's safe spot - but without cameras (step 4: every camera command is still a stub)

Camera and client (step 5, part 2):
- the script camera (game/g_camera.c, SP's cg_camera.cpp run by the server): move, pan, roll, zoom / zoom accel,
  follow a camera group (centre or tag), track a path_corner chain with distance, ROFF camera paths with their cut /
  fov notetracks, fades and shakes; one broadcast entity carries it to the clients (CS_CAMPAIGN_CAMERA), and the engine
  sends what the camera sees while it has the view (sv_snapshot.cpp: a broadcast SVF_PORTAL)
- cgame/cg_camera.c: the view from it (interpolated, never across a cut), SP's letterbox bars, fade and shake (the shake
  also outside the camera), no HUD / view weapon in a cinematic; SP's captions ("ct" / "cts", cg_subtitles = SP's
  g_subtitles: 0 off, 1 all, 2 cinematics); in-game videos (SET_VIDEO_PLAY, fades)
- players are frozen, have no contents and lose active powers in a cinematic; use skips it (its skip script, timescale 100
  until the camera is off)
- the remaining SP set / get commands (g_ICARUScb.c): every SP set has a body or a "campaign UI step pending" note -
  the UI ones (objectives, mission failed / status, credits, scroll text, HUD, load game, datapad) are the next step
- vjun3: the boss intro plays with its cameras, bars and captions

SP weapons and the vjun3 boss fight:
- SP's NPC-only weapons after WP_TURRET (WP_BOT_LASER .. WP_NOGHRI_STICK, WP_NUM_PLAYER_WEAPONS = the old 19): fire code,
  NPC use, cgame visuals; players never get, select or pick them up; only given out in the campaign (other mods'
  clients know 19 weapons)
- SET_ORIGIN moves a player / NPC itself (MP moved only the entity: the player snapped back), SET_ANIM_HOLDTIME_* (MP
  stub: cinematic poses never released), Rosh's kneel held the MP way (SP's -1 hold is no hold in MP)
- vjun3: intro cameras, skip (time back to normal, player in the boss room), Rosh fights, kneels at 1 hp, the Kothos twins
  beam him back to full health while he is invulnerable - the OJP bug is gone
- known: in some fights Rosh hangs a unit off the floor at 1 hp in his jump pose and never kneels (no heal); killing the
  twins still lets him die. A held kneel now survives the airborne check, but another movement path still resets him

NPCs and bosses (step 6, port order 3-4), 2026-12-20:
- boss classes: Tavion's scepter beam / slam (left hand), Kyle's grab (MP grapple holds), Alora's flips and spin, SP's
  kicks, katas, back-off attacks, special-attack evasions and dodges, boss damage caps and lightning shields
- new AI: civilians, assassin droid (bubble shield, shock), saber droid, sand creature (turfrange), saboteur cloak,
  Noghri stick swing, full Howler, wampa grab / bite / throw, mutant rancor fire breath and breakable smashing
- Rosh: no parry / lock / dodge while he waits at 1 hp for the twins (that kept him from kneeling), a stuck weapon timer
  clears after 1.5 s, he falls instead of hanging in the air
- open: MD3 NPCs (t3_byss's mouse droid; MP draws only Ghoul2 NPCs)

Map sweep (step 9), 2026-12-20: all 34 JA SP maps load in the campaign on the dedicated server; fixed on the way:
taspir2's crash (G_RunObject called a missing touch function - SP checks), camera aim points (MP freed info_null at
once, SP keeps it a moment so ref_tags link). No map hits MAX_SOUNDS / MAX_FX / MAX_MODELS.

Co-op fixes from the two-player vjun3 test (2026-12-20): every campaign player - human or bot - is an ally (Raven's old
GT_SINGLE_PLAYER rule put humans against bots, the bot killed the player), co-op players never telefrag each other and
the free spots beside a start are found when the start touches the floor; with a bot along, Rosh fights, kneels at 1 hp
and the twins heal him back up. Open: MP bots ignore NPCs, so a bot doesn't fight the campaign's enemies yet.

Co-op: a script move of the campaign player brings the others along (vjun3's skip locks a door behind it); SP's
"use <targetname>" / "use list" cheat; campaign map changes run next (EXEC_INSERT); the "player" NPC takes the
previous level's player model when the next map spawns before anyone reconnects. Tested with two players (a bot):
t1_sour -> mission menu -> t1_surprise, both players' states carried over, t1_surprise's intro plays.

Campaign UI (step 8):
- objectives (CS_CAMPAIGN_UI, shared by every co-op player, late joiners too), SP's "New Objective Information" flash,
  the datapad objectives page while +campaign_objectives is held (cg_campaignui.c); mission failed (SP's box and reason,
  every player held, the map restarts after 5 s); SP's closing credits, scroll text and text colours, HUD on/off;
  screen dissolve approximated by a fade; SET_LOADGAME restarts the level
- start points and script runners are logical entities (numbers past MAX_GENTITIES): the once-per-map start targets,
  the script voice / animation task checks and the voice-time table now cover them (t1_sour's intro never ran before)
- SP's "player" NPC (the player's double in cinematics) takes the campaign player's model and skin
- t1_sour: the intro plays with cameras, bars and captions, skips, objectives screen works

Still missing on t1_sour: misc_trip_mine, misc_camera (step 4), a "ghoul2 instance has no model" warning (x3).
