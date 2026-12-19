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

// These define the working combat range for these suckers
#define MIN_DISTANCE		54
#define MIN_DISTANCE_SQR	( MIN_DISTANCE * MIN_DISTANCE )

#define MAX_DISTANCE		128
#define MAX_DISTANCE_SQR	( MAX_DISTANCE * MAX_DISTANCE )

#define LSTATE_CLEAR		0
#define LSTATE_WAITING		1
#define LSTATE_FLEE			2	// NicJK campaign: SP's
#define LSTATE_BERZERK		3	// NicJK campaign: SP's

#define HOWLER_RETREAT_DIST	300.0f	// NicJK campaign: SP's
#define HOWLER_PANIC_HEALTH	10		// NicJK campaign: SP's

extern qboolean PM_InKnockDown( playerState_t *ps );
extern void G_GetBoltPosition( gentity_t *self, int boltIndex, vec3_t pos, int modelIndex );
extern void G_Knockdown( gentity_t *victim );
extern void G_SoundOnEnt( gentity_t *ent, int channel, const char *soundPath );

/*
-------------------------
NPC_Howler_Precache
-------------------------
*/
void NPC_Howler_Precache( void )
{
	int i;

	if ( level.gametype != GT_SINGLE_PLAYER )
	{//MP's howler has no sounds or effects of its own
		return;
	}
	// NicJK campaign: SP's howl effect and voice
	G_EffectIndex( "howler/sonic" );
	G_SoundIndex( "sound/chars/howler/howl.mp3" );
	for ( i = 1; i < 3; i++ )
	{
		G_SoundIndex( va( "sound/chars/howler/idle_hiss%d.mp3", i ) );
	}
	for ( i = 1; i < 6; i++ )
	{
		G_SoundIndex( va( "sound/chars/howler/howl_talk%d.mp3", i ) );
		G_SoundIndex( va( "sound/chars/howler/howl_yell%d.mp3", i ) );
	}
}

// NicJK campaign: SP's Howler_ClearTimers (SP's NPC_SetMiscDefaultData calls it when a howler spawns)
void Howler_ClearTimers( gentity_t *self )
{
	//clear all my timers
	TIMER_Set( self, "flee", -level.time );
	TIMER_Set( self, "retreating", -level.time );
	TIMER_Set( self, "standing", -level.time );
	TIMER_Set( self, "walking", -level.time );
	TIMER_Set( self, "running", -level.time );
	TIMER_Set( self, "aggressionDecay", -level.time );
	TIMER_Set( self, "speaking", -level.time );
}


/*
=========================================================================================
MP's howler (every gametype but the campaign)
=========================================================================================
*/

/*
-------------------------
Howler_Idle
-------------------------
*/
void Howler_Idle( void ) {
}


/*
-------------------------
Howler_Patrol
-------------------------
*/
void Howler_Patrol( void )
{
	vec3_t dif;

	NPCS.NPCInfo->localState = LSTATE_CLEAR;

	//If we have somewhere to go, then do that
	if ( UpdateGoal() )
	{
		NPCS.ucmd.buttons &= ~BUTTON_WALKING;
		NPC_MoveToGoal( qtrue );
	}
	else
	{
		if ( TIMER_Done( NPCS.NPC, "patrolTime" ))
		{
			TIMER_Set( NPCS.NPC, "patrolTime", Q_flrand(-1.0f, 1.0f) * 5000 + 5000 );
		}
	}

	//rwwFIXMEFIXME: Care about all clients, not just client 0
	//OJK: clientnum 0
	VectorSubtract( g_entities[0].r.currentOrigin, NPCS.NPC->r.currentOrigin, dif );

	if ( VectorLengthSquared( dif ) < 256 * 256 )
	{
		G_SetEnemy( NPCS.NPC, &g_entities[0] );
	}

	if ( NPC_CheckEnemyExt( qtrue ) == qfalse )
	{
		Howler_Idle();
		return;
	}
}

/*
-------------------------
Howler_Move
-------------------------
*/
void Howler_Move( qboolean visible )
{
	if ( NPCS.NPCInfo->localState != LSTATE_WAITING )
	{
		NPCS.NPCInfo->goalEntity = NPCS.NPC->enemy;
		NPC_MoveToGoal( qtrue );
		NPCS.NPCInfo->goalRadius = MAX_DISTANCE;	// just get us within combat range
	}
}

//---------------------------------------------------------
void Howler_TryDamage( gentity_t *enemy, int damage )
{
	vec3_t	end, dir;
	trace_t	tr;

	if ( !enemy )
	{
		return;
	}

	AngleVectors( NPCS.NPC->client->ps.viewangles, dir, NULL, NULL );
	VectorMA( NPCS.NPC->r.currentOrigin, MIN_DISTANCE, dir, end );

	// Should probably trace from the mouth, but, ah well.
	trap->Trace( &tr, NPCS.NPC->r.currentOrigin, vec3_origin, vec3_origin, end, NPCS.NPC->s.number, MASK_SHOT, qfalse, 0, 0 );

	if ( tr.entityNum != ENTITYNUM_WORLD )
	{
		G_Damage( &g_entities[tr.entityNum], NPCS.NPC, NPCS.NPC, dir, tr.endpos, damage, DAMAGE_NO_KNOCKBACK, MOD_MELEE );
	}
}

//------------------------------
void Howler_Attack( void )
{
	if ( !TIMER_Exists( NPCS.NPC, "attacking" ))
	{
		// Going to do ATTACK1
		TIMER_Set( NPCS.NPC, "attacking", 1700 + Q_flrand(0.0f, 1.0f) * 200 );
		NPC_SetAnim( NPCS.NPC, SETANIM_BOTH, BOTH_ATTACK1, SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD );

		TIMER_Set( NPCS.NPC, "attack_dmg", 200 ); // level two damage
	}

	// Need to do delayed damage since the attack animations encapsulate multiple mini-attacks
	if ( TIMER_Done2( NPCS.NPC, "attack_dmg", qtrue ))
	{
		Howler_TryDamage( NPCS.NPC->enemy, 5 );
	}

	// Just using this to remove the attacking flag at the right time
	TIMER_Done2( NPCS.NPC, "attacking", qtrue );
}

//----------------------------------
void Howler_Combat( void )
{
	float distance;
	qboolean advance;

	// If we cannot see our target or we have somewhere to go, then do that
	if ( !NPC_ClearLOS4( NPCS.NPC->enemy ) || UpdateGoal( ))
	{
		NPCS.NPCInfo->combatMove = qtrue;
		NPCS.NPCInfo->goalEntity = NPCS.NPC->enemy;
		NPCS.NPCInfo->goalRadius = MAX_DISTANCE;	// just get us within combat range

		NPC_MoveToGoal( qtrue );
		return;
	}

	// Sometimes I have problems with facing the enemy I'm attacking, so force the issue so I don't look dumb
	NPC_FaceEnemy( qtrue );

	distance	= DistanceHorizontalSquared( NPCS.NPC->r.currentOrigin, NPCS.NPC->enemy->r.currentOrigin );
	advance = (qboolean)( distance > MIN_DISTANCE_SQR ? qtrue : qfalse  );

	if (( advance || NPCS.NPCInfo->localState == LSTATE_WAITING ) && TIMER_Done( NPCS.NPC, "attacking" )) // waiting monsters can't attack
	{
		if ( TIMER_Done2( NPCS.NPC, "takingPain", qtrue ))
		{
			NPCS.NPCInfo->localState = LSTATE_CLEAR;
		}
		else
		{
			Howler_Move( qtrue );
		}
	}
	else
	{
		Howler_Attack();
	}
}


/*
=========================================================================================
NicJK campaign: SP's howler (AI_Howler.cpp) - howls (sonic pain, screen shake), tongue lashes,
claw lunges, jumps after its goal when it can't path there, backs off when hurt, goes berzerk
or flees when nearly dead, walks/runs/stands on timers and chatters. Campaign (GT_SINGLE_PLAYER) only.
=========================================================================================
*/

static void Howler_SP_Attack( float enemyDist, qboolean howl );

// NicJK campaign: SP checks "player" (entity 0); in co-op any human player counts
static qboolean Howler_SP_IsHumanClient( gentity_t *ent )
{
	return (qboolean)( ent && ent->inuse && ent->client && ent->s.number < MAX_CLIENTS && !ent->NPC );
}

static qboolean Howler_SP_InKnockDown( gentity_t *ent )
{
	if ( !ent || !ent->client )
	{
		return qfalse;
	}
	// MP knockdowns start as a hand-extend before the knockdown anim plays
	return (qboolean)( PM_InKnockDown( &ent->client->ps ) || ent->client->ps.forceHandExtend == HANDEXTEND_KNOCKDOWN );
}

// SP keeps genericBolt1/2 (tongue base/tip) and handLBolt on the gentity; MP has no such fields, so look them up
// (G2API_AddBolt returns the existing bolt once it has been added)
static int Howler_SP_Bolt( const char *boltName )
{
	if ( !NPCS.NPC->ghoul2 )
	{
		return -1;
	}
	return trap->G2API_AddBolt( NPCS.NPC->ghoul2, 0, boltName );
}

static void Howler_SP_BoltOrg( int boltIndex, vec3_t org )
{
	if ( boltIndex >= 0 )
	{
		G_GetBoltPosition( NPCS.NPC, boltIndex, org, 0 );
	}
	else
	{
		VectorCopy( NPCS.NPC->r.currentOrigin, org );
	}
}

// SP's NAV_DirSafe (not in MP): can I move a little that way without hitting something or going over a ledge?
static qboolean Howler_SP_DirSafe( vec3_t dir, float dist )
{
	vec3_t	end, down;
	trace_t	tr;

	VectorMA( NPCS.NPC->r.currentOrigin, dist, dir, end );
	trap->Trace( &tr, NPCS.NPC->r.currentOrigin, NPCS.NPC->r.mins, NPCS.NPC->r.maxs, end, NPCS.NPC->s.number, NPCS.NPC->clipmask|CONTENTS_BOTCLIP, qfalse, 0, 0 );
	if ( tr.allsolid || tr.startsolid || tr.fraction < 1.0f )
	{
		return qfalse;
	}
	VectorCopy( tr.endpos, down );
	down[2] -= 64.0f;
	trap->Trace( &tr, end, NPCS.NPC->r.mins, NPCS.NPC->r.maxs, down, NPCS.NPC->s.number, NPCS.NPC->clipmask|CONTENTS_BOTCLIP, qfalse, 0, 0 );
	if ( tr.allsolid || tr.startsolid || tr.fraction >= 1.0f )
	{//ledge
		return qfalse;
	}
	return qtrue;
}

// SP's NPC_TryJump (not in MP): a ballistic hop at the goal when we can't path there
static qboolean Howler_SP_TryJump( gentity_t *goal, float maxXYDist, float maxZDiff )
{
	vec3_t	dest, delta, apex;
	trace_t	tr;
	float	xyDist, dz, gravity, apexHeight, vz, tUp, tDown, xySpeed;

	if ( !goal
		|| NPCS.NPC->client->ps.groundEntityNum == ENTITYNUM_NONE
		|| (NPCS.NPCInfo->scriptFlags&SCF_NO_ACROBATICS)//MP has no SCF_NAV_CAN_JUMP (SP gives it to every howler)
		|| !TIMER_Done( NPCS.NPC, "jumpChaseDebounce" ) )
	{
		return qfalse;
	}

	VectorCopy( goal->r.currentOrigin, dest );
	VectorSubtract( dest, NPCS.NPC->r.currentOrigin, delta );
	dz = delta[2];
	delta[2] = 0;
	xyDist = VectorNormalize( delta );
	if ( xyDist < 32.0f || xyDist > maxXYDist || dz < maxZDiff || dz > 128.0f )
	{
		return qfalse;
	}

	gravity = (NPCS.NPC->client->ps.gravity > 0) ? (float)NPCS.NPC->client->ps.gravity : 800.0f;
	apexHeight = ((dz > 0) ? dz : 0) + 32.0f + xyDist*0.125f;
	vz = (float)sqrt( 2.0f*gravity*apexHeight );
	tUp = vz/gravity;
	tDown = (float)sqrt( 2.0f*(apexHeight-dz)/gravity );
	xySpeed = xyDist/(tUp+tDown);

	//check the arc (roughly): up to the apex, then down to the goal
	VectorMA( NPCS.NPC->r.currentOrigin, xyDist*(tUp/(tUp+tDown)), delta, apex );
	apex[2] = NPCS.NPC->r.currentOrigin[2] + apexHeight;
	trap->Trace( &tr, NPCS.NPC->r.currentOrigin, NPCS.NPC->r.mins, NPCS.NPC->r.maxs, apex, NPCS.NPC->s.number, NPCS.NPC->clipmask, qfalse, 0, 0 );
	if ( tr.allsolid || tr.startsolid || tr.fraction < 1.0f )
	{
		return qfalse;
	}
	dest[2] += 8.0f;
	trap->Trace( &tr, apex, NPCS.NPC->r.mins, NPCS.NPC->r.maxs, dest, NPCS.NPC->s.number, NPCS.NPC->clipmask, qfalse, 0, 0 );
	if ( tr.allsolid || tr.startsolid || (tr.fraction < 1.0f && tr.entityNum != goal->s.number) )
	{
		return qfalse;
	}

	VectorScale( delta, xySpeed, NPCS.NPC->client->ps.velocity );
	NPCS.NPC->client->ps.velocity[2] = vz;
	NPCS.NPC->client->ps.groundEntityNum = ENTITYNUM_NONE;
	//SP's NPC_JumpAnimation: howlers never flip
	NPC_SetAnim( NPCS.NPC, SETANIM_BOTH, BOTH_JUMP1, SETANIM_FLAG_OVERRIDE|SETANIM_FLAG_HOLD );
	TIMER_Set( NPCS.NPC, "jumpChaseDebounce", Q_irand( 2000, 4000 ) );
	return qtrue;
}

// SP's NPC_BSFlee for the howler: MP's NPC_BSFlee can make the NPC surrender and drop its weapon, so just run
// directly away from the enemy (trying a few angles) and report whether we could
static qboolean Howler_SP_Flee( void )
{
	vec3_t	away, dir, angs;
	int		i;
	static const float tryYaw[5] = { 0, 45, -45, 90, -90 };

	if ( !NPCS.NPC->enemy || NPCS.NPC->client->ps.groundEntityNum == ENTITYNUM_NONE )
	{
		return qfalse;
	}
	VectorSubtract( NPCS.NPC->r.currentOrigin, NPCS.NPC->enemy->r.currentOrigin, away );
	away[2] = 0;
	if ( VectorNormalize( away ) <= 0 )
	{
		return qfalse;
	}
	vectoangles( away, angs );
	for ( i = 0; i < 5; i++ )
	{
		vec3_t tryAngs;
		VectorSet( tryAngs, 0, AngleNormalize360( angs[YAW] + tryYaw[i] ), 0 );
		AngleVectors( tryAngs, dir, NULL, NULL );
		if ( Howler_SP_DirSafe( dir, 64.0f ) )
		{
			NPCS.NPCInfo->desiredYaw = NPCS.NPCInfo->lockedDesiredYaw = tryAngs[YAW];
			NPCS.ucmd.forwardmove = 127;
			NPCS.ucmd.rightmove = 0;
			NPCS.ucmd.buttons &= ~BUTTON_WALKING;
			NPCS.NPC->client->ps.speed = NPCS.NPCInfo->stats.runSpeed;
			NPC_UpdateAngles( qfalse, qtrue );
			return qtrue;
		}
	}
	return qfalse;
}

/* SP's NPC_Howler_Move */
static qboolean Howler_SP_MoveToGoal( int randomJumpChance )
{
	if ( !TIMER_Done( NPCS.NPC, "standing" ) )
	{//standing around
		return qfalse;
	}
	if ( NPCS.NPC->client->ps.groundEntityNum == ENTITYNUM_NONE )
	{//in air, don't do anything
		return qfalse;
	}
	if ( (!NPCS.NPC->enemy&&TIMER_Done( NPCS.NPC, "running" )) || !TIMER_Done( NPCS.NPC, "walking" ) )
	{
		NPCS.ucmd.buttons |= BUTTON_WALKING;
	}
	if ( (!randomJumpChance||Q_irand( 0, randomJumpChance ))
		&& NPC_MoveToGoal( qtrue ) )
	{
		if ( VectorCompare( NPCS.NPC->client->ps.moveDir, vec3_origin )
			|| !NPCS.NPC->client->ps.speed )
		{//uh.... wtf?  Got there?
			if ( NPCS.NPCInfo->goalEntity )
			{
				NPC_FaceEntity( NPCS.NPCInfo->goalEntity, qfalse );
			}
			else
			{
				NPC_UpdateAngles( qfalse, qtrue );
			}
			return qtrue;
		}
		//TEMP: don't want to strafe
		VectorClear( NPCS.NPC->client->ps.moveDir );
		NPCS.ucmd.rightmove = 0;
		//if backing up, go slow...
		if ( NPCS.ucmd.forwardmove < 0 )
		{
			NPCS.ucmd.buttons |= BUTTON_WALKING;
			NPCS.NPC->client->ps.speed = NPCS.NPCInfo->stats.walkSpeed;
		}
		else
		{
			if ( (NPCS.ucmd.buttons&BUTTON_WALKING) )
			{
				NPCS.NPC->client->ps.speed = NPCS.NPCInfo->stats.walkSpeed;
			}
			else
			{
				NPCS.NPC->client->ps.speed = NPCS.NPCInfo->stats.runSpeed;
			}
		}
		NPCS.NPCInfo->lockedDesiredYaw = NPCS.NPCInfo->desiredYaw = NPCS.NPCInfo->lastPathAngles[YAW];
		NPC_UpdateAngles( qfalse, qtrue );
	}
	else if ( NPCS.NPCInfo->goalEntity )
	{//couldn't get where we wanted to go, try to jump there
		NPC_FaceEntity( NPCS.NPCInfo->goalEntity, qfalse );
		Howler_SP_TryJump( NPCS.NPCInfo->goalEntity, 400.0f, -256.0f );
	}
	return qtrue;
}

/* SP's Howler_Idle */
static void Howler_SP_Idle( void )
{
}

/* SP's Howler_Patrol */
static void Howler_SP_Patrol( void )
{
	gentity_t	*closest = NULL;
	float		closestDistSq = 256.0f*256.0f;
	int			i;

	NPCS.NPCInfo->localState = LSTATE_CLEAR;

	//If we have somewhere to go, then do that
	if ( UpdateGoal() )
	{
		Howler_SP_MoveToGoal( 100 );
	}

	// NicJK campaign (co-op): SP takes the player (entity 0) as its enemy if within 256 - take the nearest human player
	for ( i = 0; i < level.maxclients; i++ )
	{
		gentity_t	*ent = &g_entities[i];
		float		distSq;

		if ( !Howler_SP_IsHumanClient( ent )
			|| ent->client->pers.connected != CON_CONNECTED
			|| ent->client->sess.sessionTeam == TEAM_SPECTATOR
			|| ent->health <= 0
			|| (ent->flags&FL_NOTARGET) )
		{
			continue;
		}
		distSq = DistanceSquared( ent->r.currentOrigin, NPCS.NPC->r.currentOrigin );
		if ( distSq < closestDistSq )
		{
			closestDistSq = distSq;
			closest = ent;
		}
	}
	if ( closest )
	{
		G_SetEnemy( NPCS.NPC, closest );
	}

	if ( NPC_CheckEnemyExt( qtrue ) == qfalse )
	{
		Howler_SP_Idle();
		return;
	}

	Howler_SP_Attack( 0.0f, qtrue );
}

/* SP's Howler_Move */
static qboolean Howler_SP_Move( qboolean visible )
{
	if ( NPCS.NPCInfo->localState != LSTATE_WAITING )
	{
		NPCS.NPCInfo->goalEntity = NPCS.NPC->enemy;
		NPCS.NPCInfo->goalRadius = MAX_DISTANCE;	// just get us within combat range
		return Howler_SP_MoveToGoal( 30 );
	}
	return qfalse;
}

/* SP's Howler_TryDamage */
static void Howler_SP_TryDamage( int damage, qboolean tongue, qboolean knockdown )
{
	vec3_t	start, end, dir;
	trace_t	tr;

	if ( tongue )
	{
		float dist;
		Howler_SP_BoltOrg( Howler_SP_Bolt( "Tongue01" ), start );// tongue base
		Howler_SP_BoltOrg( Howler_SP_Bolt( "Tongue08" ), end );// tongue tip
		VectorSubtract( end, start, dir );
		dist = VectorNormalize( dir );
		VectorMA( start, dist+16, dir, end );
	}
	else
	{
		vec3_t yawAngs;
		VectorCopy( NPCS.NPC->r.currentOrigin, start );
		VectorSet( yawAngs, 0, NPCS.NPC->client->ps.viewangles[YAW], 0 );
		AngleVectors( yawAngs, dir, NULL, NULL );
		VectorMA( start, MIN_DISTANCE*2, dir, end );
	}

	// Should probably trace from the mouth, but, ah well.
	trap->Trace( &tr, start, vec3_origin, vec3_origin, end, NPCS.NPC->s.number, MASK_SHOT, qfalse, 0, 0 );

	if ( tr.entityNum < ENTITYNUM_WORLD )
	{//hit *something*
		gentity_t *victim = &g_entities[tr.entityNum];
		if ( !victim->client
			|| victim->client->NPC_class != CLASS_HOWLER )
		{//not another howler

			if ( knockdown && victim->client )
			{//only do damage if victim isn't knocked down.  If he isn't, knock him down
				if ( Howler_SP_InKnockDown( victim ) )
				{
					return;
				}
			}
			//FIXME: some sort of damage effect (claws and tongue are cutting you... blood?)
			G_Damage( victim, NPCS.NPC, NPCS.NPC, dir, tr.endpos, damage, DAMAGE_NO_KNOCKBACK, MOD_MELEE );
			if ( knockdown && victim->health > 0 )
			{//victim still alive
				G_Knockdown( victim );
			}
		}
	}
}

/* SP's Howler_Howl */
static void Howler_SP_Howl( void )
{
	int			radiusEntNums[128];
	int			numEnts;
	const float	radius = (NPCS.NPC->spawnflags&1)?256:128;
	const float	halfRadSquared = ((radius/2)*(radius/2));
	const float	radiusSquared = (radius*radius);
	float		distSq;
	int			i;
	vec3_t		boltOrg, mins, maxs, tongueOrg;

	AddSoundEvent( NPCS.NPC, NPCS.NPC->r.currentOrigin, 512, AEL_DANGER, qfalse );

	//SP's NPC_GetEntsNearBolt on handLBolt
	Howler_SP_BoltOrg( Howler_SP_Bolt( "*l_hand" ), boltOrg );
	for ( i = 0; i < 3; i++ )
	{
		mins[i] = boltOrg[i] - radius;
		maxs[i] = boltOrg[i] + radius;
	}
	numEnts = trap->EntitiesInBox( mins, maxs, radiusEntNums, 128 );

	for ( i = 0; i < numEnts; i++ )
	{
		gentity_t *radiusEnt = &g_entities[radiusEntNums[i]];

		if ( !radiusEnt->inuse )
		{
			continue;
		}

		if ( radiusEnt == NPCS.NPC )
		{//Skip the howler ent
			continue;
		}

		if ( radiusEnt->client == NULL )
		{//must be a client
			continue;
		}

		if ( radiusEnt->client->NPC_class == CLASS_HOWLER )
		{//other howlers immune
			continue;
		}

		distSq = DistanceSquared( radiusEnt->r.currentOrigin, boltOrg );
		if ( distSq <= radiusSquared )
		{
			if ( distSq < halfRadSquared )
			{//close enough to do damage, too
				if ( Q_irand( 0, g_npcspskill.integer ) )
				{//does no damage on easy, does 1 point every other frame on medium, more often on hard
					G_Damage( radiusEnt, NPCS.NPC, NPCS.NPC, vec3_origin, NPCS.NPC->r.currentOrigin, 1, DAMAGE_NO_KNOCKBACK, MOD_MELEE );
				}
			}
			if ( radiusEnt->health > 0
				&& radiusEnt->client
				&& radiusEnt->client->NPC_class != CLASS_RANCOR
				&& radiusEnt->client->NPC_class != CLASS_ATST
				&& !Howler_SP_InKnockDown( radiusEnt ) )
			{
				if ( BG_HasAnimation( radiusEnt->localAnimIndex, BOTH_SONICPAIN_START ) )
				{
					if ( radiusEnt->client->ps.torsoAnim != BOTH_SONICPAIN_START
						&& radiusEnt->client->ps.torsoAnim != BOTH_SONICPAIN_HOLD )
					{
						NPC_SetAnim( radiusEnt, SETANIM_LEGS, BOTH_SONICPAIN_START, SETANIM_FLAG_NORMAL );
						NPC_SetAnim( radiusEnt, SETANIM_TORSO, BOTH_SONICPAIN_START, SETANIM_FLAG_OVERRIDE|SETANIM_FLAG_HOLD );
						radiusEnt->client->ps.torsoTimer += 100;
						radiusEnt->client->ps.weaponTime = radiusEnt->client->ps.torsoTimer;
					}
					else if ( radiusEnt->client->ps.torsoTimer <= 100 )
					{//at the end of the sonic pain start or hold anim
						NPC_SetAnim( radiusEnt, SETANIM_LEGS, BOTH_SONICPAIN_HOLD, SETANIM_FLAG_NORMAL );
						NPC_SetAnim( radiusEnt, SETANIM_TORSO, BOTH_SONICPAIN_HOLD, SETANIM_FLAG_OVERRIDE|SETANIM_FLAG_HOLD );
						radiusEnt->client->ps.torsoTimer += 100;
						radiusEnt->client->ps.weaponTime = radiusEnt->client->ps.torsoTimer;
					}
				}
			}
		}
	}

	// NicJK campaign (co-op): SP shakes the player's camera within 256 of the tongue - shake every human player in range
	// (one temp entity each, at most every 150ms; SP re-shakes every frame for 200ms)
	if ( TIMER_Done( NPCS.NPC, "howlShake" ) )
	{
		TIMER_Set( NPCS.NPC, "howlShake", 150 );
		Howler_SP_BoltOrg( Howler_SP_Bolt( "Tongue01" ), tongueOrg );
		for ( i = 0; i < level.maxclients; i++ )
		{
			gentity_t	*ent = &g_entities[i];
			float		playerDist;

			if ( !Howler_SP_IsHumanClient( ent ) || ent->client->pers.connected != CON_CONNECTED )
			{
				continue;
			}
			playerDist = Distance( ent->r.currentOrigin, tongueOrg );
			if ( playerDist < 256.0f )
			{
				G_ScreenShake( tongueOrg, ent, 1.0f*playerDist/128.0f, 200, qfalse );
			}
		}
	}
}

/* SP's Howler_Attack */
static void Howler_SP_Attack( float enemyDist, qboolean howl )
{
	int dmg = (NPCS.NPCInfo->localState==LSTATE_BERZERK)?5:2;
	int animLength, animElapsed;

	if ( !TIMER_Exists( NPCS.NPC, "attacking" ))
	{
		int attackAnim = BOTH_GESTURE1;
		// Going to do an attack
		if ( NPCS.NPC->enemy && NPCS.NPC->enemy->client && Howler_SP_InKnockDown( NPCS.NPC->enemy )
			&& enemyDist <= MIN_DISTANCE )
		{
			attackAnim = BOTH_ATTACK2;
		}
		else if ( !Q_irand( 0, 4 ) || howl )
		{//howl attack
		}
		else if ( enemyDist > MIN_DISTANCE && Q_irand( 0, 1 ) )
		{//lunge attack
			//jump foward
			vec3_t	fwd, yawAng;
			VectorSet( yawAng, 0, NPCS.NPC->client->ps.viewangles[YAW], 0 );
			AngleVectors( yawAng, fwd, NULL, NULL );
			VectorScale( fwd, (enemyDist*3.0f), NPCS.NPC->client->ps.velocity );
			NPCS.NPC->client->ps.velocity[2] = 200;
			NPCS.NPC->client->ps.groundEntityNum = ENTITYNUM_NONE;

			attackAnim = BOTH_ATTACK1;
		}
		else
		{//tongue attack
			attackAnim = BOTH_ATTACK2;
		}

		NPC_SetAnim( NPCS.NPC, SETANIM_BOTH, attackAnim, SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD | SETANIM_FLAG_RESTART );
		if ( NPCS.NPCInfo->localState == LSTATE_BERZERK )
		{//attack again right away
			TIMER_Set( NPCS.NPC, "attacking", NPCS.NPC->client->ps.legsTimer );
		}
		else
		{
			TIMER_Set( NPCS.NPC, "attacking", NPCS.NPC->client->ps.legsTimer + Q_irand( 0, 1500 ) );//FIXME: base on skill
			TIMER_Set( NPCS.NPC, "standing", -level.time );
			TIMER_Set( NPCS.NPC, "walking", -level.time );
			TIMER_Set( NPCS.NPC, "running", NPCS.NPC->client->ps.legsTimer + 5000 );
		}
	}

	// Need to do delayed damage since the attack animations encapsulate multiple mini-attacks
	animLength = BG_AnimLength( NPCS.NPC->localAnimIndex, (animNumber_t)NPCS.NPC->client->ps.legsAnim );
	animElapsed = animLength - NPCS.NPC->client->ps.legsTimer;
	switch ( NPCS.NPC->client->ps.legsAnim )
	{
	case BOTH_ATTACK1:
	case BOTH_MELEE1:
		if ( NPCS.NPC->client->ps.legsTimer > 650//more than 13 frames left
			&& animElapsed >= 800 )//at least 16 frames into anim
		{
			Howler_SP_TryDamage( dmg, qfalse, qfalse );
		}
		break;
	case BOTH_ATTACK2:
	case BOTH_MELEE2:
		if ( NPCS.NPC->client->ps.legsTimer > 350//more than 7 frames left
			&& animElapsed >= 550 )//at least 11 frames into anim
		{
			Howler_SP_TryDamage( dmg, qtrue, qfalse );
		}
		break;
	case BOTH_GESTURE1:
		{
			if ( NPCS.NPC->client->ps.legsTimer > 1800//more than 36 frames left
				&& animElapsed >= 950 )//at least 19 frames into anim
			{
				Howler_SP_Howl();
				if ( !NPCS.NPC->count )
				{
					// SP bolts the sonic effect to the tongue base for 4750ms; MP's game module can only start an
					// effect at a point, so play it once at the tongue base, facing where the howler looks
					vec3_t fxOrg, fxAngs;
					Howler_SP_BoltOrg( Howler_SP_Bolt( "Tongue01" ), fxOrg );
					VectorSet( fxAngs, NPCS.NPC->client->ps.viewangles[PITCH], NPCS.NPC->client->ps.viewangles[YAW], 0 );
					G_PlayEffectID( G_EffectIndex( "howler/sonic" ), fxOrg, fxAngs );
					G_SoundOnEnt( NPCS.NPC, CHAN_VOICE, "sound/chars/howler/howl.mp3" );
					NPCS.NPC->count = 1;
				}
			}
		}
		break;
	default:
		//anims seem to get reset after a load, so just stop attacking and it will restart as needed.
		TIMER_Remove( NPCS.NPC, "attacking" );
		break;
	}

	// Just using this to remove the attacking flag at the right time
	TIMER_Done2( NPCS.NPC, "attacking", qtrue );
}

/* SP's Howler_Combat */
static void Howler_SP_Combat( void )
{
	qboolean	faced = qfalse;
	float		distance;
	qboolean	advance = qfalse;

	if ( NPCS.NPC->client->ps.groundEntityNum == ENTITYNUM_NONE )
	{//not on the ground
		if ( NPCS.NPC->client->ps.legsAnim == BOTH_JUMP1
			|| NPCS.NPC->client->ps.legsAnim == BOTH_INAIR1 )
		{//flying through the air with the greatest of ease, etc
			Howler_SP_TryDamage( 10, qfalse, qfalse );
		}
	}
	else
	{//not in air, see if we should attack or advance
		// If we cannot see our target or we have somewhere to go, then do that
		if ( !NPC_ClearLOS4( NPCS.NPC->enemy ) )//|| UpdateGoal( ))
		{
			NPCS.NPCInfo->goalEntity = NPCS.NPC->enemy;
			NPCS.NPCInfo->goalRadius = MAX_DISTANCE;	// just get us within combat range

			if ( NPCS.NPCInfo->localState == LSTATE_BERZERK )
			{
				Howler_SP_MoveToGoal( 3 );
			}
			else
			{
				Howler_SP_MoveToGoal( 10 );
			}
			NPC_UpdateAngles( qfalse, qtrue );
			return;
		}

		distance = DistanceHorizontal( NPCS.NPC->r.currentOrigin, NPCS.NPC->enemy->r.currentOrigin );

		if ( NPCS.NPC->enemy && NPCS.NPC->enemy->client && Howler_SP_InKnockDown( NPCS.NPC->enemy ) )
		{//get really close to knocked down enemies
			advance = (qboolean)( distance > MIN_DISTANCE ? qtrue : qfalse  );
		}
		else
		{
			advance = (qboolean)( distance > MAX_DISTANCE ? qtrue : qfalse  );//MIN_DISTANCE
		}

		if (( advance || NPCS.NPCInfo->localState == LSTATE_WAITING ) && TIMER_Done( NPCS.NPC, "attacking" )) // waiting monsters can't attack
		{
			if ( TIMER_Done2( NPCS.NPC, "takingPain", qtrue ))
			{
				NPCS.NPCInfo->localState = LSTATE_CLEAR;
			}
			else if ( TIMER_Done( NPCS.NPC, "standing" ) )
			{
				faced = Howler_SP_Move( qtrue );
			}
		}
		else
		{
			Howler_SP_Attack( distance, qfalse );
		}
	}

	if ( !faced )
	{
		if ( TIMER_Done( NPCS.NPC, "attacking" ) )// not attacking
		{//not standing around
			// Sometimes I have problems with facing the enemy I'm attacking, so force the issue so I don't look dumb
			NPC_FaceEnemy( qtrue );
		}
		else
		{
			NPC_UpdateAngles( qfalse, qtrue );
		}
	}
}

/* SP's NPC_Howler_Pain */
static void Howler_SP_Pain( gentity_t *self, gentity_t *attacker, int damage )
{
	if ( !self || !self->NPC || !self->client )
	{
		return;
	}

	if ( self->NPC->localState != LSTATE_BERZERK )//damage >= 10 )
	{
		self->NPC->stats.aggression += damage;
		self->NPC->localState = LSTATE_WAITING;

		TIMER_Remove( self, "attacking" );

		VectorCopy( self->NPC->lastPathAngles, self->s.angles );

		//(SP stops its bolted sonic effect here - MP's is a one-shot effect at a point)

		NPC_SetAnim( self, SETANIM_BOTH, BOTH_PAIN1, SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD );
		TIMER_Set( self, "takingPain", self->client->ps.legsTimer );//2900 );

		if ( self->health > HOWLER_PANIC_HEALTH )
		{//still have some health left
			int maxHealth = self->client->ps.stats[STAT_MAX_HEALTH];
			if ( maxHealth <= 0 )
			{
				maxHealth = self->health;
			}
			if ( Q_irand( 0, maxHealth ) > self->health )//FIXME: or check damage?
			{//back off!
				TIMER_Set( self, "standing", -level.time );
				TIMER_Set( self, "running", -level.time );
				TIMER_Set( self, "walking", -level.time );
				TIMER_Set( self, "retreating", Q_irand( 1000, 5000 ) );
			}
			else
			{//go after him!
				TIMER_Set( self, "standing", -level.time );
				TIMER_Set( self, "running", self->client->ps.legsTimer+Q_irand(3000,6000) );
				TIMER_Set( self, "walking", -level.time );
				TIMER_Set( self, "retreating", -level.time );
			}
		}
		else if ( self->NPC )
		{//panic!
			if ( Q_irand( 0, 1 ) )
			{//berzerk
				self->NPC->localState = LSTATE_BERZERK;
			}
			else
			{//flee
				self->NPC->localState = LSTATE_FLEE;
				TIMER_Set( self, "flee", Q_irand( 10000, 30000 ) );
			}
		}
	}
}

/* SP's NPC_BSHowler_Default */
static void NPC_BSHowler_SP_Default( void )
{
	if ( !TIMER_Exists( NPCS.NPC, "howlerSPInit" ) )
	{//SP's NPC_SetMiscDefaultData for howlers (MP's spawn code doesn't do it)
		TIMER_Set( NPCS.NPC, "howlerSPInit", Q3_INFINITE );
		NPCS.NPCInfo->scriptFlags |= SCF_NO_FALLTODEATH;	// (SP also sets SCF_NAV_CAN_JUMP - MP has none; Howler_SP_TryJump always may jump)
		NPCS.NPC->flags |= FL_NO_IMPACT_DMG;
	}

	if ( NPCS.NPC->client->ps.legsAnim != BOTH_GESTURE1 )
	{
		NPCS.NPC->count = 0;
	}
	//FIXME: if in jump, do damage in front and maybe knock them down?
	if ( !TIMER_Done( NPCS.NPC, "attacking" ) )
	{
		if ( NPCS.NPC->enemy )
		{
			Howler_SP_Attack( Distance( NPCS.NPC->enemy->r.currentOrigin, NPCS.NPC->r.currentOrigin ), qfalse );
		}
		else
		{
			Howler_SP_Attack( 0.0f, qfalse );
		}
		NPC_UpdateAngles( qfalse, qtrue );
		return;
	}

	if ( NPCS.NPC->enemy )
	{
		if ( NPCS.NPCInfo->stats.aggression > 0 )
		{
			if ( TIMER_Done( NPCS.NPC, "aggressionDecay" ) )
			{
				NPCS.NPCInfo->stats.aggression--;
				TIMER_Set( NPCS.NPC, "aggressionDecay", 500 );
			}
		}
		if ( !TIMER_Done( NPCS.NPC, "flee" )
			&& Howler_SP_Flee() )
		{//successfully trying to run away
			return;
		}
		if ( NPCS.NPC->enemy == NULL )
		{
			NPC_UpdateAngles( qfalse, qtrue );
			return;
		}
		if ( NPCS.NPCInfo->localState == LSTATE_FLEE )
		{//we were fleeing, now done (either timer ran out or we cannot flee anymore
			if ( NPC_ClearLOS4( NPCS.NPC->enemy ) )
			{//if enemy is still around, go berzerk
				NPCS.NPCInfo->localState = LSTATE_BERZERK;
			}
			else
			{//otherwise, lick our wounds?
				NPCS.NPCInfo->localState = LSTATE_CLEAR;
				TIMER_Set( NPCS.NPC, "standing", Q_irand( 3000, 10000 ) );
			}
		}
		else if ( NPCS.NPCInfo->localState == LSTATE_BERZERK )
		{//go nuts!
		}
		else if ( NPCS.NPCInfo->stats.aggression >= Q_irand( 75, 125 ) )
		{//that's it, go nuts!
			NPCS.NPCInfo->localState = LSTATE_BERZERK;
		}
		else if ( !TIMER_Done( NPCS.NPC, "retreating" ) )
		{//trying to back off
			NPC_FaceEnemy( qtrue );
			if ( NPCS.NPC->client->ps.speed > NPCS.NPCInfo->stats.walkSpeed )
			{
				NPCS.NPC->client->ps.speed = NPCS.NPCInfo->stats.walkSpeed;
			}
			NPCS.ucmd.buttons |= BUTTON_WALKING;
			if ( Distance( NPCS.NPC->enemy->r.currentOrigin, NPCS.NPC->r.currentOrigin ) < HOWLER_RETREAT_DIST )
			{//enemy is close
				vec3_t moveDir, yawAngs;
				VectorSet( yawAngs, 0, NPCS.NPC->client->ps.viewangles[YAW], 0 );
				AngleVectors( yawAngs, moveDir, NULL, NULL );
				VectorScale( moveDir, -1, moveDir );
				if ( !Howler_SP_DirSafe( moveDir, 8 ) )
				{//enemy is backing me up against a wall or ledge!  Start to get really mad!
					NPCS.NPCInfo->stats.aggression += 2;
				}
				else
				{//back off
					NPCS.ucmd.forwardmove = -127;
				}
				//enemy won't leave me alone, get mad...
				NPCS.NPCInfo->stats.aggression++;
			}
			return;
		}
		else if ( TIMER_Done( NPCS.NPC, "standing" ) )
		{//not standing around
			if ( !(NPCS.NPCInfo->last_ucmd.forwardmove)
				&& !(NPCS.NPCInfo->last_ucmd.rightmove) )
			{//stood last frame
				if ( TIMER_Done( NPCS.NPC, "walking" )
					&& TIMER_Done( NPCS.NPC, "running" ) )
				{//not walking or running
					if ( Q_irand( 0, 2 ) )
					{//run for a while
						TIMER_Set( NPCS.NPC, "walking", Q_irand( 4000, 8000 ) );
					}
					else
					{//walk for a bit
						TIMER_Set( NPCS.NPC, "running", Q_irand( 2500, 5000 ) );
					}
				}
			}
			else if ( (NPCS.NPCInfo->last_ucmd.buttons&BUTTON_WALKING) )
			{//walked last frame
				if ( TIMER_Done( NPCS.NPC, "walking" ) )
				{//just finished walking
					if ( Q_irand( 0, 5 ) || DistanceSquared( NPCS.NPC->enemy->r.currentOrigin, NPCS.NPC->r.currentOrigin ) < MAX_DISTANCE_SQR )
					{//run for a while
						TIMER_Set( NPCS.NPC, "running", Q_irand( 4000, 20000 ) );
					}
					else
					{//stand for a bit
						TIMER_Set( NPCS.NPC, "standing", Q_irand( 2000, 6000 ) );
					}
				}
			}
			else
			{//ran last frame
				if ( TIMER_Done( NPCS.NPC, "running" ) )
				{//just finished running
					if ( Q_irand( 0, 8 ) || DistanceSquared( NPCS.NPC->enemy->r.currentOrigin, NPCS.NPC->r.currentOrigin ) < MAX_DISTANCE_SQR )
					{//walk for a while
						TIMER_Set( NPCS.NPC, "walking", Q_irand( 3000, 10000 ) );
					}
					else
					{//stand for a bit
						TIMER_Set( NPCS.NPC, "standing", Q_irand( 2000, 6000 ) );
					}
				}
			}
		}
		if ( NPC_ValidEnemy( NPCS.NPC->enemy ) == qfalse )
		{
			TIMER_Remove( NPCS.NPC, "lookForNewEnemy" );//make them look again right now
			if ( !NPCS.NPC->enemy->inuse || level.time - NPCS.NPC->enemy->s.time > Q_irand( 10000, 15000 ) )
			{//it's been a while since the enemy died, or enemy is completely gone, get bored with him
				NPCS.NPC->enemy = NULL;
				Howler_SP_Patrol();
				NPC_UpdateAngles( qtrue, qtrue );
				return;
			}
		}
		if ( TIMER_Done( NPCS.NPC, "lookForNewEnemy" ) )
		{
			gentity_t *newEnemy, *sav_enemy = NPCS.NPC->enemy;//FIXME: what about NPC->lastEnemy?
			NPCS.NPC->enemy = NULL;
			newEnemy = NPC_CheckEnemy( (qboolean)(NPCS.NPCInfo->confusionTime < level.time), qfalse, qfalse );
			NPCS.NPC->enemy = sav_enemy;
			if ( newEnemy && newEnemy != sav_enemy )
			{//picked up a new enemy!
				NPCS.NPC->lastEnemy = NPCS.NPC->enemy;
				G_SetEnemy( NPCS.NPC, newEnemy );
				if ( NPCS.NPC->enemy != NPCS.NPC->lastEnemy )
				{//clear this so that we only sniff the player the first time we pick them up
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
		Howler_SP_Combat();
		if ( TIMER_Done( NPCS.NPC, "speaking" ) )
		{
			if ( !TIMER_Done( NPCS.NPC, "standing" )
				|| !TIMER_Done( NPCS.NPC, "retreating" ))
			{
				G_SoundOnEnt( NPCS.NPC, CHAN_VOICE, va( "sound/chars/howler/idle_hiss%d.mp3", Q_irand( 1, 2 ) ) );
			}
			else if ( !TIMER_Done( NPCS.NPC, "walking" )
				|| NPCS.NPCInfo->localState == LSTATE_FLEE )
			{
				G_SoundOnEnt( NPCS.NPC, CHAN_VOICE, va( "sound/chars/howler/howl_talk%d.mp3", Q_irand( 1, 5 ) ) );
			}
			else
			{
				G_SoundOnEnt( NPCS.NPC, CHAN_VOICE, va( "sound/chars/howler/howl_yell%d.mp3", Q_irand( 1, 5 ) ) );
			}
			if ( NPCS.NPCInfo->localState == LSTATE_BERZERK
				|| NPCS.NPCInfo->localState == LSTATE_FLEE )
			{
				TIMER_Set( NPCS.NPC, "speaking", Q_irand( 1000, 4000 ) );
			}
			else
			{
				TIMER_Set( NPCS.NPC, "speaking", Q_irand( 3000, 8000 ) );
			}
		}
		return;
	}
	else
	{
		if ( TIMER_Done( NPCS.NPC, "speaking" ) )
		{
			if ( !Q_irand( 0, 3 ) )
			{
				G_SoundOnEnt( NPCS.NPC, CHAN_VOICE, va( "sound/chars/howler/idle_hiss%d.mp3", Q_irand( 1, 2 ) ) );
			}
			else
			{
				G_SoundOnEnt( NPCS.NPC, CHAN_VOICE, va( "sound/chars/howler/howl_talk%d.mp3", Q_irand( 1, 5 ) ) );
			}
			TIMER_Set( NPCS.NPC, "speaking", Q_irand( 4000, 12000 ) );
		}
		if ( NPCS.NPCInfo->stats.aggression > 0 )
		{
			if ( TIMER_Done( NPCS.NPC, "aggressionDecay" ) )
			{
				NPCS.NPCInfo->stats.aggression--;
				TIMER_Set( NPCS.NPC, "aggressionDecay", 200 );
			}
		}
		if ( TIMER_Done( NPCS.NPC, "standing" ) )
		{//not standing around
			if ( !(NPCS.NPCInfo->last_ucmd.forwardmove)
				&& !(NPCS.NPCInfo->last_ucmd.rightmove) )
			{//stood last frame
				if ( TIMER_Done( NPCS.NPC, "walking" )
					&& TIMER_Done( NPCS.NPC, "running" ) )
				{//not walking or running
					if ( NPCS.NPCInfo->goalEntity )
					{//have somewhere to go
						if ( Q_irand( 0, 2 ) )
						{//walk for a while
							TIMER_Set( NPCS.NPC, "walking", Q_irand( 3000, 10000 ) );
						}
						else
						{//run for a bit
							TIMER_Set( NPCS.NPC, "running", Q_irand( 2500, 5000 ) );
						}
					}
				}
			}
			else if ( (NPCS.NPCInfo->last_ucmd.buttons&BUTTON_WALKING) )
			{//walked last frame
				if ( TIMER_Done( NPCS.NPC, "walking" ) )
				{//just finished walking
					if ( Q_irand( 0, 3 ) )
					{//run for a while
						TIMER_Set( NPCS.NPC, "running", Q_irand( 3000, 6000 ) );
					}
					else
					{//stand for a bit
						TIMER_Set( NPCS.NPC, "standing", Q_irand( 2500, 5000 ) );
					}
				}
			}
			else
			{//ran last frame
				if ( TIMER_Done( NPCS.NPC, "running" ) )
				{//just finished running
					if ( Q_irand( 0, 2 ) )
					{//walk for a while
						TIMER_Set( NPCS.NPC, "walking", Q_irand( 6000, 15000 ) );
					}
					else
					{//stand for a bit
						TIMER_Set( NPCS.NPC, "standing", Q_irand( 4000, 6000 ) );
					}
				}
			}
		}
		if ( NPCS.NPCInfo->scriptFlags & SCF_LOOK_FOR_ENEMIES )
		{
			Howler_SP_Patrol();
		}
		else
		{
			Howler_SP_Idle();
		}
	}

	NPC_UpdateAngles( qfalse, qtrue );
}


/*
=========================================================================================
Entry points (NPC_spawn.c / NPC.c)
=========================================================================================
*/

/*
-------------------------
NPC_Howler_Pain
-------------------------
*/
void NPC_Howler_Pain( gentity_t *self, gentity_t *attacker, int damage )
{
	if ( level.gametype == GT_SINGLE_PLAYER )
	{// NicJK campaign: SP's howler pain - backs off, gets angry, panics (berzerk or flee) when nearly dead
		Howler_SP_Pain( self, attacker, damage );
		return;
	}

	if ( damage >= 10 )
	{
		TIMER_Remove( self, "attacking" );
		TIMER_Set( self, "takingPain", 2900 );

		VectorCopy( self->NPC->lastPathAngles, self->s.angles );

		NPC_SetAnim( self, SETANIM_BOTH, BOTH_PAIN1, SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD );

		if ( self->NPC )
		{
			self->NPC->localState = LSTATE_WAITING;
		}
	}
}


/*
-------------------------
NPC_BSHowler_Default
-------------------------
*/
void NPC_BSHowler_Default( void )
{
	if ( level.gametype == GT_SINGLE_PLAYER )
	{// NicJK campaign: SP's howler AI
		NPC_BSHowler_SP_Default();
		return;
	}

	if ( NPCS.NPC->enemy )
		Howler_Combat();
	else if ( NPCS.NPCInfo->scriptFlags & SCF_LOOK_FOR_ENEMIES )
		Howler_Patrol();
	else
		Howler_Idle();

	NPC_UpdateAngles( qtrue, qtrue );
}
