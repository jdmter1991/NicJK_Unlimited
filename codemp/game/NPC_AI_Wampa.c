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

#include "b_local.h"
#include "g_nav.h"

// These define the working combat range for these suckers
#define MIN_DISTANCE		48
#define MIN_DISTANCE_SQR	( MIN_DISTANCE * MIN_DISTANCE )

#define MAX_DISTANCE		1024
#define MAX_DISTANCE_SQR	( MAX_DISTANCE * MAX_DISTANCE )

#define LSTATE_CLEAR		0
#define LSTATE_WAITING		1

float enemyDist = 0;

// NicJK campaign: SP's wampa grab (AI_Wampa.cpp) - in the campaign (GT_SINGLE_PLAYER) only
static qboolean Wampa_SP_TryGrab( void );
static qboolean Wampa_SP_GrabThink( void );

// NicJK campaign: SP checks "the player" (s.number < MAX_CLIENTS, i.e. 0); in co-op that is any human player
static qboolean Wampa_SP_IsHumanClient( gentity_t *ent )
{
	return (qboolean)( ent && ent->inuse && ent->client && ent->s.number < MAX_CLIENTS && !ent->NPC );
}

void Wampa_SetBolts( gentity_t *self )
{
	if ( self && self->client )
	{
		renderInfo_t *ri = &self->client->renderInfo;
		ri->headBolt = trap->G2API_AddBolt(self->ghoul2, 0, "*head_eyes");
		//ri->cervicalBolt = trap->G2API_AddBolt(self->ghoul2, 0, "neck_bone" );
		//ri->chestBolt = trap->G2API_AddBolt(self->ghoul2, 0, "upper_spine");
		//ri->gutBolt = trap->G2API_AddBolt(self->ghoul2, 0, "mid_spine");
		ri->torsoBolt = trap->G2API_AddBolt(self->ghoul2, 0, "lower_spine");
		ri->crotchBolt = trap->G2API_AddBolt(self->ghoul2, 0, "rear_bone");
		//ri->elbowLBolt = trap->G2API_AddBolt(self->ghoul2, 0, "*l_arm_elbow");
		//ri->elbowRBolt = trap->G2API_AddBolt(self->ghoul2, 0, "*r_arm_elbow");
		ri->handLBolt = trap->G2API_AddBolt(self->ghoul2, 0, "*l_hand");
		ri->handRBolt = trap->G2API_AddBolt(self->ghoul2, 0, "*r_hand");
		//ri->kneeLBolt = trap->G2API_AddBolt(self->ghoul2, 0, "*hips_l_knee");
		//ri->kneeRBolt = trap->G2API_AddBolt(self->ghoul2, 0, "*hips_r_knee");
		ri->footLBolt = trap->G2API_AddBolt(self->ghoul2, 0, "*l_leg_foot");
		ri->footRBolt = trap->G2API_AddBolt(self->ghoul2, 0, "*r_leg_foot");
	}
}

/*
-------------------------
NPC_Wampa_Precache
-------------------------
*/
void NPC_Wampa_Precache( void )
{
	/*
	int i;
	for ( i = 1; i < 4; i ++ )
	{
		G_SoundIndex( va("sound/chars/wampa/growl%d.wav", i) );
	}
	for ( i = 1; i < 3; i ++ )
	{
		G_SoundIndex( va("sound/chars/wampa/snort%d.wav", i) );
	}
	*/
	G_SoundIndex( "sound/chars/rancor/swipehit.wav" );
	//G_SoundIndex( "sound/chars/wampa/chomp.wav" );
}


/*
-------------------------
Wampa_Idle
-------------------------
*/
void Wampa_Idle( void )
{
	NPCS.NPCInfo->localState = LSTATE_CLEAR;

	//If we have somewhere to go, then do that
	if ( UpdateGoal() )
	{
		NPCS.ucmd.buttons &= ~BUTTON_WALKING;
		NPC_MoveToGoal( qtrue );
	}
}

qboolean Wampa_CheckRoar( gentity_t *self )
{
	if ( self->wait < level.time )
	{
		self->wait = level.time + Q_irand( 5000, 20000 );
		NPC_SetAnim( self, SETANIM_BOTH, Q_irand(BOTH_GESTURE1,BOTH_GESTURE2), (SETANIM_FLAG_OVERRIDE|SETANIM_FLAG_HOLD) );
		TIMER_Set( self, "rageTime", self->client->ps.legsTimer );
		return qtrue;
	}
	return qfalse;
}
/*
-------------------------
Wampa_Patrol
-------------------------
*/
void Wampa_Patrol( void )
{
	NPCS.NPCInfo->localState = LSTATE_CLEAR;

	//If we have somewhere to go, then do that
	if ( UpdateGoal() )
	{
		NPCS.ucmd.buttons |= BUTTON_WALKING;
		NPC_MoveToGoal( qtrue );
	}
	else
	{
		if ( TIMER_Done( NPCS.NPC, "patrolTime" ))
		{
			TIMER_Set( NPCS.NPC, "patrolTime", Q_flrand(-1.0f, 1.0f) * 5000 + 5000 );
		}
	}

	if ( NPC_CheckEnemyExt( qtrue ) == qfalse )
	{
		Wampa_Idle();
		return;
	}
	Wampa_CheckRoar( NPCS.NPC );
	TIMER_Set( NPCS.NPC, "lookForNewEnemy", Q_irand( 5000, 15000 ) );
}

/*
-------------------------
Wampa_Move
-------------------------
*/
void Wampa_Move( qboolean visible )
{
	if ( NPCS.NPCInfo->localState != LSTATE_WAITING )
	{
		NPCS.NPCInfo->goalEntity = NPCS.NPC->enemy;

		if ( NPCS.NPC->enemy )
		{//pick correct movement speed and anim
			//run by default
			NPCS.ucmd.buttons &= ~BUTTON_WALKING;
			if ( !TIMER_Done( NPCS.NPC, "runfar" )
				|| !TIMER_Done( NPCS.NPC, "runclose" ) )
			{//keep running with this anim & speed for a bit
			}
			else if ( !TIMER_Done( NPCS.NPC, "walk" ) )
			{//keep walking for a bit
				NPCS.ucmd.buttons |= BUTTON_WALKING;
			}
			else if ( visible && enemyDist > 384 && NPCS.NPCInfo->stats.runSpeed == 180 )
			{//fast run, all fours
				NPCS.NPCInfo->stats.runSpeed = 300;
				TIMER_Set( NPCS.NPC, "runfar", Q_irand( 2000, 4000 ) );
			}
			else if ( enemyDist > 256 && NPCS.NPCInfo->stats.runSpeed == 300 )
			{//slow run, upright
				NPCS.NPCInfo->stats.runSpeed = 180;
				TIMER_Set( NPCS.NPC, "runclose", Q_irand( 3000, 5000 ) );
			}
			else if ( enemyDist < 128 )
			{//walk
				NPCS.NPCInfo->stats.runSpeed = 180;
				NPCS.ucmd.buttons |= BUTTON_WALKING;
				TIMER_Set( NPCS.NPC, "walk", Q_irand( 4000, 6000 ) );
			}
		}

		if ( NPCS.NPCInfo->stats.runSpeed == 300 )
		{//need to use the alternate run - hunched over on all fours
			NPCS.NPC->client->ps.eFlags2 |= EF2_USE_ALT_ANIM;
		}
		NPC_MoveToGoal( qtrue );
		NPCS.NPCInfo->goalRadius = MAX_DISTANCE;	// just get us within combat range
	}
}

//---------------------------------------------------------
extern void G_Knockdown( gentity_t *victim );
extern void G_Dismember( gentity_t *ent, gentity_t *enemy, vec3_t point, int limbType, float limbRollBase, float limbPitchBase, int deathAnim, qboolean postDeath );
extern int NPC_GetEntsNearBolt( int *radiusEnts, float radius, int boltIndex, vec3_t boltOrg );

void Wampa_Slash( int boltIndex, qboolean backhand )
{
	int			radiusEntNums[128];
	int			numEnts;
	const float	radius = 88;
	const float	radiusSquared = (radius*radius);
	int			i;
	vec3_t		boltOrg;
	int			damage = (backhand)?Q_irand(10,15):Q_irand(20,30);

	numEnts = NPC_GetEntsNearBolt( radiusEntNums, radius, boltIndex, boltOrg );

	for ( i = 0; i < numEnts; i++ )
	{
		gentity_t *radiusEnt = &g_entities[radiusEntNums[i]];
		if ( !radiusEnt->inuse )
		{
			continue;
		}

		if ( radiusEnt == NPCS.NPC )
		{//Skip the wampa ent
			continue;
		}

		if ( radiusEnt->client == NULL )
		{//must be a client
			continue;
		}

		if ( DistanceSquared( radiusEnt->r.currentOrigin, boltOrg ) <= radiusSquared )
		{
			//smack
			G_Damage( radiusEnt, NPCS.NPC, NPCS.NPC, vec3_origin, radiusEnt->r.currentOrigin, damage, ((backhand)?DAMAGE_NO_ARMOR:(DAMAGE_NO_ARMOR|DAMAGE_NO_KNOCKBACK)), MOD_MELEE );
			if ( backhand )
			{
				//actually push the enemy
				vec3_t pushDir;
				vec3_t angs;
				VectorCopy( NPCS.NPC->client->ps.viewangles, angs );
				angs[YAW] += flrand( 25, 50 );
				angs[PITCH] = flrand( -25, -15 );
				AngleVectors( angs, pushDir, NULL, NULL );
				if ( radiusEnt->client->NPC_class != CLASS_WAMPA
					&& radiusEnt->client->NPC_class != CLASS_RANCOR
					&& radiusEnt->client->NPC_class != CLASS_ATST )
				{
					G_Throw( radiusEnt, pushDir, 65 );
					if ( BG_KnockDownable(&radiusEnt->client->ps) &&
						radiusEnt->health > 0 && Q_irand( 0, 1 ) )
					{//do pain on enemy
						radiusEnt->client->ps.forceHandExtend = HANDEXTEND_KNOCKDOWN;
						radiusEnt->client->ps.forceDodgeAnim = 0;
						radiusEnt->client->ps.forceHandExtendTime = level.time + 1100;
						radiusEnt->client->ps.quickerGetup = qfalse;
					}
				}
			}
			else if ( radiusEnt->health <= 0 && radiusEnt->client )
			{//killed them, chance of dismembering
				if ( !Q_irand( 0, 1 ) )
				{//bite something off
					int hitLoc = Q_irand( G2_MODELPART_HEAD, G2_MODELPART_RLEG );
					if ( hitLoc == G2_MODELPART_HEAD )
					{
						NPC_SetAnim( radiusEnt, SETANIM_BOTH, BOTH_DEATH17, SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD );
					}
					else if ( hitLoc == G2_MODELPART_WAIST )
					{
						NPC_SetAnim( radiusEnt, SETANIM_BOTH, BOTH_DEATHBACKWARD2, SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD );
					}
					G_Dismember( radiusEnt, NPCS.NPC, radiusEnt->r.currentOrigin, hitLoc, 90, 0, radiusEnt->client->ps.torsoAnim, qtrue);
				}
			}
			else if ( !Q_irand( 0, 3 ) && radiusEnt->health > 0 )
			{//one out of every 4 normal hits does a knockdown, too
				vec3_t pushDir;
				vec3_t angs;
				VectorCopy( NPCS.NPC->client->ps.viewangles, angs );
				angs[YAW] += flrand( 25, 50 );
				angs[PITCH] = flrand( -25, -15 );
				AngleVectors( angs, pushDir, NULL, NULL );
				G_Knockdown( radiusEnt );
			}
			G_Sound( radiusEnt, CHAN_WEAPON, G_SoundIndex( "sound/chars/rancor/swipehit.wav" ) );
		}
	}
}

//------------------------------
void Wampa_Attack( float distance, qboolean doCharge )
{
	if ( !TIMER_Exists( NPCS.NPC, "attacking" ) )
	{
		int attackChoice;//0 = double slash, 1 = leap, 2 = grab, 3 = backhand

		if ( level.gametype == GT_SINGLE_PLAYER )
		{// NicJK campaign: SP's attack choice - fewer double slashes, and grab enemies that come close
			if ( !Q_irand(0, 3) && !doCharge )
			{
				attackChoice = 0;
			}
			else if ( doCharge || (distance > 270 && distance < 430 && !Q_irand(0, 1)) )
			{
				attackChoice = 1;
			}
			else if ( distance < 100 )
			{
				attackChoice = 2;
			}
			else
			{
				attackChoice = 3;
			}
		}
		else if ( Q_irand(0, 2) && !doCharge )
		{
			attackChoice = 0;
		}
		else if ( doCharge || (distance > 270 && distance < 430 && !Q_irand(0, 1)) )
		{
			attackChoice = 1;
		}
		else
		{
			attackChoice = 3;
		}

		if ( attackChoice == 0 )
		{//double slash
			NPC_SetAnim( NPCS.NPC, SETANIM_BOTH, BOTH_ATTACK1, SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD );
			TIMER_Set( NPCS.NPC, "attack_dmg", 750 );
		}
		else if ( attackChoice == 2 )
		{// NicJK campaign: SP's grab - reach out; NPC_BSWampa_Default checks for the victim near the end of the anim
			NPC_SetAnim( NPCS.NPC, SETANIM_BOTH, BOTH_HOLD_START, SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD );
			NPCS.NPC->client->ps.legsTimer += 200;
			TIMER_Set( NPCS.NPC, "attack_dmg", 250 );
		}
		else if ( attackChoice == 1 )
		{//leap
			vec3_t	fwd, yawAng;
			VectorSet( yawAng, 0, NPCS.NPC->client->ps.viewangles[YAW], 0 );
			NPC_SetAnim( NPCS.NPC, SETANIM_BOTH, BOTH_ATTACK2, SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD );
			TIMER_Set( NPCS.NPC, "attack_dmg", 500 );
			AngleVectors( yawAng, fwd, NULL, NULL );
			VectorScale( fwd, distance*1.5f, NPCS.NPC->client->ps.velocity );
			NPCS.NPC->client->ps.velocity[2] = 150;
			NPCS.NPC->client->ps.groundEntityNum = ENTITYNUM_NONE;
		}
		else
		{//backhand
			NPC_SetAnim( NPCS.NPC, SETANIM_BOTH, BOTH_ATTACK3, SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD );
			TIMER_Set( NPCS.NPC, "attack_dmg", 250 );
		}

		TIMER_Set( NPCS.NPC, "attacking", NPCS.NPC->client->ps.legsTimer + Q_flrand(0.0f, 1.0f) * 200 );
		//allow us to re-evaluate our running speed/anim
		TIMER_Set( NPCS.NPC, "runfar", -1 );
		TIMER_Set( NPCS.NPC, "runclose", -1 );
		TIMER_Set( NPCS.NPC, "walk", -1 );
	}

	// Need to do delayed damage since the attack animations encapsulate multiple mini-attacks

	if ( TIMER_Done2( NPCS.NPC, "attack_dmg", qtrue ) )
	{
		switch ( NPCS.NPC->client->ps.legsAnim )
		{
		case BOTH_ATTACK1:
			Wampa_Slash( NPCS.NPC->client->renderInfo.handRBolt, qfalse );
			//do second hit
			TIMER_Set( NPCS.NPC, "attack_dmg2", 100 );
			break;
		case BOTH_ATTACK2:
			Wampa_Slash( NPCS.NPC->client->renderInfo.handRBolt, qfalse );
			TIMER_Set( NPCS.NPC, "attack_dmg2", 100 );
			break;
		case BOTH_ATTACK3:
			Wampa_Slash( NPCS.NPC->client->renderInfo.handLBolt, qtrue );
			break;
		}
	}
	else if ( TIMER_Done2( NPCS.NPC, "attack_dmg2", qtrue ) )
	{
		switch ( NPCS.NPC->client->ps.legsAnim )
		{
		case BOTH_ATTACK1:
			Wampa_Slash( NPCS.NPC->client->renderInfo.handLBolt, qfalse );
			break;
		case BOTH_ATTACK2:
			Wampa_Slash( NPCS.NPC->client->renderInfo.handLBolt, qfalse );
			break;
		}
	}

	// Just using this to remove the attacking flag at the right time
	TIMER_Done2( NPCS.NPC, "attacking", qtrue );

	if ( NPCS.NPC->client->ps.legsAnim == BOTH_ATTACK1 && distance > (NPCS.NPC->r.maxs[0]+MIN_DISTANCE) )
	{//okay to keep moving
		NPCS.ucmd.buttons |= BUTTON_WALKING;
		Wampa_Move( qtrue );
	}
}

//----------------------------------
void Wampa_Combat( void )
{
	// If we cannot see our target or we have somewhere to go, then do that
	if ( !NPC_ClearLOS( NPCS.NPC->r.currentOrigin, NPCS.NPC->enemy->r.currentOrigin ) )
	{
		if ( !Q_irand( 0, 10 ) )
		{
			if ( Wampa_CheckRoar( NPCS.NPC ) )
			{
				return;
			}
		}
		NPCS.NPCInfo->combatMove = qtrue;
		NPCS.NPCInfo->goalEntity = NPCS.NPC->enemy;
		NPCS.NPCInfo->goalRadius = MAX_DISTANCE;	// just get us within combat range

		Wampa_Move( qfalse );
		return;
	}
	else if ( UpdateGoal() )
	{
		NPCS.NPCInfo->combatMove = qtrue;
		NPCS.NPCInfo->goalEntity = NPCS.NPC->enemy;
		NPCS.NPCInfo->goalRadius = MAX_DISTANCE;	// just get us within combat range

		Wampa_Move( qtrue );
		return;
	}
	else
	{
		float		distance = enemyDist = Distance( NPCS.NPC->r.currentOrigin, NPCS.NPC->enemy->r.currentOrigin );
		qboolean	advance = (qboolean)( distance > (NPCS.NPC->r.maxs[0]+MIN_DISTANCE) ? qtrue : qfalse  );
		qboolean	doCharge = qfalse;

		// Sometimes I have problems with facing the enemy I'm attacking, so force the issue so I don't look dumb
		//FIXME: always seems to face off to the left or right?!!!!
		NPC_FaceEnemy( qtrue );


		if ( advance )
		{//have to get closer
			vec3_t	yawOnlyAngles;
			VectorSet( yawOnlyAngles, 0, NPCS.NPC->r.currentAngles[YAW], 0 );
			if ( NPCS.NPC->enemy->health > 0//enemy still alive
				&& fabs(distance-350) <= 80 //enemy anywhere from 270 to 430 away
				&& InFOV3( NPCS.NPC->enemy->r.currentOrigin, NPCS.NPC->r.currentOrigin, yawOnlyAngles, 20, 20 ) )//enemy generally in front
			{//10% chance of doing charge anim
				if ( !Q_irand( 0, 9 ) )
				{//go for the charge
					doCharge = qtrue;
					advance = qfalse;
				}
			}
		}

		if (( advance || NPCS.NPCInfo->localState == LSTATE_WAITING ) && TIMER_Done( NPCS.NPC, "attacking" )) // waiting monsters can't attack
		{
			if ( TIMER_Done2( NPCS.NPC, "takingPain", qtrue ))
			{
				NPCS.NPCInfo->localState = LSTATE_CLEAR;
			}
			else
			{
				Wampa_Move( qtrue );
			}
		}
		else
		{
			if ( !Q_irand( 0, 20 ) )
			{//FIXME: only do this if we just damaged them or vice-versa?
				if ( Wampa_CheckRoar( NPCS.NPC ) )
				{
					return;
				}
			}
			if ( !Q_irand( 0, 1 ) )
			{//FIXME: base on skill
				Wampa_Attack( distance, doCharge );
			}
		}
	}
}

/*
-------------------------
NPC_Wampa_Pain
-------------------------
*/
void NPC_Wampa_Pain( gentity_t *self, gentity_t *attacker, int damage )
{
	qboolean hitByWampa = qfalse;
	qboolean attackerIsPlayer;
	if ( level.gametype == GT_SINGLE_PLAYER && self->count && self->activator )
	{// NicJK campaign: SP's - any hit while holding a victim makes the wampa flinch; NPC_BSWampa_Default
	 // then lets go of the victim if there's room
		NPC_SetAnim( self, SETANIM_BOTH, BOTH_STAND2TO1, SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD );
		TIMER_Set( self, "takingPain", self->client->ps.legsTimer );
		TIMER_Set( self, "attacking", -level.time );
		return;
	}
	if ( attacker&&attacker->client&&attacker->client->NPC_class==CLASS_WAMPA )
	{
		hitByWampa = qtrue;
	}
	if ( level.gametype == GT_SINGLE_PLAYER )
	{// NicJK campaign (co-op): SP's "attacked by the player" (entity 0) - any human player
		attackerIsPlayer = Wampa_SP_IsHumanClient( attacker );
	}
	else
	{
		attackerIsPlayer = (qboolean)( attacker && !attacker->s.number );
	}
	if ( attacker
		&& attacker->inuse
		&& attacker != self->enemy
		&& !(attacker->flags&FL_NOTARGET) )
	{
		if ( (attackerIsPlayer&&!Q_irand(0,3))
			|| !self->enemy
			|| self->enemy->health == 0
			|| (self->enemy->client&&self->enemy->client->NPC_class == CLASS_WAMPA)
			|| (!Q_irand(0, 4 ) && DistanceSquared( attacker->r.currentOrigin, self->r.currentOrigin ) < DistanceSquared( self->enemy->r.currentOrigin, self->r.currentOrigin )) )
		{//if my enemy is dead (or attacked by player) and I'm not still holding/eating someone, turn on the attacker
			//FIXME: if can't nav to my enemy, take this guy if I can nav to him
			if ( level.gametype == GT_SINGLE_PLAYER )
			{// NicJK campaign: SP's - a new enemy gets sniffed the first time he's grabbed
				self->lastEnemy = attacker;
				G_SetEnemy( self, attacker );
				if ( self->enemy != self->lastEnemy )
				{
					self->useDebounceTime = 0;
				}
			}
			else
			{
				G_SetEnemy( self, attacker );
			}
			TIMER_Set( self, "lookForNewEnemy", Q_irand( 5000, 15000 ) );
			if ( hitByWampa )
			{//stay mad at this Wampa for 2-5 secs before looking for attacker enemies
				TIMER_Set( self, "wampaInfight", Q_irand( 2000, 5000 ) );
			}
		}
	}
	if ( (hitByWampa|| Q_irand( 0, 100 ) < damage )//hit by wampa, hit while holding live victim, or took a lot of damage
		&& self->client->ps.legsAnim != BOTH_GESTURE1
		&& self->client->ps.legsAnim != BOTH_GESTURE2
		&& TIMER_Done( self, "takingPain" ) )
	{
		if ( !Wampa_CheckRoar( self ) )
		{
			if ( self->client->ps.legsAnim != BOTH_ATTACK1
				&& self->client->ps.legsAnim != BOTH_ATTACK2
				&& self->client->ps.legsAnim != BOTH_ATTACK3 )
			{//cant interrupt one of the big attack anims
				if ( self->health > 100 || hitByWampa )
				{
					TIMER_Remove( self, "attacking" );

					VectorCopy( self->NPC->lastPathAngles, self->s.angles );

					if ( !Q_irand( 0, 1 ) )
					{
						NPC_SetAnim( self, SETANIM_BOTH, BOTH_PAIN2, SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD );
					}
					else
					{
						NPC_SetAnim( self, SETANIM_BOTH, BOTH_PAIN1, SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD );
					}
					TIMER_Set( self, "takingPain", self->client->ps.legsTimer+Q_irand(0, 500) );
					//allow us to re-evaluate our running speed/anim
					TIMER_Set( self, "runfar", -1 );
					TIMER_Set( self, "runclose", -1 );
					TIMER_Set( self, "walk", -1 );

					if ( self->NPC )
					{
						self->NPC->localState = LSTATE_WAITING;
					}
				}
			}
		}
	}
}

/*
=========================================================================================
NicJK campaign: SP's wampa grab (AI_Wampa.cpp) - the wampa reaches out (BOTH_HOLD_START) and grabs an enemy in reach
of its right hand, smacks him away if he's a bit further. It holds the victim dangling from its hand, sniffs a human
player the first time it grabs him, slashes the held victim (and sniffs and drops his corpse), and lets go when hurt
(if there's room for the victim) or when it dies. A held human player with a saber can only stab at the arm.

MP conventions: EF2_HELD_BY_MONSTER (SP's EF_HELD_BY_WAMPA) + ps.hasLookTarget/lookTarget = the wampa, as the
rancor does - cgame already draws such a victim at the holder's "*r_hand" (BG_AttachToRancor); EF2_USE_ALT_ANIM on
the wampa means "holding a victim" to MP's pmove (stands in BOTH_STAND2). The victim's position and SP's
"hold forever" anims are re-set every think, since MP's pmove knows nothing of a wampa's victim.
=========================================================================================
*/

extern float NPC_EnemyRangeFromBolt( int boltIndex );
extern void G_GetBoltPosition( gentity_t *self, int boltIndex, vec3_t pos, int modelIndex );

static void Wampa_SP_Die( gentity_t *self, gentity_t *inflictor, gentity_t *attacker, int damage, int mod );

static void Wampa_SP_RestoreDie( gentity_t *self )
{
	if ( self->die == Wampa_SP_Die )
	{
		self->die = player_die;
	}
}

/* SP's Wampa_DropVictim */
void Wampa_DropVictim( gentity_t *self )
{
	gentity_t *victim;

	//FIXME: if Wampa is removed, it must remove its victim.
	//FIXME: if in BOTH_HOLD_DROP, throw them a little, too?
	if ( !self )
	{
		return;
	}
	if ( self->health > 0 && self->client )
	{
		NPC_SetAnim( self, SETANIM_BOTH, BOTH_STAND2TO1, SETANIM_FLAG_OVERRIDE|SETANIM_FLAG_HOLD );
	}
	TIMER_Set( self, "attacking", -level.time );
	TIMER_Remove( self, "forceDrop" );
	TIMER_Remove( self, "hangAttackDmg" );
	if ( self->client )
	{
		self->client->ps.eFlags2 &= ~EF2_USE_ALT_ANIM;
	}
	victim = self->activator;
	if ( victim && victim->inuse && victim->client )
	{
		gclient_t *vcl = victim->client;

		vcl->ps.eFlags2 &= ~EF2_HELD_BY_MONSTER;
		if ( vcl->ps.lookTarget == self->s.number )
		{
			vcl->ps.hasLookTarget = qfalse;
			vcl->ps.lookTarget = ENTITYNUM_NONE;
		}
		NPC_SetAnim( victim, SETANIM_BOTH, BOTH_RELEASED, SETANIM_FLAG_OVERRIDE|SETANIM_FLAG_HOLD );
		vcl->ps.legsTimer += 500;
		vcl->ps.weaponTime = vcl->ps.torsoTimer = vcl->ps.legsTimer;
		vcl->ps.viewangles[ROLL] = 0;
		victim->r.currentAngles[PITCH] = victim->r.currentAngles[ROLL] = 0;
		G_SetAngles( victim, victim->r.currentAngles );
		if ( victim->health > 0 )
		{
			if ( victim->NPC )
			{//start thinking again
				victim->NPC->nextBStateThink = level.time;
			}
			if ( victim->s.number < MAX_CLIENTS )
			{// NicJK campaign (co-op): SP's "player" - every player client, facing away from the wampa
				vec3_t vicAngles;
				VectorSet( vicAngles, 30, AngleNormalize180( (self->client ? self->client->ps.viewangles[YAW] : self->r.currentAngles[YAW]) + 180 ), 0 );
				SetClientViewAngle( victim, vicAngles );
			}
			else
			{
				SetClientViewAngle( victim, vcl->ps.viewangles );
			}
		}
		else
		{
			if ( self->enemy == victim )
			{
				self->enemy = NULL;
			}
			victim->clipmask &= ~CONTENTS_BODY;
		}
	}
	self->activator = NULL;
	self->count = 0;//drop him
	Wampa_SP_RestoreDie( self );
}

/* SP's Wampa_CheckDropVictim - drop the victim if there's room for him where he hangs */
qboolean Wampa_CheckDropVictim( gentity_t *self, qboolean excludeMe )
{
	vec3_t	mins, maxs, start, end;
	trace_t	trace;
	gentity_t *victim;

	if ( !self
		|| !self->activator )
	{
		return qtrue;
	}
	victim = self->activator;
	if ( !victim->inuse || !victim->client )
	{//gone - just forget him
		Wampa_DropVictim( self );
		return qtrue;
	}
	VectorSet( mins, victim->r.mins[0]-1, victim->r.mins[1]-1, 0 );
	VectorSet( maxs, victim->r.maxs[0]+1, victim->r.maxs[1]+1, 1 );
	VectorSet( start, victim->r.currentOrigin[0], victim->r.currentOrigin[1], victim->r.absmin[2] );
	VectorSet( end, victim->r.currentOrigin[0], victim->r.currentOrigin[1], victim->r.absmax[2]-1 );
	if ( excludeMe )
	{
		trap->UnlinkEntity( (sharedEntity_t *)self );
	}
	trap->Trace( &trace, start, mins, maxs, end, victim->s.number, victim->clipmask, qfalse, 0, 0 );
	if ( excludeMe )
	{
		trap->LinkEntity( (sharedEntity_t *)self );
	}
	if ( !trace.allsolid && !trace.startsolid && trace.fraction >= 1.0f )
	{
		Wampa_DropVictim( self );
		return qtrue;
	}
	if ( excludeMe )
	{//victim stuck in wall
		if ( self->NPC )
		{//turn
			self->NPC->desiredYaw += Q_irand( -30, 30 );
			self->NPC->lockedDesiredYaw = self->NPC->desiredYaw;
		}
	}
	return qfalse;
}

// SP's g_combat.c: a wampa that dies holding someone lets go, and loses its arm if the victim cut his way out.
// MP's player_die doesn't know about the wampa's victim, so while holding one the wampa dies through this.
static void Wampa_SP_Die( gentity_t *self, gentity_t *inflictor, gentity_t *attacker, int damage, int mod )
{
	self->die = player_die;
	if ( self->count && self->activator )
	{
		if ( attacker && attacker == self->activator && mod == MOD_SABER && self->client )
		{
			G_Dismember( self, attacker, self->r.currentOrigin, G2_MODELPART_RARM, 90, 0, self->client->ps.torsoAnim, qtrue );
		}
		Wampa_DropVictim( self );
	}
	player_die( self, inflictor, attacker, damage, mod );
}

/* SP's Wampa_TryGrab */
static qboolean Wampa_SP_TryGrab( void )
{
	const float	radius = 64.0f;
	gentity_t	*self = NPCS.NPC;
	gentity_t	*enemy = self->enemy;
	float		grabDist;

	if ( !enemy
		|| !enemy->inuse
		|| !enemy->client
		|| enemy->health <= 0 )
	{
		return qfalse;
	}

	grabDist = NPC_EnemyRangeFromBolt( self->client->renderInfo.handRBolt );
	if ( grabDist <= radius
		&& !self->count //don't have one in hand already
		&& !(enemy->client->ps.eFlags2&EF2_HELD_BY_MONSTER)//MP: not already in another monster's hand
		&& !enemy->client->ps.m_iVehicleNum//MP: not riding a vehicle
		&& enemy->client->sess.sessionTeam != TEAM_SPECTATOR
		&& enemy->client->NPC_class != CLASS_RANCOR
		&& enemy->client->NPC_class != CLASS_WAMPA
		&& enemy->client->NPC_class != CLASS_GALAKMECH
		&& enemy->client->NPC_class != CLASS_ATST
		&& enemy->client->NPC_class != CLASS_GONK
		&& enemy->client->NPC_class != CLASS_R2D2
		&& enemy->client->NPC_class != CLASS_R5D2
		&& enemy->client->NPC_class != CLASS_MARK1
		&& enemy->client->NPC_class != CLASS_MARK2
		&& enemy->client->NPC_class != CLASS_MOUSE
		&& enemy->client->NPC_class != CLASS_PROBE
		&& enemy->client->NPC_class != CLASS_SEEKER
		&& enemy->client->NPC_class != CLASS_REMOTE
		&& enemy->client->NPC_class != CLASS_SENTRY
		&& enemy->client->NPC_class != CLASS_INTERROGATOR
		&& enemy->client->NPC_class != CLASS_VEHICLE )
	{//grab
		enemy->client->ps.eFlags2 |= EF2_HELD_BY_MONSTER;
		//MP: the victim's lookTarget is the monster holding him (g_active.c G_HeldByMonster, cg_players.c)
		enemy->client->ps.hasLookTarget = qtrue;
		enemy->client->ps.lookTarget = self->s.number;
		enemy->client->ps.forceHandExtend = HANDEXTEND_NONE;
		enemy->client->ps.forceHandExtendTime = 0;
		self->activator = enemy;//remember him
		self->count = 1;//in my hand
		//wait to attack
		TIMER_Set( self, "attacking", self->client->ps.legsTimer + Q_irand(500, 2500) );
		NPC_SetAnim( enemy, SETANIM_BOTH, BOTH_GRABBED, SETANIM_FLAG_OVERRIDE|SETANIM_FLAG_HOLD );
		NPC_SetAnim( self, SETANIM_BOTH, BOTH_HOLD_END, SETANIM_FLAG_OVERRIDE|SETANIM_FLAG_HOLD );
		TIMER_Set( self, "takingPain", -level.time );
		TIMER_Remove( self, "forceDrop" );
		self->client->ps.eFlags2 |= EF2_USE_ALT_ANIM;
		if ( self->die == player_die )
		{//let go if we die (see Wampa_SP_Die)
			self->die = Wampa_SP_Die;
		}
		return qtrue;
	}
	else if ( grabDist < radius*2.0f )
	{//smack
		vec3_t pushDir;
		vec3_t angs;

		G_Sound( enemy, CHAN_AUTO, G_SoundIndex( "sound/chars/rancor/swipehit.wav" ) );
		//actually push the enemy
		VectorCopy( self->client->ps.viewangles, angs );
		angs[YAW] += flrand( 25, 50 );
		angs[PITCH] = flrand( -25, -15 );
		AngleVectors( angs, pushDir, NULL, NULL );
		if ( enemy->client->NPC_class != CLASS_RANCOR
			&& enemy->client->NPC_class != CLASS_ATST
			&& !(enemy->flags&FL_NO_KNOCKBACK) )
		{
			G_Throw( enemy, pushDir, Q_irand( 30, 70 ) );
			if ( enemy->health > 0 )
			{//do pain on enemy
				G_Knockdown( enemy );
			}
		}
	}
	return qfalse;
}

// Keep the held victim in the wampa's hand, dangling (SP's pmove does this for EF_HELD_BY_WAMPA)
static void Wampa_SP_HoldVictim( gentity_t *self, gentity_t *victim )
{
	playerState_t	*vps = &victim->client->ps;
	vec3_t			handOrg;

	//in my right hand (cgame draws him there too); MP's G_HeldByMonster only places a rancor's victim
	if ( self->client->renderInfo.handRBolt >= 0 )
	{
		G_GetBoltPosition( self, self->client->renderInfo.handRBolt, handOrg, 0 );
		VectorCopy( handOrg, vps->origin );
		VectorClear( vps->velocity );
		G_SetOrigin( victim, handOrg );
		trap->LinkEntity( (sharedEntity_t *)victim );
	}
	else
	{
		VectorCopy( victim->r.currentOrigin, handOrg );
	}

	if ( victim->health <= 0 )
	{//corpses keep their death anim
		return;
	}

	//SP's pmove: hang there (SP holds these anims forever - MP needs its timers re-set every think)
	if ( !((vps->legsAnim == BOTH_GRABBED || vps->legsAnim == BOTH_HANG_PAIN || vps->legsAnim == BOTH_HANG_ATTACK)
			&& vps->legsTimer > 0) )
	{
		if ( vps->legsAnim != BOTH_HANG_IDLE || vps->torsoAnim != BOTH_HANG_IDLE )
		{
			NPC_SetAnim( victim, SETANIM_BOTH, BOTH_HANG_IDLE, SETANIM_FLAG_OVERRIDE|SETANIM_FLAG_HOLD );
		}
		if ( vps->legsTimer < 200 )
		{
			vps->legsTimer = 200;
		}
		if ( vps->torsoTimer < 200 )
		{
			vps->torsoTimer = 200;
		}
	}

	//SP: a held victim can only use the attack button, and only a saber does anything with it (PM_WeaponWampa)
	if ( vps->weaponTime < 200 )
	{
		vps->weaponTime = 200;
	}
	if ( Wampa_SP_IsHumanClient( victim )
		&& vps->weapon == WP_SABER
		&& (victim->client->pers.cmd.buttons&BUTTON_ATTACK)
		&& vps->legsAnim == BOTH_HANG_IDLE )
	{//stab at the arm holding me
		NPC_SetAnim( victim, SETANIM_BOTH, BOTH_HANG_ATTACK, SETANIM_FLAG_OVERRIDE|SETANIM_FLAG_HOLD );
		vps->saberHolstered = 0;
		vps->weaponstate = WEAPON_FIRING;
		//SP's saber hits the arm through normal saber collision; MP's saber code doesn't run while held,
		//so deal the hit half-way through the stab
		TIMER_Set( self, "hangAttackDmg", vps->legsTimer/2 );
	}
	else if ( vps->legsAnim == BOTH_HANG_IDLE )
	{
		vps->weaponstate = WEAPON_READY;
	}
	if ( vps->legsAnim == BOTH_HANG_ATTACK
		&& TIMER_Done2( self, "hangAttackDmg", qtrue ) )
	{
		G_Sound( self, CHAN_AUTO, G_SoundIndex( "sound/weapons/saber/saberhit.wav" ) );
		G_Damage( self, victim, victim, vec3_origin, handOrg, Q_irand( 20, 40 ), DAMAGE_NO_KNOCKBACK, MOD_SABER );
	}
}

// Keep the wampa itself in its holding anims when nothing else is playing (SP's pmove: BOTH_HOLD_IDLE while holding)
static void Wampa_SP_KeepHoldAnim( gentity_t *self )
{
	playerState_t *ps = &self->client->ps;

	if ( ps->legsAnim == BOTH_HOLD_IDLE )
	{
		if ( ps->legsTimer < 200 )
		{
			ps->legsTimer = 200;
		}
		if ( ps->torsoTimer < 200 )
		{
			ps->torsoTimer = 200;
		}
	}
	else if ( ps->legsTimer <= 0 )
	{
		NPC_SetAnim( self, SETANIM_BOTH, BOTH_HOLD_IDLE, SETANIM_FLAG_OVERRIDE|SETANIM_FLAG_HOLD );
	}
}

// SP's grab part of NPC_BSWampa_Default: reaching for a victim, or holding one. qtrue if it ran this think.
static qboolean Wampa_SP_GrabThink( void )
{
	gentity_t	*self = NPCS.NPC;
	gentity_t	*victim;

	if ( self->client->ps.legsAnim == BOTH_HOLD_START )
	{
		NPC_FaceEnemy( qtrue );
		if ( self->client->ps.legsTimer < 200 )
		{//see if he's there to grab
			if ( !Wampa_SP_TryGrab() )
			{
				NPC_SetAnim( self, SETANIM_BOTH, BOTH_HOLD_MISS, SETANIM_FLAG_OVERRIDE|SETANIM_FLAG_HOLD );
			}
		}
		return qtrue;
	}

	if ( !self->count )
	{
		return qfalse;
	}

	victim = self->activator;
	if ( !victim
		|| !victim->inuse
		|| !victim->client
		|| victim->client->sess.sessionTeam == TEAM_SPECTATOR
		|| !(victim->client->ps.eFlags2&EF2_HELD_BY_MONSTER)
		|| victim->client->ps.lookTarget != self->s.number )
	{//wtf? (gone, went spectator or respawned)
		if ( victim && victim->inuse && victim->client
			&& (victim->client->ps.eFlags2&EF2_HELD_BY_MONSTER) && victim->client->ps.lookTarget == self->s.number )
		{
			Wampa_DropVictim( self );
		}
		else
		{
			self->count = 0;
			self->activator = NULL;
			self->client->ps.eFlags2 &= ~EF2_USE_ALT_ANIM;
			Wampa_SP_RestoreDie( self );
		}
		return qfalse;
	}

	self->client->ps.eFlags2 |= EF2_USE_ALT_ANIM;//MP's pmove: a wampa holding a victim

	if ( self->client->ps.legsAnim == BOTH_HOLD_DROP )
	{
		if ( self->client->ps.legsTimer < BG_AnimLength( self->localAnimIndex, BOTH_HOLD_DROP )-500 )
		{//at least half a second into the anim
			if ( Wampa_CheckDropVictim( self, qfalse ) )
			{
				TIMER_Set( self, "attacking", 1000+(Q_irand(500,1000)*(3-g_npcspskill.integer)) );
			}
		}
	}
	else if ( !TIMER_Done( self, "takingPain" ) )
	{
		Wampa_CheckDropVictim( self, qfalse );
	}
	else if ( victim->health <= 0 )
	{
		if ( !TIMER_Exists( self, "forceDrop" ) )
		{//MP: SP keeps trying to drop a corpse until there's room; a dead player can't respawn while held, so give up after a while
			TIMER_Set( self, "forceDrop", (TIMER_Done( self, "sniffCorpse" ) ? 0 : TIMER_Get( self, "sniffCorpse" )-level.time) + 5000 );
		}
		if ( TIMER_Done( self, "sniffCorpse" ) )
		{
			if ( !Wampa_CheckDropVictim( self, qfalse )
				&& TIMER_Done( self, "forceDrop" ) )
			{
				Wampa_DropVictim( self );
			}
		}
	}
	else if ( self->useDebounceTime >= level.time )
	{//just sniffing the guy
		if ( self->useDebounceTime <= level.time + 100
			&& self->client->ps.legsAnim != BOTH_HOLD_DROP )
		{//just about done, drop him
			NPC_SetAnim( self, SETANIM_BOTH, BOTH_HOLD_DROP, SETANIM_FLAG_OVERRIDE|SETANIM_FLAG_HOLD );
			TIMER_Set( self, "attacking", self->client->ps.legsTimer+500 );
		}
	}
	else
	{
		if ( !self->useDebounceTime
			&& Wampa_SP_IsHumanClient( victim ) )
		{//first time I pick up a player, just sniff them (NicJK campaign (co-op): SP's "player" - any human player)
			if ( TIMER_Done( self, "attacking" ) )
			{//ready to attack
				NPC_SetAnim( self, SETANIM_BOTH, BOTH_HOLD_SNIFF, SETANIM_FLAG_OVERRIDE|SETANIM_FLAG_HOLD );
				self->useDebounceTime = level.time + self->client->ps.legsTimer + Q_irand( 500, 2000 );
			}
		}
		else
		{
			if ( TIMER_Done( self, "attacking" ) )
			{//ready to attack
				NPC_SetAnim( self, SETANIM_BOTH, BOTH_HOLD_ATTACK, SETANIM_FLAG_OVERRIDE|SETANIM_FLAG_HOLD );
				TIMER_Set( self, "grabAttackDamage", 1400 );
				TIMER_Set( self, "attacking", self->client->ps.legsTimer+Q_irand(3000,10000) );
			}

			if ( self->client->ps.legsAnim == BOTH_HOLD_ATTACK )
			{
				if ( self->client->ps.legsTimer > 0 )
				{
					if ( TIMER_Done2( self, "grabAttackDamage", qtrue ) )
					{
						G_Sound( victim, CHAN_AUTO, G_SoundIndex( "sound/chars/rancor/swipehit.wav" ) );
						G_Damage( victim, self, self, vec3_origin, victim->r.currentOrigin, Q_irand( 25, 40 ), (DAMAGE_NO_KNOCKBACK|DAMAGE_NO_ARMOR), MOD_MELEE );
						if ( victim->inuse && victim->client )
						{
							if ( victim->health <= 0 )
							{//killed them, chance of dismembering
								//FIXME: the limb should just disappear, cuz I ate it
								G_Dismember( victim, self, victim->r.currentOrigin, Q_irand( G2_MODELPART_HEAD, G2_MODELPART_RLEG ), 90, 0, victim->client->ps.torsoAnim, qtrue );
								TIMER_Set( self, "sniffCorpse", Q_irand( 2000, 5000 ) );
							}
							NPC_SetAnim( victim, SETANIM_BOTH, BOTH_HANG_PAIN, SETANIM_FLAG_OVERRIDE|SETANIM_FLAG_HOLD );
						}
					}
				}
				else
				{
					NPC_SetAnim( self, SETANIM_BOTH, BOTH_HOLD_IDLE, SETANIM_FLAG_NORMAL );
				}
			}
			else if ( self->client->ps.legsAnim == BOTH_STAND2TO1
				&& self->client->ps.legsTimer <= 0 )
			{
				NPC_SetAnim( self, SETANIM_BOTH, BOTH_HOLD_IDLE, SETANIM_FLAG_NORMAL );
			}
		}
	}

	if ( self->count && self->activator == victim )
	{//still holding him
		Wampa_SP_HoldVictim( self, victim );
		Wampa_SP_KeepHoldAnim( self );
	}

	NPC_UpdateAngles( qtrue, qtrue );
	return qtrue;
}

/*
-------------------------
NPC_BSWampa_Default
-------------------------
*/
void NPC_BSWampa_Default( void )
{

	NPCS.NPC->client->ps.eFlags2 &= ~EF2_USE_ALT_ANIM;
	if ( level.gametype == GT_SINGLE_PLAYER && Wampa_SP_GrabThink() )
	{// NicJK campaign: SP's grab - reaching for, or holding, a victim
		return;
	}
	//NORMAL ANIMS
	//	stand1 = normal stand
	//	walk1 = normal, non-angry walk
	//	walk2 = injured
	//	run1 = far away run
	//	run2 = close run
	//VICTIM ANIMS
	//	grabswipe = melee1 - sweep out and grab
	//	stand2 attack = attack4 - while holding victim, swipe at him
	//	walk3_drag = walk5 - walk with drag
	//	stand2 = hold victim
	//	stand2to1 = drop victim
	if ( !TIMER_Done( NPCS.NPC, "rageTime" ) )
	{//do nothing but roar first time we see an enemy
		NPC_FaceEnemy( qtrue );
		return;
	}
	if ( NPCS.NPC->enemy )
	{
		if ( level.gametype == GT_SINGLE_PLAYER
			&& NPCS.NPC->enemy->client //enemy is a client
			&& (NPCS.NPC->enemy->client->NPC_class == CLASS_UGNAUGHT || NPCS.NPC->enemy->client->NPC_class == CLASS_JAWA )//enemy is a lowly jawa or ugnaught
			&& NPCS.NPC->enemy->NPC
			&& NPCS.NPC->enemy->enemy != NPCS.NPC//enemy's enemy is not me
			&& (!NPCS.NPC->enemy->enemy || !NPCS.NPC->enemy->enemy->client || NPCS.NPC->enemy->enemy->client->NPC_class!=CLASS_RANCOR) )//enemy's enemy is not a client or is not a rancor (which is scarier than me)
		{// NicJK campaign: SP's - they should be scared of ME and no-one else
			G_SetEnemy( NPCS.NPC->enemy, NPCS.NPC );
		}
		if ( !TIMER_Done(NPCS.NPC,"attacking") )
		{//in middle of attack
			//face enemy
			NPC_FaceEnemy( qtrue );
			//continue attack logic
			enemyDist = Distance( NPCS.NPC->r.currentOrigin, NPCS.NPC->enemy->r.currentOrigin );
			Wampa_Attack( enemyDist, qfalse );
			return;
		}
		else
		{
			if ( TIMER_Done(NPCS.NPC,"angrynoise") )
			{
				G_Sound( NPCS.NPC, CHAN_VOICE, G_SoundIndex( va("sound/chars/wampa/misc/anger%d.wav", Q_irand(1, 2)) ) );

				TIMER_Set( NPCS.NPC, "angrynoise", Q_irand( 5000, 10000 ) );
			}
			//else, if he's in our hand, we eat, else if he's on the ground, we keep attacking his dead body for a while
			if( NPCS.NPC->enemy->client && NPCS.NPC->enemy->client->NPC_class == CLASS_WAMPA )
			{//got mad at another Wampa, look for a valid enemy
				if ( TIMER_Done( NPCS.NPC, "wampaInfight" ) )
				{
					NPC_CheckEnemyExt( qtrue );
				}
			}
			else
			{
				if ( ValidEnemy( NPCS.NPC->enemy ) == qfalse )
				{
					TIMER_Remove( NPCS.NPC, "lookForNewEnemy" );//make them look again right now
					if ( !NPCS.NPC->enemy->inuse || level.time - NPCS.NPC->enemy->s.time > Q_irand( 10000, 15000 ) )
					{//it's been a while since the enemy died, or enemy is completely gone, get bored with him
						NPCS.NPC->enemy = NULL;
						Wampa_Patrol();
						NPC_UpdateAngles( qtrue, qtrue );
						//just lost my enemy
						if ( (NPCS.NPC->spawnflags&2) )
						{//search around me if I don't have an enemy
							NPC_BSSearchStart( NPCS.NPC->waypoint, BS_SEARCH );
							NPCS.NPCInfo->tempBehavior = BS_DEFAULT;
						}
						else if ( (NPCS.NPC->spawnflags&1) )
						{//wander if I don't have an enemy
							NPC_BSSearchStart( NPCS.NPC->waypoint, BS_WANDER );
							NPCS.NPCInfo->tempBehavior = BS_DEFAULT;
						}
						return;
					}
				}
				if ( TIMER_Done( NPCS.NPC, "lookForNewEnemy" ) )
				{
					gentity_t *newEnemy, *sav_enemy = NPCS.NPC->enemy;//FIXME: what about NPC->lastEnemy?
					NPCS.NPC->enemy = NULL;
					newEnemy = NPC_CheckEnemy( NPCS.NPCInfo->confusionTime < level.time, qfalse, qfalse );
					NPCS.NPC->enemy = sav_enemy;
					if ( newEnemy && newEnemy != sav_enemy )
					{//picked up a new enemy!
						NPCS.NPC->lastEnemy = NPCS.NPC->enemy;
						G_SetEnemy( NPCS.NPC, newEnemy );
						if ( level.gametype == GT_SINGLE_PLAYER && NPCS.NPC->enemy != NPCS.NPC->lastEnemy )
						{// NicJK campaign: SP's - clear this so that we only sniff a player the first time we pick them up
							NPCS.NPC->useDebounceTime = 0;
						}
						//hold this one for at least 5-15 seconds
						TIMER_Set( NPCS.NPC, "lookForNewEnemy", Q_irand( 5000, 15000 ) );
					}
					else
					{//look again in 2-5 secs
						TIMER_Set( NPCS.NPC, "lookForNewEnemy", Q_irand( 2000, 5000 ) );
					}
				}
			}
			Wampa_Combat();
			return;
		}
	}
	else
	{
		if ( TIMER_Done(NPCS.NPC,"idlenoise") )
		{
			G_Sound( NPCS.NPC, CHAN_AUTO, G_SoundIndex( "sound/chars/wampa/misc/anger3.wav" ) );

			TIMER_Set( NPCS.NPC, "idlenoise", Q_irand( 2000, 4000 ) );
		}
		if ( (NPCS.NPC->spawnflags&2) )
		{//search around me if I don't have an enemy
			if ( NPCS.NPCInfo->homeWp == WAYPOINT_NONE )
			{//no homewap, initialize the search behavior
				NPC_BSSearchStart( WAYPOINT_NONE, BS_SEARCH );
				NPCS.NPCInfo->tempBehavior = BS_DEFAULT;
			}
			NPCS.ucmd.buttons |= BUTTON_WALKING;
			NPC_BSSearch();//this automatically looks for enemies
		}
		else if ( (NPCS.NPC->spawnflags&1) )
		{//wander if I don't have an enemy
			if ( NPCS.NPCInfo->homeWp == WAYPOINT_NONE )
			{//no homewap, initialize the wander behavior
				NPC_BSSearchStart( WAYPOINT_NONE, BS_WANDER );
				NPCS.NPCInfo->tempBehavior = BS_DEFAULT;
			}
			NPCS.ucmd.buttons |= BUTTON_WALKING;
			NPC_BSWander();
			if ( NPCS.NPCInfo->scriptFlags & SCF_LOOK_FOR_ENEMIES )
			{
				if ( NPC_CheckEnemyExt( qtrue ) == qfalse )
				{
					Wampa_Idle();
				}
				else
				{
					Wampa_CheckRoar( NPCS.NPC );
					TIMER_Set( NPCS.NPC, "lookForNewEnemy", Q_irand( 5000, 15000 ) );
				}
			}
		}
		else
		{
			if ( NPCS.NPCInfo->scriptFlags & SCF_LOOK_FOR_ENEMIES )
			{
				Wampa_Patrol();
			}
			else
			{
				Wampa_Idle();
			}
		}
	}

	NPC_UpdateAngles( qtrue, qtrue );
}
