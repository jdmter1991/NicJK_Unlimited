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

#include "g_local.h"
#include "bg_campaign.h"
#include "ghoul2/G2.h"
#include "qcommon/q_shared.h"

void G_SetEnemy( gentity_t *self, gentity_t *enemy );
qboolean turret_base_spawn_top( gentity_t *base );
void ObjectDie (gentity_t *self, gentity_t *inflictor, gentity_t *attacker, int damage, int meansOfDeath );

//------------------------------------------------------------------------------------------------------------
void TurretPain( gentity_t *self, gentity_t *attacker, int damage )
//------------------------------------------------------------------------------------------------------------
{
	if (self->target_ent)
	{
		self->target_ent->health = self->health;
		if (self->target_ent->maxHealth)
		{
			G_ScaleNetHealth(self->target_ent);
		}
	}

	if ( attacker->client && attacker->client->ps.weapon == WP_DEMP2 )
	{
		self->attackDebounceTime = level.time + 800 + Q_flrand(0.0f, 1.0f) * 500;
		self->painDebounceTime = self->attackDebounceTime;
	}
	if ( !self->enemy )
	{//react to being hit
		G_SetEnemy( self, attacker );
	}
}

//------------------------------------------------------------------------------------------------------------
void TurretBasePain( gentity_t *self, gentity_t *attacker, int damage )
//------------------------------------------------------------------------------------------------------------
{
	if (self->target_ent)
	{
		self->target_ent->health = self->health;
		if (self->target_ent->maxHealth)
		{
			G_ScaleNetHealth(self->target_ent);
		}

		TurretPain(self->target_ent, attacker, damage);
	}
}

//------------------------------------------------------------------------------------------------------------
void auto_turret_die ( gentity_t *self, gentity_t *inflictor, gentity_t *attacker, int damage, int meansOfDeath )
//------------------------------------------------------------------------------------------------------------
{
	vec3_t	forward = { 0,0, 1 }, pos;

	// Turn off the thinking of the base & use it's targets
	g_entities[self->r.ownerNum].think = NULL;
	g_entities[self->r.ownerNum].use = NULL;

	// clear my data
	self->die = NULL;
	self->takedamage = qfalse;
	self->s.health = self->health = 0;
	self->s.loopSound = 0;
	self->s.shouldtarget = qfalse;
	//self->s.owner = MAX_CLIENTS; //not owned by any client

	VectorCopy( self->r.currentOrigin, pos );
	pos[2] += self->r.maxs[2]*0.5f;
	G_PlayEffect( EFFECT_EXPLOSION_TURRET, pos, forward );
	G_PlayEffectID( G_EffectIndex( "turret/explode" ), pos, forward );

	if ( self->splashDamage > 0 && self->splashRadius > 0 )
	{
		G_RadiusDamage( self->r.currentOrigin,
						attacker,
						self->splashDamage,
						self->splashRadius,
						attacker,
						NULL,
						MOD_UNKNOWN );
	}

	self->s.weapon = 0; // crosshair code uses this to mark crosshair red


	if ( self->s.modelindex2 )
	{
		// switch to damage model if we should
		self->s.modelindex = self->s.modelindex2;

		if (self->target_ent && self->target_ent->s.modelindex2)
		{
			self->target_ent->s.modelindex = self->target_ent->s.modelindex2;
		}

		VectorCopy( self->r.currentAngles, self->s.apos.trBase );
		VectorClear( self->s.apos.trDelta );

		if ( self->target )
		{
			G_UseTargets( self, attacker );
		}
	}
	else
	{
		ObjectDie( self, inflictor, attacker, damage, meansOfDeath );
	}
}

//------------------------------------------------------------------------------------------------------------
void bottom_die ( gentity_t *self, gentity_t *inflictor, gentity_t *attacker, int damage, int meansOfDeath )
//------------------------------------------------------------------------------------------------------------
{
	if (self->target_ent && self->target_ent->health > 0)
	{
		self->target_ent->health = self->health;
		if (self->target_ent->maxHealth)
		{
			G_ScaleNetHealth(self->target_ent);
		}
		auto_turret_die(self->target_ent, inflictor, attacker, damage, meansOfDeath);
	}
}

#define START_DIS 15

//----------------------------------------------------------------
static void turret_fire ( gentity_t *ent, vec3_t start, vec3_t dir )
//----------------------------------------------------------------
{
	vec3_t		org;
	gentity_t	*bolt;

	if ( (trap->PointContents( start, ent->s.number )&MASK_SHOT) )
	{
		return;
	}

	VectorMA( start, -START_DIS, dir, org ); // dumb....
	G_PlayEffectID( ent->genericValue13, org, dir );

	bolt = G_Spawn(qtrue);
	
	//use a custom shot effect
	bolt->s.otherEntityNum2 = ent->genericValue14;
	//use a custom impact effect
	bolt->s.emplacedOwner = ent->genericValue15;

	bolt->classname = "turret_proj";
	bolt->nextthink = level.time + 10000;
	bolt->think = G_FreeEntity;
	bolt->s.eType = ET_MISSILE;
	bolt->s.weapon = WP_EMPLACED_GUN;
	bolt->r.ownerNum = ent->s.number;
	bolt->damage = ent->damage;
	bolt->alliedTeam = ent->alliedTeam;
	bolt->teamnodmg = ent->teamnodmg;
	//bolt->dflags = DAMAGE_NO_KNOCKBACK;// | DAMAGE_HEAVY_WEAP_CLASS;		// Don't push them around, or else we are constantly re-aiming
	bolt->splashDamage = ent->damage;
	bolt->splashRadius = 100;
	bolt->methodOfDeath = MOD_TARGET_LASER;
	bolt->splashMethodOfDeath = MOD_TARGET_LASER;
	bolt->clipmask = MASK_SHOT | CONTENTS_LIGHTSABER;
	//bolt->trigger_formation = qfalse;		// don't draw tail on first frame

	VectorSet( bolt->r.maxs, 1.5, 1.5, 1.5 );
	VectorScale( bolt->r.maxs, -1, bolt->r.mins );
	bolt->s.pos.trType = TR_LINEAR;
	bolt->s.pos.trTime = level.time;
	VectorCopy( start, bolt->s.pos.trBase );
	VectorScale( dir, ent->mass, bolt->s.pos.trDelta );
	SnapVector( bolt->s.pos.trDelta );		// save net bandwidth
	VectorCopy( start, bolt->r.currentOrigin);

	bolt->parent = ent;
}

//-----------------------------------------------------
void turret_head_think( gentity_t *self )
//-----------------------------------------------------
{
	gentity_t *top = &g_entities[self->r.ownerNum];
	if ( !top )
	{
		return;
	}
	if ( self->painDebounceTime > level.time )
	{
		vec3_t	v_up;
		VectorSet( v_up, 0, 0, 1 );
		G_PlayEffect( EFFECT_SPARKS, self->r.currentOrigin, v_up );
		if ( Q_irand( 0, 3) )
		{//25% chance of still firing
			return;
		}
	}
	// if it's time to fire and we have an enemy, then gun 'em down!  pushDebounce time controls next fire time
	if ( self->enemy && self->setTime < level.time && self->attackDebounceTime < level.time )
	{
		vec3_t		fwd, org;
		// set up our next fire time
		self->setTime = level.time + self->wait;

		/*
		mdxaBone_t	boltMatrix;

		// Getting the flash bolt here
		trap->G2API_GetBoltMatrix( self->ghoul2, self->playerModel,
					self->torsoBolt,
					&boltMatrix, self->r.currentAngles, self->r.currentOrigin, (cg.time?cg.time:level.time),
					NULL, self->s.modelScale );

		trap->G2API_GiveMeVectorFromMatrix( boltMatrix, ORIGIN, org );
		trap->G2API_GiveMeVectorFromMatrix( boltMatrix, POSITIVE_Y, fwd );
		*/
		VectorCopy( top->r.currentOrigin, org );
		org[2] += top->r.maxs[2]-8;
		AngleVectors( top->r.currentAngles, fwd, NULL, NULL );

		VectorMA( org, START_DIS, fwd, org );

		turret_fire( top, org, fwd );
		self->fly_sound_debounce_time = level.time;//used as lastShotTime
	}
}

//-----------------------------------------------------
static void turret_aim( gentity_t *self )
//-----------------------------------------------------
{
	vec3_t	enemyDir, org, org2;
	vec3_t	desiredAngles, setAngle;
	float	diffYaw = 0.0f, diffPitch = 0.0f, turnSpeed;
	const float pitchCap = 40.0f;
	gentity_t *top = &g_entities[self->r.ownerNum];
	if ( !top )
	{
		return;
	}

	// move our gun base yaw to where we should be at this time....
	BG_EvaluateTrajectory( &top->s.apos, level.time, top->r.currentAngles );
	top->r.currentAngles[YAW] = AngleNormalize180( top->r.currentAngles[YAW] );
	top->r.currentAngles[PITCH] = AngleNormalize180( top->r.currentAngles[PITCH] );
	turnSpeed = top->speed;

	if ( self->painDebounceTime > level.time )
	{
		desiredAngles[YAW] = top->r.currentAngles[YAW]+flrand(-45,45);
		desiredAngles[PITCH] = top->r.currentAngles[PITCH]+flrand(-10,10);

		if (desiredAngles[PITCH] < -pitchCap)
		{
			desiredAngles[PITCH] = -pitchCap;
		}
		else if (desiredAngles[PITCH] > pitchCap)
		{
			desiredAngles[PITCH] = pitchCap;
		}

		diffYaw = AngleSubtract( desiredAngles[YAW], top->r.currentAngles[YAW] );
		diffPitch = AngleSubtract( desiredAngles[PITCH], top->r.currentAngles[PITCH] );
		turnSpeed = flrand( -5, 5 );
	}
	else if ( self->enemy )
	{
		// ...then we'll calculate what new aim adjustments we should attempt to make this frame
		// Aim at enemy
		VectorCopy( self->enemy->r.currentOrigin, org );
		org[2]+=self->enemy->r.maxs[2]*0.5f;
		if (self->enemy->s.eType == ET_NPC &&
			self->enemy->s.NPC_class == CLASS_VEHICLE &&
			self->enemy->m_pVehicle &&
			self->enemy->m_pVehicle->m_pVehicleInfo->type == VH_WALKER)
		{ //hack!
			org[2] += 32.0f;
		}
		/*
		mdxaBone_t	boltMatrix;

		// Getting the "eye" here
		trap->G2API_GetBoltMatrix( self->ghoul2, self->playerModel,
					self->torsoBolt,
					&boltMatrix, self->r.currentAngles, self->s.origin, (cg.time?cg.time:level.time),
					NULL, self->s.modelScale );

		trap->G2API_GiveMeVectorFromMatrix( boltMatrix, ORIGIN, org2 );
		*/
		VectorCopy( top->r.currentOrigin, org2 );

		VectorSubtract( org, org2, enemyDir );
		vectoangles( enemyDir, desiredAngles );
		desiredAngles[PITCH] = AngleNormalize180(desiredAngles[PITCH]);

		if (desiredAngles[PITCH] < -pitchCap)
		{
			desiredAngles[PITCH] = -pitchCap;
		}
		else if (desiredAngles[PITCH] > pitchCap)
		{
			desiredAngles[PITCH] = pitchCap;
		}

		diffYaw = AngleSubtract( desiredAngles[YAW], top->r.currentAngles[YAW] );
		diffPitch = AngleSubtract( desiredAngles[PITCH], top->r.currentAngles[PITCH] );
	}
	else
	{//FIXME: Pan back and forth in original facing
		// no enemy, so make us slowly sweep back and forth as if searching for a new one
		desiredAngles[YAW] = sin( level.time * 0.0001f + top->count );
		desiredAngles[YAW] *=  60.0f;
		desiredAngles[YAW] += self->s.angles[YAW];
		desiredAngles[YAW] = AngleNormalize180( desiredAngles[YAW] );
		diffYaw = AngleSubtract( desiredAngles[YAW], top->r.currentAngles[YAW] );
		diffPitch = AngleSubtract( 0, top->r.currentAngles[PITCH] );
		turnSpeed = 1.0f;
	}

	if ( diffYaw )
	{
		// cap max speed....
		if ( fabs(diffYaw) > turnSpeed )
		{
			diffYaw = ( diffYaw >= 0 ? turnSpeed : -turnSpeed );
		}
	}
	if ( diffPitch )
	{
		if ( fabs(diffPitch) > turnSpeed )
		{
			// cap max speed
			diffPitch = (diffPitch > 0.0f ? turnSpeed : -turnSpeed );
		}
	}
	// ...then set up our desired yaw
	VectorSet( setAngle, diffPitch, diffYaw, 0 );

	VectorCopy( top->r.currentAngles, top->s.apos.trBase );
	VectorScale( setAngle, (1000/FRAMETIME), top->s.apos.trDelta );
	top->s.apos.trTime = level.time;
	top->s.apos.trType = TR_LINEAR_STOP;
	top->s.apos.trDuration = FRAMETIME;

	if ( diffYaw || diffPitch )
	{
		top->s.loopSound = G_SoundIndex( "sound/vehicles/weapons/hoth_turret/turn.wav" );
	}
	else
	{
		top->s.loopSound = 0;
	}
}

//-----------------------------------------------------
static void turret_turnoff( gentity_t *self )
//-----------------------------------------------------
{
	gentity_t *top = &g_entities[self->r.ownerNum];
	if ( top != NULL )
	{//still have a top
		//stop it from rotating
		VectorCopy( top->r.currentAngles, top->s.apos.trBase );
		VectorClear( top->s.apos.trDelta );
		top->s.apos.trTime = level.time;
		top->s.apos.trType = TR_STATIONARY;
	}

	self->s.loopSound = 0;
	// shut-down sound
	//G_Sound( self, CHAN_BODY, G_SoundIndex( "sound/chars/turret/shutdown.wav" ));

	// Clear enemy
	self->enemy = NULL;
}

//-----------------------------------------------------
static void turret_sleep( gentity_t *self )
//-----------------------------------------------------
{
	if ( self->enemy == NULL )
	{
		// we don't need to play sound
		return;
	}

	// make turret play ping sound for 5 seconds
	self->aimDebounceTime = level.time + 5000;

	// Clear enemy
	self->enemy = NULL;
}

//-----------------------------------------------------
static qboolean turret_find_enemies( gentity_t *self )
//-----------------------------------------------------
{
	qboolean	found = qfalse;
	int			i, count;
	float		bestDist = self->radius * self->radius;
	float		enemyDist;
	vec3_t		enemyDir, org, org2;
	gentity_t	*entity_list[MAX_GENTITIES], *target, *bestTarget = NULL;
	trace_t		tr;
	gentity_t *top = &g_entities[self->r.ownerNum];
	if ( !top )
	{
		return qfalse;
	}

	if ( self->aimDebounceTime > level.time ) // time since we've been shut off
	{
		// We were active and alert, i.e. had an enemy in the last 3 secs
		if ( self->timestamp < level.time )
		{
			//G_Sound(self, CHAN_BODY, G_SoundIndex( "sound/chars/turret/ping.wav" ));
			self->timestamp = level.time + 1000;
		}
	}

	VectorCopy( top->r.currentOrigin, org2 );

	count = G_RadiusList( org2, self->radius, self, qtrue, entity_list );

	for ( i = 0; i < count; i++ )
	{
		target = entity_list[i];

		if ( !target->client )
		{
			// only attack clients
			continue;
		}
		if ( target == self || !target->takedamage || target->health <= 0 || ( target->flags & FL_NOTARGET ))
		{
			continue;
		}
		if ( target->client->sess.sessionTeam == TEAM_SPECTATOR )
		{
			continue;
		}
		if ( target->client->tempSpectate >= level.time )
		{
			continue;
		}
		if ( self->alliedTeam )
		{
			if ( target->client )
			{
				if ( target->client->sess.sessionTeam == self->alliedTeam )
				{
					// A bot/client/NPC we don't want to shoot
					continue;
				}
			}
			else if ( target->teamnodmg == self->alliedTeam )
			{
				// An ent we don't want to shoot
				continue;
			}
		}
		if ( !trap->InPVS( org2, target->r.currentOrigin ))
		{
			continue;
		}

		VectorCopy( target->r.currentOrigin, org );
		org[2] += target->r.maxs[2]*0.5f;

		trap->Trace( &tr, org2, NULL, NULL, org, self->s.number, MASK_SHOT, qfalse, 0, 0 );

		if ( !tr.allsolid && !tr.startsolid && ( tr.fraction == 1.0 || tr.entityNum == target->s.number ))
		{
			// Only acquire if have a clear shot, Is it in range and closer than our best?
			VectorSubtract( target->r.currentOrigin, top->r.currentOrigin, enemyDir );
			enemyDist = VectorLengthSquared( enemyDir );

			if ( enemyDist < bestDist // all things equal, keep current
				|| (!Q_stricmp( "atst_vehicle", target->NPC_type ) && bestTarget && Q_stricmp( "atst_vehicle", bestTarget->NPC_type ) ) )//target AT-STs over non-AT-STs... FIXME: must be a better, easier way to tell this, no?
			{
				if ( self->attackDebounceTime < level.time )
				{
					// We haven't fired or acquired an enemy in the last 2 seconds-start-up sound
					//G_Sound( self, CHAN_BODY, G_SoundIndex( "sound/chars/turret/startup.wav" ));

					// Wind up turrets for a bit
					self->attackDebounceTime = level.time + 1400;
				}

				bestTarget = target;
				bestDist = enemyDist;
				found = qtrue;
			}
		}
	}

	if ( found )
	{
		G_SetEnemy( self, bestTarget );
		if ( VALIDSTRING( self->target2 ))
		{
			G_UseTargets2( self, self, self->target2 );
		}
	}

	return found;
}

//-----------------------------------------------------
void turret_base_think( gentity_t *self )
//-----------------------------------------------------
{
	qboolean	turnOff = qtrue;
	float		enemyDist;
	vec3_t		enemyDir, org, org2;

	if ( self->spawnflags & 1 )
	{
		// not turned on
		turret_turnoff( self );

		// No target
		self->flags |= FL_NOTARGET;
		self->nextthink = -1;//never think again
		return;
	}
	else
	{
		// I'm all hot and bothered
		self->flags &= ~FL_NOTARGET;
		//remember to keep thinking!
		self->nextthink = level.time + FRAMETIME;
	}

	if ( !self->enemy )
	{
		if ( turret_find_enemies( self ))
		{
			turnOff = qfalse;
		}
	}
	else if ( self->enemy->client && self->enemy->client->sess.sessionTeam == TEAM_SPECTATOR )
	{//don't keep going after spectators
		self->enemy = NULL;
	}
	else if ( self->enemy->client && self->enemy->client->tempSpectate >= level.time )
	{//don't keep going after spectators
		self->enemy = NULL;
	}
	else
	{//FIXME: remain single-minded or look for a new enemy every now and then?
		if ( self->enemy->health > 0 )
		{
			// enemy is alive
			VectorSubtract( self->enemy->r.currentOrigin, self->r.currentOrigin, enemyDir );
			enemyDist = VectorLengthSquared( enemyDir );

			if ( enemyDist < (self->radius * self->radius) )
			{
				// was in valid radius
				if ( trap->InPVS( self->r.currentOrigin, self->enemy->r.currentOrigin ) )
				{
					// Every now and again, check to see if we can even trace to the enemy
					trace_t tr;

					if ( self->enemy->client )
					{
						VectorCopy( self->enemy->client->renderInfo.eyePoint, org );
					}
					else
					{
						VectorCopy( self->enemy->r.currentOrigin, org );
					}
					VectorCopy( self->r.currentOrigin, org2 );
					if ( self->spawnflags & 2 )
					{
						org2[2] += 10;
					}
					else
					{
						org2[2] -= 10;
					}
					trap->Trace( &tr, org2, NULL, NULL, org, self->s.number, MASK_SHOT, qfalse, 0, 0 );

					if ( !tr.allsolid && !tr.startsolid && tr.entityNum == self->enemy->s.number )
					{
						turnOff = qfalse;	// Can see our enemy
					}
				}
			}
		}

		turret_head_think( self );
	}

	if ( turnOff )
	{
		if ( self->bounceCount < level.time ) // bounceCount is used to keep the thing from ping-ponging from on to off
		{
			turret_sleep( self );
		}
	}
	else
	{
		// keep our enemy for a minimum of 2 seconds from now
		self->bounceCount = level.time + 2000 + Q_flrand(0.0f, 1.0f) * 150;
	}

	turret_aim( self );
}

//-----------------------------------------------------------------------------
void turret_base_use( gentity_t *self, gentity_t *other, gentity_t *activator )
//-----------------------------------------------------------------------------
{
	// Toggle on and off
	self->spawnflags = (self->spawnflags ^ 1);

	/*
	if (( self->s.eFlags & EF_SHADER_ANIM ) && ( self->spawnflags & 1 )) // Start_Off
	{
		self->s.frame = 1; // black
	}
	else
	{
		self->s.frame = 0; // glow
	}
	*/
}


/*QUAKED misc_turret (1 0 0) (-48 -48 0) (48 48 144) START_OFF
Large 2-piece turbolaser turret

  START_OFF - Starts off

  radius - How far away an enemy can be for it to pick it up (default 1024)
  wait	- Time between shots (default 300 ms)
  dmg	- How much damage each shot does (default 100)
  health - How much damage it can take before exploding (default 3000)
  speed - how fast it turns (default 10)

  splashDamage - How much damage the explosion does (300)
  splashRadius - The radius of the explosion (128)

  shotspeed - speed at which projectiles will move

  targetname - Toggles it on/off
  target - What to use when destroyed
  target2 - What to use when it decides to start shooting at an enemy

  showhealth - set to 1 to show health bar on this entity when crosshair is over it

  teamowner - crosshair shows green for this team, red for opposite team
	0 - none
	1 - red
	2 - blue

  alliedTeam - team that this turret won't target
	0 - none
	1 - red
	2 - blue

  teamnodmg - team that turret does not take damage from
	0 - none
	1 - red
	2 - blue

"icon" - icon that represents the objective on the radar
*/
//-----------------------------------------------------
void SP_misc_turret( gentity_t *base )
//-----------------------------------------------------
{
	char* s;

	base->s.modelindex2 = G_ModelIndex( "models/map_objects/hoth/turret_bottom.md3" );
	base->s.modelindex = G_ModelIndex( "models/map_objects/hoth/turret_base.md3" );
	//base->playerModel = trap->G2API_InitGhoul2Model( base->ghoul2, "models/map_objects/imp_mine/turret_canon.glm", base->s.modelindex );
	//base->s.radius = 80.0f;

	//trap->G2API_SetBoneAngles( &base->ghoul2[base->playerModel], "Bone_body", vec3_origin, BONE_ANGLES_POSTMULT, POSITIVE_Y, POSITIVE_Z, POSITIVE_X, NULL );
	//base->torsoBolt = trap->G2API_AddBolt( &base->ghoul2[base->playerModel], "*flash03" );

	G_SpawnString( "icon", "", &s );
	if (s && s[0])
	{
		// We have an icon, so index it now.  We are reusing the genericenemyindex
		// variable rather than adding a new one to the entity state.
		base->s.genericenemyindex = G_IconIndex(s);
	}

	G_SetAngles( base, base->s.angles );
	G_SetOrigin( base, base->s.origin );

	base->r.contents = CONTENTS_BODY;

	VectorSet( base->r.maxs, 32.0f, 32.0f, 128.0f );
	VectorSet( base->r.mins, -32.0f, -32.0f, 0.0f );

	base->use = turret_base_use;
	base->think = turret_base_think;
	// don't start working right away
	base->nextthink = level.time + FRAMETIME * 5;

	trap->LinkEntity( (sharedEntity_t *)base );

	if ( !turret_base_spawn_top( base ) )
	{
		G_FreeEntity( base );
	}
}

//-----------------------------------------------------
qboolean turret_base_spawn_top( gentity_t *base )
{
	vec3_t		org;
	int			t;

	gentity_t *top = G_Spawn(qtrue);
	if ( !top )
	{
		return qfalse;
	}

	top->s.modelindex = G_ModelIndex( "models/map_objects/hoth/turret_top_new.md3" );
	top->s.modelindex2 = G_ModelIndex( "models/map_objects/hoth/turret_top.md3" );
	G_SetAngles( top, base->s.angles );
	VectorCopy( base->s.origin, org );
	org[2] += 128;
	G_SetOrigin( top, org );

	base->r.ownerNum = top->s.number;
	top->r.ownerNum = base->s.number;

	if ( base->team && base->team[0] && //level.gametype == GT_SIEGE &&
		!base->teamnodmg)
	{
		base->teamnodmg = atoi(base->team);
	}
	base->team = NULL;
	top->teamnodmg = base->teamnodmg;
	top->alliedTeam = base->alliedTeam;

	base->s.eType = ET_GENERAL;

	// Set up our explosion effect for the ExplodeDeath code....
	G_EffectIndex( "turret/explode" );
	G_EffectIndex( "sparks/spark_exp_nosnd" );
	G_EffectIndex( "turret/hoth_muzzle_flash" );

	// this is really the pitch angle.....
	top->speed = 0;

	// this is a random time offset for the no-enemy-search-around-mode
	top->count = Q_flrand(0.0f, 1.0f) * 9000;

	if ( !base->health )
	{
		base->health = 3000;
	}
	top->health = base->health;

	G_SpawnInt( "showhealth", "0", &t );

	if (t)
	{ //a non-0 maxhealth value will mean we want to show the health on the hud
		top->maxHealth = base->health; //acts as "maxhealth"
		G_ScaleNetHealth(top);

		base->maxHealth = base->health;
		G_ScaleNetHealth(base);
	}

	base->takedamage = qtrue;
	base->pain = TurretBasePain;
	base->die = bottom_die;

	//design specified shot speed
	G_SpawnFloat( "shotspeed", "1100", &base->mass );
	top->mass = base->mass;

	//even if we don't want to show health, let's at least light the crosshair up properly over ourself
	if ( !top->s.teamowner )
	{
		top->s.teamowner = top->alliedTeam;
	}

	base->alliedTeam = top->alliedTeam;
	base->s.teamowner = top->s.teamowner;

	base->s.shouldtarget = qtrue;
	top->s.shouldtarget = qtrue;

	//link them to each other
	base->target_ent = top;
	top->target_ent = base;

	//top->s.owner = MAX_CLIENTS; //not owned by any client

	// search radius
	if ( !base->radius )
	{
		base->radius = 1024;
	}
	top->radius = base->radius;

	// How quickly to fire
	if ( !base->wait )
	{
		base->wait = 300 + Q_flrand(0.0f, 1.0f) * 55;
	}
	top->wait = base->wait;

	if ( !base->splashDamage )
	{
		base->splashDamage = 300;
	}
	top->splashDamage = base->splashDamage;

	if ( !base->splashRadius )
	{
		base->splashRadius = 128;
	}
	top->splashRadius = base->splashRadius;

	// how much damage each shot does
	if ( !base->damage )
	{
		base->damage = 100;
	}
	top->damage = base->damage;

	// how fast it turns
	if ( !base->speed )
	{
		base->speed = 20;
	}
	top->speed = base->speed;

	VectorSet( top->r.maxs, 48.0f, 48.0f, 16.0f );
	VectorSet( top->r.mins, -48.0f, -48.0f, 0.0f );
	// Precache moving sounds
	//G_SoundIndex( "sound/chars/turret/startup.wav" );
	//G_SoundIndex( "sound/chars/turret/shutdown.wav" );
	//G_SoundIndex( "sound/chars/turret/ping.wav" );
	G_SoundIndex( "sound/vehicles/weapons/hoth_turret/turn.wav" );
	top->genericValue13 = G_EffectIndex( "turret/hoth_muzzle_flash" );
	top->genericValue14 = G_EffectIndex( "turret/hoth_shot" );
	top->genericValue15 = G_EffectIndex( "turret/hoth_impact" );

	top->r.contents = CONTENTS_BODY;

	//base->max_health = base->health;
	top->takedamage = qtrue;
	top->pain = TurretPain;
	top->die  = auto_turret_die;

	top->material = MAT_METAL;
	//base->r.svFlags |= SVF_NO_TELEPORT|SVF_NONNPC_ENEMY|SVF_SELF_ANIMATING;

	// Register this so that we can use it for the missile effect
	RegisterItem( BG_FindItemForWeapon( WP_EMPLACED_GUN ));

	// But set us as a turret so that we can be identified as a turret
	top->s.weapon = WP_EMPLACED_GUN;

	trap->LinkEntity( (sharedEntity_t *)top );
	return qtrue;
}

// Campaign map defenses. The SP ion cannon and sentry both use a Ghoul2
// muzzle. Map sentries have no deployer, carry their own ammunition and
// compare NPC allegiances instead of the owner's multiplayer team.
static qboolean Campaign_DefenseModel( gentity_t *self, const char *path, int marker, int scale, int radius ) {
	if ( level.gametype != GT_SINGLE_PLAYER ) {
		G_FreeEntity( self );
		return qfalse;
	}
	G_SetOrigin( self, self->s.origin );
	G_SetAngles( self, self->s.angles );
	self->s.eType = ET_GENERAL;
	self->s.generic1 = marker;
	self->s.modelindex = G_ModelIndex( path );
	self->s.g2radius = radius;
	self->s.modelGhoul2 = 1;
	self->s.iModelScale = scale;
	VectorSet( self->modelScale, scale * 0.01f, scale * 0.01f, scale * 0.01f );
	trap->G2API_InitGhoul2Model( &self->ghoul2, path, 0, 0, 0, 0, 0 );
	if ( !self->ghoul2 || (self->genericValue11 = trap->G2API_AddBolt( self->ghoul2, 0, "*flash02" )) < 0 ) {
		Com_Printf( S_COLOR_YELLOW "Campaign: missing turret muzzle on %s\n", path );
		G_FreeEntity( self );
		return qfalse;
	}
	self->takedamage = qtrue;
	return qtrue;
}

static qboolean Campaign_DefenseMuzzle( gentity_t *self, vec3_t org, vec3_t forward ) {
	mdxaBone_t matrix;
	if ( !trap->G2API_GetBoltMatrix( self->ghoul2, 0, self->genericValue11, &matrix,
		self->r.currentAngles, self->r.currentOrigin, level.time, NULL, self->modelScale ) ) return qfalse;
	BG_GiveMeVectorFromMatrix( &matrix, ORIGIN, org );
	// GetBoltMatrix in MP rotates the first two basis vectors. SP's positive
	// Y is the negative X column here, including barrel motion and recoil.
	BG_GiveMeVectorFromMatrix( &matrix, NEGATIVE_X, forward );
	return VectorNormalize( forward ) > 0;
}

static void Campaign_DefenseAnim( gentity_t *self, int end, float rate ) {
	self->s.eFlags |= EF_G2ANIMATING;
	self->s.torsoAnim = 0;
	self->s.legsAnim = end;
	self->s.torsoFlip = !self->s.torsoFlip;
	trap->G2API_SetBoneAnim( self->ghoul2, 0, "model_root", 0, end, BONE_ANIM_OVERRIDE_FREEZE,
		rate, level.time, -1, 0 );
}

static void Campaign_DefenseDie( gentity_t *self, gentity_t *inflictor, gentity_t *attacker, int damage, int mod ) {
	qboolean ion = self->s.generic1 == CAMP_ION_CANNON;
	vec3_t origin, up = { 0, 0, 1 };
	self->die = NULL;
	self->use = NULL;
	self->think = NULL;
	self->nextthink = 0;
	self->takedamage = qfalse;
	self->health = self->s.loopSound = self->r.contents = 0;
	self->s.eFlags &= ~EF_G2ANIMATING;
	self->s.weapon = WP_NONE;
	VectorCopy( self->r.currentOrigin, origin );
	origin[2] += ion ? 20 : 10;
	G_PlayEffectID( G_EffectIndex( ion ? "env/ion_cannon_explosion" : "turret/explode" ), origin, up );
	if ( developer.integer ) Com_Printf( "CAMPDEFENSE destroyed=%s id=%d\n", self->classname, self->s.number );
	if ( self->splashDamage > 0 && self->splashRadius > 0 )
		G_RadiusDamage( self->r.currentOrigin, attacker, self->splashDamage, self->splashRadius, attacker, NULL, MOD_UNKNOWN );
	if ( ion ) {
		G_KillG2Queue( self->s.number );
		trap->G2API_RemoveGhoul2Model( &self->ghoul2, 0 );
		self->s.modelGhoul2 = 0;
		self->s.modelindex = G_ModelIndex( "models/map_objects/imp_mine/ion_cannon_damage.md3" );
		trap->LinkEntity( (sharedEntity_t *)self );
	}
	if ( self->target ) G_UseTargets( self, attacker );
	if ( !ion && self->inuse ) G_FreeEntity( self );
}

static void Campaign_DefenseUse( gentity_t *self, gentity_t *other, gentity_t *activator ) {
	self->spawnflags ^= 1;
	self->nextthink = (self->spawnflags & 1) ? 0 : level.time + FRAMETIME;
	if ( developer.integer ) Com_Printf( "CAMPDEFENSE toggle=%s id=%d active=%d\n",
		self->classname, self->s.number, !(self->spawnflags & 1) );
}

static int Campaign_IonTime( gentity_t *self, float delay ) {
	int interval = (int)(delay + Q_flrand( -1, 1 ) * self->random);
	return level.time + Q_max( FRAMETIME, interval );
}

static void Campaign_IonThink( gentity_t *self ) {
	if ( self->spawnflags & 2 ) {
		if ( !self->count ) {
			self->nextthink = Campaign_IonTime( self, self->delay );
			self->count = Q_irand( 0, 5 );
			return;
		}
		--self->count;
	}
	vec3_t org, dir;
	self->nextthink = Campaign_IonTime( self, self->wait );
	if ( Campaign_DefenseMuzzle( self, org, dir ) ) {
		G_PlayEffectID( self->genericValue13, org, dir );
		Campaign_DefenseAnim( self, 8, 0.6f );
		if ( developer.integer ) Com_Printf( "CAMPDEFENSE ion=%d time=%d left=%d muzzle=%.0f,%.0f,%.0f dir=%.2f,%.2f,%.2f\n",
			self->s.number, level.time, self->count, org[0], org[1], org[2], dir[0], dir[1], dir[2] );
		if ( self->target2 ) G_UseTargets2( self, self, self->target2 );
	}
}

void SP_misc_ion_cannon( gentity_t *self ) {
	if ( !Campaign_DefenseModel( self, "models/map_objects/imp_mine/ion_cannon.glm", CAMP_ION_CANNON, 200, 320 ) ) return;
	G_ModelIndex( "models/map_objects/imp_mine/ion_cannon_damage.md3" );
	G_EffectIndex( "env/ion_cannon_explosion" );
	self->genericValue13 = G_EffectIndex( "env/ion_cannon" );
	self->wait = self->wait ? Q_max( 500, self->wait ) : 1500;
	if ( !self->random ) self->random = 400;
	G_SpawnInt( "delay", "6000", &self->delay );
	self->delay = self->delay ? Q_max( 1000, self->delay ) : 6000;
	self->flags |= FL_DMG_BY_HEAVY_WEAP_ONLY;
	if ( self->spawnflags & 4 ) self->flags |= FL_SHIELDED;
	G_SpawnInt( "health", "2000", &self->health );
	self->think = Campaign_IonThink;
	self->die = Campaign_DefenseDie;
	self->use = Campaign_DefenseUse;
	if ( self->spawnflags & 2 ) self->count = Q_irand( 0, 5 );
	if ( !(self->spawnflags & 1) ) self->nextthink = Campaign_IonTime( self, self->wait );
	self->r.contents = CONTENTS_BODY;
	VectorSet( self->r.mins, -141, -148, 0 );
	VectorSet( self->r.maxs, 142, 135, 245 );
	trap->LinkEntity( (sharedEntity_t *)self );
	if ( developer.integer ) Com_Printf( "CAMPDEFENSE cannon=%d flags=%d wait=%d delay=%d health=%d\n",
		self->s.number, self->spawnflags, (int)self->wait, self->delay, self->health );
}

static qboolean Campaign_SentrySees( gentity_t *self, gentity_t *target, vec3_t muzzle ) {
	trace_t trace;
	vec3_t eye;
	if ( !target || !target->inuse || !target->client || !target->takedamage || target->health <= 0 ||
		(target->flags & FL_NOTARGET) || target->client->playerTeam == self->genericValue12 ||
		(target->s.number < MAX_CLIENTS && target->client->sess.sessionTeam == TEAM_SPECTATOR) ||
		!trap->InPVS( muzzle, target->r.currentOrigin ) ) return qfalse;
	VectorCopy( target->r.currentOrigin, eye );
	eye[2] += target->client->ps.viewheight - 15;
	JP_Trace( &trace, muzzle, NULL, NULL, eye, self->s.number, MASK_SHOT, qfalse, 0, 0 );
	return !trace.startsolid && !trace.allsolid && (trace.entityNum == target->s.number || trace.fraction == 1);
}

static void Campaign_SentryAcquire( gentity_t *self, vec3_t muzzle ) {
	gentity_t *list[MAX_GENTITIES];
	int count = G_RadiusList( muzzle, self->radius, self, qtrue, list );
	float best = self->radius * self->radius;
	for ( int i = 0; i < count; ++i ) {
		float d = DistanceSquared( list[i]->r.currentOrigin, self->r.currentOrigin );
		if ( d < best && Campaign_SentrySees( self, list[i], muzzle ) ) {
			self->enemy = list[i];
			best = d;
		}
	}
	if ( !self->enemy ) return;
	G_Sound( self, CHAN_BODY, G_SoundIndex( "sound/chars/turret/startup.wav" ) );
	self->attackDebounceTime = level.time + Q_irand( 900, 1100 );
	self->bounceCount = level.time + 600;
	if ( developer.integer ) Com_Printf( "CAMPDEFENSE acquire=%d target=%d team=%d ignore=%d distance=%.0f\n",
		self->s.number, self->enemy->s.number, self->enemy->client->playerTeam, self->genericValue12, sqrtf( best ) );
	if ( self->target2 ) G_UseTargets2( self, self, self->target2 );
}

static void Campaign_SentryAim( gentity_t *self ) {
	vec3_t desired, pitch = { 0 }, yaw = { 0 };
	if ( self->enemy && self->enemy->client ) {
		vec3_t delta;
		VectorSubtract( self->enemy->r.currentOrigin, self->r.currentOrigin, delta );
		delta[2] += self->enemy->client->ps.viewheight - 40;
		vectoangles( delta, desired );
		self->s.angles2[YAW] += Com_Clamp( -10, 10, AngleSubtract( desired[YAW], self->s.angles2[YAW] ) );
		self->s.angles2[PITCH] += Com_Clamp( -4, 4, AngleSubtract( desired[PITCH], self->s.angles2[PITCH] ) );
	} else {
		self->s.angles2[YAW] -= 2.0f * sinf( level.time * 0.0001f + self->count );
	}
	self->s.angles2[YAW] = AngleNormalize360( self->s.angles2[YAW] );
	pitch[0] = -self->s.angles2[PITCH];
	yaw[2] = self->s.angles2[YAW] - self->r.currentAngles[YAW];
	trap->G2API_SetBoneAngles( self->ghoul2, 0, "bone_barrel", pitch, BONE_ANGLES_POSTMULT,
		POSITIVE_Y, POSITIVE_Z, NEGATIVE_X, NULL, 0, level.time );
	trap->G2API_SetBoneAngles( self->ghoul2, 0, "bone_gback", pitch, BONE_ANGLES_POSTMULT,
		POSITIVE_Y, POSITIVE_Z, NEGATIVE_X, NULL, 0, level.time );
	trap->G2API_SetBoneAngles( self->ghoul2, 0, "bone_hinge", yaw, BONE_ANGLES_POSTMULT,
		POSITIVE_Y, POSITIVE_Z, POSITIVE_X, NULL, 0, level.time );
}

static void Campaign_SentryThink( gentity_t *self ) {
	if ( !self->count || (self->spawnflags & 1) ) return;
	if ( !(self->s.eFlags & EF_G2ANIMATING) ) {
		Campaign_DefenseAnim( self, 11, 0.8f );
		self->nextthink = level.time + 1200;
		return;
	}
	self->nextthink = level.time + FRAMETIME;
	vec3_t org, dir;
	if ( !Campaign_DefenseMuzzle( self, org, dir ) ) return;
	if ( self->enemy ) {
		if ( Campaign_SentrySees( self, self->enemy, org ) ) {
			self->bounceCount = level.time + Q_irand( 500, 650 );
		} else if ( self->bounceCount < level.time || !self->enemy->inuse || !self->enemy->client ||
			self->enemy->health <= 0 || self->enemy->client->playerTeam == self->genericValue12 ) {
			self->enemy = NULL;
			self->aimDebounceTime = level.time + 5000;
			G_Sound( self, CHAN_BODY, G_SoundIndex( "sound/chars/turret/shutdown.wav" ) );
		}
	}
	if ( !self->enemy && self->aimDebounceTime <= level.time ) Campaign_SentryAcquire( self, org );
	if ( !self->inuse || (self->spawnflags & 1) ) return;
	Campaign_SentryAim( self );
	if ( !self->enemy || self->attackDebounceTime >= level.time || Q_flrand( 0, 1 ) <= 0.3f ||
		!Campaign_DefenseMuzzle( self, org, dir ) ) return;
	if ( self->count > 0 && !--self->count ) {
		self->nextthink = 0;
		G_Sound( self, CHAN_BODY, G_SoundIndex( "sound/chars/turret/shutdown.wav" ) );
		return;
	}
	G_PlayEffectID( self->genericValue13, org, dir );
	gentity_t *bolt = CreateMissileNew( org, dir, 900, 10000, self, qfalse, qfalse, qfalse );
	bolt->classname = "turret_proj";
	bolt->s.weapon = WP_TURRET;
	bolt->damage = 2;
	bolt->dflags = DAMAGE_NO_KNOCKBACK;
	bolt->methodOfDeath = MOD_SENTRY;
	bolt->clipmask = MASK_SHOT | CONTENTS_LIGHTSABER;
	VectorSet( bolt->r.mins, -1, -1, -1 );
	VectorSet( bolt->r.maxs, 1, 1, 1 );
	if ( developer.integer ) Com_Printf( "CAMPDEFENSE shot=%d target=%d left=%d muzzle=%.0f,%.0f,%.0f dir=%.2f,%.2f,%.2f\n",
		self->s.number, self->enemy->s.number, self->count, org[0], org[1], org[2], dir[0], dir[1], dir[2] );
}

void SP_misc_sentry_turret( gentity_t *self ) {
	if ( !Campaign_DefenseModel( self, "models/items/psgun.glm", CAMP_SENTRY, 100, 30 ) ) return;
	self->genericValue12 = NPCTEAM_NEUTRAL;
	if ( self->team && !Q_stricmp( self->team, "enemy" ) ) self->genericValue12 = NPCTEAM_ENEMY;
	if ( self->team && !Q_stricmp( self->team, "player" ) ) self->genericValue12 = NPCTEAM_PLAYER;
	self->team = NULL;
	self->s.angles2[YAW] = self->r.currentAngles[YAW];
	if ( self->radius <= 0 ) self->radius = 512;
	if ( !self->health ) self->health = 50;
	if ( !self->count ) self->count = 150;
	self->s.weapon = WP_TURRET;
	self->s.shouldtarget = qtrue;
	self->s.owner = ENTITYNUM_NONE;
	self->genericValue13 = G_EffectIndex( "turret/muzzle_flash" );
	G_EffectIndex( "turret/explode" );
	self->think = Campaign_SentryThink;
	self->die = Campaign_DefenseDie;
	self->use = Campaign_DefenseUse;
	if ( !(self->spawnflags & 1) ) self->nextthink = level.time + 1000;
	self->r.contents = CONTENTS_SHOTCLIP | CONTENTS_CORPSE;
	VectorSet( self->r.mins, -8, -8, 0 );
	VectorSet( self->r.maxs, 8, 8, 18 );
	trap->LinkEntity( (sharedEntity_t *)self );
	if ( developer.integer ) Com_Printf( "CAMPDEFENSE sentry=%d team=%d radius=%.0f count=%d health=%d\n",
		self->s.number, self->genericValue12, (double)self->radius, self->count, self->health );
}
