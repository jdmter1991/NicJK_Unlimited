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

extern void G_GetBoltPosition( gentity_t *self, int boltIndex, vec3_t pos, int modelIndex );

// These define the working combat range for these suckers
#define MIN_DISTANCE		128
#define MIN_DISTANCE_SQR	( MIN_DISTANCE * MIN_DISTANCE )

#define MAX_DISTANCE		1024
#define MAX_DISTANCE_SQR	( MAX_DISTANCE * MAX_DISTANCE )

#define LSTATE_CLEAR		0
#define LSTATE_WAITING		1

// NicJK campaign: SP's rancor spawnflags (OpenJK code/game/AI_Rancor.cpp)
#define SPF_RANCOR_MUTANT	1
#define SPF_RANCOR_FASTKILL	2

extern qboolean G_EntIsBreakable( int entityNum );
extern void G_UcmdMoveForDir( gentity_t *self, usercmd_t *cmd, vec3_t dir );
extern void G_SoundOnEnt( gentity_t *ent, soundChannel_t channel, const char *soundPath );

// NicJK campaign: SP's rancor AI only runs in the campaign gametype; every other gametype keeps the MP rancor
static qboolean Rancor_SPMode( void )
{
	return (level.gametype == GT_SINGLE_PLAYER) ? qtrue : qfalse;
}

// NicJK campaign: SP's mutant rancor (spawnflags&1, which SP's NPC_SetMiscDefaultData sets for "mutant_rancor")
static qboolean Rancor_IsMutant( gentity_t *self )
{
	if ( !Rancor_SPMode() || !self )
	{
		return qfalse;
	}
	if ( (self->spawnflags&SPF_RANCOR_MUTANT) )
	{
		return qtrue;
	}
	if ( self->NPC_type && !Q_stricmp( "mutant_rancor", self->NPC_type ) )
	{
		return qtrue;
	}
	return qfalse;
}

// NicJK campaign: SP's g_spskill (0-2) is MP's g_npcspskill
static int Rancor_Skill( void )
{
	if ( g_npcspskill.integer < 0 )
	{
		return 0;
	}
	if ( g_npcspskill.integer > 2 )
	{
		return 2;
	}
	return g_npcspskill.integer;
}

static qboolean Rancor_IsFastKill( gentity_t *self )
{
	return (Rancor_SPMode() && self && (self->spawnflags&SPF_RANCOR_FASTKILL)) ? qtrue : qfalse;
}

// NicJK campaign: SP's "s.number == 0" (the player) for co-op - any human client, never just client 0
static qboolean Rancor_IsHuman( gentity_t *ent )
{
	return (ent && ent->client && ent->s.number < MAX_CLIENTS && !ent->NPC) ? qtrue : qfalse;
}

// NicJK campaign: SP's NPC->s.modelScale[]
static float Rancor_Scale( gentity_t *self, int axis )
{
	if ( self->modelScale[axis] > 0.0f )
	{
		return self->modelScale[axis];
	}
	return 1.0f;
}

// NicJK campaign: SP's global "player" for co-op - the nearest living human client
static gentity_t *Rancor_NearestPlayer( gentity_t *self )
{
	gentity_t	*best = NULL;
	float		bestDistSq = 0;
	int			i;

	for ( i = 0; i < level.maxclients && i < MAX_CLIENTS; i++ )
	{
		gentity_t *ent = &g_entities[i];
		float distSq;
		if ( !ent->inuse || !Rancor_IsHuman( ent ) )
		{
			continue;
		}
		if ( ent->client->pers.connected != CON_CONNECTED
			|| ent->client->sess.sessionTeam == TEAM_SPECTATOR
			|| ent->health <= 0
			|| (ent->flags&FL_NOTARGET) )
		{
			continue;
		}
		distSq = DistanceSquared( ent->r.currentOrigin, self->r.currentOrigin );
		if ( !best || distSq < bestDistSq )
		{
			best = ent;
			bestDistSq = distSq;
		}
	}
	return best;
}

// NicJK campaign: SP's NPCInfo->blockedEntity - MP's gNPC_t has no such field, so it is kept here per rancor
static int rancorBlockedEnt[MAX_GENTITIES];//entity number + 1, 0 = none

static gentity_t *Rancor_GetBlocked( gentity_t *self )
{
	int num = rancorBlockedEnt[self->s.number] - 1;
	if ( num < 0 || num >= ENTITYNUM_WORLD )
	{
		return NULL;
	}
	return &g_entities[num];
}

static void Rancor_SetBlocked( gentity_t *self, gentity_t *blocker )
{
	rancorBlockedEnt[self->s.number] = blocker ? (blocker->s.number + 1) : 0;
}

// NicJK campaign: SP's gutBolt for the rancor is "*head_mouth" (SP g_client.cpp); MP's Rancor_SetBolts has no mouth bolt
static int Rancor_MouthBolt( gentity_t *self )
{
	int bolt = trap->G2API_AddBolt( self->ghoul2, 0, "*head_mouth" );
	if ( bolt < 0 )
	{
		bolt = self->client->renderInfo.headBolt;
	}
	return bolt;
}

void Rancor_SetBolts( gentity_t *self )
{
	if ( self && self->client )
	{
		renderInfo_t *ri = &self->client->renderInfo;
		ri->handRBolt = trap->G2API_AddBolt( self->ghoul2, 0, "*r_hand" );
		ri->handLBolt = trap->G2API_AddBolt( self->ghoul2, 0, "*l_hand" );
		ri->headBolt = trap->G2API_AddBolt( self->ghoul2, 0, "*head_eyes" );
		ri->torsoBolt = trap->G2API_AddBolt( self->ghoul2, 0, "jaw_bone" );
	}
}

/*
-------------------------
NPC_Rancor_Precache
-------------------------
*/
void NPC_Rancor_Precache( void )
{
	int i;
	// NicJK campaign: SP's idle noise picks snort_1..4
	for ( i = 1; i < 5; i ++ )
	{
		G_SoundIndex( va("sound/chars/rancor/snort_%d.wav", i) );
	}
	G_SoundIndex( "sound/chars/rancor/swipehit.wav" );
	G_SoundIndex( "sound/chars/rancor/chomp.wav" );
}

// NicJK campaign: SP's NPC_MutantRancor_Precache (fire breath)
void NPC_MutantRancor_Precache( void )
{
	G_SoundIndex( "sound/chars/rancor/breath_start.wav" );
	G_SoundIndex( "sound/chars/rancor/breath_loop.wav" );
	G_EffectIndex( "mrancor/breath" );
}


/*
-------------------------
Rancor_Idle
-------------------------
*/
void Rancor_Idle( void )
{
	NPCS.NPCInfo->localState = LSTATE_CLEAR;

	//If we have somewhere to go, then do that
	if ( UpdateGoal() )
	{
		NPCS.ucmd.buttons &= ~BUTTON_WALKING;
		NPC_MoveToGoal( qtrue );
	}
}


qboolean Rancor_CheckRoar( gentity_t *self )
{
	if ( !self->wait )
	{//haven't ever gotten mad yet
		self->wait = 1;//do this only once
		self->client->ps.eFlags2 |= EF2_ALERTED;
		NPC_SetAnim( self, SETANIM_BOTH, BOTH_STAND1TO2, SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD );
		TIMER_Set( self, "rageTime", self->client->ps.legsTimer );
		return qtrue;
	}
	return qfalse;
}
/*
-------------------------
Rancor_Patrol
-------------------------
*/
void Rancor_Patrol( void )
{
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

	if ( NPC_CheckEnemyExt( qtrue ) == qfalse )
	{
		Rancor_Idle();
		return;
	}
	Rancor_CheckRoar( NPCS.NPC );
	TIMER_Set( NPCS.NPC, "lookForNewEnemy", Q_irand( 5000, 15000 ) );
}

/*
-------------------------
Rancor_Move
-------------------------
*/
void Rancor_Move( qboolean visible )
{
	if ( NPCS.NPCInfo->localState != LSTATE_WAITING )
	{
		NPCS.NPCInfo->goalEntity = NPCS.NPC->enemy;
		if ( !NPC_MoveToGoal( qtrue ) )
		{
			NPCS.NPCInfo->consecutiveBlockedMoves++;
		}
		else
		{
			NPCS.NPCInfo->consecutiveBlockedMoves = 0;
		}
		NPCS.NPCInfo->goalRadius = MAX_DISTANCE;	// just get us within combat range
	}
}

//---------------------------------------------------------
extern void G_Knockdown( gentity_t *victim );
extern void G_Dismember( gentity_t *ent, gentity_t *enemy, vec3_t point, int limbType, float limbRollBase, float limbPitchBase, int deathAnim, qboolean postDeath );
extern float NPC_EntRangeFromBolt( gentity_t *targEnt, int boltIndex );
extern int NPC_GetEntsNearBolt( int *radiusEnts, float radius, int boltIndex, vec3_t boltOrg );

void Rancor_DropVictim( gentity_t *self )
{
	//FIXME: if Rancor dies, it should drop its victim.
	//FIXME: if Rancor is removed, it must remove its victim.
	if ( self->activator )
	{
		if ( self->activator->client )
		{
			self->activator->client->ps.eFlags2 &= ~EF2_HELD_BY_MONSTER;
			self->activator->client->ps.hasLookTarget = qfalse;
			self->activator->client->ps.lookTarget = ENTITYNUM_NONE;
			self->activator->client->ps.viewangles[ROLL] = 0;
			SetClientViewAngle( self->activator, self->activator->client->ps.viewangles );
			self->activator->r.currentAngles[PITCH] = self->activator->r.currentAngles[ROLL] = 0;
			G_SetAngles( self->activator, self->activator->r.currentAngles );
		}
		if ( self->activator->health <= 0 )
		{
			//if ( self->activator->s.number )
			{//never free player
				if ( self->count == 1 )
				{//in my hand, just drop them
					if ( self->activator->client )
					{
						self->activator->client->ps.legsTimer = self->activator->client->ps.torsoTimer = 0;
						//FIXME: ragdoll?
					}
				}
				else
				{
					if ( self->activator->client )
					{
						self->activator->client->ps.eFlags |= EF_NODRAW;//so his corpse doesn't drop out of me...
					}
					//G_FreeEntity( self->activator );
				}
			}
		}
		else
		{
			if ( self->activator->NPC )
			{//start thinking again
				self->activator->NPC->nextBStateThink = level.time;
			}
			//clear their anim and let them fall
			self->activator->client->ps.legsTimer = self->activator->client->ps.torsoTimer = 0;
		}
		if ( self->enemy == self->activator )
		{
			self->enemy = NULL;
		}
		// NicJK campaign: SP's "don't attack the player again for a bit" - any human client in co-op
		if ( Rancor_SPMode() && Rancor_IsHuman( self->activator ) )
		{
			TIMER_Set( self, "attackDebounce", Q_irand( 2000, 4000+((2-Rancor_Skill())*2000) ) );
		}
		self->activator = NULL;
	}
	self->count = 0;//drop him

	// NicJK campaign: MP's death path calls this when the rancor dies - stop SP's breath loop and forget its blocker
	if ( Rancor_SPMode() && self->health <= 0 )
	{
		self->s.loopSound = 0;//the breath loop is the rancor's only loop sound
		TIMER_Remove( self, "breathAttack" );
		Rancor_SetBlocked( self, NULL );
	}
}

void Rancor_Swing( qboolean tryGrab )
{
	int			radiusEntNums[128];
	int			numEnts;
	const float	radius = 88;
	const float	radiusSquared = (radius*radius);
	int			i;
	vec3_t		boltOrg;

	numEnts = NPC_GetEntsNearBolt( radiusEntNums, radius, NPCS.NPC->client->renderInfo.handRBolt, boltOrg );

	for ( i = 0; i < numEnts; i++ )
	{
		gentity_t *radiusEnt = &g_entities[radiusEntNums[i]];
		if ( !radiusEnt->inuse )
		{
			continue;
		}

		if ( radiusEnt == NPCS.NPC )
		{//Skip the rancor ent
			continue;
		}

		if ( radiusEnt->client == NULL )
		{//must be a client
			continue;
		}

		if ( (radiusEnt->client->ps.eFlags2&EF2_HELD_BY_MONSTER) )
		{//can't be one already being held
			continue;
		}

		if ( DistanceSquared( radiusEnt->r.currentOrigin, boltOrg ) <= radiusSquared )
		{
			if ( tryGrab
				&& NPCS.NPC->count != 1 //don't have one in hand or in mouth already - FIXME: allow one in hand and any number in mouth!
				&& radiusEnt->client->NPC_class != CLASS_RANCOR
				&& radiusEnt->client->NPC_class != CLASS_GALAKMECH
				&& radiusEnt->client->NPC_class != CLASS_ATST
				&& radiusEnt->client->NPC_class != CLASS_GONK
				&& radiusEnt->client->NPC_class != CLASS_R2D2
				&& radiusEnt->client->NPC_class != CLASS_R5D2
				&& radiusEnt->client->NPC_class != CLASS_MARK1
				&& radiusEnt->client->NPC_class != CLASS_MARK2
				&& radiusEnt->client->NPC_class != CLASS_MOUSE
				&& radiusEnt->client->NPC_class != CLASS_PROBE
				&& radiusEnt->client->NPC_class != CLASS_SEEKER
				&& radiusEnt->client->NPC_class != CLASS_REMOTE
				&& radiusEnt->client->NPC_class != CLASS_SENTRY
				&& radiusEnt->client->NPC_class != CLASS_INTERROGATOR
				&& radiusEnt->client->NPC_class != CLASS_VEHICLE )
			{//grab
				if ( NPCS.NPC->count == 2 )
				{//have one in my mouth, remove him
					TIMER_Remove( NPCS.NPC, "clearGrabbed" );
					Rancor_DropVictim( NPCS.NPC );
				}
				NPCS.NPC->enemy = radiusEnt;//make him my new best friend
				radiusEnt->client->ps.eFlags2 |= EF2_HELD_BY_MONSTER;
				//FIXME: this makes it so that the victim can't hit us with shots!  Just use activator or something
				radiusEnt->client->ps.hasLookTarget = qtrue;
				radiusEnt->client->ps.lookTarget = NPCS.NPC->s.number;
				NPCS.NPC->activator = radiusEnt;//remember him
				NPCS.NPC->count = 1;//in my hand
				//wait to attack
				TIMER_Set( NPCS.NPC, "attacking", NPCS.NPC->client->ps.legsTimer + Q_irand(500, 2500) );
				if ( radiusEnt->health > 0 && radiusEnt->pain )
				{//do pain on enemy
					radiusEnt->pain( radiusEnt, NPCS.NPC, 100 );
					//GEntity_PainFunc( radiusEnt, NPC, NPC, radiusEnt->r.currentOrigin, 0, MOD_CRUSH );
				}
				else if ( radiusEnt->client )
				{
					radiusEnt->client->ps.forceHandExtend = HANDEXTEND_NONE;
					radiusEnt->client->ps.forceHandExtendTime = 0;
					NPC_SetAnim( radiusEnt, SETANIM_BOTH, BOTH_SWIM_IDLE1, SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD );
				}
			}
			else
			{//smack
				vec3_t pushDir;
				vec3_t angs;

				G_Sound( radiusEnt, CHAN_AUTO, G_SoundIndex( "sound/chars/rancor/swipehit.wav" ) );
				//actually push the enemy
				/*
				//VectorSubtract( radiusEnt->r.currentOrigin, boltOrg, pushDir );
				VectorSubtract( radiusEnt->r.currentOrigin, NPC->r.currentOrigin, pushDir );
				pushDir[2] = Q_flrand( 100, 200 );
				VectorNormalize( pushDir );
				*/
				VectorCopy( NPCS.NPC->client->ps.viewangles, angs );
				angs[YAW] += flrand( 25, 50 );
				angs[PITCH] = flrand( -25, -15 );
				AngleVectors( angs, pushDir, NULL, NULL );
				if ( radiusEnt->client->NPC_class != CLASS_RANCOR
					&& radiusEnt->client->NPC_class != CLASS_ATST )
				{
					G_Damage( radiusEnt, NPCS.NPC, NPCS.NPC, vec3_origin, radiusEnt->r.currentOrigin, Q_irand( 25, 40 ), DAMAGE_NO_ARMOR|DAMAGE_NO_KNOCKBACK, MOD_MELEE );
					G_Throw( radiusEnt, pushDir, 250 );
					if ( radiusEnt->health > 0 )
					{//do pain on enemy
						G_Knockdown( radiusEnt );//, NPC, pushDir, 100, qtrue );
					}
				}
			}
		}
	}
}

void Rancor_Smash( void )
{
	int			radiusEntNums[128];
	int			numEnts;
	const float	radius = 128;
	const float	halfRadSquared = ((radius/2)*(radius/2));
	const float	radiusSquared = (radius*radius);
	float		distSq;
	int			i;
	vec3_t		boltOrg;

	AddSoundEvent( NPCS.NPC, NPCS.NPC->r.currentOrigin, 512, AEL_DANGER, qfalse );//, qtrue );

	numEnts = NPC_GetEntsNearBolt( radiusEntNums, radius, NPCS.NPC->client->renderInfo.handLBolt, boltOrg );

	for ( i = 0; i < numEnts; i++ )
	{
		gentity_t *radiusEnt = &g_entities[radiusEntNums[i]];
		if ( !radiusEnt->inuse )
		{
			continue;
		}

		if ( radiusEnt == NPCS.NPC )
		{//Skip the rancor ent
			continue;
		}

		if ( radiusEnt->client == NULL )
		{//must be a client
			continue;
		}

		if ( (radiusEnt->client->ps.eFlags2&EF2_HELD_BY_MONSTER) )
		{//can't be one being held
			continue;
		}

		distSq = DistanceSquared( radiusEnt->r.currentOrigin, boltOrg );
		if ( distSq <= radiusSquared )
		{
			G_Sound( radiusEnt, CHAN_AUTO, G_SoundIndex( "sound/chars/rancor/swipehit.wav" ) );
			if ( distSq < halfRadSquared )
			{//close enough to do damage, too
				G_Damage( radiusEnt, NPCS.NPC, NPCS.NPC, vec3_origin, radiusEnt->r.currentOrigin, Q_irand( 10, 25 ), DAMAGE_NO_ARMOR|DAMAGE_NO_KNOCKBACK, MOD_MELEE );
			}
			if ( radiusEnt->health > 0
				&& radiusEnt->client
				&& radiusEnt->client->NPC_class != CLASS_RANCOR
				&& radiusEnt->client->NPC_class != CLASS_ATST )
			{
				if ( distSq < halfRadSquared
					|| radiusEnt->client->ps.groundEntityNum != ENTITYNUM_NONE )
				{//within range of my fist or withing ground-shaking range and not in the air
					G_Knockdown( radiusEnt );//, NPC, vec3_origin, 100, qtrue );
				}
			}
		}
	}
}

void Rancor_Bite( void )
{
	int			radiusEntNums[128];
	int			numEnts;
	const float	radius = 100;
	const float	radiusSquared = (radius*radius);
	int			i;
	vec3_t		boltOrg;

	numEnts = NPC_GetEntsNearBolt( radiusEntNums, radius, NPCS.NPC->client->renderInfo.crotchBolt, boltOrg );//was gutBolt?

	for ( i = 0; i < numEnts; i++ )
	{
		gentity_t *radiusEnt = &g_entities[radiusEntNums[i]];
		if ( !radiusEnt->inuse )
		{
			continue;
		}

		if ( radiusEnt == NPCS.NPC )
		{//Skip the rancor ent
			continue;
		}

		if ( radiusEnt->client == NULL )
		{//must be a client
			continue;
		}

		if ( (radiusEnt->client->ps.eFlags2&EF2_HELD_BY_MONSTER) )
		{//can't be one already being held
			continue;
		}

		if ( DistanceSquared( radiusEnt->r.currentOrigin, boltOrg ) <= radiusSquared )
		{
			G_Damage( radiusEnt, NPCS.NPC, NPCS.NPC, vec3_origin, radiusEnt->r.currentOrigin, Q_irand( 15, 30 ), DAMAGE_NO_ARMOR|DAMAGE_NO_KNOCKBACK, MOD_MELEE );
			if ( radiusEnt->health <= 0 && radiusEnt->client )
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
					//radiusEnt->client->dismembered = qfalse;
					//FIXME: the limb should just disappear, cuz I ate it
					G_Dismember( radiusEnt, NPCS.NPC, radiusEnt->r.currentOrigin, hitLoc, 90, 0, radiusEnt->client->ps.torsoAnim, qtrue);
					//G_DoDismemberment( radiusEnt, radiusEnt->r.currentOrigin, MOD_SABER, 1000, hitLoc, qtrue );
				}
			}
			G_Sound( radiusEnt, CHAN_AUTO, G_SoundIndex( "sound/chars/rancor/chomp.wav" ) );
		}
	}
}
//------------------------------
extern void TossClientItems( gentity_t *self );
void Rancor_Attack( float distance, qboolean doCharge )
{

	if ( !TIMER_Exists( NPCS.NPC, "attacking" ) )
	{
		if ( NPCS.NPC->count == 2 && NPCS.NPC->activator )
		{
		}
		else if ( NPCS.NPC->count == 1 && NPCS.NPC->activator )
		{//holding enemy
			if ( NPCS.NPC->activator->health > 0 && Q_irand( 0, 1 ) )
			{//quick bite
				NPC_SetAnim( NPCS.NPC, SETANIM_BOTH, BOTH_ATTACK1, SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD );
				TIMER_Set( NPCS.NPC, "attack_dmg", 450 );
			}
			else
			{//full eat
				NPC_SetAnim( NPCS.NPC, SETANIM_BOTH, BOTH_ATTACK3, SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD );
				TIMER_Set( NPCS.NPC, "attack_dmg", 900 );
				//Make victim scream in fright
				if ( NPCS.NPC->activator->health > 0 && NPCS.NPC->activator->client )
				{
					G_AddEvent( NPCS.NPC->activator, Q_irand(EV_DEATH1, EV_DEATH3), 0 );
					NPC_SetAnim( NPCS.NPC->activator, SETANIM_TORSO, BOTH_FALLDEATH1, SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD );
					if ( NPCS.NPC->activator->NPC )
					{//no more thinking for you
						TossClientItems( NPCS.NPC );
						NPCS.NPC->activator->NPC->nextBStateThink = Q3_INFINITE;
					}
				}
			}
		}
		else if ( NPCS.NPC->enemy->health > 0 && doCharge )
		{//charge
			vec3_t	fwd, yawAng;
			VectorSet( yawAng, 0, NPCS.NPC->client->ps.viewangles[YAW], 0 );
			AngleVectors( yawAng, fwd, NULL, NULL );
			VectorScale( fwd, distance*1.5f, NPCS.NPC->client->ps.velocity );
			NPCS.NPC->client->ps.velocity[2] = 150;
			NPCS.NPC->client->ps.groundEntityNum = ENTITYNUM_NONE;

			NPC_SetAnim( NPCS.NPC, SETANIM_BOTH, BOTH_MELEE2, SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD );
			TIMER_Set( NPCS.NPC, "attack_dmg", 1250 );
		}
		else if ( !Q_irand(0, 1) )
		{//smash
			NPC_SetAnim( NPCS.NPC, SETANIM_BOTH, BOTH_MELEE1, SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD );
			TIMER_Set( NPCS.NPC, "attack_dmg", 1000 );
		}
		else
		{//try to grab
			NPC_SetAnim( NPCS.NPC, SETANIM_BOTH, BOTH_ATTACK2, SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD );
			TIMER_Set( NPCS.NPC, "attack_dmg", 1000 );
		}

		TIMER_Set( NPCS.NPC, "attacking", NPCS.NPC->client->ps.legsTimer + Q_flrand(0.0f, 1.0f) * 200 );
	}

	// Need to do delayed damage since the attack animations encapsulate multiple mini-attacks

	if ( TIMER_Done2( NPCS.NPC, "attack_dmg", qtrue ) )
	{
		vec3_t shakePos;
		switch ( NPCS.NPC->client->ps.legsAnim )
		{
		case BOTH_MELEE1:
			Rancor_Smash();
			G_GetBoltPosition( NPCS.NPC, NPCS.NPC->client->renderInfo.handLBolt, shakePos, 0 );
			G_ScreenShake( shakePos, NULL, 4.0f, 1000, qfalse );
			//CGCam_Shake( 1.0f*playerDist/128.0f, 1000 );
			break;
		case BOTH_MELEE2:
			Rancor_Bite();
			TIMER_Set( NPCS.NPC, "attack_dmg2", 450 );
			break;
		case BOTH_ATTACK1:
			if ( NPCS.NPC->count == 1 && NPCS.NPC->activator )
			{
				G_Damage( NPCS.NPC->activator, NPCS.NPC, NPCS.NPC, vec3_origin, NPCS.NPC->activator->r.currentOrigin, Q_irand( 25, 40 ), DAMAGE_NO_ARMOR|DAMAGE_NO_KNOCKBACK, MOD_MELEE );
				if ( NPCS.NPC->activator->health <= 0 )
				{//killed him
					//make it look like we bit his head off
					//NPC->activator->client->dismembered = qfalse;
					G_Dismember( NPCS.NPC->activator, NPCS.NPC, NPCS.NPC->activator->r.currentOrigin, G2_MODELPART_HEAD, 90, 0, NPCS.NPC->activator->client->ps.torsoAnim, qtrue);
					//G_DoDismemberment( NPC->activator, NPC->activator->r.currentOrigin, MOD_SABER, 1000, HL_HEAD, qtrue );
					NPCS.NPC->activator->client->ps.forceHandExtend = HANDEXTEND_NONE;
					NPCS.NPC->activator->client->ps.forceHandExtendTime = 0;
					NPC_SetAnim( NPCS.NPC->activator, SETANIM_BOTH, BOTH_SWIM_IDLE1, SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD );
				}
				G_Sound( NPCS.NPC->activator, CHAN_AUTO, G_SoundIndex( "sound/chars/rancor/chomp.wav" ) );
			}
			break;
		case BOTH_ATTACK2:
			//try to grab
			Rancor_Swing( qtrue );
			break;
		case BOTH_ATTACK3:
			if ( NPCS.NPC->count == 1 && NPCS.NPC->activator )
			{
				//cut in half
				if ( NPCS.NPC->activator->client )
				{
					//NPC->activator->client->dismembered = qfalse;
					G_Dismember( NPCS.NPC->activator, NPCS.NPC, NPCS.NPC->activator->r.currentOrigin, G2_MODELPART_WAIST, 90, 0, NPCS.NPC->activator->client->ps.torsoAnim, qtrue);
					//G_DoDismemberment( NPC->activator, NPC->enemy->r.currentOrigin, MOD_SABER, 1000, HL_WAIST, qtrue );
				}
				//KILL
				G_Damage( NPCS.NPC->activator, NPCS.NPC, NPCS.NPC, vec3_origin, NPCS.NPC->activator->r.currentOrigin, NPCS.NPC->enemy->health+10, DAMAGE_NO_PROTECTION|DAMAGE_NO_ARMOR|DAMAGE_NO_KNOCKBACK|DAMAGE_NO_HIT_LOC, MOD_MELEE );//, HL_NONE );//
				if ( NPCS.NPC->activator->client )
				{
					NPCS.NPC->activator->client->ps.forceHandExtend = HANDEXTEND_NONE;
					NPCS.NPC->activator->client->ps.forceHandExtendTime = 0;
					NPC_SetAnim( NPCS.NPC->activator, SETANIM_BOTH, BOTH_SWIM_IDLE1, SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD );
				}
				TIMER_Set( NPCS.NPC, "attack_dmg2", 1350 );
				G_Sound( NPCS.NPC->activator, CHAN_AUTO, G_SoundIndex( "sound/chars/rancor/swipehit.wav" ) );
				G_AddEvent( NPCS.NPC->activator, EV_JUMP, NPCS.NPC->activator->health );
			}
			break;
		}
	}
	else if ( TIMER_Done2( NPCS.NPC, "attack_dmg2", qtrue ) )
	{
		switch ( NPCS.NPC->client->ps.legsAnim )
		{
		case BOTH_MELEE1:
			break;
		case BOTH_MELEE2:
			Rancor_Bite();
			break;
		case BOTH_ATTACK1:
			break;
		case BOTH_ATTACK2:
			break;
		case BOTH_ATTACK3:
			if ( NPCS.NPC->count == 1 && NPCS.NPC->activator )
			{//swallow victim
				G_Sound( NPCS.NPC->activator, CHAN_AUTO, G_SoundIndex( "sound/chars/rancor/chomp.wav" ) );
				//FIXME: sometimes end up with a live one in our mouths?
				//just make sure they're dead
				if ( NPCS.NPC->activator->health > 0 )
				{
					//cut in half
					//NPC->activator->client->dismembered = qfalse;
					G_Dismember( NPCS.NPC->activator, NPCS.NPC, NPCS.NPC->activator->r.currentOrigin, G2_MODELPART_WAIST, 90, 0, NPCS.NPC->activator->client->ps.torsoAnim, qtrue);
					//G_DoDismemberment( NPC->activator, NPC->enemy->r.currentOrigin, MOD_SABER, 1000, HL_WAIST, qtrue );
					//KILL
					G_Damage( NPCS.NPC->activator, NPCS.NPC, NPCS.NPC, vec3_origin, NPCS.NPC->activator->r.currentOrigin, NPCS.NPC->enemy->health+10, DAMAGE_NO_PROTECTION|DAMAGE_NO_ARMOR|DAMAGE_NO_KNOCKBACK|DAMAGE_NO_HIT_LOC, MOD_MELEE );//, HL_NONE );
					NPCS.NPC->activator->client->ps.forceHandExtend = HANDEXTEND_NONE;
					NPCS.NPC->activator->client->ps.forceHandExtendTime = 0;
					NPC_SetAnim( NPCS.NPC->activator, SETANIM_BOTH, BOTH_SWIM_IDLE1, SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD );
					G_AddEvent( NPCS.NPC->activator, EV_JUMP, NPCS.NPC->activator->health );
				}
				if ( NPCS.NPC->activator->client )
				{//*sigh*, can't get tags right, just remove them?
					NPCS.NPC->activator->client->ps.eFlags |= EF_NODRAW;
				}
				NPCS.NPC->count = 2;
				TIMER_Set( NPCS.NPC, "clearGrabbed", 2600 );
			}
			break;
		}
	}
	else if ( NPCS.NPC->client->ps.legsAnim == BOTH_ATTACK2 )
	{
		if ( NPCS.NPC->client->ps.legsTimer >= 1200 && NPCS.NPC->client->ps.legsTimer <= 1350 )
		{
			if ( Q_irand( 0, 2 ) )
			{
				Rancor_Swing( qfalse );
			}
			else
			{
				Rancor_Swing( qtrue );
			}
		}
		else if ( NPCS.NPC->client->ps.legsTimer >= 1100 && NPCS.NPC->client->ps.legsTimer <= 1550 )
		{
			Rancor_Swing( qtrue );
		}
	}

	// Just using this to remove the attacking flag at the right time
	TIMER_Done2( NPCS.NPC, "attacking", qtrue );
}

//----------------------------------
void Rancor_Combat( void )
{
	if ( NPCS.NPC->count )
	{//holding my enemy
		if ( TIMER_Done2( NPCS.NPC, "takingPain", qtrue ))
		{
			NPCS.NPCInfo->localState = LSTATE_CLEAR;
		}
		else
		{
			Rancor_Attack( 0, qfalse );
		}
		NPC_UpdateAngles( qtrue, qtrue );
		return;
	}
	// If we cannot see our target or we have somewhere to go, then do that
	if ( !NPC_ClearLOS4( NPCS.NPC->enemy ) )//|| UpdateGoal( ))
	{
		NPCS.NPCInfo->combatMove = qtrue;
		NPCS.NPCInfo->goalEntity = NPCS.NPC->enemy;
		NPCS.NPCInfo->goalRadius = MIN_DISTANCE;//MAX_DISTANCE;	// just get us within combat range

		if ( !NPC_MoveToGoal( qtrue ) )
		{//couldn't go after him?  Look for a new one
			TIMER_Set( NPCS.NPC, "lookForNewEnemy", 0 );
			NPCS.NPCInfo->consecutiveBlockedMoves++;
		}
		else
		{
			NPCS.NPCInfo->consecutiveBlockedMoves = 0;
		}
		return;
	}

	// Sometimes I have problems with facing the enemy I'm attacking, so force the issue so I don't look dumb
	NPC_FaceEnemy( qtrue );

	{
		float	distance;
		qboolean	advance;
		qboolean	doCharge;

		distance	= Distance( NPCS.NPC->r.currentOrigin, NPCS.NPC->enemy->r.currentOrigin );
		advance = (qboolean)( distance > (NPCS.NPC->r.maxs[0]+MIN_DISTANCE) ? qtrue : qfalse  );
		doCharge = qfalse;

		if ( advance )
		{//have to get closer
			vec3_t	yawOnlyAngles;
			VectorSet( yawOnlyAngles, 0, NPCS.NPC->r.currentAngles[YAW], 0 );
			if ( NPCS.NPC->enemy->health > 0
				&& fabs(distance-250) <= 80
				&& InFOV3( NPCS.NPC->enemy->r.currentOrigin, NPCS.NPC->r.currentOrigin, yawOnlyAngles, 30, 30 ) )
			{
				if ( !Q_irand( 0, 9 ) )
				{//go for the charge
					doCharge = qtrue;
					advance = qfalse;
				}
			}
		}

		if (( advance /*|| NPCInfo->localState == LSTATE_WAITING*/ ) && TIMER_Done( NPCS.NPC, "attacking" )) // waiting monsters can't attack
		{
			if ( TIMER_Done2( NPCS.NPC, "takingPain", qtrue ))
			{
				NPCS.NPCInfo->localState = LSTATE_CLEAR;
			}
			else
			{
				Rancor_Move( qtrue );
			}
		}
		else
		{
			Rancor_Attack( distance, doCharge );
		}
	}
}

/*
-------------------------
NPC_Rancor_Pain
-------------------------
*/
void NPC_Rancor_Pain( gentity_t *self, gentity_t *attacker, int damage )
{
	qboolean hitByRancor = qfalse;
	const qboolean spMode = Rancor_SPMode();

	if ( spMode )
	{// NicJK campaign: SP's pain gates
		if ( self->NPC && self->NPC->ignorePain )
		{
			return;
		}
		if ( !TIMER_Done( self, "breathAttack" ) )
		{//nothing interrupts breath attack
			return;
		}
		TIMER_Remove( self, "confusionTime" );
	}

	if ( attacker&&attacker->client&&attacker->client->NPC_class==CLASS_RANCOR )
	{
		hitByRancor = qtrue;
	}
	if ( spMode )
	{// NicJK campaign: SP's enemy switch (SP's "attacked by player" is any human client in co-op)
		if ( attacker
			&& attacker->inuse
			&& attacker != self->enemy
			&& !(attacker->flags&FL_NOTARGET)
			&& !self->count )
		{
			if ( (Rancor_IsHuman( attacker )&&!Q_irand(0,3))
				|| !self->enemy
				|| self->enemy->health == 0
				|| (self->enemy->client&&self->enemy->client->NPC_class == CLASS_RANCOR)
				|| (!Q_irand(0, 4 ) && DistanceSquared( attacker->r.currentOrigin, self->r.currentOrigin ) < DistanceSquared( self->enemy->r.currentOrigin, self->r.currentOrigin )) )
			{
				self->lastEnemy = self->enemy;
				G_SetEnemy( self, attacker );
				if ( self->enemy != self->lastEnemy )
				{//clear this so that we only sniff the player the first time we pick them up
					self->useDebounceTime = 0;
				}
				TIMER_Set( self, "lookForNewEnemy", Q_irand( 5000, 15000 ) );
				if ( hitByRancor )
				{//stay mad at this Rancor for 2-5 secs before looking for other enemies
					TIMER_Set( self, "rancorInfight", Q_irand( 2000, 5000 ) );
				}
			}
		}
	}
	else if ( attacker
		&& attacker->inuse
		&& attacker != self->enemy
		&& !(attacker->flags&FL_NOTARGET) )
	{
		if ( !self->count )
		{
			if ( (!attacker->s.number&&!Q_irand(0,3))
				|| !self->enemy
				|| self->enemy->health == 0
				|| (self->enemy->client&&self->enemy->client->NPC_class == CLASS_RANCOR)
				|| (self->NPC && self->NPC->consecutiveBlockedMoves>=10 && DistanceSquared( attacker->r.currentOrigin, self->r.currentOrigin ) < DistanceSquared( self->enemy->r.currentOrigin, self->r.currentOrigin )) )
			{//if my enemy is dead (or attacked by player) and I'm not still holding/eating someone, turn on the attacker
				//FIXME: if can't nav to my enemy, take this guy if I can nav to him
				G_SetEnemy( self, attacker );
				TIMER_Set( self, "lookForNewEnemy", Q_irand( 5000, 15000 ) );
				if ( hitByRancor )
				{//stay mad at this Rancor for 2-5 secs before looking for attacker enemies
					TIMER_Set( self, "rancorInfight", Q_irand( 2000, 5000 ) );
				}

			}
		}
	}
	if ( (hitByRancor|| (self->count==1&&self->activator&&!Q_irand(0,4)) || Q_irand( 0, 200 ) < damage )//hit by rancor, hit while holding live victim, or took a lot of damage
		&& self->client->ps.legsAnim != BOTH_STAND1TO2
		&& TIMER_Done( self, "takingPain" ) )
	{
		if ( !Rancor_CheckRoar( self ) )
		{
			if ( self->client->ps.legsAnim != BOTH_MELEE1
				&& self->client->ps.legsAnim != BOTH_MELEE2
				&& self->client->ps.legsAnim != BOTH_ATTACK2
				&& (!spMode || (self->client->ps.legsAnim != BOTH_ATTACK10 && self->client->ps.legsAnim != BOTH_ATTACK11)) )// NicJK campaign: SP's high grabs
			{//cant interrupt one of the big attack anims
				/*
				if ( self->count != 1
					|| attacker == self->activator
					|| (self->client->ps.legsAnim != BOTH_ATTACK1&&self->client->ps.legsAnim != BOTH_ATTACK3) )
				*/
				{//if going to bite our victim, only victim can interrupt that anim
					if ( self->health > 100 || hitByRancor )
					{
						TIMER_Remove( self, "attacking" );

						VectorCopy( self->NPC->lastPathAngles, self->s.angles );

						if ( self->count == 1 )
						{
							NPC_SetAnim( self, SETANIM_BOTH, BOTH_PAIN2, SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD );
						}
						else
						{
							NPC_SetAnim( self, SETANIM_BOTH, BOTH_PAIN1, SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD );
						}
						if ( spMode )
						{// NicJK campaign: SP's skill-scaled pain time
							TIMER_Set( self, "takingPain", self->client->ps.legsTimer+Q_irand(0, 500*(2-Rancor_Skill())) );
						}
						else
						{
							TIMER_Set( self, "takingPain", self->client->ps.legsTimer+Q_irand(0, 500) );
						}

						if ( self->NPC )
						{
							self->NPC->localState = LSTATE_WAITING;
						}
					}
				}
			}
		}
		//let go
		/*
		if ( !Q_irand( 0, 3 ) && self->count == 1 )
		{
			Rancor_DropVictim( self );
		}
		*/
	}
}

void Rancor_CheckDropVictim( void )
{
	vec3_t mins, maxs;
	vec3_t start, end;
	trace_t	trace;

	if ( Rancor_IsFastKill( NPCS.NPC )
		&& !Rancor_IsHuman( NPCS.NPC->activator ) )
	{// NicJK campaign: SP's FASTKILL rancor never drops an NPC victim
		return;
	}

	VectorSet( mins, NPCS.NPC->activator->r.mins[0]-1, NPCS.NPC->activator->r.mins[1]-1, 0 );
	VectorSet( maxs, NPCS.NPC->activator->r.maxs[0]+1, NPCS.NPC->activator->r.maxs[1]+1, 1 );
	VectorSet( start, NPCS.NPC->activator->r.currentOrigin[0], NPCS.NPC->activator->r.currentOrigin[1], NPCS.NPC->activator->r.absmin[2] );
	VectorSet( end, NPCS.NPC->activator->r.currentOrigin[0], NPCS.NPC->activator->r.currentOrigin[1], NPCS.NPC->activator->r.absmax[2]-1 );

	trap->Trace( &trace, start, mins, maxs, end, NPCS.NPC->activator->s.number, NPCS.NPC->activator->clipmask, qfalse, 0, 0 );
	if ( !trace.allsolid && !trace.startsolid && trace.fraction >= 1.0f )
	{
		Rancor_DropVictim( NPCS.NPC );
	}
}

//if he's stepping on things then crush them -rww
void Rancor_Crush(void)
{
	gentity_t *crush;

	if (!NPCS.NPC ||
		!NPCS.NPC->client ||
		NPCS.NPC->client->ps.groundEntityNum >= ENTITYNUM_WORLD)
	{ //nothing to crush
		return;
	}

	crush = &g_entities[NPCS.NPC->client->ps.groundEntityNum];
	if (crush->inuse && crush->client && !crush->localAnimIndex)
	{ //a humanoid, smash them good.
		G_Damage(crush, NPCS.NPC, NPCS.NPC, NULL, NPCS.NPC->r.currentOrigin, 200, 0, MOD_CRUSH);
	}
}

//==========================================================================
// NicJK campaign: SP's rancor AI (OpenJK code/game/AI_Rancor.cpp), GT_SINGLE_PLAYER only.
// The mutant rancor's fire breath, bigger smash/swipe/bite, FASTKILL, the ATTACK5 double swipe,
// high grabs (ATTACK10/11), sniffing/dropping a grabbed player, smashing breakables in its way,
// and SP's fuller Rancor_Move. Every other gametype keeps the MP rancor above untouched.
//==========================================================================
static void Rancor_SP_Attack( float distance, qboolean doCharge, qboolean aimAtBlockedEntity );

// NicJK campaign: SP centers a blocker on its origin brush or its mins/maxs; MP's absmin/absmax covers both
static void Rancor_SP_EntCenter( gentity_t *ent, vec3_t center )
{
	VectorAdd( ent->r.absmin, ent->r.absmax, center );
	VectorScale( center, 0.5f, center );
}

// NicJK campaign: stand-in for SP's STEER::Seek (MP has no steering) - walk straight at dest, facing it
static void Rancor_SP_Seek( vec3_t dest )
{
	vec3_t dir;

	VectorSubtract( dest, NPCS.NPC->r.currentOrigin, dir );
	dir[2] = 0;
	if ( VectorNormalize( dir ) < 1.0f )
	{
		return;
	}
	NPCS.NPCInfo->desiredYaw = vectoyaw( dir );
	G_UcmdMoveForDir( NPCS.NPC, &NPCS.ucmd, dir );
}

// NicJK campaign: stand-in for SP's NPC_Touch blockedEntity (MP's NPC_Touch doesn't set one) - whatever
// breakable or client the rancor is walking into right now becomes its blocker
static void Rancor_SP_CheckBumped( void )
{
	gentity_t	*npc = NPCS.NPC;
	gentity_t	*other;
	trace_t		trace;
	vec3_t		fwd, rt, dir, end;

	if ( !NPCS.ucmd.forwardmove && !NPCS.ucmd.rightmove )
	{
		return;
	}
	if ( !TIMER_Done( npc, "blockedEntityIgnore" ) )
	{
		return;
	}
	AngleVectors( npc->r.currentAngles, fwd, rt, NULL );
	VectorScale( fwd, NPCS.ucmd.forwardmove, dir );
	VectorMA( dir, NPCS.ucmd.rightmove, rt, dir );
	dir[2] = 0;
	if ( VectorNormalize( dir ) < 0.001f )
	{
		return;
	}
	VectorMA( npc->r.currentOrigin, 32.0f, dir, end );
	trap->Trace( &trace, npc->r.currentOrigin, npc->r.mins, npc->r.maxs, end, npc->s.number, npc->clipmask, qfalse, 0, 0 );
	if ( trace.allsolid || trace.startsolid || trace.fraction >= 1.0f || trace.entityNum >= ENTITYNUM_WORLD )
	{
		return;
	}
	other = &g_entities[trace.entityNum];
	if ( other == Rancor_GetBlocked( npc ) || !other->inuse )
	{
		return;
	}
	if ( G_EntIsBreakable( other->s.number )
		|| (other->client && !(other->client->ps.eFlags2&EF2_HELD_BY_MONSTER)) )
	{
		Rancor_SetBlocked( npc, other );
	}
}

/*
-------------------------
Rancor_SP_CheckAhead (SP's Rancor_CheckAhead)
-------------------------
*/
static qboolean Rancor_SP_CheckAhead( vec3_t end )
{
	gentity_t	*npc = NPCS.NPC;
	trace_t		trace;
	int			clipmask = npc->clipmask|CONTENTS_BOTCLIP;
	vec3_t		bottom;

	//make sure our goal isn't underground (else the trace will fail)
	VectorSet( bottom, end[0], end[1], end[2]+npc->r.mins[2] );
	trap->Trace( &trace, end, NULL, NULL, bottom, npc->s.number, npc->clipmask, qfalse, 0, 0 );
	if ( trace.fraction < 1.0f )
	{//in the ground, raise it up
		end[2] -= npc->r.mins[2]*(1.0f-trace.fraction)-0.125f;
	}

	trap->Trace( &trace, npc->r.currentOrigin, npc->r.mins, npc->r.maxs, end, npc->s.number, clipmask, qfalse, 0, 0 );

	if ( trace.startsolid&&(trace.contents&CONTENTS_BOTCLIP) )
	{//started inside do not enter, so ignore them
		clipmask &= ~CONTENTS_BOTCLIP;
		trap->Trace( &trace, npc->r.currentOrigin, npc->r.mins, npc->r.maxs, end, npc->s.number, clipmask, qfalse, 0, 0 );
	}
	//Do a simple check
	if ( ( trace.allsolid == qfalse ) && ( trace.startsolid == qfalse ) && ( trace.fraction == 1.0f ) )
	{
		return qtrue;
	}

	if ( trace.entityNum < ENTITYNUM_WORLD
		&& G_EntIsBreakable( trace.entityNum ) )
	{//breakable brush in our way, walk into it (Rancor_SP_CheckBumped then makes it the blocker to smash)
		return qtrue;
	}

	//Aw screw it, always try to go straight at him if we can at all
	if ( trace.fraction >= 0.25f )
	{
		return qtrue;
	}

	return qfalse;
}

/*
-------------------------
Rancor_SP_Move (SP's Rancor_Move)
-------------------------
*/
static void Rancor_SP_Move( qboolean visible )
{
	gentity_t	*npc = NPCS.NPC;
	gNPC_t		*info = NPCS.NPCInfo;
	float		savYaw;
	qboolean	savWalking;
	vec3_t		dest;

	if ( info->localState == LSTATE_WAITING )
	{
		return;
	}

	info->goalEntity = npc->enemy;
	info->goalRadius = npc->r.maxs[0]+(MIN_DISTANCE*Rancor_Scale( npc, 0 ));	// just get us within combat range
	savYaw = info->desiredYaw;
	savWalking = (NPCS.ucmd.buttons&BUTTON_WALKING) ? qtrue : qfalse;
	if ( NPC_MoveToGoal( qtrue ) )
	{
		info->consecutiveBlockedMoves = 0;
		return;
	}
	info->consecutiveBlockedMoves++;

	//can't macro-nav, just head right for him
	if ( !info->goalEntity )
	{
		return;
	}
	VectorCopy( info->goalEntity->r.currentOrigin, dest );
	if ( Rancor_SP_CheckAhead( dest ) )
	{//use our temp move straight to goal check
		if ( !savWalking )
		{
			NPCS.ucmd.buttons &= ~BUTTON_WALKING;				// Unset from MoveToGoal()
		}
		Rancor_SP_Seek( dest );
	}
	else
	{//all else fails, look at him
		info->lockedDesiredYaw = info->desiredYaw = savYaw;
		if ( !Rancor_GetBlocked( npc ) && npc->enemy && trap->InPVS( npc->r.currentOrigin, npc->enemy->r.currentOrigin ) )
		{//nothing to destroy?  just go straight at goal dest
			qboolean horzClose = qfalse;
			if ( !savWalking )
			{
				NPCS.ucmd.buttons &= ~BUTTON_WALKING;				// Unset from MoveToGoal()
			}

			if ( DistanceHorizontal( npc->enemy->r.currentOrigin, npc->r.currentOrigin ) < (npc->r.maxs[0]+(MIN_DISTANCE*Rancor_Scale( npc, 0 ))) )
			{//close, just look at him
				horzClose = qtrue;
				NPC_FaceEnemy( qtrue );
			}
			else
			{//try to move towards him
				Rancor_SP_Seek( dest );
			}
			//let him know he should attack at random out of frustration?
			if ( info->goalEntity == npc->enemy )
			{
				if ( TIMER_Done( npc, "attacking" )
					&& TIMER_Done( npc, "frustrationAttack" ) )
				{
					float enemyDist = Distance( dest, npc->r.currentOrigin );
					if ( (!horzClose||!Q_irand(0,5))
						&& Q_irand( 0, 1 ) )
					{
						Rancor_SP_Attack( enemyDist, qtrue, qfalse );
					}
					else
					{
						Rancor_SP_Attack( enemyDist, qfalse, qfalse );
					}
					if ( horzClose )
					{
						TIMER_Set( npc, "frustrationAttack", Q_irand( 2000, 5000 ) );
					}
					else
					{
						TIMER_Set( npc, "frustrationAttack", Q_irand( 5000, 15000 ) );
					}
				}
			}
		}
	}
}

// NicJK campaign: SP's grab of a victim, done the MP way (EF2_HELD_BY_MONSTER + look target)
static qboolean Rancor_SP_CanGrab( gentity_t *radiusEnt )
{
	switch ( radiusEnt->client->NPC_class )
	{
	case CLASS_RANCOR:
	case CLASS_GALAKMECH:
	case CLASS_ATST:
	case CLASS_GONK:
	case CLASS_R2D2:
	case CLASS_R5D2:
	case CLASS_MARK1:
	case CLASS_MARK2:
	case CLASS_MOUSE:
	case CLASS_PROBE:
	case CLASS_SEEKER:
	case CLASS_REMOTE:
	case CLASS_SENTRY:
	case CLASS_INTERROGATOR:
	case CLASS_VEHICLE:
		return qfalse;
	default:
		return qtrue;
	}
}

// NicJK campaign: SP damages breakables the hand passes through (trace from the last hand pos to this one)
static void Rancor_SP_HitBreakables( vec3_t from, vec3_t boltOrg, vec3_t from2, int damage1, int damage2 )
{
	gentity_t	*npc = NPCS.NPC;
	trace_t		trace;

	trap->Trace( &trace, from, NULL, NULL, boltOrg, npc->s.number, CONTENTS_SOLID|CONTENTS_BODY, qfalse, 0, 0 );
	if ( G_EntIsBreakable( trace.entityNum ) )
	{
		G_Damage( &g_entities[trace.entityNum], npc, npc, vec3_origin, boltOrg, damage1, 0, MOD_MELEE );
	}
	else
	{//do an actual line trace, too
		trap->Trace( &trace, from2, NULL, NULL, boltOrg, npc->s.number, CONTENTS_SOLID|CONTENTS_BODY, qfalse, 0, 0 );
		if ( G_EntIsBreakable( trace.entityNum ) )
		{
			G_Damage( &g_entities[trace.entityNum], npc, npc, vec3_origin, boltOrg, damage2, 0, MOD_MELEE );
		}
	}
}

/*
-------------------------
Rancor_SP_Swing (SP's Rancor_Swing)
-------------------------
*/
static void Rancor_SP_Swing( int boltIndex, qboolean tryGrab )
{
	gentity_t	*npc = NPCS.NPC;
	int			radiusEntNums[128];
	int			numEnts;
	const float	radius = Rancor_IsMutant( npc ) ? 200 : 88;
	const float	radiusSquared = (radius*radius);
	int			i;
	vec3_t		boltOrg;
	vec3_t		originUp;
	vec3_t		lastHandPos;

	VectorCopy( npc->r.currentOrigin, originUp );
	originUp[2] += (npc->r.maxs[2]*0.75f);

	numEnts = NPC_GetEntsNearBolt( radiusEntNums, radius, boltIndex, boltOrg );

	//attacking a breakable brush: if the hand went through one, damage it
	VectorCopy( npc->pos3, lastHandPos );
	//remember pos3 for the trace from last hand pos to current hand pos next time
	VectorCopy( boltOrg, npc->pos3 );
	Rancor_SP_HitBreakables( lastHandPos, boltOrg, originUp, 100, 200 );

	for ( i = 0; i < numEnts; i++ )
	{
		gentity_t *radiusEnt = &g_entities[radiusEntNums[i]];
		if ( !radiusEnt->inuse )
		{
			continue;
		}

		if ( radiusEnt == npc )
		{//Skip the rancor ent
			continue;
		}

		if ( radiusEnt->client == NULL )
		{//must be a client
			continue;
		}

		if ( (radiusEnt->client->ps.eFlags2&EF2_HELD_BY_MONSTER) )
		{//can't be one already being held
			continue;
		}

		if ( (radiusEnt->s.eFlags&EF_NODRAW) )
		{//not if invisible
			continue;
		}

		if ( DistanceSquared( radiusEnt->r.currentOrigin, boltOrg ) <= radiusSquared )
		{
			if ( !trap->InPVS( radiusEnt->r.currentOrigin, npc->r.currentOrigin ) )
			{//don't grab anything that's in another PVS
				continue;
			}
			if ( tryGrab
				&& npc->count != 1 //don't have one in hand or in mouth already
				&& Rancor_SP_CanGrab( radiusEnt ) )
			{//grab
				if ( npc->count == 2 )
				{//have one in my mouth, remove him
					TIMER_Remove( npc, "clearGrabbed" );
					Rancor_DropVictim( npc );
				}
				npc->enemy = radiusEnt;//make him my new best friend
				radiusEnt->client->ps.eFlags2 |= EF2_HELD_BY_MONSTER;
				radiusEnt->client->ps.hasLookTarget = qtrue;
				radiusEnt->client->ps.lookTarget = npc->s.number;
				npc->activator = radiusEnt;//remember him
				npc->count = 1;//in my hand
				//wait to attack
				TIMER_Set( npc, "attacking", npc->client->ps.legsTimer + Q_irand(500, 2500) );
				if ( radiusEnt->health > 0 && radiusEnt->pain )
				{//do pain on enemy
					radiusEnt->pain( radiusEnt, npc, 100 );
				}
				else if ( radiusEnt->client )
				{
					radiusEnt->client->ps.forceHandExtend = HANDEXTEND_NONE;
					radiusEnt->client->ps.forceHandExtendTime = 0;
					NPC_SetAnim( radiusEnt, SETANIM_BOTH, BOTH_SWIM_IDLE1, SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD );
				}
			}
			else
			{//smack
				vec3_t pushDir;
				vec3_t angs;

				G_Sound( radiusEnt, CHAN_AUTO, G_SoundIndex( "sound/chars/rancor/swipehit.wav" ) );
				if ( Rancor_IsFastKill( npc )
					&& !Rancor_IsHuman( radiusEnt ) )
				{
					G_Damage( radiusEnt, npc, npc, vec3_origin, boltOrg, radiusEnt->health+1000, (DAMAGE_NO_KNOCKBACK|DAMAGE_NO_PROTECTION), MOD_MELEE );
				}
				//actually push the enemy
				VectorCopy( npc->client->ps.viewangles, angs );
				angs[YAW] += flrand( 25, 50 );
				angs[PITCH] = flrand( -25, -15 );
				AngleVectors( angs, pushDir, NULL, NULL );
				if ( radiusEnt->client->NPC_class != CLASS_RANCOR
					&& radiusEnt->client->NPC_class != CLASS_ATST
					&& !(radiusEnt->flags&FL_NO_KNOCKBACK) )
				{
					G_Throw( radiusEnt, pushDir, 250 );
					if ( radiusEnt->health > 0 )
					{//do pain on enemy
						G_Knockdown( radiusEnt );//SP: , NPC, pushDir, 100, qtrue
					}
				}
			}
		}
	}
}

/*
-------------------------
Rancor_SP_Smash (SP's Rancor_Smash)
-------------------------
*/
static void Rancor_SP_Smash( void )
{
	gentity_t	*npc = NPCS.NPC;
	int			radiusEntNums[128];
	int			numEnts;
	const qboolean mutant = Rancor_IsMutant( npc );
	const float	radius = mutant ? 256 : 128;
	const float	halfRadSquared = ((radius/2)*(radius/2));
	const float	radiusSquared = (radius*radius);
	float		distSq;
	int			i;
	vec3_t		boltOrg;
	vec3_t		lastHandPos;

	AddSoundEvent( npc, npc->r.currentOrigin, 512, AEL_DANGER, qfalse );

	numEnts = NPC_GetEntsNearBolt( radiusEntNums, radius, npc->client->renderInfo.handLBolt, boltOrg );

	//attacking a breakable brush: if the fist went through one, damage it (SP traces this one fist-to-last-pos)
	VectorCopy( npc->pos3, lastHandPos );
	VectorCopy( boltOrg, npc->pos3 );
	{
		trace_t trace;
		trap->Trace( &trace, boltOrg, NULL, NULL, lastHandPos, npc->s.number, CONTENTS_SOLID|CONTENTS_BODY, qfalse, 0, 0 );
		if ( G_EntIsBreakable( trace.entityNum ) )
		{
			G_Damage( &g_entities[trace.entityNum], npc, npc, vec3_origin, boltOrg, 200, 0, MOD_MELEE );
		}
		else
		{
			trap->Trace( &trace, npc->r.currentOrigin, NULL, NULL, boltOrg, npc->s.number, CONTENTS_SOLID|CONTENTS_BODY, qfalse, 0, 0 );
			if ( G_EntIsBreakable( trace.entityNum ) )
			{
				G_Damage( &g_entities[trace.entityNum], npc, npc, vec3_origin, boltOrg, 200, 0, MOD_MELEE );
			}
		}
	}

	for ( i = 0; i < numEnts; i++ )
	{
		gentity_t *radiusEnt = &g_entities[radiusEntNums[i]];
		if ( !radiusEnt->inuse )
		{
			continue;
		}

		if ( radiusEnt == npc )
		{//Skip the rancor ent
			continue;
		}

		if ( radiusEnt->client == NULL )
		{//must be a client
			if ( G_EntIsBreakable( radiusEnt->s.number ) )
			{//damage breakables within range, but not as much
				if ( !Q_irand( 0, 1 ) )
				{
					G_Damage( radiusEnt, npc, npc, vec3_origin, radiusEnt->r.currentOrigin, 100, 0, MOD_MELEE );
				}
			}
			continue;
		}

		if ( (radiusEnt->client->ps.eFlags2&EF2_HELD_BY_MONSTER) )
		{//can't be one being held
			continue;
		}

		if ( (radiusEnt->s.eFlags&EF_NODRAW) )
		{//not if invisible
			continue;
		}

		distSq = DistanceSquared( radiusEnt->r.currentOrigin, boltOrg );
		if ( distSq <= radiusSquared )
		{
			if ( distSq < halfRadSquared )
			{//close enough to do damage, too
				G_Sound( radiusEnt, CHAN_AUTO, G_SoundIndex( "sound/chars/rancor/swipehit.wav" ) );
				if ( Rancor_IsFastKill( npc )
					&& !Rancor_IsHuman( radiusEnt ) )
				{
					G_Damage( radiusEnt, npc, npc, vec3_origin, boltOrg, radiusEnt->health+1000, (DAMAGE_NO_KNOCKBACK|DAMAGE_NO_PROTECTION), MOD_MELEE );
				}
				else if ( mutant )
				{//more damage
					G_Damage( radiusEnt, npc, npc, vec3_origin, radiusEnt->r.currentOrigin, Q_irand( 40, 55 ), DAMAGE_NO_KNOCKBACK, MOD_MELEE );
				}
				else
				{
					G_Damage( radiusEnt, npc, npc, vec3_origin, radiusEnt->r.currentOrigin, Q_irand( 10, 25 ), DAMAGE_NO_KNOCKBACK, MOD_MELEE );
				}
			}
			if ( radiusEnt->health > 0
				&& radiusEnt->client
				&& radiusEnt->client->NPC_class != CLASS_RANCOR
				&& radiusEnt->client->NPC_class != CLASS_ATST )
			{
				if ( distSq < halfRadSquared
					|| radiusEnt->client->ps.groundEntityNum != ENTITYNUM_NONE )
				{//within range of my fist or within ground-shaking range and not in the air
					G_Knockdown( radiusEnt );//SP: strength 500 (mutant) or 200-350 - MP's G_Knockdown has no strength
				}
			}
		}
	}
}

/*
-------------------------
Rancor_SP_Bite (SP's Rancor_Bite)
-------------------------
*/
static void Rancor_SP_Bite( void )
{
	gentity_t	*npc = NPCS.NPC;
	int			radiusEntNums[128];
	int			numEnts;
	const float	radius = 100;
	const float	radiusSquared = (radius*radius);
	int			i;
	vec3_t		boltOrg;

	numEnts = NPC_GetEntsNearBolt( radiusEntNums, radius, Rancor_MouthBolt( npc ), boltOrg );

	for ( i = 0; i < numEnts; i++ )
	{
		gentity_t *radiusEnt = &g_entities[radiusEntNums[i]];
		if ( !radiusEnt->inuse )
		{
			continue;
		}

		if ( radiusEnt == npc )
		{//Skip the rancor ent
			continue;
		}

		if ( radiusEnt->client == NULL )
		{//must be a client
			continue;
		}

		if ( (radiusEnt->client->ps.eFlags2&EF2_HELD_BY_MONSTER) )
		{//can't be one already being held
			continue;
		}

		if ( (radiusEnt->s.eFlags&EF_NODRAW) )
		{//not if invisible
			continue;
		}

		if ( DistanceSquared( radiusEnt->r.currentOrigin, boltOrg ) <= radiusSquared )
		{
			if ( Rancor_IsFastKill( npc )
				&& !Rancor_IsHuman( radiusEnt ) )
			{
				G_Damage( radiusEnt, npc, npc, vec3_origin, radiusEnt->r.currentOrigin, radiusEnt->health+1000, (DAMAGE_NO_KNOCKBACK|DAMAGE_NO_PROTECTION), MOD_MELEE );
			}
			else if ( Rancor_IsMutant( npc ) )
			{//more damage
				G_Damage( radiusEnt, npc, npc, vec3_origin, radiusEnt->r.currentOrigin, Q_irand( 35, 50 ), DAMAGE_NO_KNOCKBACK, MOD_MELEE );
			}
			else
			{
				G_Damage( radiusEnt, npc, npc, vec3_origin, radiusEnt->r.currentOrigin, Q_irand( 15, 30 ), DAMAGE_NO_KNOCKBACK, MOD_MELEE );
			}
			if ( radiusEnt->health <= 0 && radiusEnt->client )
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
					G_Dismember( radiusEnt, npc, radiusEnt->r.currentOrigin, hitLoc, 90, 0, radiusEnt->client->ps.torsoAnim, qtrue);
				}
			}
			G_Sound( radiusEnt, CHAN_AUTO, G_SoundIndex( "sound/chars/rancor/chomp.wav" ) );
		}
	}
}

// NicJK campaign: SP's "don't attack the player again for a bit" - any human enemy in co-op
static void Rancor_SP_PlayerAttackDebounce( gentity_t *npc )
{
	if ( Rancor_IsHuman( npc->enemy ) )
	{
		TIMER_Set( npc, "attackDebounce", npc->client->ps.legsTimer + Q_irand( 2000, 4000+((2-Rancor_Skill())*2000) ) );
	}
}

// NicJK campaign: SP's CGCam_Shake on "player" when the smash lands - every human client in range
static void Rancor_SP_SmashShake( gentity_t *npc )
{
	const qboolean	mutant = Rancor_IsMutant( npc );
	const float		range = mutant ? 512.0f : 256.0f;
	vec3_t			shakePos;
	int				i;

	G_GetBoltPosition( npc, npc->client->renderInfo.handLBolt, shakePos, 0 );
	for ( i = 0; i < level.maxclients && i < MAX_CLIENTS; i++ )
	{
		gentity_t *ent = &g_entities[i];
		float playerDist;
		if ( !ent->inuse || !Rancor_IsHuman( ent ) || ent->client->pers.connected != CON_CONNECTED )
		{
			continue;
		}
		playerDist = NPC_EntRangeFromBolt( ent, npc->client->renderInfo.handLBolt );
		if ( playerDist < range )
		{
			G_ScreenShake( shakePos, ent, mutant ? (1.0f*playerDist/256.0f) : (1.0f*playerDist/128.0f), 1000, qfalse );
		}
	}
}

/*
-------------------------
Rancor_SP_Attack (SP's Rancor_Attack)
-------------------------
*/
static void Rancor_SP_Attack( float distance, qboolean doCharge, qboolean aimAtBlockedEntity )
{
	gentity_t	*npc = NPCS.NPC;
	gentity_t	*blocked = Rancor_GetBlocked( npc );
	const qboolean mutant = Rancor_IsMutant( npc );

	if ( !TIMER_Exists( npc, "attacking" )
		&& TIMER_Done( npc, "attackDebounce" ) )
	{
		if ( npc->count == 2 && npc->activator )
		{
		}
		else if ( npc->count == 1 && npc->activator )
		{//holding enemy
			if ( (!Rancor_IsFastKill( npc ) || Rancor_IsHuman( npc->activator ))
				&& npc->activator->health > 0
				&& Q_irand( 0, 1 ) )
			{//quick bite
				NPC_SetAnim( npc, SETANIM_BOTH, BOTH_ATTACK1, SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD );
				TIMER_Set( npc, "attack_dmg", 450 );
			}
			else
			{//full eat
				NPC_SetAnim( npc, SETANIM_BOTH, BOTH_ATTACK3, SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD );
				TIMER_Set( npc, "attack_dmg", 900 );
				//Make victim scream in fright
				if ( npc->activator->health > 0 && npc->activator->client )
				{
					G_AddEvent( npc->activator, Q_irand(EV_DEATH1, EV_DEATH3), 0 );
					NPC_SetAnim( npc->activator, SETANIM_TORSO, BOTH_FALLDEATH1, SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD );
					if ( npc->activator->NPC )
					{//no more thinking for you
						TossClientItems( npc );
						npc->activator->NPC->nextBStateThink = Q3_INFINITE;
					}
				}
			}
		}
		else if ( npc->enemy && npc->enemy->health > 0 && doCharge )
		{//charge
			if ( !Q_irand( 0, 3 ) )
			{//SP's double swipe, damage done by Rancor_CheckAnimDamage
				NPC_SetAnim( npc, SETANIM_BOTH, BOTH_ATTACK5, SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD );
				TIMER_Set( npc, "attack_dmg", 1250 );
				Rancor_SP_PlayerAttackDebounce( npc );
			}
			else if ( mutant )
			{//breath attack
				int breathAnim = BOTH_ATTACK4;
				gentity_t *checkEnt = NULL;
				vec3_t	center;
				if ( npc->enemy && npc->enemy->inuse )
				{
					checkEnt = npc->enemy;
					VectorCopy( npc->enemy->r.currentOrigin, center );
				}
				else if ( blocked && blocked->inuse )
				{
					checkEnt = blocked;
					Rancor_SP_EntCenter( blocked, center );
				}
				if ( checkEnt )
				{
					float zHeightRelative = center[2]-npc->r.currentOrigin[2];
					if ( zHeightRelative >= (128.0f*Rancor_Scale( npc, 2 )) )
					{
						breathAnim = BOTH_ATTACK7;
					}
					else if ( zHeightRelative >= (64.0f*Rancor_Scale( npc, 2 )) )
					{
						breathAnim = BOTH_ATTACK6;
					}
				}
				NPC_SetAnim( npc, SETANIM_BOTH, breathAnim, SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD );
				//start effect here (MP has no bolted looping effect - Rancor_FireBreathAttack replays it from the mouth)
				TIMER_Remove( npc, "breathFx" );
				TIMER_Set( npc, "breathAttack", npc->client->ps.legsTimer-500 );
				G_SoundOnEnt( npc, CHAN_WEAPON, "sound/chars/rancor/breath_start.wav" );
				npc->s.loopSound = G_SoundIndex( "sound/chars/rancor/breath_loop.wav" );
				npc->s.loopIsSoundset = qfalse;
				Rancor_SP_PlayerAttackDebounce( npc );
			}
			else
			{
				vec3_t	fwd, yawAng;
				NPC_SetAnim( npc, SETANIM_BOTH, BOTH_MELEE2, SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD );
				TIMER_Set( npc, "attack_dmg", 1250 );
				VectorSet( yawAng, 0, npc->client->ps.viewangles[YAW], 0 );
				AngleVectors( yawAng, fwd, NULL, NULL );
				VectorScale( fwd, distance*1.5f, npc->client->ps.velocity );
				npc->client->ps.velocity[2] = 150;
				npc->client->ps.groundEntityNum = ENTITYNUM_NONE;
				Rancor_SP_PlayerAttackDebounce( npc );
			}
		}
		else if ( !Q_irand(0, 1) )
		{//smash
			NPC_SetAnim( npc, SETANIM_BOTH, BOTH_MELEE1, SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD );
			TIMER_Set( npc, "attack_dmg", 900 );
			//init pos3 for the trace from last hand pos to current hand pos
			VectorCopy( npc->r.currentOrigin, npc->pos3 );
		}
		else if ( mutant
			|| distance >= npc->r.maxs[0]+(MIN_DISTANCE*Rancor_Scale( npc, 0 ))-64.0f )
		{//try to grab
			int grabAnim = BOTH_ATTACK2;
			gentity_t *checkEnt = NULL;
			vec3_t	center;
			if ( (!aimAtBlockedEntity||!blocked) && npc->enemy && npc->enemy->inuse )
			{
				checkEnt = npc->enemy;
				VectorCopy( npc->enemy->r.currentOrigin, center );
			}
			else if ( blocked && blocked->inuse )
			{
				checkEnt = blocked;
				Rancor_SP_EntCenter( blocked, center );
			}
			if ( checkEnt )
			{
				float zHeightRelative = center[2]-npc->r.currentOrigin[2];
				if ( zHeightRelative >= (128.0f*Rancor_Scale( npc, 2 )) )
				{
					grabAnim = BOTH_ATTACK11;
				}
				else if ( zHeightRelative >= (64.0f*Rancor_Scale( npc, 2 )) )
				{
					grabAnim = BOTH_ATTACK10;
				}
			}
			NPC_SetAnim( npc, SETANIM_BOTH, grabAnim, SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD );
			TIMER_Set( npc, "attack_dmg", 800 );
			Rancor_SP_PlayerAttackDebounce( npc );
			//init pos3 for the trace from last hand pos to current hand pos
			VectorCopy( npc->r.currentOrigin, npc->pos3 );
		}
		else
		{
			//FIXME: back up?
			NPCS.ucmd.forwardmove = -64;
			return;
		}

		TIMER_Set( npc, "attacking", npc->client->ps.legsTimer + Q_flrand(0.0f, 1.0f) * 200 );
	}

	// Need to do delayed damage since the attack animations encapsulate multiple mini-attacks
	if ( TIMER_Done2( npc, "attack_dmg", qtrue ) )
	{
		switch ( npc->client->ps.legsAnim )
		{
		case BOTH_MELEE1:
			Rancor_SP_Smash();
			Rancor_SP_SmashShake( npc );
			break;
		case BOTH_MELEE2:
			Rancor_SP_Bite();
			TIMER_Set( npc, "attack_dmg2", 450 );
			break;
		case BOTH_ATTACK1:
			if ( npc->count == 1 && npc->activator )
			{
				if ( Rancor_IsFastKill( npc )
					&& !Rancor_IsHuman( npc->activator ) )
				{
					G_Damage( npc->activator, npc, npc, vec3_origin, npc->activator->r.currentOrigin, npc->activator->health+1000, (DAMAGE_NO_KNOCKBACK|DAMAGE_NO_PROTECTION), MOD_MELEE );
				}
				else if ( mutant )
				{//more damage
					G_Damage( npc->activator, npc, npc, vec3_origin, npc->activator->r.currentOrigin, Q_irand( 55, 70 ), DAMAGE_NO_KNOCKBACK, MOD_MELEE );
				}
				else
				{
					G_Damage( npc->activator, npc, npc, vec3_origin, npc->activator->r.currentOrigin, Q_irand( 25, 40 ), DAMAGE_NO_KNOCKBACK, MOD_MELEE );
				}
				if ( npc->activator->health <= 0 && npc->activator->client )
				{//killed him
					//make it look like we bit his head off
					G_Dismember( npc->activator, npc, npc->activator->r.currentOrigin, G2_MODELPART_HEAD, 90, 0, npc->activator->client->ps.torsoAnim, qtrue);
					npc->activator->client->ps.forceHandExtend = HANDEXTEND_NONE;
					npc->activator->client->ps.forceHandExtendTime = 0;
					NPC_SetAnim( npc->activator, SETANIM_BOTH, BOTH_SWIM_IDLE1, SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD );
				}
				G_Sound( npc->activator, CHAN_AUTO, G_SoundIndex( "sound/chars/rancor/chomp.wav" ) );
			}
			break;
		case BOTH_ATTACK2:
		case BOTH_ATTACK10:
		case BOTH_ATTACK11:
			//try to grab
			Rancor_SP_Swing( npc->client->renderInfo.handRBolt, qtrue );
			break;
		case BOTH_ATTACK3:
			if ( npc->count == 1 && npc->activator )
			{
				//cut in half
				if ( npc->activator->client )
				{
					G_Dismember( npc->activator, npc, npc->activator->r.currentOrigin, G2_MODELPART_WAIST, 90, 0, npc->activator->client->ps.torsoAnim, qtrue);
				}
				//KILL
				G_Damage( npc->activator, npc, npc, vec3_origin, npc->activator->r.currentOrigin, npc->activator->health+1000, DAMAGE_NO_PROTECTION|DAMAGE_NO_ARMOR|DAMAGE_NO_KNOCKBACK|DAMAGE_NO_HIT_LOC, MOD_MELEE );
				if ( npc->activator->client )
				{
					npc->activator->client->ps.forceHandExtend = HANDEXTEND_NONE;
					npc->activator->client->ps.forceHandExtendTime = 0;
					NPC_SetAnim( npc->activator, SETANIM_BOTH, BOTH_SWIM_IDLE1, SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD );
				}
				TIMER_Set( npc, "attack_dmg2", 1350 );
				G_Sound( npc->activator, CHAN_AUTO, G_SoundIndex( "sound/chars/rancor/swipehit.wav" ) );
				G_AddEvent( npc->activator, EV_JUMP, npc->activator->health );
			}
			break;
		}
	}
	else if ( TIMER_Done2( npc, "attack_dmg2", qtrue ) )
	{
		switch ( npc->client->ps.legsAnim )
		{
		case BOTH_MELEE2:
			Rancor_SP_Bite();
			break;
		case BOTH_ATTACK3:
			if ( npc->count == 1 && npc->activator )
			{//swallow victim
				G_Sound( npc->activator, CHAN_AUTO, G_SoundIndex( "sound/chars/rancor/chomp.wav" ) );
				//just make sure they're dead
				if ( npc->activator->health > 0 )
				{
					if ( npc->activator->client )
					{
						G_Dismember( npc->activator, npc, npc->activator->r.currentOrigin, G2_MODELPART_WAIST, 90, 0, npc->activator->client->ps.torsoAnim, qtrue);
					}
					//KILL
					G_Damage( npc->activator, npc, npc, vec3_origin, npc->activator->r.currentOrigin, npc->activator->health+1000, DAMAGE_NO_PROTECTION|DAMAGE_NO_ARMOR|DAMAGE_NO_KNOCKBACK|DAMAGE_NO_HIT_LOC, MOD_MELEE );
					if ( npc->activator->client )
					{
						npc->activator->client->ps.forceHandExtend = HANDEXTEND_NONE;
						npc->activator->client->ps.forceHandExtendTime = 0;
						NPC_SetAnim( npc->activator, SETANIM_BOTH, BOTH_SWIM_IDLE1, SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD );
					}
					G_AddEvent( npc->activator, EV_JUMP, npc->activator->health );
				}
				if ( npc->activator->client )
				{//can't get tags right, just remove them (MP)
					npc->activator->client->ps.eFlags |= EF_NODRAW;
				}
				npc->count = 2;
				TIMER_Set( npc, "clearGrabbed", 2600 );
			}
			break;
		default:
			break;
		}
	}

	// Just using this to remove the attacking flag at the right time
	TIMER_Done2( npc, "attacking", qtrue );
}

/*
-------------------------
Rancor_SP_Combat (SP's Rancor_Combat)
-------------------------
*/
static void Rancor_SP_Combat( void )
{
	gentity_t	*npc = NPCS.NPC;
	gNPC_t		*info = NPCS.NPCInfo;
	float		distance;
	qboolean	advance;
	qboolean	doCharge;

	if ( npc->count )
	{//holding my enemy
		info->enemyLastSeenTime = level.time;
		if ( TIMER_Done2( npc, "takingPain", qtrue ))
		{
			info->localState = LSTATE_CLEAR;
		}
		else if ( Rancor_IsFastKill( npc )
			&& npc->activator
			&& !Rancor_IsHuman( npc->activator ) )
		{
			Rancor_SP_Attack( 0, qfalse, qfalse );
		}
		else if ( npc->useDebounceTime >= level.time
			&& npc->activator )
		{//just sniffing the guy
			if ( npc->useDebounceTime <= level.time + 100
				&& npc->client->ps.legsAnim != BOTH_HOLD_DROP )
			{//just about done, drop him
				NPC_SetAnim( npc, SETANIM_BOTH, BOTH_HOLD_DROP, SETANIM_FLAG_OVERRIDE|SETANIM_FLAG_HOLD );
				TIMER_Set( npc, "attacking", npc->client->ps.legsTimer+(Q_irand(500,1000)*(3-Rancor_Skill())) );
			}
		}
		else
		{
			if ( !npc->useDebounceTime
				&& npc->activator
				&& Rancor_IsHuman( npc->activator ) )
			{//first time I pick a player, just sniff them
				if ( TIMER_Done( npc, "attacking" ) )
				{//ready to attack
					NPC_SetAnim( npc, SETANIM_BOTH, BOTH_HOLD_SNIFF, SETANIM_FLAG_OVERRIDE|SETANIM_FLAG_HOLD );
					npc->useDebounceTime = level.time + npc->client->ps.legsTimer + Q_irand( 500, 2000 );
				}
			}
			else
			{
				Rancor_SP_Attack( 0, qfalse, qfalse );
			}
		}
		NPC_UpdateAngles( qtrue, qtrue );
		return;
	}

	info->goalRadius = npc->r.maxs[0]+(MAX_DISTANCE*Rancor_Scale( npc, 0 ));	// just get us within combat range

	// If we cannot see our target or we have somewhere to go, then do that
	if ( !NPC_ClearLOS4( npc->enemy ) || UpdateGoal() )
	{
		info->combatMove = qtrue;
		info->goalEntity = npc->enemy;

		Rancor_SP_Move( qfalse );
		return;
	}

	info->enemyLastSeenTime = level.time;
	// Sometimes I have problems with facing the enemy I'm attacking, so force the issue so I don't look dumb
	NPC_FaceEnemy( qtrue );

	distance = Distance( npc->r.currentOrigin, npc->enemy->r.currentOrigin );
	advance = (qboolean)( distance > (npc->r.maxs[0]+(MIN_DISTANCE*Rancor_Scale( npc, 0 ))) ? qtrue : qfalse );
	doCharge = qfalse;

	if ( advance )
	{//have to get closer
		if ( Rancor_IsMutant( npc )
			&& (!npc->enemy||!npc->enemy->client) )
		{//don't do breath attack vs. bbrushes
		}
		else
		{
			vec3_t	yawOnlyAngles;
			VectorSet( yawOnlyAngles, 0, npc->r.currentAngles[YAW], 0 );
			if ( npc->enemy->health > 0
				&& fabs(distance-(250.0f*Rancor_Scale( npc, 0 ))) <= (80.0f*Rancor_Scale( npc, 0 ))
				&& InFOV3( npc->enemy->r.currentOrigin, npc->r.currentOrigin, yawOnlyAngles, 30, 30 ) )
			{
				int chance = 9;
				if ( Rancor_IsMutant( npc ) )
				{//higher chance of doing breath attack
					chance = 5-Rancor_Skill();
				}
				if ( !Q_irand( 0, chance ) )
				{//go for the charge
					doCharge = qtrue;
					advance = qfalse;
				}
			}
		}
	}

	if (( advance || info->localState == LSTATE_WAITING ) && TIMER_Done( npc, "attacking" )) // waiting monsters can't attack
	{
		if ( TIMER_Done2( npc, "takingPain", qtrue ))
		{
			info->localState = LSTATE_CLEAR;
		}
		else
		{
			Rancor_SP_Move( qtrue );
		}
	}
	else
	{
		Rancor_SP_Attack( distance, doCharge, qfalse );
	}
}

/*
-------------------------
Rancor_SP_AttackBBrush (SP's Rancor_AttackBBrush)
-------------------------
*/
static qboolean Rancor_SP_AttackBBrush( void )
{
	gentity_t	*npc = NPCS.NPC;
	gentity_t	*blocked = Rancor_GetBlocked( npc );
	trace_t		trace;
	vec3_t		center;
	vec3_t		dir2Brush, end;
	float		checkDist = 64.0f;
	float		brushSize, dist2Brush;

	if ( !blocked )
	{
		return qfalse;
	}
	memset( &trace, 0, sizeof( trace ) );

	Rancor_SP_EntCenter( blocked, center );
	center[2] = npc->r.currentOrigin[2];//we can't fly, so let's ignore z diff
	NPC_FacePosition( center, qfalse );
	//see if we're close to it
	VectorSubtract( center, npc->r.currentOrigin, dir2Brush );
	brushSize = ((blocked->r.maxs[0] - blocked->r.mins[0])*0.5f+(blocked->r.maxs[1] - blocked->r.mins[1])*0.5f) * 0.5f;
	dist2Brush = VectorNormalize( dir2Brush )-(npc->r.maxs[0])-brushSize;
	if ( dist2Brush < (MIN_DISTANCE*Rancor_Scale( npc, 0 )) )
	{//close enough to just hit it
		trace.fraction = 0.0f;
		trace.entityNum = blocked->s.number;
	}
	else
	{
		VectorMA( npc->r.currentOrigin, checkDist, dir2Brush, end );
		trap->Trace( &trace, npc->r.currentOrigin, npc->r.mins, npc->r.maxs, end, npc->s.number, npc->clipmask, qfalse, 0, 0 );
		if ( trace.allsolid || trace.startsolid )
		{//wtf?
			Rancor_SetBlocked( npc, NULL );
			return qfalse;
		}
	}
	if ( trace.fraction >= 1.0f //too far away
		|| trace.entityNum != blocked->s.number )//OR blocked by something else
	{//keep moving towards it
		NPCS.ucmd.buttons &= ~BUTTON_WALKING;				// Unset from MoveToGoal()
		Rancor_SP_Seek( center );
	}
	else
	{//close enough, smash it!
		Rancor_SP_Attack( (trace.fraction*checkDist), qfalse, qtrue );
		TIMER_Remove( npc, "attackDebounce" );//don't wait on these
		NPCS.NPCInfo->enemyLastSeenTime = level.time;
	}
	return qtrue;
}

/*
-------------------------
Rancor_FireBreathAttack (SP's mutant rancor breath)
-------------------------
*/
// NicJK campaign: the client plays an effect along its axis[2] from the dir it gets (MakeNormalVectors), and
// mrancor/breath shoots down its local -Z; pick the dir whose derived axis points the flames along the breath
static void Rancor_SP_BreathFxAngles( const vec3_t breathDir, vec3_t outAngles )
{
	vec3_t	f, right, up, bestF;
	float	bestDot = -2.0f;
	int		yaw, pitch;

	VectorCopy( breathDir, bestF );
	for ( pitch = -90; pitch <= 90; pitch += 10 )
	{
		for ( yaw = 0; yaw < 360; yaw += 10 )
		{
			float d;
			float cp = cos( DEG2RAD( (float)pitch ) );
			VectorSet( f, cp*cos( DEG2RAD( (float)yaw ) ), cp*sin( DEG2RAD( (float)yaw ) ), sin( DEG2RAD( (float)pitch ) ) );
			if ( fabs( f[2] ) > 0.999f )
			{//degenerate for MakeNormalVectors' permutation, skip the poles
				continue;
			}
			MakeNormalVectors( f, right, up );
			d = -DotProduct( up, breathDir );
			if ( d > bestDot )
			{
				bestDot = d;
				VectorCopy( f, bestF );
			}
		}
	}
	vectoangles( bestF, outAngles );
}

static void Rancor_FireBreathAttack( void )
{
	gentity_t	*npc = NPCS.NPC;
	int			damage	= Q_irand( 10, 15 );
	trace_t		tr;
	mdxaBone_t	boltMatrix;
	vec3_t		start, end, dir, rancAngles;
	vec3_t		traceMins, traceMaxs;

	VectorSet( traceMins, -4, -4, -4 );
	VectorSet( traceMaxs, 4, 4, 4 );
	VectorSet( rancAngles, 0, npc->client->ps.viewangles[YAW], 0 );

	trap->G2API_GetBoltMatrix( npc->ghoul2, 0, Rancor_MouthBolt( npc ), &boltMatrix, rancAngles, npc->r.currentOrigin, level.time, NULL, npc->modelScale );
	BG_GiveMeVectorFromMatrix( &boltMatrix, ORIGIN, start );
	BG_GiveMeVectorFromMatrix( &boltMatrix, NEGATIVE_Z, dir );
	VectorMA( start, 512, dir, end );

	if ( TIMER_Done( npc, "breathFx" ) )
	{//SP bolts one looping effect to the mouth; MP replays it from the mouth at the efx's repeatDelay (280)
		vec3_t fxAngles;
		Rancor_SP_BreathFxAngles( dir, fxAngles );
		G_PlayEffectID( G_EffectIndex( "mrancor/breath" ), start, fxAngles );
		TIMER_Set( npc, "breathFx", 250 );
	}

	trap->Trace( &tr, start, traceMins, traceMaxs, end, npc->s.number, MASK_SHOT, qfalse, 0, 0 );

	if ( tr.entityNum < ENTITYNUM_WORLD )
	{
		gentity_t *traceEnt = &g_entities[tr.entityNum];
		if ( traceEnt->takedamage
			&& traceEnt->client )
		{//breath attack only does damage to living things
			G_Damage( traceEnt, npc, npc, dir, tr.endpos, damage*2, DAMAGE_NO_ARMOR|DAMAGE_NO_KNOCKBACK|DAMAGE_NO_HIT_LOC|DAMAGE_IGNORE_TEAM, MOD_LAVA );
		}
	}
	if ( tr.fraction < 1.0f )
	{//hit something, do radius damage
		G_RadiusDamage( tr.endpos, npc, damage, 250, npc, NULL, MOD_LAVA );
	}
}

/*
-------------------------
Rancor_CheckAnimDamage (SP's swipe windows for the grab and ATTACK5 anims)
-------------------------
*/
static void Rancor_CheckAnimDamage( void )
{
	gentity_t	*npc = NPCS.NPC;
	const int	anim = npc->client->ps.legsAnim;
	const int	animTimer = npc->client->ps.legsTimer;

	if ( anim == BOTH_ATTACK2
		|| anim == BOTH_ATTACK10
		|| anim == BOTH_ATTACK11 )
	{
		if ( animTimer >= 1200 && animTimer <= 1350 )
		{
			if ( Q_irand( 0, 2 ) )
			{
				Rancor_SP_Swing( npc->client->renderInfo.handRBolt, qfalse );
			}
			else
			{
				Rancor_SP_Swing( npc->client->renderInfo.handRBolt, qtrue );
			}
		}
		else if ( animTimer >= 1100 && animTimer <= 1550 )
		{
			Rancor_SP_Swing( npc->client->renderInfo.handRBolt, qtrue );
		}
	}
	else if ( anim == BOTH_ATTACK5 )
	{
		if ( animTimer >= 750 && animTimer <= 1300 )
		{
			Rancor_SP_Swing( npc->client->renderInfo.handLBolt, qfalse );
		}
		else if ( animTimer >= 1700 && animTimer <= 2300 )
		{
			Rancor_SP_Swing( npc->client->renderInfo.handRBolt, qfalse );
		}
	}
}

// NicJK campaign: SP's mutant "all else failing, always go after the player" - the nearest human in co-op
static qboolean Rancor_SP_GoAfterPlayer( gentity_t *npc )
{
	gentity_t *player;

	if ( !Rancor_IsMutant( npc ) )
	{
		return qfalse;
	}
	player = Rancor_NearestPlayer( npc );
	if ( !player )
	{
		return qfalse;
	}
	npc->lastEnemy = npc->enemy;
	G_SetEnemy( npc, player );
	if ( npc->enemy != npc->lastEnemy )
	{//clear this so that we only sniff the player the first time we pick them up
		npc->useDebounceTime = 0;
	}
	return qtrue;
}

/*
-------------------------
NPC_BSRancor_SPDefault (SP's NPC_BSRancor_Default)
-------------------------
*/
static void NPC_BSRancor_SPDefault( void )
{
	gentity_t	*npc = NPCS.NPC;
	gNPC_t		*info = NPCS.NPCInfo;
	gentity_t	*blocked;

	AddSightEvent( npc, npc->r.currentOrigin, 1024, AEL_DANGER_GREAT, 50 );

	//MP's crush and held-victim render flags stay
	Rancor_Crush();

	npc->client->ps.eFlags2 &= ~(EF2_USE_ALT_ANIM|EF2_GENERIC_NPC_FLAG);
	if ( npc->count )
	{//holding someone
		npc->client->ps.eFlags2 |= EF2_USE_ALT_ANIM;
		if ( npc->count == 2 )
		{//in my mouth
			npc->client->ps.eFlags2 |= EF2_GENERIC_NPC_FLAG;
		}
	}

	blocked = Rancor_GetBlocked( npc );
	if ( blocked && TIMER_Done( npc, "blockedEntityIgnore" ) )
	{
		if ( !TIMER_Exists( npc, "blockedEntityTimeOut" ) )
		{
			TIMER_Set( npc, "blockedEntityTimeOut", 5000 );
		}
		else if ( TIMER_Done( npc, "blockedEntityTimeOut" ) )
		{
			TIMER_Remove( npc, "blockedEntityTimeOut" );
			TIMER_Set( npc, "blockedEntityIgnore", 25000 );
			Rancor_SetBlocked( npc, NULL );
		}
	}
	else
	{
		TIMER_Remove( npc, "blockedEntityTimeOut" );
		TIMER_Remove( npc, "blockedEntityIgnore" );
	}

	Rancor_CheckAnimDamage();

	if ( !TIMER_Done( npc, "breathAttack" ) )
	{//doing breath attack, just do damage
		Rancor_FireBreathAttack();
		NPC_UpdateAngles( qtrue, qtrue );
		return;
	}
	else if ( npc->client->ps.legsAnim == BOTH_ATTACK4
		|| npc->client->ps.legsAnim == BOTH_ATTACK6
		|| npc->client->ps.legsAnim == BOTH_ATTACK7 )
	{//breath over (the replayed effects die out on their own)
		npc->s.loopSound = 0;
	}

	if ( TIMER_Done2( npc, "clearGrabbed", qtrue ) )
	{
		Rancor_DropVictim( npc );
	}
	else if ( (npc->client->ps.legsAnim == BOTH_PAIN2 || npc->client->ps.legsAnim == BOTH_HOLD_DROP )
		&& npc->count == 1
		&& npc->activator )
	{
		Rancor_CheckDropVictim();
	}
	if ( !TIMER_Done( npc, "rageTime" ) )
	{//do nothing but roar first time we see an enemy
		AddSoundEvent( npc, npc->r.currentOrigin, 1024, AEL_DANGER_GREAT, qfalse );
		NPC_FaceEnemy( qtrue );
		return;
	}

	if ( info->localState == LSTATE_WAITING
		&& TIMER_Done2( npc, "takingPain", qtrue ) )
	{//was not doing anything because we were taking pain, but pain is done now, so clear it...
		info->localState = LSTATE_CLEAR;
	}

	if ( !TIMER_Done( npc, "confusionTime" ) )
	{
		NPC_UpdateAngles( qtrue, qtrue );
		return;
	}

	if ( npc->enemy )
	{
		if ( npc->enemy->client //enemy is a client
			&& (npc->enemy->client->NPC_class == CLASS_UGNAUGHT || npc->enemy->client->NPC_class == CLASS_JAWA )//enemy is a lowly jawa or ugnaught
			&& npc->enemy->NPC //(SP: never the player, who is not a jawa)
			&& npc->enemy->enemy != npc//enemy's enemy is not me
			&& (!npc->enemy->enemy || !npc->enemy->enemy->client || npc->enemy->enemy->client->NPC_class!=CLASS_RANCOR) )//enemy's enemy is not a client or is not a rancor (which is as scary as me anyway)
		{//they should be scared of ME and no-one else
			G_SetEnemy( npc->enemy, npc );
		}
		if ( TIMER_Done( npc, "angrynoise" ) )
		{
			G_Sound( npc, CHAN_AUTO, G_SoundIndex( va("sound/chars/rancor/misc/anger%d.wav", Q_irand(1, 3))) );

			TIMER_Set( npc, "angrynoise", Q_irand( 5000, 10000 ) );
		}
		else
		{
			AddSoundEvent( npc, npc->r.currentOrigin, 512, AEL_DANGER_GREAT, qfalse );
		}
		if ( npc->count == 2 && npc->client->ps.legsAnim == BOTH_ATTACK3 )
		{//we're still chewing our enemy up
			NPC_UpdateAngles( qtrue, qtrue );
			return;
		}
		//else, if he's in our hand, we eat, else if he's on the ground, we keep attacking his dead body for a while
		if ( npc->enemy->client && npc->enemy->client->NPC_class == CLASS_RANCOR )
		{//got mad at another Rancor, look for a valid enemy
			if ( TIMER_Done( npc, "rancorInfight" ) )
			{
				NPC_CheckEnemyExt( qtrue );
			}
		}
		else if ( !npc->count )
		{
			blocked = Rancor_GetBlocked( npc );
			if ( blocked )
			{//something in our way
				if ( !blocked->inuse )
				{//was destroyed
					Rancor_SetBlocked( npc, NULL );
				}
				else if ( G_EntIsBreakable( blocked->s.number ) )
				{//breakable brush
					if ( !Rancor_SP_AttackBBrush() )
					{//didn't move inside that func, so call move here...?
						Rancor_SP_Move( qtrue );
					}
					Rancor_SP_CheckBumped();
					NPC_UpdateAngles( qtrue, qtrue );
					return;
				}
				else
				{//if it's a client and in our way, get mad at it!
					if ( blocked != npc->enemy
						&& blocked->client
						&& NPC_ValidEnemy( blocked )
						&& !Q_irand( 0, 9 ) )
					{
						G_SetEnemy( npc, blocked );
						//look again in 2-5 secs
						TIMER_Set( npc, "lookForNewEnemy", Q_irand( 2000, 5000 ) );
						Rancor_SetBlocked( npc, NULL );
					}
				}
			}
			if ( NPC_ValidEnemy( npc->enemy ) == qfalse )
			{
				TIMER_Remove( npc, "lookForNewEnemy" );//make them look again right now
				if ( !npc->enemy->inuse
					|| level.time - npc->enemy->s.time > Q_irand( 10000, 15000 )
					|| Rancor_IsFastKill( npc ) )//don't linger on dead bodies
				{//it's been a while since the enemy died, or enemy is completely gone, get bored with him
					if ( !Rancor_SP_GoAfterPlayer( npc ) )
					{
						npc->enemy = NULL;
						Rancor_Patrol();
						NPC_UpdateAngles( qtrue, qtrue );
						return;
					}
				}
			}
			if ( TIMER_Done( npc, "lookForNewEnemy" ) )
			{
				gentity_t *newEnemy, *sav_enemy = npc->enemy;
				npc->enemy = NULL;
				newEnemy = NPC_CheckEnemy( (qboolean)(info->confusionTime < level.time), qfalse, qfalse );
				npc->enemy = sav_enemy;
				if ( newEnemy && newEnemy != sav_enemy )
				{//picked up a new enemy!
					npc->lastEnemy = npc->enemy;
					G_SetEnemy( npc, newEnemy );
					if ( npc->enemy != npc->lastEnemy )
					{//clear this so that we only sniff the player the first time we pick them up
						npc->useDebounceTime = 0;
					}
					//hold this one for at least 5-15 seconds
					TIMER_Set( npc, "lookForNewEnemy", Q_irand( 5000, 15000 ) );
				}
				else
				{//look again in 2-5 secs
					TIMER_Set( npc, "lookForNewEnemy", Q_irand( 2000, 5000 ) );
				}
			}
		}
		if ( !npc->enemy )
		{//(MP safety: G_SetEnemy or the checks above may have cleared it)
			NPC_UpdateAngles( qtrue, qtrue );
			return;
		}
		Rancor_SP_Combat();
		if ( TIMER_Done( npc, "attacking" )
			&& TIMER_Done( npc, "takingpain" )
			&& TIMER_Done( npc, "confusionDebounce" )
			&& info->localState == LSTATE_CLEAR
			&& !npc->count )
		{//not busy
			if ( !NPCS.ucmd.forwardmove
				&& !NPCS.ucmd.rightmove
				&& VectorCompare( npc->client->ps.moveDir, vec3_origin ) )
			{//not moving
				if ( level.time - info->enemyLastSeenTime > 5000 )
				{//haven't seen an enemy in a while
					if ( !Q_irand( 0, 20 ) )
					{
						if ( Q_irand( 0, 1 ) )
						{
							NPC_SetAnim( npc, SETANIM_BOTH, BOTH_GUARD_IDLE1, SETANIM_FLAG_OVERRIDE|SETANIM_FLAG_HOLD );
						}
						else
						{
							NPC_SetAnim( npc, SETANIM_BOTH, BOTH_GUARD_LOOKAROUND1, SETANIM_FLAG_OVERRIDE|SETANIM_FLAG_HOLD );
						}
						TIMER_Set( npc, "confusionTime", npc->client->ps.legsTimer );
						TIMER_Set( npc, "confusionDebounce", npc->client->ps.legsTimer+Q_irand( 4000, 8000 ) );
					}
				}
			}
		}
	}
	else
	{
		if ( TIMER_Done( npc, "idlenoise" ) )
		{
			G_Sound( npc, CHAN_AUTO, G_SoundIndex( va("sound/chars/rancor/snort_%d.wav", Q_irand(1, 4))) );

			TIMER_Set( npc, "idlenoise", Q_irand( 2000, 4000 ) );
			AddSoundEvent( npc, npc->r.currentOrigin, 384, AEL_DANGER, qfalse );
		}
		if ( info->scriptFlags & SCF_LOOK_FOR_ENEMIES )
		{
			Rancor_Patrol();
			if ( !npc->enemy && npc->wait )
			{//we've been mad before and can't find an enemy
				Rancor_SP_GoAfterPlayer( npc );
			}
		}
		else
		{
			Rancor_Idle();
		}
	}

	Rancor_SP_CheckBumped();
	NPC_UpdateAngles( qtrue, qtrue );
}

/*
-------------------------
NPC_BSRancor_Default
-------------------------
*/
void NPC_BSRancor_Default( void )
{
	if ( Rancor_SPMode() )
	{// NicJK campaign: SP's rancor AI
		NPC_BSRancor_SPDefault();
		return;
	}

	AddSightEvent( NPCS.NPC, NPCS.NPC->r.currentOrigin, 1024, AEL_DANGER_GREAT, 50 );

	Rancor_Crush();

	NPCS.NPC->client->ps.eFlags2 &= ~(EF2_USE_ALT_ANIM|EF2_GENERIC_NPC_FLAG);
	if ( NPCS.NPC->count )
	{//holding someone
		NPCS.NPC->client->ps.eFlags2 |= EF2_USE_ALT_ANIM;
		if ( NPCS.NPC->count == 2 )
		{//in my mouth
			NPCS.NPC->client->ps.eFlags2 |= EF2_GENERIC_NPC_FLAG;
		}
	}
	else
	{
		NPCS.NPC->client->ps.eFlags2 &= ~(EF2_USE_ALT_ANIM|EF2_GENERIC_NPC_FLAG);
	}

	if ( TIMER_Done2( NPCS.NPC, "clearGrabbed", qtrue ) )
	{
		Rancor_DropVictim( NPCS.NPC );
	}
	else if ( NPCS.NPC->client->ps.legsAnim == BOTH_PAIN2
		&& NPCS.NPC->count == 1
		&& NPCS.NPC->activator )
	{
		if ( !Q_irand( 0, 3 ) )
		{
			Rancor_CheckDropVictim();
		}
	}
	if ( !TIMER_Done( NPCS.NPC, "rageTime" ) )
	{//do nothing but roar first time we see an enemy
		AddSoundEvent( NPCS.NPC, NPCS.NPC->r.currentOrigin, 1024, AEL_DANGER_GREAT, qfalse );//, qfalse );
		NPC_FaceEnemy( qtrue );
		return;
	}
	if ( NPCS.NPC->enemy )
	{
		/*
		if ( NPC->enemy->client //enemy is a client
			&& (NPC->enemy->client->NPC_class == CLASS_UGNAUGHT || NPC->enemy->client->NPC_class == CLASS_JAWA )//enemy is a lowly jawa or ugnaught
			&& NPC->enemy->enemy != NPC//enemy's enemy is not me
			&& (!NPC->enemy->enemy || !NPC->enemy->enemy->client || NPC->enemy->enemy->client->NPC_class!=CLASS_RANCOR) )//enemy's enemy is not a client or is not a rancor (which is as scary as me anyway)
		{//they should be scared of ME and no-one else
			G_SetEnemy( NPC->enemy, NPC );
		}
		*/
		if ( TIMER_Done(NPCS.NPC,"angrynoise") )
		{
			G_Sound( NPCS.NPC, CHAN_AUTO, G_SoundIndex( va("sound/chars/rancor/misc/anger%d.wav", Q_irand(1, 3))) );

			TIMER_Set( NPCS.NPC, "angrynoise", Q_irand( 5000, 10000 ) );
		}
		else
		{
			AddSoundEvent( NPCS.NPC, NPCS.NPC->r.currentOrigin, 512, AEL_DANGER_GREAT, qfalse );//, qfalse );
		}
		if ( NPCS.NPC->count == 2 && NPCS.NPC->client->ps.legsAnim == BOTH_ATTACK3 )
		{//we're still chewing our enemy up
			NPC_UpdateAngles( qtrue, qtrue );
			return;
		}
		//else, if he's in our hand, we eat, else if he's on the ground, we keep attacking his dead body for a while
		if( NPCS.NPC->enemy->client && NPCS.NPC->enemy->client->NPC_class == CLASS_RANCOR )
		{//got mad at another Rancor, look for a valid enemy
			if ( TIMER_Done( NPCS.NPC, "rancorInfight" ) )
			{
				NPC_CheckEnemyExt( qtrue );
			}
		}
		else if ( !NPCS.NPC->count )
		{
			if ( ValidEnemy( NPCS.NPC->enemy ) == qfalse )
			{
				TIMER_Remove( NPCS.NPC, "lookForNewEnemy" );//make them look again right now
				if ( !NPCS.NPC->enemy->inuse || level.time - NPCS.NPC->enemy->s.time > Q_irand( 10000, 15000 ) )
				{//it's been a while since the enemy died, or enemy is completely gone, get bored with him
					NPCS.NPC->enemy = NULL;
					Rancor_Patrol();
					NPC_UpdateAngles( qtrue, qtrue );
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
					//hold this one for at least 5-15 seconds
					TIMER_Set( NPCS.NPC, "lookForNewEnemy", Q_irand( 5000, 15000 ) );
				}
				else
				{//look again in 2-5 secs
					TIMER_Set( NPCS.NPC, "lookForNewEnemy", Q_irand( 2000, 5000 ) );
				}
			}
		}
		Rancor_Combat();
	}
	else
	{
		if ( TIMER_Done(NPCS.NPC,"idlenoise") )
		{
			G_Sound( NPCS.NPC, CHAN_AUTO, G_SoundIndex( va("sound/chars/rancor/snort_%d.wav", Q_irand(1, 2))) );

			TIMER_Set( NPCS.NPC, "idlenoise", Q_irand( 2000, 4000 ) );
			AddSoundEvent( NPCS.NPC, NPCS.NPC->r.currentOrigin, 384, AEL_DANGER, qfalse );//, qfalse );
		}
		if ( NPCS.NPCInfo->scriptFlags & SCF_LOOK_FOR_ENEMIES )
		{
			Rancor_Patrol();
		}
		else
		{
			Rancor_Idle();
		}
	}

	NPC_UpdateAngles( qtrue, qtrue );
}
