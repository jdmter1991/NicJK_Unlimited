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

// NicJK campaign: SP's saber droid (OpenJK code/game/AI_SaberDroid.cpp, GPLv2): it turns its blade on when it
// has an enemy, walks up to him and swings one of its four whole-body attacks, and turns the blade off again when
// it has been idle a while. The swings are its own animations with the matching saber move set, so MP's saber
// code does the hits as for any saber attack.

#include "b_local.h"
#include "anims.h"

extern void WP_DeactivateSaber( gentity_t *self, qboolean clearLength );
extern void WP_ActivateSaber( gentity_t *self );
extern qboolean BG_SabersOff( playerState_t *ps );
qboolean NPC_CheckPlayerTeamStealth( void );

static qboolean enemyLOS;
static qboolean enemyCS;
static qboolean faceEnemy;
static qboolean doMove;
static qboolean shoot;
static float	enemyDist;

static qboolean SaberDroid_Move( void )
{
	qboolean moved;

	NPCS.NPCInfo->combatMove = qtrue;//always doMove straight toward our goal
	UpdateGoal();
	if ( !NPCS.NPCInfo->goalEntity )
	{
		NPCS.NPCInfo->goalEntity = NPCS.NPC->enemy;
	}
	NPCS.NPCInfo->goalRadius = 30.0f;

	moved = NPC_MoveToGoal( qtrue );
	return moved;
}

void NPC_BSSaberDroid_Patrol( void )
{//FIXME: pick up on bodies of dead buddies?
	if ( NPCS.NPCInfo->confusionTime < level.time )
	{
		//Look for any enemies
		if ( NPCS.NPCInfo->scriptFlags&SCF_LOOK_FOR_ENEMIES )
		{
			if ( NPC_CheckPlayerTeamStealth() )
			{
				NPC_UpdateAngles( qtrue, qtrue );
				return;
			}
		}

		if ( !(NPCS.NPCInfo->scriptFlags&SCF_IGNORE_ALERTS) )
		{
			//Is there danger nearby
			int alertEvent = NPC_CheckAlertEvents( qtrue, qtrue, -1, qfalse, AEL_SUSPICIOUS );
			//There is an event to look at
			if ( alertEvent >= 0 )
			{
				if ( level.alertEvents[alertEvent].level >= AEL_DISCOVERED )
				{
					if ( level.alertEvents[alertEvent].owner &&
						level.alertEvents[alertEvent].owner->client &&
						level.alertEvents[alertEvent].owner->health >= 0 &&
						level.alertEvents[alertEvent].owner->client->playerTeam == NPCS.NPC->client->enemyTeam )
					{//an enemy
						G_SetEnemy( NPCS.NPC, level.alertEvents[alertEvent].owner );
						TIMER_Set( NPCS.NPC, "attackDelay", Q_irand( 500, 2500 ) );
					}
				}
				else
				{//FIXME: get more suspicious over time?
					//Save the position for movement (if necessary)
					VectorCopy( level.alertEvents[alertEvent].position, NPCS.NPCInfo->investigateGoal );
					NPCS.NPCInfo->investigateDebounceTime = level.time + Q_irand( 500, 1000 );
					if ( level.alertEvents[alertEvent].level == AEL_SUSPICIOUS )
					{//suspicious looks longer
						NPCS.NPCInfo->investigateDebounceTime += Q_irand( 500, 2500 );
					}
				}
			}

			if ( NPCS.NPCInfo->investigateDebounceTime > level.time )
			{//NOTE: stops walking or doing anything else below
				vec3_t	dir, angles;
				float	o_yaw, o_pitch;

				VectorSubtract( NPCS.NPCInfo->investigateGoal, NPCS.NPC->client->renderInfo.eyePoint, dir );
				vectoangles( dir, angles );

				o_yaw = NPCS.NPCInfo->desiredYaw;
				o_pitch = NPCS.NPCInfo->desiredPitch;
				NPCS.NPCInfo->desiredYaw = angles[YAW];
				NPCS.NPCInfo->desiredPitch = angles[PITCH];

				NPC_UpdateAngles( qtrue, qtrue );

				NPCS.NPCInfo->desiredYaw = o_yaw;
				NPCS.NPCInfo->desiredPitch = o_pitch;
				return;
			}
		}
	}

	//If we have somewhere to go, then do that
	if ( UpdateGoal() )
	{
		NPCS.ucmd.buttons |= BUTTON_WALKING;
		NPC_MoveToGoal( qtrue );
	}
	else if ( !NPCS.NPC->client->ps.weaponTime
		&& TIMER_Done( NPCS.NPC, "attackDelay" )
		&& TIMER_Done( NPCS.NPC, "inactiveDelay" ) )
	{
		if ( !BG_SabersOff( &NPCS.NPC->client->ps ) )
		{
			WP_DeactivateSaber( NPCS.NPC, qfalse );
			NPC_SetAnim( NPCS.NPC, SETANIM_BOTH, BOTH_TURNOFF, SETANIM_FLAG_OVERRIDE|SETANIM_FLAG_HOLD );
		}
	}

	NPC_UpdateAngles( qtrue, qtrue );
}

static void NPC_SaberDroid_PickAttack( void )
{
	gentity_t	*self = NPCS.NPC;
	int			attackAnim;

	switch ( Q_irand( 0, 3 ) )
	{
	case 0:
	default:
		attackAnim = BOTH_A2_TR_BL;
		self->client->ps.saberMove = LS_A_TR2BL;
		self->client->ps.fd.saberAnimLevel = SS_MEDIUM;
		break;
	case 1:
		attackAnim = BOTH_A1_BL_TR;
		self->client->ps.saberMove = LS_A_BL2TR;
		self->client->ps.fd.saberAnimLevel = SS_FAST;
		break;
	case 2:
		attackAnim = BOTH_A1__L__R;
		self->client->ps.saberMove = LS_A_L2R;
		self->client->ps.fd.saberAnimLevel = SS_FAST;
		break;
	case 3:
		attackAnim = BOTH_A3__L__R;
		self->client->ps.saberMove = LS_A_L2R;
		self->client->ps.fd.saberAnimLevel = SS_STRONG;
		break;
	}
	self->client->ps.saberBlocking = saberMoveData[self->client->ps.saberMove].blocking;

	NPC_SetAnim( self, SETANIM_BOTH, attackAnim, SETANIM_FLAG_HOLD|SETANIM_FLAG_OVERRIDE );
	self->client->ps.torsoAnim = self->client->ps.legsAnim;//need to do this because we have no anim split but saber code checks torsoAnim
	self->client->ps.weaponTime = self->client->ps.torsoTimer = self->client->ps.legsTimer;
	self->client->ps.weaponstate = WEAPON_FIRING;
}

void NPC_BSSaberDroid_Attack( void )
{
	//Don't do anything if we're hurt
	if ( NPCS.NPC->painDebounceTime > level.time )
	{
		NPC_UpdateAngles( qtrue, qtrue );
		return;
	}

	//If we don't have an enemy, just idle
	if ( NPC_CheckEnemyExt( qfalse ) == qfalse )
	{
		NPCS.NPC->enemy = NULL;
		NPC_BSSaberDroid_Patrol();
		return;
	}

	if ( !NPCS.NPC->enemy )
	{//WTF?  somehow we lost our enemy?
		NPC_BSSaberDroid_Patrol();
		return;
	}

	enemyLOS = enemyCS = qfalse;
	doMove = qtrue;
	faceEnemy = qfalse;
	shoot = qfalse;
	enemyDist = DistanceSquared( NPCS.NPC->enemy->r.currentOrigin, NPCS.NPC->r.currentOrigin );

	//can we see our target?
	if ( NPC_ClearLOS4( NPCS.NPC->enemy ) )
	{
		NPCS.NPCInfo->enemyLastSeenTime = level.time;
		enemyLOS = qtrue;

		if ( enemyDist <= 4096 && InFOV3( NPCS.NPC->enemy->r.currentOrigin, NPCS.NPC->r.currentOrigin, NPCS.NPC->client->ps.viewangles, 90, 45 ) )//within 64 & infront
		{
			VectorCopy( NPCS.NPC->enemy->r.currentOrigin, NPCS.NPCInfo->enemyLastSeenLocation );
			enemyCS = qtrue;
		}
	}

	if ( enemyLOS )
	{
		faceEnemy = qtrue;
	}

	if ( !TIMER_Done( NPCS.NPC, "taunting" ) )
	{
		doMove = qfalse;
	}
	else if ( enemyCS )
	{
		const float reach = NPCS.NPC->r.maxs[0] + NPCS.NPC->enemy->r.maxs[0] + 32;
		shoot = qtrue;
		if ( enemyDist < reach*reach )
		{//close enough
			doMove = qfalse;
		}
	}//this should make him chase enemy when out of range...?

	if ( NPCS.NPC->client->ps.legsTimer > 0
		&& NPCS.NPC->client->ps.legsAnim != BOTH_A3__L__R )//this one is a running attack
	{//in the middle of a held, stationary anim, can't doMove
		doMove = qfalse;
	}

	if ( doMove )
	{//doMove toward goal
		doMove = SaberDroid_Move();
		if ( doMove )
		{//if we had to chase him, be sure to attack as soon as possible
			TIMER_Set( NPCS.NPC, "attackDelay", NPCS.NPC->client->ps.weaponTime );
		}
	}

	if ( !faceEnemy )
	{//we want to face in the dir we're running
		if ( doMove )
		{//don't run away and shoot
			NPCS.NPCInfo->desiredYaw = NPCS.NPCInfo->lastPathAngles[YAW];
			NPCS.NPCInfo->desiredPitch = 0;
			shoot = qfalse;
		}
		NPC_UpdateAngles( qtrue, qtrue );
	}
	else
	{//face the enemy
		NPC_FaceEnemy( qtrue );
	}

	if ( NPCS.NPCInfo->scriptFlags&SCF_DONT_FIRE )
	{
		shoot = qfalse;
	}

	if ( shoot )
	{//try to shoot if it's time
		if ( TIMER_Done( NPCS.NPC, "attackDelay" ) )
		{
			if ( !(NPCS.NPCInfo->scriptFlags & SCF_FIRE_WEAPON) ) // we've already fired, no need to do it again here
			{
				NPC_SaberDroid_PickAttack();
				if ( NPCS.NPCInfo->rank > RANK_CREWMAN )
				{
					TIMER_Set( NPCS.NPC, "attackDelay", NPCS.NPC->client->ps.weaponTime+Q_irand( 0, 1000 ) );
				}
				else
				{
					TIMER_Set( NPCS.NPC, "attackDelay", NPCS.NPC->client->ps.weaponTime+Q_irand( 0, 1000 )+(Q_irand( 0, (3-g_npcspskill.integer)*2 )*500) );
				}
			}
		}
	}
}

void NPC_BSSD_Default( void )
{
	if ( !NPCS.NPC->enemy )
	{//don't have an enemy, look for one
		NPC_BSSaberDroid_Patrol();
	}
	else
	{//have an enemy
		if ( BG_SabersOff( &NPCS.NPC->client->ps ) )
		{
			WP_ActivateSaber( NPCS.NPC );
			if ( NPCS.NPC->client->ps.legsAnim == BOTH_TURNOFF
				|| NPCS.NPC->client->ps.legsAnim == BOTH_STAND1 )
			{
				NPC_SetAnim( NPCS.NPC, SETANIM_BOTH, BOTH_TURNON, SETANIM_FLAG_OVERRIDE|SETANIM_FLAG_HOLD );
			}
		}

		NPC_BSSaberDroid_Attack();
		TIMER_Set( NPCS.NPC, "inactiveDelay", Q_irand( 2000, 4000 ) );
	}
	if ( NPCS.NPC->client->ps.weaponTime <= 0 )
	{
		NPCS.NPC->client->ps.saberMove = LS_READY;
		NPCS.NPC->client->ps.saberBlocking = saberMoveData[LS_READY].blocking;
		NPCS.NPC->client->ps.fd.saberAnimLevel = SS_MEDIUM;
		NPCS.NPC->client->ps.weaponstate = WEAPON_READY;
	}
}
