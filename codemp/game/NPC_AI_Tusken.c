/*
===========================================================================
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

// NicJK campaign: SP's Tusken AI (AI_Tusken.cpp) for NPCs holding SP's WP_TUSKEN_STAFF, or WP_TUSKEN_RIFLE without
// alt-fire (with it they snipe, as in SP): close in, strike up close, lunge (staff) or shoot (rifle) from a little
// further, taunt now and then. Its patrol is the stormtrooper's (SP's is a copy of it); the staff's hit is dealt when
// the swing starts (g_weapon.c WP_SPTuskenMelee) where SP traces the staff through the swing's hit window.

#include "b_local.h"
#include "g_nav.h"
#include "anims.h"

extern void NPC_BSST_Patrol( void );

/* SP's NPC_Tusken_Taunt */
static void NPC_Tusken_Taunt( void )
{
	NPC_SetAnim( NPCS.NPC, SETANIM_BOTH, BOTH_TUSKENTAUNT1, SETANIM_FLAG_OVERRIDE|SETANIM_FLAG_HOLD );
	TIMER_Set( NPCS.NPC, "taunting", NPCS.NPC->client->ps.torsoTimer );
	TIMER_Set( NPCS.NPC, "duck", -1 );
}

/* SP's Tusken_Move */
static qboolean Tusken_Move( void )
{
	qboolean moved;

	NPCS.NPCInfo->combatMove = qtrue;	// always move straight toward our goal
	moved = NPC_MoveToGoal( qtrue );
	if ( moved == qfalse )
	{	// couldn't get to enemy - hold position
		NPC_FreeCombatPoint( NPCS.NPCInfo->combatPoint, qtrue );
		NPCS.NPCInfo->goalEntity = NULL;
	}
	return moved;
}

/* SP's NPC_BSTusken_Attack */
static void NPC_BSTusken_Attack( void )
{
	float		enemyDist, boundsMin, lungeRange, strikeRange;
	qboolean	meleeRange, meleeWeapon, canSeeEnemy;

	// don't do anything if we're hurt
	if ( NPCS.NPC->painDebounceTime > level.time )
	{
		NPC_UpdateAngles( qtrue, qtrue );
		return;
	}

	// if we're running away, keep it up
	if ( TIMER_Done( NPCS.NPC, "flee" ) && NPC_CheckForDanger( NPC_CheckAlertEvents( qtrue, qtrue, -1, qfalse, AEL_DANGER ) ) )
	{
		NPC_UpdateAngles( qtrue, qtrue );
		return;
	}

	// if we have no enemy, look for one
	if ( NPC_CheckEnemyExt( qfalse ) == qfalse || !NPCS.NPC->enemy )
	{
		NPC_BSST_Patrol();
		return;
	}

	enemyDist = Distance( NPCS.NPC->enemy->r.currentOrigin, NPCS.NPC->r.currentOrigin );

	// is the current enemy a Jawa? make sure his enemy is me
	if ( NPCS.NPC->enemy->client && NPCS.NPC->enemy->client->NPC_class == CLASS_JAWA && NPCS.NPC->enemy->enemy != NPCS.NPC )
	{
		G_SetEnemy( NPCS.NPC->enemy, NPCS.NPC );
	}

	// update our last seen time
	if ( NPC_ClearLOS4( NPCS.NPC->enemy ) )
	{
		NPCS.NPCInfo->enemyLastSeenTime = level.time;
	}

	// check to see if we are in attack range
	boundsMin	= ( NPCS.NPC->r.maxs[0] + NPCS.NPC->enemy->r.maxs[0] );
	lungeRange	= ( boundsMin + 65.0f );
	strikeRange	= ( boundsMin + 40.0f );
	meleeRange	= (qboolean)( enemyDist < lungeRange );
	meleeWeapon	= (qboolean)( NPCS.NPC->client->ps.weapon != WP_TUSKEN_RIFLE );
	canSeeEnemy	= (qboolean)( ( level.time - NPCS.NPCInfo->enemyLastSeenTime ) < 3000 );

	// check to start taunting
	if ( canSeeEnemy && !meleeRange && TIMER_Done( NPCS.NPC, "tuskenTauntCheck" ) )
	{
		TIMER_Set( NPCS.NPC, "tuskenTauntCheck", Q_irand( 2000, 6000 ) );
		if ( !Q_irand( 0, 3 ) )
		{
			NPC_Tusken_Taunt();
		}
	}

	if ( TIMER_Done( NPCS.NPC, "taunting" ) )
	{
		// should I attack?
		if ( meleeRange || ( !meleeWeapon && canSeeEnemy ) )
		{
			if ( !( NPCS.NPCInfo->scriptFlags & SCF_FIRE_WEAPON )	// if this flag is on, it calls attack from elsewhere
				&& !( NPCS.NPCInfo->scriptFlags & SCF_DONT_FIRE )	// if this flag is on, don't fire at all
				&& TIMER_Done( NPCS.NPC, "attackDelay" ) )
			{
				NPCS.ucmd.buttons &= ~BUTTON_ALT_ATTACK;

				// if not in strike range, do lunge, or if we don't have the staff, just shoot normally
				if ( enemyDist > strikeRange )
				{
					NPCS.ucmd.buttons |= BUTTON_ALT_ATTACK;
				}

				WeaponThink( qtrue );
				TIMER_Set( NPCS.NPC, "attackDelay", NPCS.NPCInfo->shotTime - level.time );
			}

			if ( !TIMER_Done( NPCS.NPC, "duck" ) )
			{
				NPCS.ucmd.upmove = -127;
			}
		}
		// or should I move?
		else if ( NPCS.NPCInfo->scriptFlags & SCF_CHASE_ENEMIES )
		{
			NPCS.NPCInfo->goalEntity = NPCS.NPC->enemy;
			NPCS.NPCInfo->goalRadius = lungeRange;
			Tusken_Move();
		}
	}

	// update angles
	if ( canSeeEnemy )
	{
		NPC_FaceEnemy( qtrue );
	}
	NPC_UpdateAngles( qtrue, qtrue );
}

/* SP's NPC_BSTusken_Default */
void NPC_BSTusken_Default( void )
{
	if ( NPCS.NPCInfo->scriptFlags & SCF_FIRE_WEAPON )
	{
		WeaponThink( qtrue );
	}

	if ( !NPCS.NPC->enemy )
	{	// don't have an enemy, look for one
		NPC_BSST_Patrol();
	}
	else
	{	// have an enemy
		NPC_BSTusken_Attack();
	}
}
