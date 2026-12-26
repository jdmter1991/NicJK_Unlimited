/*
===========================================================================
Copyright (C) 1999 - 2005, Id Software, Inc.
Copyright (C) 2000 - 2013, Raven Software, Inc.
Copyright (C) 2001 - 2013, Activision, Inc.
Copyright (C) 2013 - 2015, OpenJK contributors

This file is part of the OpenJK source code.

OpenJK is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as
published by the Free Software Foundation.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, see <http://www.gnu.org/licenses/>.
===========================================================================
*/

#pragma once

// bg_local.h -- local definitions for the bg (both games) files

#define	MIN_WALK_NORMAL	0.7f		// can't walk on very steep slopes

#define	TIMER_LAND		130
#define	TIMER_GESTURE	(34*66+50)

#define	OVERCLIP		1.001f

// all of the locals will be zeroed before each
// pmove, just to make damn sure we don't have
// any differences when running on client or server
typedef struct
{
	vec3_t		forward, right, up;
	float		frametime;

	int			msec;

	qboolean	walking;
	qboolean	groundPlane;
	trace_t		groundTrace;

	float		impactSpeed;

	vec3_t		previous_origin;
	vec3_t		previous_velocity;
	int			previous_waterlevel;

	qboolean	clipped;
	qboolean	altAttackHeld;
	int			legsTimerBefore;	// legsTimer at the start of this move (PM_RootMotion)
	qboolean	rootMotionLeaves;	// the way of an animation ends here if there is no ground under him: he flies on
	vec3_t		rootMotionSpeed;	// with this speed
} pml_t;


extern	pml_t		pml;

// movement parameters
// movement parameters
extern  float   forceSpeedLevels[];
extern  float   forceJumpHeight[];
extern  float   forceJumpStrength[];

extern	int		c_pmove;

extern int forcePowerNeeded[NUM_FORCE_POWER_LEVELS][NUM_FORCE_POWERS];

//PM anim utility functions:
qboolean PM_SaberInParry( int move );
qboolean PM_SaberInKnockaway( int move );
qboolean PM_SaberInReflect( int move );
qboolean PM_SaberInStart( int move );
qboolean PM_InSaberAnim( int anim );
qboolean PM_InKnockDown( playerState_t *ps );
qboolean PM_PainAnim( int anim );
qboolean PM_JumpingAnim( int anim );
qboolean PM_LandingAnim( int anim );
qboolean PM_SpinningAnim( int anim );
qboolean PM_InOnGroundAnim ( int anim );
qboolean PM_InRollComplete( playerState_t *ps, int anim );

int PM_AnimLength( int index, animNumber_t anim );

int PM_GetSaberStance(void);
float PM_GroundDistance(void);
qboolean PM_SomeoneInFront(trace_t *tr);
saberMoveName_t PM_SaberFlipOverAttackMove(void);
saberMoveName_t PM_SaberJumpAttackMove( void );
qboolean PM_CanDesannJumpAttack(void);
void PM_DesannJumpAttackCost(void);

void PM_ClipVelocity( vec3_t in, vec3_t normal, vec3_t out, float overbounce );
void PM_AddTouchEnt( int entityNum );
void PM_AddEvent( int newEvent );

qboolean	PM_SlideMove( qboolean gravity );
void		PM_StepSlideMove( qboolean gravity );

void PM_StartTorsoAnim( int anim );
void PM_ContinueLegsAnim( int anim );
void PM_ForceLegsAnim( int anim );

void PM_BeginWeaponChange( int weapon );
void PM_FinishWeaponChange( void );

void PM_SetAnim(int setAnimParts,int anim,int setAnimFlags);

void PM_WeaponLightsaber(void);
qboolean BG_OwnFullBodySwing( int anim );
void PM_SetSaberMove(short newMove);

// JK2 1.02 saber system (bg_saber_jk2.c), only used while JK2SABER() is true
void PM_WeaponLightsaber_JK2( void );
void PM_SetSaberMove_JK2( short newMove );
void PM_CheckJumpAttack_JK2( void );
int PM_GetSaberStance_JK2( void );
qboolean BG_SaberInAttack_JK2( int move );
qboolean BG_SaberInSpecial_JK2( int move );
qboolean BG_SaberInSpecialAttack_JK2( int anim );
qboolean BG_SpinningSaberAnim_JK2( int anim );
qboolean BG_FlippingAnim_JK2( int anim );
qboolean PM_SaberInBrokenParry_JK2( int move );
void PM_SetAnim_JK2( int setAnimParts, int anim, int setAnimFlags );

// JK2 1.02 force, movement, weapons and match rules (bg_pmove_jk2.c, w_force_jk2.c, g_jk2.c)
qboolean BG_InSpecialJump_JK2( int anim );
void BG_JK2SetTables( qboolean on );

void PM_SetForceJumpZStart(float value);

void BG_CycleInven(playerState_t *ps, int direction);

// JK2 1.02 saber system (g_jk2_102sabersystem). Every 1.02 code path is gated by this.
#ifdef _GAME
#ifndef JK2SABER
#define JK2SABER() ( g_jk2_102sabersystem.integer != 0 )
#endif
#else
#define JK2SABER() ( cgs.jk2_102sabersystem != 0 )
#endif

// JK2 1.02's ANIM_TOGGLEBIT (2048): 1.02 flipped it in torsoAnim / legsAnim each time an animation started, and some
// of its tests compare those without masking it (saber locks, the blocked-pose hold, the flip and spin lists), so they
// fail while the bit is set. Here the player's torsoFlip / legsFlip carry it (networked and predicted already; JKA
// made them to replace the bit): in JK2 1.02 mode they flip on every start (BG_StartTorsoAnim / BG_StartLegsAnim),
// and those tests read the animation with the bit added back. Every JKA animation number is below 2048.
#define JK2_ANIM_TOGGLEBIT		2048
#define JK2_TORSO_1_02(ps)		( (ps)->torsoAnim | ( (ps)->torsoFlip ? JK2_ANIM_TOGGLEBIT : 0 ) )
#define JK2_LEGS_1_02(ps)		( (ps)->legsAnim | ( (ps)->legsFlip ? JK2_ANIM_TOGGLEBIT : 0 ) )

// NicJK: the ledge grab (g_ledgeGrab) - the server's cvar; on clients its serverinfo (a NicJK server), or an
// original server's cinfo bit (predicted as before)
#ifdef _GAME
#define NJK_LEDGEGRAB() ( g_ledgeGrab.integer != 0 )
#else
#define NJK_LEDGEGRAB() ( cgs.exLedgeGrab != 0 || JAPLUS_SERVER_HAS( JAPLUS_CINFO_LEDGEGRAB ) )
#endif

// NicJK: the Single Player attacks (g_spAttacks): pull attacks, the SP kicks (two-sided, spin, hilt bash) and
// the long leap - on NicJK's own server too (its cvar; clients its serverinfo), as before on other servers that have them.
// NJK_ON_JAPLUS: connected to another mod's server that has them (clients only). NJK_NEWKICKS: the extra GLA kicks
// NJK_NEWDFA: acrobatic attacks: flips, jump attacks and kicks (g_acrobaticAttacks). NJK_NEWDFA_GLA(optOut): the ones that need 's
// own animations - on NicJK's server they play stock Single Player substitutes (BG_FixSaberMoveData), on an
// original server only with the animations installed. NJK_PLUGIN_OPTOUT: a client's plugin opt-out.
#ifdef _GAME
#define NJK_SPATTACKS()			( g_spAttacks.integer != 0 )
#define NJK_ON_JAPLUS()			( qfalse )
#define NJK_NEWDFA()			( g_acrobaticAttacks.integer != 0 )
#define NJK_NEWDFA_GLA(optOut)	( g_acrobaticAttacks.integer != 0 )
#define NJK_PLUGIN_OPTOUT(bit)	( 0 )
#else
#define NJK_SPATTACKS()			( cgs.exSPAttacks != 0 || JAPLUS_SERVER_HAS( JAPLUS_CINFO_SPATTACKS ) )
#define NJK_ON_JAPLUS()			( cgs.serverMod == SVMOD_JAPLUS )
#define NJK_NEWDFA()			( cgs.exAcrobaticAttacks != 0 || JAPLUS_SERVER_HAS( JAPLUS_CINFO_NEWDFA ) )
#define NJK_NEWDFA_GLA(optOut)	( cgs.exAcrobaticAttacks != 0 || ( JAPLUS_SERVER_HAS( JAPLUS_CINFO_NEWDFA ) && JAPLUS_GLA_MOVES( optOut ) ) )
#define NJK_PLUGIN_OPTOUT(bit)	( cp_pluginDisable.integer & (bit) )
#endif
#define NJK_NEWKICKS()	NJK_NEWDFA_GLA( 0 )

// NicJK: Single Player boss melee (g_bossMelee) - Tavion's ground slam, Alora's spin throw
#ifdef _GAME
#define NJK_SPBOSSMELEE()		( g_bossMelee.integer != 0 )
#else
#define NJK_SPBOSSMELEE()		( cgs.exBossMelee != 0 )
#endif
#define NJK_BOSSSLAM_POWER		50		// Force for Tavion's ground slam

// NicJK: the Single Player Force (g_spForces) - 1 the SP Force animations, 2 also Sith Kiss and Jedi Tornado
#ifdef _GAME
#define NJK_SPFORCES()			( g_spForces.integer )
#else
#define NJK_SPFORCES()			( cgs.exSPForces )
#endif
// NicJK: the g_forceCombo and g_gripSpeedScale (speeds, so predicted)
#ifdef _GAME
#define NJK_FORCECOMBO()		( g_forceCombo.integer )
#define NJK_GRIPSPEED()			( g_gripSpeedScale.value )
#else
#define NJK_FORCECOMBO()		( cgs.exForceCombo )
#define NJK_GRIPSPEED()			( cgs.exGripSpeedScale )
#endif
// NicJK: the g_saberNoForceDrain - 1 special saber moves cost no force, 2 katas neither
#ifdef _GAME
#define NJK_SABERNODRAIN()		( g_saberNoForceDrain.integer )
#else
#define NJK_SABERNODRAIN()		( cgs.exSaberNoForceDrain )
#endif

// Manual Block Button (BUTTON_BLOCK, +block): allowed by the server's g_manualBlock (clients: its server info).
// Each saber system declares who owns the block input: SHARED - the universal Manual Block Button, read through
// BG_ManualBlockHeld, with the system's own block rules deciding what it blocks; NATIVE - the system's own block
// button and rules (none yet; a faithful port of a game with its own block, such as Revenge of the Sith, would be).
#ifdef _GAME
#define NJK_MANUALBLOCK_ALLOWED() ( g_manualBlock.integer != 0 )
#else
#define NJK_MANUALBLOCK_ALLOWED() ( cgs.manualBlock != 0 )
#endif

// Ways of animations (bg_rootmotion.h): 0 off, 1 as the animation has them, 2 at Jedi Academy's distance where its own code
// moves the player (g_rootMotion, clients: the server info)
#ifdef _GAME
#define NJK_ROOTMOTION()		( g_rootMotion.integer )
#else
#define NJK_ROOTMOTION()		( cgs.rootMotion )
#endif
typedef enum {
	SABER_BLOCK_INPUT_SHARED,
	SABER_BLOCK_INPUT_NATIVE
} saberBlockInputPolicy_t;
saberBlockInputPolicy_t BG_SaberBlockInputPolicy( void );
qboolean BG_ManualBlockHeld( const playerState_t *ps, const usercmd_t *cmd );

#ifdef _GAME
#define JK2SWINGS(ps) (ps && (g_tweakSaber.integer & (1<<5)/*ST_NO_REDCHAIN*/) && !ps->stats[STAT_RACEMODE])
#else
#define JK2SWINGS(ps) (ps && cgs.serverMod == SVMOD_JAPRO && (cgs.jcinfo & (1<<28)/*CINFO_JAPRO_NOREDCHAIN*/) && !ps->stats[STAT_RACEMODE])
#endif
