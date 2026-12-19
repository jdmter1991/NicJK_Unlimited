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

// NicJK campaign: SP's sand creature AI (from OpenJK code/game/AI_SandCreature.cpp, GPLv2). It swims non-solid and
// unseen under the sand, hears every ground sound within its earshot and feels anything moving across the ground
// (and thermal detonators), chases it, now and then breaches (turns solid and visible for a moment), and when right
// under its prey bursts up and swallows it whole - or, a little further off, bursts up beside it and throws it.
// MP differences: SP's "player" camera shakes go to every human client near it (EV_SCREENSHAKE aimed at that client);
// SP's EF_HELD_BY_SAND_CREATURE is MP's EF2_HELD_BY_MONSTER (without a look target, so the cgame does not try to
// attach the victim to rancor bolts - the victim is pinned in place instead, as in SP); a swallowed thermal detonator
// is frozen where it was caught (SP carries it on the creature's gut bolt); SP's onGround sound alerts are taken to be
// sounds whose owner is a client standing on the ground (MP's alert events have no onGround field).

#include "b_local.h"
#include "g_nav.h"
#include "anims.h"

extern void G_Knockdown( gentity_t *victim );
extern void G_SoundOnEnt( gentity_t *ent, soundChannel_t channel, const char *soundPath );
extern void G_UcmdMoveForDir( gentity_t *self, usercmd_t *cmd, vec3_t dir );
extern void NPC_BehaviorSet_Default( int bState );

#define MIN_ATTACK_DIST_SQ	128
#define MIN_MISS_DIST		100
#define MIN_MISS_DIST_SQ	(MIN_MISS_DIST*MIN_MISS_DIST)
#define MAX_MISS_DIST		500
#define MAX_MISS_DIST_SQ	(MAX_MISS_DIST*MAX_MISS_DIST)
#define MIN_SCORE			-37500 //speed of (50*50) - dist of (200*200)

#define SC_SHAKE_RANGE		256.0f

#ifndef MIN_WALK_NORMAL
#define	MIN_WALK_NORMAL		0.7f	// as bg_local.h (not included by the game's NPC files)
#endif

// MP has no ps.lastStationary or a spare home origin on the NPC: kept here per entity
static int		sc_lastMoveTime[MAX_GENTITIES];
static vec3_t	sc_homeOrigin[MAX_GENTITIES];

/* SP's DistanceHorizontal */
static float SC_DistanceHorizontal( const vec3_t p1, const vec3_t p2 )
{
	vec3_t	v;

	VectorSubtract( p2, p1, v );
	return sqrt( v[0]*v[0] + v[1]*v[1] );
}

/* SP's CGCam_Shake on the player when he is within 256: here every human client within 256 (intensity = scale*dist/div, as SP) */
static void SandCreature_ShakeClients( gentity_t *self, float scale, float div, int duration )
{
	int			i;
	gentity_t	*ent;
	float		dist;

	if ( duration <= 0 )
	{
		return;
	}
	for ( i = 0; i < level.maxclients; i++ )
	{
		ent = &g_entities[i];
		if ( !ent->inuse || !ent->client || ent->NPC )
		{
			continue;
		}
		if ( ent->client->pers.connected != CON_CONNECTED
			|| ent->client->sess.sessionTeam == TEAM_SPECTATOR )
		{
			continue;
		}
		dist = Distance( ent->r.currentOrigin, self->r.currentOrigin );
		if ( dist < SC_SHAKE_RANGE )
		{
			G_ScreenShake( self->r.currentOrigin, ent, scale*dist/div, duration, qfalse );
		}
	}
}

/* SP's SandCreature_Precache */
void NPC_SandCreature_Precache( void )
{
	int i;
	G_EffectIndex( "env/sand_dive" );
	G_EffectIndex( "env/sand_spray" );
	G_EffectIndex( "env/sand_move" );
	G_EffectIndex( "env/sand_move_breach" );
	//G_EffectIndex( "env/sand_attack_breach" );
	for ( i = 1; i < 4; i++ )
	{
		G_SoundIndex( va( "sound/chars/sand_creature/voice%d.mp3", i ) );
	}
	G_SoundIndex( "sound/chars/sand_creature/slither.wav" );
}

/* SP's SandCreature_ClearTimers (SP used the NPC global here - this uses ent); also remembers the spawn spot for the turf radius */
void SandCreature_ClearTimers( gentity_t *ent )
{
	if ( !ent )
	{
		return;
	}
	TIMER_Set( ent, "speaking", -level.time );
	TIMER_Set( ent, "breaching", -level.time );
	TIMER_Set( ent, "breachDebounce", -level.time );
	TIMER_Set( ent, "pain", -level.time );
	TIMER_Set( ent, "attacking", -level.time );
	TIMER_Set( ent, "missDebounce", -level.time );
	TIMER_Set( ent, "shakeDebounce", -level.time );
	sc_lastMoveTime[ent->s.number] = 0;
	if ( ent->client )
	{
		VectorCopy( ent->client->ps.origin, sc_homeOrigin[ent->s.number] );
	}
	else
	{
		VectorCopy( ent->r.currentOrigin, sc_homeOrigin[ent->s.number] );
	}
}

/* lets go of whatever is in our mouth without eating it (for a death/removal hook; SP has none) */
void SandCreature_ReleaseVictim( gentity_t *self )
{
	gentity_t *victim;

	if ( !self )
	{
		return;
	}
	victim = self->activator;
	self->activator = NULL;
	if ( !victim || !victim->inuse || victim->activator != self )
	{
		return;
	}
	victim->activator = NULL;
	if ( victim->client )
	{
		victim->client->ps.eFlags2 &= ~EF2_HELD_BY_MONSTER;
		victim->client->ps.legsTimer = victim->client->ps.torsoTimer = 0;
		if ( victim->health > 0 )
		{
			victim->r.contents = CONTENTS_BODY;
			victim->clipmask = victim->NPC ? MASK_NPCSOLID : MASK_PLAYERSOLID;
			if ( victim->NPC )
			{//start thinking again
				victim->NPC->nextBStateThink = level.time;
			}
		}
	}
	if ( self->enemy == victim )
	{
		self->enemy = NULL;
	}
}

/* SP's NPC_SandCreature_Pain (MP pain signature) */
void SandCreature_Pain( gentity_t *self, gentity_t *attacker, int damage )
{
	if ( !self || !self->client )
	{
		return;
	}
	if ( TIMER_Done( self, "pain" ) )
	{
		//FIXME: effect and sound
		//FIXME: shootable during this anim?
		NPC_SetAnim( self, SETANIM_LEGS, Q_irand(BOTH_ATTACK1,BOTH_ATTACK2), SETANIM_FLAG_OVERRIDE|SETANIM_FLAG_HOLD|SETANIM_FLAG_RESTART );
		G_AddEvent( self, EV_PAIN, Q_irand( 0, 100 ) );
		TIMER_Set( self, "pain", self->client->ps.legsTimer + Q_irand( 500, 2000 ) );
		SandCreature_ShakeClients( self, 1.0f, 128.0f, self->client->ps.legsTimer );
	}
	self->enemy = NULL;
	if ( self->NPC )
	{
		self->NPC->goalEntity = NULL;
	}
}

/* SP's SandCreature_MoveEffect */
static void SandCreature_MoveEffect( void )
{
	gentity_t	*self = NPCS.NPC;
	vec3_t		up = {0,0,1};
	vec3_t		org;

	VectorSet( org, self->r.currentOrigin[0], self->r.currentOrigin[1], self->r.absmin[2]+2 );

	if ( TIMER_Done( self, "shakeDebounce" ) )
	{//SP shook every frame for 250ms; one targeted temp entity per nearby client every 200ms here
		SandCreature_ShakeClients( self, 0.75f, 256.0f, 250 );
		TIMER_Set( self, "shakeDebounce", 200 );
	}

	if ( level.time - sc_lastMoveTime[self->s.number] > 2000 )
	{//first time moving for at least 2 seconds
		//clear speakingtime
		TIMER_Set( self, "speaking", -level.time );
	}
	sc_lastMoveTime[self->s.number] = level.time;

	if ( TIMER_Done( self, "breaching" )
		&& TIMER_Done( self, "breachDebounce" )
		&& TIMER_Done( self, "pain" )
		&& TIMER_Done( self, "attacking" )
		&& !Q_irand( 0, 10 ) )
	{//Breach!
		//FIXME: only do this while moving forward?
		trace_t	trace;
		//make him solid here so he can be hit/gets blocked on stuff. Check clear first.
		trap->Trace( &trace, self->r.currentOrigin, self->r.mins, self->r.maxs, self->r.currentOrigin, self->s.number, MASK_NPCSOLID, qfalse, 0, 0 );
		if ( !trace.allsolid && !trace.startsolid )
		{
			self->clipmask = MASK_NPCSOLID;//turn solid for a little bit
			self->r.contents = CONTENTS_BODY;
			//self->takedamage = qtrue;//can be shot?

			//FIXME: Breach sound?
			//FIXME: Breach effect?
			NPC_SetAnim( self, SETANIM_LEGS, BOTH_WALK2, SETANIM_FLAG_OVERRIDE|SETANIM_FLAG_HOLD|SETANIM_FLAG_RESTART );
			TIMER_Set( self, "breaching", self->client->ps.legsTimer );
			TIMER_Set( self, "breachDebounce", self->client->ps.legsTimer+Q_irand( 0, 10000 ) );
		}
	}
	if ( !TIMER_Done( self, "breaching" ) )
	{//different effect when breaching
		//FIXME: make effect
		G_PlayEffectID( G_EffectIndex( "env/sand_move_breach" ), org, up );
	}
	else
	{
		G_PlayEffectID( G_EffectIndex( "env/sand_move" ), org, up );
	}
	// MP: the entity state's loopSound is copied from the playerstate each client think
	self->client->ps.loopSound = G_SoundIndex( "sound/chars/sand_creature/slither.wav" );
	self->s.loopSound = self->client->ps.loopSound;
}

/* SP's SandCreature_CheckAhead */
static qboolean SandCreature_CheckAhead( vec3_t end )
{
	gentity_t	*self = NPCS.NPC;
	trace_t		trace;
	int			clipmask = self->clipmask|CONTENTS_BOTCLIP;
	vec3_t		bottom;
	float		radius, dist, tFrac;

	//make sure our goal isn't underground (else the trace will fail)
	VectorSet( bottom, end[0], end[1], end[2]+self->r.mins[2] );
	trap->Trace( &trace, end, vec3_origin, vec3_origin, bottom, self->s.number, self->clipmask, qfalse, 0, 0 );
	if ( trace.fraction < 1.0f )
	{//in the ground, raise it up
		end[2] -= self->r.mins[2]*(1.0f-trace.fraction)-0.125f;
	}

	trap->Trace( &trace, self->r.currentOrigin, self->r.mins, self->r.maxs, end, self->s.number, clipmask, qfalse, 0, 0 );

	if ( trace.startsolid&&(trace.contents&CONTENTS_BOTCLIP) )
	{//started inside do not enter, so ignore them
		clipmask &= ~CONTENTS_BOTCLIP;
		trap->Trace( &trace, self->r.currentOrigin, self->r.mins, self->r.maxs, end, self->s.number, clipmask, qfalse, 0, 0 );
	}
	//Do a simple check
	if ( ( trace.allsolid == qfalse ) && ( trace.startsolid == qfalse ) && ( trace.fraction == 1.0f ) )
		return qtrue;

	if ( trace.plane.normal[2] >= MIN_WALK_NORMAL )
	{
		return qtrue;
	}

	//This is a work around
	radius = ( self->r.maxs[0] > self->r.maxs[1] ) ? self->r.maxs[0] : self->r.maxs[1];
	dist = Distance( self->r.currentOrigin, end );
	if ( dist <= 0.0f )
	{
		return qtrue;
	}
	tFrac = 1.0f - ( radius / dist );

	if ( trace.fraction >= tFrac )
		return qtrue;

	return qfalse;
}

/* SP's SandCreature_Move */
static qboolean SandCreature_Move( void )
{
	gentity_t	*self = NPCS.NPC;
	qboolean	moved = qfalse;
	vec3_t		dest, dir;
	float		speed;

	if ( !NPCS.NPCInfo->goalEntity )
	{
		return qfalse;
	}
	//FIXME should ignore doors..?
	VectorCopy( NPCS.NPCInfo->goalEntity->r.currentOrigin, dest );
	//Sand Creatures look silly using waypoints when they can go straight to the goal
	if ( SandCreature_CheckAhead( dest ) )
	{//use our temp move straight to goal check
		VectorSubtract( dest, self->r.currentOrigin, dir );
		speed = VectorNormalize( dir );
		if ( (NPCS.ucmd.buttons&BUTTON_WALKING) && speed > NPCS.NPCInfo->stats.walkSpeed )
		{
			speed = NPCS.NPCInfo->stats.walkSpeed;
		}
		else
		{
			if ( speed < NPCS.NPCInfo->stats.walkSpeed )
			{
				speed = NPCS.NPCInfo->stats.walkSpeed;
			}
			if ( !(NPCS.ucmd.buttons&BUTTON_WALKING) && speed < NPCS.NPCInfo->stats.runSpeed )
			{
				speed = NPCS.NPCInfo->stats.runSpeed;
			}
			else if ( speed > NPCS.NPCInfo->stats.runSpeed )
			{
				speed = NPCS.NPCInfo->stats.runSpeed;
			}
		}
		// MP: SP set ps.moveDir/ps.speed directly; MP's NPC movement goes through the command and turns toward
		// desiredYaw (ClientThink stops NPCs turning more than 45 degrees away from it), so face the goal and steer
		NPCS.NPCInfo->distToGoal = Distance( dest, self->r.currentOrigin );
		vectoangles( dir, NPCS.NPCInfo->lastPathAngles );
		NPCS.NPCInfo->desiredPitch = 0.0f;
		NPCS.NPCInfo->desiredYaw = AngleNormalize360( NPCS.NPCInfo->lastPathAngles[YAW] );
		self->client->ps.speed = speed;
		G_UcmdMoveForDir( self, &NPCS.ucmd, dir );
		moved = qtrue;
	}
	else
	{
		moved = NPC_MoveToGoal( qtrue );
	}
	if ( moved && self->radius )
	{
		vec3_t	newPos;
		float	curTurfRange, newTurfRange;
		curTurfRange = SC_DistanceHorizontal( self->r.currentOrigin, sc_homeOrigin[self->s.number] );
		VectorMA( self->r.currentOrigin, self->client->ps.speed/100.0f, self->client->ps.moveDir, newPos );
		newTurfRange = SC_DistanceHorizontal( newPos, sc_homeOrigin[self->s.number] );
		if ( newTurfRange > self->radius && newTurfRange > curTurfRange )
		{//would leave our range
			//stop
			self->client->ps.speed = 0.0f;
			VectorClear( self->client->ps.moveDir );
			NPCS.ucmd.forwardmove = NPCS.ucmd.rightmove = 0;
			moved = qfalse;
		}
	}
	return (moved);
	//often erroneously returns false ???  something wrong with NAV...?
}

/* SP's SandCreature_Attack */
static void SandCreature_Attack( qboolean miss )
{
	gentity_t	*self = NPCS.NPC;
	gentity_t	*enemy = self->enemy;

	//FIXME: make it able to grab a thermal detonator, take it down,
	//		then have it explode inside them, killing them
	//		(or, do damage, making them stick half out of the ground and
	//		screech for a bit, giving you a chance to run for it!)

	if ( !enemy )
	{
		return;
	}
	//FIXME: effect and sound
	//FIXME: shootable during this anim?
	if ( !enemy->client )
	{
		NPC_SetAnim( self, SETANIM_LEGS, BOTH_ATTACK1, SETANIM_FLAG_OVERRIDE|SETANIM_FLAG_HOLD|SETANIM_FLAG_RESTART );
	}
	else
	{
		NPC_SetAnim( self, SETANIM_LEGS, Q_irand( BOTH_ATTACK1, BOTH_ATTACK2 ), SETANIM_FLAG_OVERRIDE|SETANIM_FLAG_HOLD|SETANIM_FLAG_RESTART );
	}
	//don't do anything else while in this anim
	TIMER_Set( self, "attacking", self->client->ps.legsTimer );
	//FIXME: tone this down
	SandCreature_ShakeClients( self, 0.75f, 128.0f, self->client->ps.legsTimer );

	if ( miss )
	{//purposely missed him, chance of knocking him down
		//FIXME: if, during the attack anim, I do end up catching him close to my mouth, then snatch him anyway...
		if ( enemy->client )
		{
			vec3_t dir2Enemy;
			VectorSubtract( enemy->r.currentOrigin, self->r.currentOrigin, dir2Enemy );
			if ( dir2Enemy[2] < 30 )
			{
				dir2Enemy[2] = 30;
			}
			if ( g_npcspskill.integer > 0 )
			{
				float enemyDist = VectorNormalize( dir2Enemy );
				//FIXME: tone this down, smaller radius
				if ( enemyDist < 200 && enemy->client->ps.groundEntityNum != ENTITYNUM_NONE )
				{
					float throwStr = ((200-enemyDist)*0.4f)+20;
					if ( throwStr > 45 )
					{
						throwStr = 45;
					}
					G_Throw( enemy, dir2Enemy, throwStr );
					if ( g_npcspskill.integer > 1 )
					{//knock them down, too
						if ( enemy->health > 0
							&& Q_flrand( 50, 150 ) > enemyDist )
						{//knock them down
							G_Knockdown( enemy );
							if ( enemy->s.number < MAX_CLIENTS && !enemy->NPC )
							{//make the player look up at me
								vec3_t vAng;
								vectoangles( dir2Enemy, vAng );
								VectorSet( vAng, AngleNormalize180(vAng[PITCH])*-1, enemy->client->ps.viewangles[YAW], 0 );
								SetClientViewAngle( enemy, vAng );
							}
						}
					}
				}
			}
		}
	}
	else
	{
		enemy->activator = self; // kind of dumb, but when we are locked to the Rancor, we are owned by it.
		self->activator = enemy;//remember him
		//this guy isn't going anywhere anymore
		enemy->r.contents = 0;
		enemy->clipmask = 0;

		if ( enemy->client )
		{
			if ( enemy->client->ps.weapon == WP_SABER && !enemy->client->ps.saberHolstered )
			{//SP's SaberDeactivate
				enemy->client->ps.saberHolstered = 2;
			}
			// no look target: the cgame would attach the victim to rancor bolts - he stays where he was caught, as in SP
			enemy->client->ps.eFlags2 |= EF2_HELD_BY_MONSTER;
			enemy->client->ps.forceHandExtend = HANDEXTEND_NONE;
			enemy->client->ps.forceHandExtendTime = 0;
			VectorClear( enemy->client->ps.velocity );
			if ( enemy->health > 0 )
			{
				G_AddEvent( enemy, Q_irand(EV_DEATH1, EV_DEATH3), 0 );
				NPC_SetAnim( enemy, SETANIM_LEGS, BOTH_SWIM_IDLE1, SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD );
				NPC_SetAnim( enemy, SETANIM_TORSO, BOTH_FALLDEATH1, SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD );
				//SP's TossClientItems( NPC ) here tossed the creature's own (empty) items: dropped
				if ( enemy->NPC )
				{//no more thinking for you
					enemy->NPC->nextBStateThink = Q3_INFINITE;
				}
			}
		}
		else
		{//a thermal detonator: SP carries it on its gut bolt (EF_HELD_BY_SAND_CREATURE in G_RunMissile) - hold it still here
			G_SetOrigin( enemy, enemy->r.currentOrigin );
			trap->LinkEntity( (sharedEntity_t *)enemy );
		}
	}
}

/* SP's SandCreature_EntScore */
static float SandCreature_EntScore( gentity_t *ent )
{
	float moveSpeed, dist;

	if ( ent->client )
	{
		moveSpeed = VectorLengthSquared( ent->client->ps.velocity );
	}
	else
	{
		moveSpeed = VectorLengthSquared( ent->s.pos.trDelta );
	}
	dist = DistanceSquared( NPCS.NPC->r.currentOrigin, ent->r.currentOrigin );
	return (moveSpeed-dist);
}

/* SP's SandCreature_SeekEnt */
static void SandCreature_SeekEnt( gentity_t *bestEnt, float score )
{
	NPCS.NPCInfo->enemyLastSeenTime = level.time;
	VectorCopy( bestEnt->r.currentOrigin, NPCS.NPCInfo->enemyLastSeenLocation );
	NPC_SetMoveGoal( NPCS.NPC, NPCS.NPCInfo->enemyLastSeenLocation, 0, qfalse, -1, NULL );
	if ( score > MIN_SCORE )
	{
		NPCS.NPC->enemy = bestEnt;
	}
}

/* SP's SandCreature_CheckMovingEnts */
static void SandCreature_CheckMovingEnts( void )
{
	int			radiusEnts[ 128 ];
	int			numEnts;
	const float	radius = NPCS.NPCInfo->stats.earshot;
	int			i;
	vec3_t		mins, maxs;
	int			bestEnt = -1;
	float		bestScore = 0;
	float		checkScore;
	gentity_t	*ent;

	for ( i = 0; i < 3; i++ )
	{
		mins[i] = NPCS.NPC->r.currentOrigin[i] - radius;
		maxs[i] = NPCS.NPC->r.currentOrigin[i] + radius;
	}

	numEnts = trap->EntitiesInBox( mins, maxs, radiusEnts, 128 );

	for ( i = 0; i < numEnts; i++ )
	{
		ent = &g_entities[radiusEnts[i]];
		if ( !ent->inuse )
		{
			continue;
		}

		if ( ent == NPCS.NPC )
		{//Skip the rancor ent
			continue;
		}

		if ( ent->client == NULL )
		{//must be a client
			if ( ent->s.eType != ET_MISSILE
				|| ent->s.weapon != WP_THERMAL )
			{//not a thermal detonator
				continue;
			}
		}
		else
		{
			if ( (ent->client->ps.eFlags2&EF2_HELD_BY_MONSTER) )
			{//can't be one being held (SP: held by rancor, wampa or sand creature)
				continue;
			}

			if ( (ent->s.eFlags&EF_NODRAW) )
			{//not if invisible
				continue;
			}

			if ( ent->client->ps.pm_type == PM_SPECTATOR
				|| ent->client->sess.sessionTeam == TEAM_SPECTATOR )
			{//MP: not spectators
				continue;
			}

			if ( ent->client->ps.groundEntityNum != ENTITYNUM_WORLD )
			{//not on the ground
				continue;
			}

			if ( ent->client->NPC_class == CLASS_SAND_CREATURE )
			{
				continue;
			}
		}

		if ( (ent->flags&FL_NOTARGET) )
		{
			continue;
		}
		checkScore = SandCreature_EntScore( ent );
		//FIXME: take mass into account too?  What else?
		if ( checkScore > bestScore )
		{
			bestScore = checkScore;
			bestEnt = i;
		}
	}
	if ( bestEnt != -1 )
	{
		SandCreature_SeekEnt( &g_entities[radiusEnts[bestEnt]], bestScore );
	}
}

/*
SP's NPC_CheckAlertEvents( qfalse, qtrue, ignoreAlert, qfalse, AEL_MINOR, qtrue ) for a sand creature: sounds only,
anything within its earshot no matter how quiet or how small the sound's radius, only sounds made on the ground.
MP's G_CheckAlertEvents has no onGround field, compares ignoreAlert against the index and gives up when client 0 is
dead, so it is done here: SP's onGround sounds are footsteps/landings, taken as sounds whose owner stands on the ground.
*/
static int SandCreature_CheckAlertEvents( int ignoreAlertID )
{
	int			i;
	int			bestEvent = -1;
	int			bestAlert = -1;
	int			bestTime = -1;
	float		dist;
	float		maxHearDist = NPCS.NPCInfo->stats.earshot * NPCS.NPCInfo->stats.earshot;
	gentity_t	*owner;

	for ( i = 0; i < level.numAlertEvents; i++ )
	{
		//are we purposely ignoring this alert?
		if ( level.alertEvents[i].ID == ignoreAlertID )
			continue;
		//We're only concerned about sounds
		if ( level.alertEvents[i].type != AET_SOUND )
			continue;
		//must be at least this noticable
		if ( level.alertEvents[i].level < AEL_MINOR )
			continue;
		//must be on the ground
		owner = level.alertEvents[i].owner;
		if ( !owner || !owner->inuse || !owner->client || owner->client->ps.groundEntityNum == ENTITYNUM_NONE )
			continue;
		if ( owner == NPCS.NPC || owner->client->NPC_class == CLASS_SAND_CREATURE )
			continue;

		//Must be within range
		dist = DistanceSquared( level.alertEvents[i].position, NPCS.NPC->r.currentOrigin );

		//can't hear it
		if ( dist > maxHearDist )
			continue;

		//sand creatures hear all in within their earshot, regardless of quietness and alert sound radius!

		//See if this one takes precedence over the previous one
		if ( (int)level.alertEvents[i].level >= bestAlert //higher alert level
			|| ((int)level.alertEvents[i].level==bestAlert&&level.alertEvents[i].timestamp >= bestTime) )//same alert level, but this one is newer
		{//NOTE: equal is better because it's later in the array
			bestEvent = i;
			bestAlert = level.alertEvents[i].level;
			bestTime = level.alertEvents[i].timestamp;
		}
	}

	return bestEvent;
}

/* SP's SandCreature_SeekAlert */
static void SandCreature_SeekAlert( int alertEvent )
{
	alertEvent_t *alert = &level.alertEvents[alertEvent];

	//FIXME: check for higher alert status or closer than last location?
	NPCS.NPCInfo->enemyLastSeenTime = level.time;
	VectorCopy( alert->position, NPCS.NPCInfo->enemyLastSeenLocation );
	NPC_SetMoveGoal( NPCS.NPC, NPCS.NPCInfo->enemyLastSeenLocation, 0, qfalse, -1, NULL );
}

/* SP's SandCreature_CheckAlerts */
static void SandCreature_CheckAlerts( void )
{
	if ( !(NPCS.NPCInfo->scriptFlags&SCF_IGNORE_ALERTS) )
	{
		int alertEvent = SandCreature_CheckAlertEvents( NPCS.NPCInfo->lastAlertID );

		//There is an event to look at
		if ( alertEvent >= 0 )
		{
			//if ( level.alertEvents[alertEvent].ID != NPCInfo->lastAlertID )
			{
				SandCreature_SeekAlert( alertEvent );
			}
		}
	}
}

/* SP's SandCreature_DistSqToGoal */
static float SandCreature_DistSqToGoal( qboolean goalIsEnemy )
{
	float goalDistSq;
	if ( !NPCS.NPCInfo->goalEntity || goalIsEnemy )
	{
		if ( !NPCS.NPC->enemy )
		{
			return Q3_INFINITE;
		}
		NPCS.NPCInfo->goalEntity = NPCS.NPC->enemy;
	}

	if ( NPCS.NPCInfo->goalEntity->client )
	{
		goalDistSq = DistanceSquared( NPCS.NPC->r.currentOrigin, NPCS.NPCInfo->goalEntity->r.currentOrigin );
	}
	else
	{
		vec3_t gOrg;
		VectorCopy( NPCS.NPCInfo->goalEntity->r.currentOrigin, gOrg );
		gOrg[2] -= (NPCS.NPC->r.mins[2]-NPCS.NPCInfo->goalEntity->r.mins[2]);//moves the gOrg up/down to make it's origin seem at the proper height as if it had my mins
		goalDistSq = DistanceSquared( NPCS.NPC->r.currentOrigin, gOrg );
	}
	return goalDistSq;
}

/* SP's SandCreature_Chase */
static void SandCreature_Chase( void )
{
	gentity_t	*self = NPCS.NPC;
	float		enemyDistSq;

	if ( !self->enemy->inuse )
	{//freed
		self->enemy = NULL;
		return;
	}

	if ( (self->r.svFlags&SVF_LOCKEDENEMY) )
	{//always know where he is
		NPCS.NPCInfo->enemyLastSeenTime = level.time;
	}

	if ( !(self->r.svFlags&SVF_LOCKEDENEMY) )
	{
		if ( level.time-NPCS.NPCInfo->enemyLastSeenTime > 10000 )
		{
			self->enemy = NULL;
			return;
		}
	}

	if ( self->enemy->client )
	{
		if ( (self->enemy->client->ps.eFlags2&EF2_HELD_BY_MONSTER) )
		{//was picked up by another monster, forget about him
			self->enemy = NULL;
			self->r.svFlags &= ~SVF_LOCKEDENEMY;
			return;
		}
	}
	//chase the enemy
	if ( self->enemy->client
		&& self->enemy->client->ps.groundEntityNum != ENTITYNUM_WORLD
		&& !(self->r.svFlags&SVF_LOCKEDENEMY) )
	{//off the ground!
		//FIXME: keep moving in the dir we were moving for a little bit...
	}
	else
	{
		float enemyScore = SandCreature_EntScore( self->enemy );
		if ( enemyScore < MIN_SCORE
			&& !(self->r.svFlags&SVF_LOCKEDENEMY) )
		{//too slow or too far away
		}
		else
		{
			float moveSpeed;
			if ( self->enemy->client )
			{
				moveSpeed = VectorLengthSquared( self->enemy->client->ps.velocity );
			}
			else
			{
				moveSpeed = VectorLengthSquared( self->enemy->s.pos.trDelta );
			}
			if ( moveSpeed )
			{//he's still moving, update my goalEntity's origin
				SandCreature_SeekEnt( self->enemy, 0 );
				NPCS.NPCInfo->enemyLastSeenTime = level.time;
			}
		}
	}

	if ( (level.time-NPCS.NPCInfo->enemyLastSeenTime) > 5000
		&& !(self->r.svFlags&SVF_LOCKEDENEMY) )
	{//enemy hasn't moved in about 5 seconds, see if there's anything else of interest
		SandCreature_CheckAlerts();
		SandCreature_CheckMovingEnts();
	}

	if ( !self->enemy )
	{
		return;
	}

	enemyDistSq = SandCreature_DistSqToGoal( qtrue );

	//FIXME: keeps chasing goalEntity even when it's already reached it...?
	if ( enemyDistSq >= MIN_ATTACK_DIST_SQ//NPCInfo->goalEntity &&
		&& (level.time-NPCS.NPCInfo->enemyLastSeenTime) <= 3000 )
	{//sensed enemy (or something) less than 3 seconds ago
		NPCS.ucmd.buttons &= ~BUTTON_WALKING;
		if ( SandCreature_Move() )
		{
			SandCreature_MoveEffect();
		}
	}
	else if ( (level.time-NPCS.NPCInfo->enemyLastSeenTime) <= 5000
		&& !(self->r.svFlags&SVF_LOCKEDENEMY) )
	{//NOTE: this leaves a 2-second dead zone in which they'll just sit there unless their enemy moves
		//If there is an event we might be interested in if we weren't still interested in our enemy
		if ( SandCreature_CheckAlertEvents( NPCS.NPCInfo->lastAlertID ) >= 0 )
		{//just stir
			SandCreature_MoveEffect();
		}
	}

	if ( enemyDistSq < MIN_ATTACK_DIST_SQ )
	{
		if ( self->enemy->client )
		{//face the way he faces (MP: through desiredYaw, NPC_UpdateAngles would undo a direct viewangles set)
			self->client->ps.viewangles[YAW] = self->enemy->client->ps.viewangles[YAW];
			NPCS.NPCInfo->desiredYaw = AngleNormalize360( self->enemy->client->ps.viewangles[YAW] );
		}
		if ( TIMER_Done( self, "breaching" ) )
		{
			//okay to attack
			SandCreature_Attack( qfalse );
		}
	}
	else if ( enemyDistSq < MAX_MISS_DIST_SQ
		&& enemyDistSq > MIN_MISS_DIST_SQ
		&& self->enemy->client
		&& TIMER_Done( self, "breaching" )
		&& TIMER_Done( self, "missDebounce" )
		&& !VectorCompare( self->pos1, self->r.currentOrigin ) //so we don't come up again in the same spot
		&& !Q_irand( 0, 10 ) )
	{
		if ( !(self->r.svFlags&SVF_LOCKEDENEMY) )
		{
			//miss them
			SandCreature_Attack( qtrue );
			VectorCopy( self->r.currentOrigin, self->pos1 );
			TIMER_Set( self, "missDebounce", Q_irand( 3000, 10000 ) );
		}
	}
}

/* SP's SandCreature_Hunt */
static void SandCreature_Hunt( void )
{
	SandCreature_CheckAlerts();
	SandCreature_CheckMovingEnts();
	//If we have somewhere to go, then do that
	//FIXME: keeps chasing goalEntity even when it's already reached it...?
	if ( NPCS.NPCInfo->goalEntity
		&& SandCreature_DistSqToGoal( qfalse ) >= MIN_ATTACK_DIST_SQ )
	{
		NPCS.ucmd.buttons |= BUTTON_WALKING;
		if ( SandCreature_Move() )
		{
			SandCreature_MoveEffect();
		}
	}
	else
	{
		NPC_ReachedGoal();
	}
}

/* SP's SandCreature_Sleep */
static void SandCreature_Sleep( void )
{
	SandCreature_CheckAlerts();
	SandCreature_CheckMovingEnts();
	//FIXME: keeps chasing goalEntity even when it's already reached it!
	if ( NPCS.NPCInfo->goalEntity
		&& SandCreature_DistSqToGoal( qfalse ) >= MIN_ATTACK_DIST_SQ )
	{
		NPCS.ucmd.buttons |= BUTTON_WALKING;
		if ( SandCreature_Move() )
		{
			SandCreature_MoveEffect();
		}
	}
	else
	{
		NPC_ReachedGoal();
	}
}

/* SP's SandCreature_PushEnts */
static void SandCreature_PushEnts( void )
{
	int			numEnts;
	int			radiusEnts[128];
	const float	radius = 70;
	vec3_t		mins, maxs;
	vec3_t		smackDir;
	float		smackDist;
	int			i, entIndex;
	gentity_t	*ent;

	for ( i = 0; i < 3; i++ )
	{
		mins[i] = NPCS.NPC->r.currentOrigin[i] - radius;
		maxs[i] = NPCS.NPC->r.currentOrigin[i] + radius;
	}

	numEnts = trap->EntitiesInBox( mins, maxs, radiusEnts, 128 );
	for ( entIndex = 0; entIndex < numEnts; entIndex++ )
	{
		ent = &g_entities[radiusEnts[entIndex]];
		// Only Clients
		//--------------
		if ( !ent->inuse || !ent->client || ent == NPCS.NPC )
		{
			continue;
		}
		if ( ent == NPCS.NPC->activator || (ent->client->ps.eFlags2&EF2_HELD_BY_MONSTER) )
		{//MP: SP's pmove kept the one in our mouth still - don't fling him out
			continue;
		}
		if ( ent->client->NPC_class == CLASS_ATST
			|| ent->client->NPC_class == CLASS_RANCOR
			|| ent->client->NPC_class == CLASS_SAND_CREATURE
			|| ent->client->NPC_class == CLASS_WAMPA )
		{//SP's G_Throw never throws these (MP's does)
			continue;
		}
		if ( ent->client->ps.pm_type == PM_SPECTATOR )
		{
			continue;
		}

		// Do The Vector Distance Test
		//-----------------------------
		VectorSubtract( ent->r.currentOrigin, NPCS.NPC->r.currentOrigin, smackDir );
		smackDist = VectorNormalize( smackDir );
		if ( smackDist < radius )
		{
			G_Throw( ent, smackDir, 90 );
		}
	}
}

/* keeps the one in our mouth pinned (MP: SP's pmove did this for EF_HELD_BY_SAND_CREATURE; MP's anims need live timers) */
static void SandCreature_HoldVictim( gentity_t *self )
{
	gentity_t *victim = self->activator;

	if ( !victim )
	{
		return;
	}
	if ( !victim->inuse || victim->activator != self )
	{//gone (a thermal that blew up, a client that left)
		self->activator = NULL;
		if ( self->enemy == victim )
		{
			self->enemy = NULL;
		}
		return;
	}
	if ( victim->client )
	{
		VectorClear( victim->client->ps.velocity );
		victim->client->ps.eFlags2 |= EF2_HELD_BY_MONSTER;
		if ( victim->health > 0 )
		{
			if ( victim->client->ps.legsTimer < 200 )
			{
				victim->client->ps.legsTimer = 200;
			}
			if ( victim->client->ps.torsoTimer < 200 )
			{
				victim->client->ps.torsoTimer = 200;
			}
		}
	}
}

/* SP's end of the swallow: kill and remove the guy we ate */
static void SandCreature_EatVictim( gentity_t *self )
{
	gentity_t *victim = self->activator;

	self->activator = self->enemy = NULL;
	if ( self->NPC )
	{
		self->NPC->goalEntity = NULL;
	}
	if ( !victim || !victim->inuse || victim->activator != self )
	{
		return;
	}
	//FIXME: want to play ...?  What was I going to say?
	if ( victim->client )
	{//let go first, so a dead player can respawn
		victim->client->ps.eFlags2 &= ~EF2_HELD_BY_MONSTER;
		victim->client->ps.stats[STAT_HEALTH] = 0;
	}
	victim->health = 0;
	if ( victim->die )
	{//SP's GEntity_DieFunc( victim, NPC, NPC, 1000, MOD_MELEE )
		victim->die( victim, self, self, 1000, MOD_MELEE );
	}
	if ( !victim->inuse )
	{
		return;
	}
	if ( victim->s.number >= MAX_CLIENTS )
	{
		G_FreeEntity( victim );
	}
	else
	{//can't remove a client, just make him invisible (SP set this on the creature itself, by mistake)
		victim->activator = NULL;
		if ( victim->client )
		{
			victim->client->ps.eFlags |= EF_NODRAW;
		}
		victim->s.eFlags |= EF_NODRAW;
	}
}

/* SP's NPC_BSSandCreature_Default */
void NPC_BSSandCreature_Default( void )
{
	gentity_t	*self = NPCS.NPC;
	qboolean	visible = qfalse;

	//clear it every frame, will be set if we actually move this frame...
	self->client->ps.loopSound = 0;
	self->s.loopSound = 0;

	if ( self->health > 0 && TIMER_Done( self, "breaching" ) )
	{//go back to non-solid mode
		if ( self->r.contents )
		{
			self->r.contents = 0;
		}
		if ( self->clipmask == MASK_NPCSOLID )
		{
			self->clipmask = CONTENTS_SOLID|CONTENTS_MONSTERCLIP;
		}
		if ( TIMER_Done( self, "speaking" ) )
		{
			G_SoundOnEnt( self, CHAN_VOICE, va( "sound/chars/sand_creature/voice%d.mp3", Q_irand( 1, 3 ) ) );
			TIMER_Set( self, "speaking", Q_irand( 3000, 10000 ) );
		}
	}
	else
	{//still in breaching anim
		visible = qtrue;
		//FIXME: maybe push things up/away and maybe knock people down when doing this?
		//FIXME: don't turn while breaching?
		//FIXME: move faster while breaching?
		//NOTE: shaking now done whenever he moves
	}

	//FIXME: when in start and end of attack/pain anims, need ground disturbance effect around him
	// NOTENOTE: someone stubbed this code in, so I figured I'd use it.  The timers are all weird, ie, magic numbers that sort of work,
	//	but maybe I'll try and figure out real values later if I have time.
	if ( self->client->ps.legsAnim == BOTH_ATTACK1
		|| self->client->ps.legsAnim == BOTH_ATTACK2 )
	{//FIXME: get start and end frame numbers for this effect for each of these anims
		vec3_t	up = {0,0,1};
		vec3_t	org;
		VectorCopy( self->r.currentOrigin, org );
		org[2] -= 40;
		if ( self->client->ps.legsTimer > 3700 )
		{
//			G_PlayEffectID( G_EffectIndex( "env/sand_dive"  ), self->r.currentOrigin, up );
			G_PlayEffectID( G_EffectIndex( "env/sand_spray"  ), org, up );
		}
		else if ( self->client->ps.legsTimer > 1600 && self->client->ps.legsTimer < 1900 )
		{
			G_PlayEffectID( G_EffectIndex( "env/sand_spray"  ), org, up );
		}
		//G_PlayEffectID( G_EffectIndex( "env/sand_attack_breach" ), org, up );
	}

	SandCreature_HoldVictim( self );

	if ( !TIMER_Done( self, "pain" ) )
	{
		visible = qtrue;
	}
	else if ( !TIMER_Done( self, "attacking" ) )
	{
		visible = qtrue;
	}
	else
	{
		if ( self->activator )
		{//kill and remove the guy we ate
			SandCreature_EatVictim( self );
		}

		if ( self->enemy )
		{
			SandCreature_Chase();
		}
		else if ( (level.time - NPCS.NPCInfo->enemyLastSeenTime) < 5000 )//FIXME: should make this able to be variable
		{//we were alerted recently, move towards there and look for footsteps, etc.
			SandCreature_Hunt();
		}
		else
		{//no alerts, sleep and wake up only by alerts
			//FIXME: keeps chasing goalEntity even when it's already reached it!
			SandCreature_Sleep();
		}
	}
	NPC_UpdateAngles( qtrue, qtrue );
	if ( !visible )
	{
		self->client->ps.eFlags |= EF_NODRAW;
		self->s.eFlags |= EF_NODRAW;
	}
	else
	{
		self->client->ps.eFlags &= ~EF_NODRAW;
		self->s.eFlags &= ~EF_NODRAW;

		SandCreature_PushEnts();
	}
}

/* SP's NPC_BehaviorSet_SandCreature */
void NPC_BehaviorSet_SandCreature( int bState )
{
	switch( bState )
	{
	case BS_STAND_GUARD:
	case BS_PATROL:
	case BS_STAND_AND_SHOOT:
	case BS_HUNT_AND_KILL:
	case BS_DEFAULT:
		NPC_BSSandCreature_Default();
		break;
	default:
		NPC_BehaviorSet_Default( bState );
		break;
	}
}

//FIXME: need pain behavior of sticking up through ground, writhing and screaming
//FIXME: need death anim like pain, but flopping aside and staying above ground...
