/*
===========================================================================
NicJK - the Campaign game mode (gametype 5, GT_SINGLE_PLAYER): what the server and the clients share for SP's
campaign screens - the objective and mission-failed names of SP's game/objectives.h, in SP's order (the server
keeps the states by these numbers, cgame looks the texts up by the names: "OBJECTIVES_<name>").
Copyright (C) 2026, NicJK contributors. GPLv2 (see LICENSE.txt).
===========================================================================
*/

#pragma once

// njkface keeps eyelids independent from speech and timed expressions.
// The last argument is an absolute server time, so delivery cannot extend a hold.
typedef enum {
	CAMP_EYES_KEEP, CAMP_EYES_OPEN, CAMP_EYES_CLOSE, CAMP_EYES_TIMED
} campaignEyes_t;
#define CAMP_FACE_KEEP (-1)
#define CAMP_FACE_NORMAL (-2)

// Campaign-only markers in existing network fields. No playerState changes.
#define CAMP_RACK_ITEM 2        // ET_ITEM modelindex2 (a nonzero value is a dropped item)
#define CAMP_FORCE_VISIBLE 251  // ET_GENERAL generic1
#define CAMP_PANEL 248          // ET_GENERAL generic1, remote gun
#define CAMP_SENTRY 249         // ET_GENERAL generic1, aim in angles2
#define CAMP_ION_CANNON 250     // ET_GENERAL generic1, scale and recoil
#define CAMP_RAIL 254           // ET_MOVER generic1, scenery without player collision
#define CAMP_MONITOR 253        // Private ET_INVISIBLE modelindex2, camera body generic1
#define CAMP_TARGET_BEAM 252    // ET_GENERAL generic1

// Campaign NPCs do not collect holocrons. For an explicit blade command,
// their time2 snapshot can carry up to two sets of eight independent blades.
// Bits 0-15 are blades, 16 marks an explicit mask. Bits 17-23
// extend MP's 8-bit g2radius. Leave the weapon definition byte intact.
#define CAMPAIGN_SCRIPT_BLADES (1 << 16)
#define CAMPAIGN_BLADE_MASK ((CAMPAIGN_SCRIPT_BLADES << 1) - 1)
#define CAMPAIGN_RADIUS_MASK 0x00fe0000
#define CAMPAIGN_RADIUS_BITS(r) (((r) << 9) & CAMPAIGN_RADIUS_MASK)
#define CAMPAIGN_RADIUS_HIGH(bits) (((bits) & CAMPAIGN_RADIUS_MASK) >> 9)
#define CAMPAIGN_BLADE_BIT(s,b) (1 << ((s) * MAX_BLADES + (b)))

// SP's objectiveTable (objectives.h) - do not reorder: CS_CAMPAIGN_UI sends the states by these numbers
#define CAMPAIGN_OBJECTIVES \
	CAMPAIGN_OBJ( LIGHTSIDE_OBJ ) \
	CAMPAIGN_OBJ( HOTH2_OBJ1 ) CAMPAIGN_OBJ( HOTH2_OBJ2 ) CAMPAIGN_OBJ( HOTH2_OBJ3 ) \
	CAMPAIGN_OBJ( HOTH3_OBJ1 ) CAMPAIGN_OBJ( HOTH3_OBJ2 ) CAMPAIGN_OBJ( HOTH3_OBJ3 ) \
	CAMPAIGN_OBJ( T2_DPREDICAMENT_OBJ1 ) CAMPAIGN_OBJ( T2_DPREDICAMENT_OBJ2 ) CAMPAIGN_OBJ( T2_DPREDICAMENT_OBJ3 ) \
	CAMPAIGN_OBJ( T2_DPREDICAMENT_OBJ4 ) \
	CAMPAIGN_OBJ( T2_RANCOR_OBJ1 ) CAMPAIGN_OBJ( T2_RANCOR_OBJ2 ) CAMPAIGN_OBJ( T2_RANCOR_OBJ3 ) \
	CAMPAIGN_OBJ( T2_RANCOR_OBJ4 ) CAMPAIGN_OBJ( T2_RANCOR_OBJ5 ) CAMPAIGN_OBJ( T2_RANCOR_OBJ5_2 ) \
	CAMPAIGN_OBJ( T2_RANCOR_OBJ6 ) \
	CAMPAIGN_OBJ( T2_WEDGE_OBJ1 ) CAMPAIGN_OBJ( T2_WEDGE_OBJ2 ) CAMPAIGN_OBJ( T2_WEDGE_OBJ3 ) \
	CAMPAIGN_OBJ( T2_WEDGE_OBJ4 ) CAMPAIGN_OBJ( T2_WEDGE_OBJ5 ) CAMPAIGN_OBJ( T2_WEDGE_OBJ6 ) \
	CAMPAIGN_OBJ( T2_WEDGE_OBJ7 ) CAMPAIGN_OBJ( T2_WEDGE_OBJ8 ) CAMPAIGN_OBJ( T2_WEDGE_OBJ9 ) \
	CAMPAIGN_OBJ( T2_WEDGE_OBJ10 ) CAMPAIGN_OBJ( T2_WEDGE_OBJ11 ) CAMPAIGN_OBJ( T2_WEDGE_OBJ12 ) \
	CAMPAIGN_OBJ( T3_RIFT_OBJ1 ) CAMPAIGN_OBJ( T3_RIFT_OBJ2 ) CAMPAIGN_OBJ( T3_RIFT_OBJ3 ) \
	CAMPAIGN_OBJ( T1_DANGER_OBJ1 ) CAMPAIGN_OBJ( T1_DANGER_OBJ2 ) CAMPAIGN_OBJ( T1_DANGER_OBJ3 ) \
	CAMPAIGN_OBJ( T1_DANGER_OBJ4 ) CAMPAIGN_OBJ( T1_DANGER_OBJ5 ) \
	CAMPAIGN_OBJ( T3_BOUNTY_OBJ1 ) CAMPAIGN_OBJ( T3_BOUNTY_OBJ2 ) CAMPAIGN_OBJ( T3_BOUNTY_OBJ3 ) \
	CAMPAIGN_OBJ( T3_BOUNTY_OBJ4 ) CAMPAIGN_OBJ( T3_BOUNTY_OBJ5 ) CAMPAIGN_OBJ( T3_BOUNTY_OBJ6 ) \
	CAMPAIGN_OBJ( T3_BOUNTY_OBJ7 ) CAMPAIGN_OBJ( T3_BOUNTY_OBJ8 ) CAMPAIGN_OBJ( T3_BOUNTY_OBJ9 ) \
	CAMPAIGN_OBJ( T2_ROGUE_OBJ1 ) CAMPAIGN_OBJ( T2_ROGUE_OBJ2 ) \
	CAMPAIGN_OBJ( T2_TRIP_OBJ1 ) CAMPAIGN_OBJ( T2_TRIP_OBJ2 ) \
	CAMPAIGN_OBJ( T3_BYSS_OBJ1 ) CAMPAIGN_OBJ( T3_BYSS_OBJ2 ) CAMPAIGN_OBJ( T3_BYSS_OBJ3 ) \
	CAMPAIGN_OBJ( T3_HEVIL_OBJ1 ) CAMPAIGN_OBJ( T3_HEVIL_OBJ2 ) CAMPAIGN_OBJ( T3_HEVIL_OBJ3 ) \
	CAMPAIGN_OBJ( T3_STAMP_OBJ1 ) CAMPAIGN_OBJ( T3_STAMP_OBJ2 ) CAMPAIGN_OBJ( T3_STAMP_OBJ3 ) \
	CAMPAIGN_OBJ( T3_STAMP_OBJ4 ) \
	CAMPAIGN_OBJ( TASPIR1_OBJ1 ) CAMPAIGN_OBJ( TASPIR1_OBJ2 ) CAMPAIGN_OBJ( TASPIR1_OBJ3 ) \
	CAMPAIGN_OBJ( TASPIR1_OBJ4 ) \
	CAMPAIGN_OBJ( TASPIR2_OBJ1 ) CAMPAIGN_OBJ( TASPIR2_OBJ2 ) \
	CAMPAIGN_OBJ( VJUN1_OBJ1 ) CAMPAIGN_OBJ( VJUN1_OBJ2 ) CAMPAIGN_OBJ( VJUN2_OBJ1 ) CAMPAIGN_OBJ( VJUN3_OBJ1 ) \
	CAMPAIGN_OBJ( YAVIN1_OBJ1 ) CAMPAIGN_OBJ( YAVIN1_OBJ2 ) CAMPAIGN_OBJ( YAVIN2_OBJ1 ) \
	CAMPAIGN_OBJ( T1_FATAL_OBJ1 ) CAMPAIGN_OBJ( T1_FATAL_OBJ2 ) CAMPAIGN_OBJ( T1_FATAL_OBJ3 ) \
	CAMPAIGN_OBJ( T1_FATAL_OBJ4 ) CAMPAIGN_OBJ( T1_FATAL_OBJ5 ) CAMPAIGN_OBJ( T1_FATAL_OBJ6 ) \
	CAMPAIGN_OBJ( KOR1_OBJ1 ) CAMPAIGN_OBJ( KOR1_OBJ2 ) \
	CAMPAIGN_OBJ( KOR2_OBJ1 ) CAMPAIGN_OBJ( KOR2_OBJ2 ) CAMPAIGN_OBJ( KOR2_OBJ3 ) CAMPAIGN_OBJ( KOR2_OBJ4 ) \
	CAMPAIGN_OBJ( T1_RAIL_OBJ1 ) CAMPAIGN_OBJ( T1_RAIL_OBJ2 ) CAMPAIGN_OBJ( T1_RAIL_OBJ3 ) \
	CAMPAIGN_OBJ( T1_SOUR_OBJ1 ) CAMPAIGN_OBJ( T1_SOUR_OBJ2 ) CAMPAIGN_OBJ( T1_SOUR_OBJ3 ) CAMPAIGN_OBJ( T1_SOUR_OBJ4 ) \
	CAMPAIGN_OBJ( T1_SURPRISE_OBJ1 ) CAMPAIGN_OBJ( T1_SURPRISE_OBJ2 ) CAMPAIGN_OBJ( T1_SURPRISE_OBJ3 ) \
	CAMPAIGN_OBJ( T1_SURPRISE_OBJ4 )

// SP's missionFailedTable - the reason texts are "SP_INGAME_<name without MISSIONFAILED_>" (cg_scoreboard.cpp)
#define CAMPAIGN_MISSIONFAILED \
	CAMPAIGN_MF( JAN ) CAMPAIGN_MF( LUKE ) CAMPAIGN_MF( LANDO ) CAMPAIGN_MF( R5D2 ) CAMPAIGN_MF( WARDEN ) \
	CAMPAIGN_MF( PRISONERS ) CAMPAIGN_MF( EMPLACEDGUNS ) CAMPAIGN_MF( LADYLUCK ) CAMPAIGN_MF( KYLECAPTURE ) \
	CAMPAIGN_MF( TOOMANYALLIESDIED ) CAMPAIGN_MF( CHEWIE ) CAMPAIGN_MF( KYLE ) CAMPAIGN_MF( ROSH ) \
	CAMPAIGN_MF( WEDGE ) CAMPAIGN_MF( TURNED )

#define CAMPAIGN_OBJ( n ) CAMPAIGN_##n,
typedef enum
{
	CAMPAIGN_OBJECTIVES
	CAMPAIGN_MAX_OBJECTIVES
} campaignObjective_t;
#undef CAMPAIGN_OBJ

#define CAMPAIGN_MF( n ) CAMPAIGN_MISSIONFAILED_##n,
typedef enum
{
	CAMPAIGN_MISSIONFAILED
	CAMPAIGN_MAX_MISSIONFAILED
} campaignMissionFailed_t;
#undef CAMPAIGN_MF

// SP's objective states (objectives.h)
#define CAMPAIGN_OBJ_STAT_PENDING	0
#define CAMPAIGN_OBJ_STAT_SUCCEEDED	1
#define CAMPAIGN_OBJ_STAT_FAILED	2

// SP's script text colours (Q3_Interface.cpp SetTextColor): their index in CS_CAMPAIGN_UI ("cc" / "tc" / "sc")
typedef enum
{
	CAMPAIGN_TEXT_CAPTION,
	CAMPAIGN_TEXT_CENTER,
	CAMPAIGN_TEXT_SCROLL,
	CAMPAIGN_NUM_TEXTCOLORS
} campaignTextColor_t;

/*
CS_CAMPAIGN_UI (bg_public.h) is an info string:
	o	the objectives: one character per objective, '0' + display * 3 + status (as far as the last one set)
	u	counts SP's "objective updated" flashes (a change starts the flash on the clients)
	h	"0": a script switched the HUD off (SP's SET_HUD)
	i	"0": a script switched the status display off (SP's SET_INTERFACE / cg_drawStatus)
	mf	the mission failed: the reason (-1 the player, else campaignMissionFailed_t)
	cc, tc, sc	the caption / centre / scroll text colour: an SP colour name (RED, BLUE...)
	pc, pm	SP's ui_prisonerobj_currtotal / ui_prisonerobj_maxtotal (the t2_rancor prisoner count)
*/
