# JA_SP and JO_SP saber systems

Status: planned (stage 11 of `NICJK_UNIFIED_GAME_ARCHITECTURE.md`).

## In the SP campaigns

The JA SP and JO SP campaigns run the original OpenJK SP game modules unchanged, so their saber combat is the
original code: `JA_SP` is `code/game/wp_saber.cpp` + `bg_panimate.cpp` + `bg_pmove.cpp` of the JA SP module, `JO_SP`
the same files of `codeJK2/game`. The SP host selects them by mode: JA SP always uses `JA_SP`, JO SP always uses
`JO_SP`, independent of any MP server cvar. Level transitions and savegame loads keep the system because it is fixed
by the mode, not by a cvar.

## As optional MP saber systems

The MP ports must be server-authoritative and predicted (bg code shared by game and cgame), like the existing JK2 1.02
system. They are registered next to the existing systems; none of the existing systems change.

NJK = NicJK_Debug\codemp, SP = OpenJK-Rend2-tworld-support. Line counts are estimates.

## 1. Existing dispatch in NicJK
- Cvars (g_xcvar.h): g_manualBlock :336 (njkx field 9), g_jk2_102sabersystem :339 (ARCHIVE|SERVERINFO),
  g_jka_jk2_102sabersystem :346 (SERVERINFO, launcher .bat).
- Macros: JK2SABER() in g_local.h:2137 AND bg_local.h:134-141 (cgame reads cgs.jk2_102sabersystem) - keep in step;
  JKAJK2SABER() g_local.h:2141; JK2O_* g_local.h:2146-2177; JK2PM() bg_pmove.c:62 (clients only).
- Client: cg_servercmds.c:253 (1.02), :268 (jkajk2), :269 BG_JK2SetTables, :256-266 njkx (append-only, built by
  G_UpdateExpandedInfo g_cvar.c:660-668), :366; cg_local.h:2396/2405; cg_predict.c:1183; cg_event.c:2984; cg_players.c:19102.
- jkajk2 profile: saberProfile_jkajk2 g_cvar.c:742 (~45 pairs), G_SaberProfileEnforce :832, held :819,
  saberSystemInfo :862 (g_svcmds.c:1731). Otherwise plain JKA code (+ ai_main.c bot branch).
- bg dispatch (game+cgame): PmoveSingle -> PmoveSingle_JK2 bg_pmove.c:14710 (bg_pmove_jk2.c:1983, #included :16504);
  :1790 :12525 :4785 :9532 :10834 (PM_WeaponLightsaber_JK2) :14792-14801; bg_slidemove.c:674/983;
  bg_panimate.c:95 :3177 :3246 :3312 :3531 :3766; bg_misc.c:829/1892/2313; bg_saberLoad.c:2401; bg_saber.c:126/133.
  bg_saber_jk2.c 1748 lines (reuses saberMoveData; transitions :329, kata :434, locks :477/:603, specials :720-867,
  PM_SetSaberMove_JK2 :982, PM_WeaponLightsaber_JK2 :1124).
- Server: w_saber.c :1538 locks, :5975 missile block, :7167-7464 no disarm, :9408, :9508/:9662 blade, :9726 damage
  (WP_JK2SaberDamage, CheckSaberDamage_JK2 w_saber_jk2.c:740), :10497 block (WP_SaberCanBlock_JK2 :549);
  g_active.c:3537/5069/3811/3815; g_cmds.c:3984; g_combat.c:3068/4477/5191/5282/5341/5970; w_force.c ~20 _JK2
  early-returns; g_main.c:251/3714, frame driver :4389-4484.
- Manual block: BG_SaberBlockInputPolicy bg_pmove.c:14635 (all SHARED today, NATIVE hook bg_local.h:210-224),
  BG_ManualBlockCmd :14652 (ps.userInt3), WP_SaberCanBlock :10480, G_ManualBlockReact ~:10096-10230.
- UI: newmenu_tab4.menu:25 info row only; nicjk_expanded.menu:128-502 cvarTest greys out; no in-game selector.

## 2. Rule differences
JA SP vs BaseJKA:
- Attack choice same core (SP bg_panimate.cpp:3423) + auto-aim PM_AttackForEnemyPos (g_saberAutoAim :2286), more
  specials (back flip :3034, jump fwd :2639, dual jump :106, pull attacks :3274, lunge fallback :2484, PM_CheckKick
  bg_pmove.cpp:11385, cartwheels/katas wp_saber.cpp:4103-4385), Force cost G_EnoughPowerForSpecialMove,
  g_saberNewControlScheme. NicJK approximates via g_spAttacks / g_acrobaticAttacks / g_bossMelee.
- Chains bg_panimate.cpp:1944: saber maxChain, rage = infinite, Desann/Tavion/staff unlimited, Q_irand + chain
  angle; anim speed by style (:4450, g_saberAnimSpeed).
- Blocking is collision-based: WP_SabersIntersect wp_saber.cpp:1796, WP_SaberDamageForTrace :2447,
  SABER_COLLISION_DIST 6 (+6+4*g_spskill NPC :2619), outcome matrix :5255-5560 (lock, deflection
  WP_GetSaberDeflectionAngle :1116, knockaway/broken parry, disarm by anim power vs FP_SABER_DEFENSE), active
  defence :4048/:5283, anticipatory WP_SaberStartMissileBlockCheck :7392 -> WP_SaberBlockNonRandom :7267,
  Jedi_SaberBlockGo AI_Jedi.cpp:2948, block button when g_saberAutoBlocking 0 (bg_pmove.cpp:14413-14419).
  MP rolls WP_SaberCanBlock on body hits.
- Damage: continuous per trace, 2.5*level per frame attacking (:4755/:4782), 0.1 idle, g_saberMoreRealistic
  10/5/2.5 to 25 (:4878); WP_SaberDamageAdd :1713, WP_SaberApplyDamage :1326 once per frame, no knockback;
  caps by g_spskill/boss (:1506-1553); dismemberment. MP: SABER_HITDAMAGE 35 (w_saber.c:1162), per-move
  (~:3946-4042), d_saberSPStyleDamage (:5092).
- Locks: G_SaberLockAnim :2952, super breaks, WP_SabersCheckLock2 :3132, g_saberLockRandomNess 2;
  PM_SaberLocked bg_pmove.cpp:10500 with G_SaberLockStrength :10398. MP: saberLockHits/Advance, g_saberLockFactor.
- Force: saber resists push/pull (WP_ForceKnockdown :8495, ShouldPlayerResistForceThrow :8866), lightning
  blocking, rage, SaberDisarmBonus.
JO SP vs NicJK JK2 1.02 MP:
- Same: JK2 anims/transitions/quadrants, 3 styles (+4/5 Desann/Tavion), lunge/flip/jump attacks
  (codeJK2 bg_panimate.cpp:1320-1408), throw, no katas/kicks, similar saberMoveData (:81).
- Differ: damage continuous per trace (codeJK2 wp_saber.cpp:2509-2720) vs 1.02 fixed 35/60/100/5
  (w_saber_jk2.c:795-810); blocking collision + WP_SaberParry :2452 / WP_SaberBlock :4723 /
  missile block :4824 vs random table (w_saber_jk2.c:549-720) and random ATK_BOUNCE (:910-946); chains
  (codeJK2 bg_panimate.cpp:989) vs bg_saber_jk2.c:434; locks (codeJK2 bg_pmove.cpp:6307) vs 10 s lock
  (w_saber_jk2.c:157-160); dismemberment, g_saberAutoBlocking / BUTTON_BLOCKING (codeJK2 g_active.cpp:2656), g_spskill.

## 3. MP port needs
- Prediction-safe bg: SP pmove uses pm->gent / g_entities widely (JA bg_pmove.cpp ~540 lines, bg_panimate ~263;
  NPC refs 191/85/310); Q_irand/level.time -> PM_irand_timesync / cmd.serverTime; PM_BGEntForNum; locks split into
  predicted anim + server resolution (as the JK2 port).
- State: SP saberInfo in ps, MP client->saber[] (fields exist bg_public.h:1895-1912); need homes for saberBounceMove,
  saberBlockingTime, damage accumulators, NPC last_ucmd, forceRageRecoveryTime. Free networked: ps.userInt1/2,
  userFloat1-3, userVec1/2 (userInt3 = manual block). Server-only -> gclient_t.
- Damage: per-frame accumulation per victim, applied once per server frame, scaled for sv_fps (SP assumes 20 Hz).
- Drop/stub for MP: Jedi_* AI, ICARUS/cinematic checks, boss classes, g_spskill caps (cvars), matrix effect,
  vehicles, savegame, s.number==0 tests -> < MAX_CLIENTS.

## 4. Proposal
- Files: bg_saber_jasp.c (game+cgame), w_saber_jasp.c (game), bg_saber_josp.c, w_saber_josp.c; JO SP movement/force
  reuse bg_pmove_jk2.c / w_force_jk2.c after a diff.
- Cvars: g_jasp_sabersystem, g_josp_sabersystem (SERVERINFO, launcher) or a 10th njkx field. Priority
  JK2SABER > JOSPSABER > JASPSABER > JKAJK2SABER; macros in g_local.h AND bg_local.h; cgs fields in cg_servercmds.c.
  Optional g_spSaberAutoBlock, g_spSaberRealistic, g_spSaberDamageCap, g_spSaberLockRandomness; profile table like
  saberProfile_jkajk2.
- Hooks: bg_pmove.c :10834 :9532 :4785 :14792; bg_panimate.c :3312 :3531; w_saber.c :1538 :9726 :10497 :7167-7464
  :5975; g_cmds.c:3984; BG_SaberBlockInputPolicy NATIVE when g_saberAutoBlocking 0; saberSystemInfo; UI text; .bat.
- Size: JA SP ~11-15k SP lines (wp_saber.cpp :838-8170 ~7300, bg_panimate.cpp :122-4600 + :7084-7258 ~4600,
  bg_pmove.cpp :9170-12893 ~3700) -> ~6-8k MP lines; JO SP (wp_saber.cpp :406-~5400, bg_panimate.cpp :81-2200,
  bg_pmove.cpp :5716-7577) -> ~4-5k MP lines. wp_saberLoad.cpp not needed.
- Order: w_saber_josp.c damage+collision behind the 1.02 pmove; JO SP chain/lock deltas; then JA SP.

Note: in the SP campaigns themselves the original SP game code runs unchanged (it IS the JA_SP / JO_SP system);
the MP ports above are the optional "select in multiplayer" part.
