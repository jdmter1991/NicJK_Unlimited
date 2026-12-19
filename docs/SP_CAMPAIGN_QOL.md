# SP campaign quality of life (JACoop-inspired)

Status: planned (stage 12 of `NICJK_UNIFIED_GAME_ARCHITECTURE.md`). Reference: JACoop `coop-gfx` 946d13c at
`E:\jedi academy modding archive\JACoop-src` (GPLv2; attribution to the JACoop contributors is required for any adapted code).

Rules: features are optional and off-switchable, live in the NicJK client / SP UI module / SP game module, never
break cinematic continuity or scripted appearance changes, and none of the co-op networking is imported.

JACoop is built on the SP tree `code/`; in SP the UI (`code/ui`) is in the engine exe, so menu features live in
engine `code/ui/ui_main.cpp` + .menu files. The four co-op files (g_coop*.cpp 3480+727+870, cg_coop.cpp 2648) are
almost all networking, gated on 2+ players; the QoL features are elsewhere.

| Feature | Where | Co-op dependent | Layer |
|---|---|---|---|
| F6 quick menu | jacoop/pk3/ui/coopingame.menu; Key_CoopDefaultBinds cl_keys.cpp:979; CL_GenericMenu_f cl_ui.cpp:328; g_bindCommands ui_shared.cpp:5757 | menu generic; most buttons co-op | client+ui+data |
| Model/skin browser + preview | ui_main.cpp:845-1410, FEEDER_COOP_MODELS/SKINS, coopskins.menu, coop_rebuild g_cmds.cpp:1573 | no | ui+game (~550 lines) |
| Hilt browser | ui_main.cpp:1413-1600, ui_saber.cpp, coopsaber*.menu | no | ui (~400) |
| RGB blade colour | SABER_RGB_BIT q_shared.h:334-420, NPC_stats.cpp:270, cg_players.cpp ~5790, cg_weapons.cpp:365, picker ui_main.cpp:1600-1760, rgb_glow/line art + jacoop_saber.shader | no | shared/game/cgame/ui (~250) |
| Widescreen menu preview | ui_main.cpp:4173, ui_shared.cpp:7369/7512 | no | ui |
| NPC spawner + preview | ui_main.cpp:902-1170, coop_npcmodel g_cmds.cpp:1590, NPC_stats.cpp:4126, coopnpc.menu | host only | ui+game (~300) |
| New HUD / original | CG_CoopDrawHUD cg_draw.cpp:1832-2080, cg_coopHud | no | cgame (~250) |
| Ultrawide 2D anchoring | r_aspect2D tr_cmds.cpp:222-300, tr_font.cpp:2011, SetAspect2D tr_public.h:195, CG_R_SETASPECT2D cl_cgame.cpp:1632, CG_FullWidth2D cg_draw.cpp:3090 | no | renderer+client+cgame (~150) |
| Sharper fonts | tr_font.cpp r_fontSharpness, fonts/*_sharp1 | no | renderer+data |
| Checkpoint / pit rescue / unstick | g_coop.cpp:2841, 2271-2346, 1039 | yes (rewrite idea for SP) | game |
| Mission vote / loadout / Force allocation | g_coop_endlevel.cpp, g_coop_lobby.cpp | fully co-op | out of scope |
| Menu reskin, focusBackColor | ui_shared.cpp | no | ui (~80) |
| Dev utilities: ui_focus/ui_click, coop_key/mouse, ragdoll toggles | ui_shared.cpp, cl_main.cpp:1928, cg_coop.cpp:897 | no (waits are co-op) | client/ui |

Risks: RGB colour values carry 0x01000000 - every table indexed by saber colour (NicJK renderers too) must check
SABER_COLOR_IS_RGB. Game-side reads via G_CoopPlayerVar -> plain cvars.

Licence: GPLv2 (new files "JACoop contributors"); Titillium Web fonts under SIL OFL (keep OFL text); some menus are
edited Raven stock files.

Priority to adapt: r_aspect2D + CG_FullWidth2D; RGB blades + picker; model/skin browser; hilt browser; F6 quick menu
(solo buttons); NPC spawner; cg_coopHud; pit rescue rewritten for SP.
