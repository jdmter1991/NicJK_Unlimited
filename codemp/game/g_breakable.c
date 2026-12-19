/*
===========================================================================
NicJK - breakable map models: misc_model_breakable, misc_exploding_crate, misc_gas_tank.
Copyright (C) 1999 - 2005, Id Software, Inc.
Copyright (C) 2000 - 2013, Raven Software, Inc.
Copyright (C) 2001 - 2013, Activision, Inc.
Copyright (C) 2013 - 2015, OpenJK contributors
Copyright (C) 2026, NicJK contributors

Ported from the SP game code (OpenJK code/game/g_breakable.cpp, g_misc.cpp) to the MP game, so the breakables of the SP
maps (and of MP maps) break as they do in SP: base JKA MP only had a stub without pain, death, use or chunks. The
OpenJediProject port (GPLv2) was the guide for the MP side. Part of the Campaign game mode
(docs/SP_CAMPAIGN_GAMETYPE.md), but used by every game mode.

GPLv2, see LICENSE.txt.
===========================================================================
*/

#include "g_local.h"

void G_MiscModelExplosion( vec3_t mins, vec3_t maxs, int size, material_t chunkType );	// g_mover.c
void G_Chunks( int owner, vec3_t origin, const vec3_t normal, const vec3_t mins, const vec3_t maxs,
	float speed, int numChunks, material_t chunkType, int customChunk, float baseScale );
void CacheChunkEffects( material_t material );
void G_RunObject( gentity_t *ent );													// g_object.c
void AddSightEvent( gentity_t *owner, vec3_t position, float radius, alertEventLevel_e alertLevel, float addLight );
void AddSoundEvent( gentity_t *owner, vec3_t position, float radius, alertEventLevel_e alertLevel, qboolean needLOS );
extern stringID_table_t TeamTable[];

void misc_model_breakable_die( gentity_t *self, gentity_t *inflictor, gentity_t *attacker, int damage, int meansOfDeath );

/*
==================
pain / death
==================
*/
void misc_model_breakable_pain( gentity_t *self, gentity_t *attacker, int damage ) {
	(void)attacker; (void)damage;
	if ( self->health > 0 ) {
		// still alive, react to the pain
		if ( self->paintarget ) {
			G_UseTargets2( self, self->activator, self->paintarget );
		}
		// Don't do script if dead
		G_ActivateBehavior( self, BSET_PAIN );
	}
}

void misc_model_breakable_die( gentity_t *self, gentity_t *inflictor, gentity_t *attacker, int damage, int meansOfDeath ) {
	int		numChunks;
	float	size = 0, scale;
	vec3_t	dir, up, dis;
	(void)damage; (void)meansOfDeath;

	if ( self->die == NULL ) {
		// I was probably already killed since my die func was removed (a cyclic target chain)
		return;
	}

	self->s.frame = 0;
	self->health = 0;

	// throw some chunks
	AngleVectors( self->s.apos.trBase, dir, NULL, NULL );
	VectorNormalize( dir );

	numChunks = Q_flrand( 0.0f, 1.0f ) * 6 + 20;

	VectorSubtract( self->r.absmax, self->r.absmin, dis );

	// volume, broken down by how many chunks we have (SP's formula)
	scale = sqrt( sqrt( dis[0] * dis[1] * dis[2] ) ) * 1.75f;
	if ( scale > 48 ) {
		size = 2;
	} else if ( scale > 24 ) {
		size = 1;
	}
	scale = scale / numChunks;

	if ( self->radius > 0.0f ) {
		// designer wants to scale the number of chunks
		numChunks *= self->radius;
	}

	VectorAdd( self->r.absmax, self->r.absmin, dis );
	VectorScale( dis, 0.5f, dis );

	G_Chunks( self->s.number, dis, dir, self->r.absmin, self->r.absmax, 300, numChunks, self->material, self->s.modelindex2 ? self->genericValue9 : 0, scale );

	self->pain = NULL;
	self->die = NULL;
	self->takedamage = qfalse;

	if ( !( self->spawnflags & 4 ) ) {
		// we don't want to stay solid (DEADSOLID not set)
		self->s.solid = 0;
		self->r.contents = 0;
		self->clipmask = 0;
		trap->LinkEntity( (sharedEntity_t *)self );
	}

	VectorSet( up, 0, 0, 1 );

	if ( self->target ) {
		G_UseTargets( self, attacker );
	}

	if ( inflictor && inflictor->client ) {
		VectorSubtract( self->r.currentOrigin, inflictor->r.currentOrigin, dir );
		VectorNormalize( dir );
	} else {
		VectorCopy( up, dir );
	}

	if ( !( self->spawnflags & 2048 ) ) {
		// NO_EXPLOSION not set: explode now
		if ( self->splashDamage > 0 && self->splashRadius > 0 ) {
			vec3_t org;
			AddSightEvent( attacker, self->r.currentOrigin, 256, AEL_DISCOVERED, 100 );
			AddSoundEvent( attacker, self->r.currentOrigin, 128, AEL_DISCOVERED, qfalse );

			// up the origin a little for the damage check: several models have their origin on the ground
			VectorCopy( self->r.currentOrigin, org );
			if ( self->r.mins[2] > -4 ) {
				org[2] = self->r.currentOrigin[2] + self->r.mins[2] + ( self->r.maxs[2] - self->r.mins[2] ) / 2.0f;
			}
			G_RadiusDamage( org, self, self->splashDamage, self->splashRadius, self, NULL, MOD_UNKNOWN );

			if ( self->model && ( !Q_stricmp( "models/map_objects/ships/tie_fighter.md3", self->model )
				|| !Q_stricmp( "models/map_objects/ships/tie_bomber.md3", self->model ) ) ) {
				// Tie Fighters are HUGE
				G_PlayEffectID( G_EffectIndex( "explosions/fighter_explosion2" ), self->r.currentOrigin, self->r.currentAngles );
				G_Sound( self, CHAN_AUTO, G_SoundIndex( "sound/weapons/tie_fighter/TIEexplode.wav" ) );
				self->s.loopSound = 0;
			} else {
				G_MiscModelExplosion( self->r.absmin, self->r.absmax, size, self->material );
				G_Sound( self, CHAN_AUTO, G_SoundIndex( "sound/weapons/explosions/cargoexplode.wav" ) );
				self->s.loopSound = 0;
			}
		} else {
			// just break
			AddSightEvent( attacker, self->r.currentOrigin, 128, AEL_DISCOVERED, 0 );
			AddSoundEvent( attacker, self->r.currentOrigin, 64, AEL_SUSPICIOUS, qfalse );
			G_MiscModelExplosion( self->r.absmin, self->r.absmax, size, self->material );
			G_Sound( self, CHAN_AUTO, G_SoundIndex( "sound/weapons/explosions/cargoexplode.wav" ) );
		}
	}

	self->think = NULL;
	self->nextthink = -1;

	if ( self->s.modelindex2 && !( self->spawnflags & 8 ) ) {
		// the damage model (model_d1), unless NO_DMODEL
		self->s.modelindex = self->s.modelindex2;
		G_ActivateBehavior( self, BSET_DEATH );
	} else {
		G_FreeEntity( self );
	}
}

/*
==================
use
==================
*/
static void misc_model_throw_at_target4( gentity_t *self, gentity_t *activator ) {
	vec3_t	pushDir, kvel;
	float	knockback = 200;
	float	mass = self->mass;
	gentity_t *target = G_Find( NULL, FOFS( targetname ), self->target4 );
	(void)activator;

	if ( !target ) {
		// nothing to throw ourselves at
		return;
	}
	VectorSubtract( target->r.currentOrigin, self->r.currentOrigin, pushDir );
	knockback -= VectorNormalize( pushDir );
	if ( knockback < 100 ) {
		knockback = 100;
	}

	VectorCopy( self->r.currentOrigin, self->s.pos.trBase );
	self->s.pos.trTime = level.time;
	if ( self->s.pos.trType != TR_INTERPOLATE ) {
		self->s.pos.trType = TR_GRAVITY;
	}

	if ( mass < 50 ) {
		mass = 50;
	}

	if ( g_gravity.value > 0 ) {
		VectorScale( pushDir, g_knockback.value * knockback / mass * 0.8f, kvel );
		kvel[2] = pushDir[2] * g_knockback.value * knockback / mass * 1.5f;
	} else {
		VectorScale( pushDir, g_knockback.value * knockback / mass, kvel );
	}

	VectorAdd( self->s.pos.trDelta, kvel, self->s.pos.trDelta );
	if ( g_gravity.value > 0 ) {
		if ( self->s.pos.trDelta[2] < knockback ) {
			self->s.pos.trDelta[2] = knockback;
		}
	}

	if ( self->think != G_RunObject ) {
		// spin it
		self->s.apos.trTime = level.time;
		self->s.apos.trType = TR_LINEAR;
		VectorClear( self->s.apos.trDelta );
		self->s.apos.trDelta[1] = Q_irand( -800, 800 );
	}
}

void misc_model_use( gentity_t *self, gentity_t *other, gentity_t *activator ) {
	if ( self->target4 ) {
		// throw me at my target
		misc_model_throw_at_target4( self, activator );
		return;
	}

	if ( self->health <= 0 && self->maxHealth > 0 ) {
		// used while broken: fire target3
		G_UseTargets2( self, activator, self->target3 );
		return;
	}

	// become solid again (START_OFF)
	if ( !self->count ) {
		self->count = 1;
		self->activator = activator;
		self->r.svFlags &= ~SVF_NOCLIENT;
		self->s.eFlags &= ~EF_NODRAW;
		if ( self->genericValue10 ) {
			self->r.contents = self->genericValue10;
			self->s.solid = SOLID_BMODEL;
			trap->LinkEntity( (sharedEntity_t *)self );
		}
	}

	G_ActivateBehavior( self, BSET_USE );

	// don't explode if they've requested it to not (USE_NOT_BREAK)
	if ( self->spawnflags & 64 ) {
		// usemodel toggling
		if ( self->spawnflags & 32 ) {
			if ( self->s.modelindex == self->sound1to2 ) {
				self->s.modelindex = self->sound2to1;
			} else {
				self->s.modelindex = self->sound1to2;
			}
		}
		return;
	}

	self->die = misc_model_breakable_die;
	misc_model_breakable_die( self, other, activator, self->health, MOD_UNKNOWN );
}

/*
==================
init
==================
*/
void misc_model_breakable_init( gentity_t *ent ) {
	if ( !ent->model ) {
		trap->Error( ERR_DROP, "no model set on %s at (%.1f %.1f %.1f)\n", ent->classname, ent->s.origin[0], ent->s.origin[1], ent->s.origin[2] );
	}

	// main model
	ent->s.modelindex = ent->sound2to1 = G_ModelIndex( ent->model );

	if ( ent->spawnflags & 1 ) {
		// blocks movement
		ent->r.contents = CONTENTS_SOLID | CONTENTS_OPAQUE | CONTENTS_BODY | CONTENTS_MONSTERCLIP | CONTENTS_BOTCLIP;
	} else if ( ent->health ) {
		// can only be shot
		ent->r.contents = CONTENTS_SHOTCLIP;
	}

	ent->use = misc_model_use;

	if ( ent->health ) {
		G_SoundIndex( "sound/weapons/explosions/cargoexplode.wav" );
		ent->maxHealth = ent->health;
		ent->takedamage = qtrue;
		ent->pain = misc_model_breakable_pain;
		ent->die = misc_model_breakable_die;
	}
}

void misc_model_breakable_gravity_init( gentity_t *ent, qboolean dropToFloor ) {
	trace_t		tr;
	vec3_t		top, bottom;

	G_EffectIndex( "melee/kick_impact" );
	G_EffectIndex( "melee/kick_impact_silent" );
	G_SoundIndex( "sound/movers/objects/objectHit.wav" );
	G_SoundIndex( "sound/movers/objects/objectHitHeavy.wav" );
	G_SoundIndex( "sound/movers/objects/objectBreak.wav" );

	ent->s.eType = ET_GENERAL;
	// (SP also sets EF_BOUNCE_HALF; MP objects bounce through physicsBounce)
	ent->clipmask = MASK_SOLID | CONTENTS_BODY | CONTENTS_MONSTERCLIP | CONTENTS_BOTCLIP;
	if ( !ent->mass ) {
		// not overridden by the designer
		ent->mass = VectorLength( ent->r.maxs ) + VectorLength( ent->r.mins );
	}
	ent->physicsBounce = ent->mass;

	if ( dropToFloor ) {
		VectorCopy( ent->r.currentOrigin, top );
		top[2] += 1;
		VectorCopy( ent->r.currentOrigin, bottom );
		bottom[2] = MIN_WORLD_COORD;
		trap->Trace( &tr, top, ent->r.mins, ent->r.maxs, bottom, ent->s.number, MASK_NPCSOLID, qfalse, 0, 0 );
		if ( !tr.allsolid && !tr.startsolid && tr.fraction < 1.0f ) {
			G_SetOrigin( ent, tr.endpos );
			trap->LinkEntity( (sharedEntity_t *)ent );
		}
	} else {
		G_SetOrigin( ent, ent->r.currentOrigin );
		trap->LinkEntity( (sharedEntity_t *)ent );
	}

	// set up for object thinking
	ent->s.pos.trType = VectorCompare( ent->s.pos.trDelta, vec3_origin ) ? TR_STATIONARY : TR_GRAVITY;
	VectorCopy( ent->r.currentOrigin, ent->s.pos.trBase );
	VectorClear( ent->s.pos.trDelta );
	ent->s.pos.trTime = level.time;

	ent->s.apos.trType = VectorCompare( ent->s.apos.trDelta, vec3_origin ) ? TR_STATIONARY : TR_LINEAR;
	VectorCopy( ent->r.currentAngles, ent->s.apos.trBase );
	VectorClear( ent->s.apos.trDelta );
	ent->s.apos.trTime = level.time;

	ent->nextthink = level.time + FRAMETIME;
	ent->think = G_RunObject;
}

/*
==================
the TIE fighter and TIE bomber map models (SP: fire at / bomb the player)
==================
*/
static gentity_t *Breakable_NearestPlayer( gentity_t *self, float *dist ) {
	gentity_t *best = NULL;
	float bestDist = 0;
	for ( int i = 0; i < level.maxclients; i++ ) {
		gentity_t *p = &g_entities[i];
		if ( !p->inuse || !p->client || p->health <= 0 || p->client->sess.sessionTeam == TEAM_SPECTATOR ) {
			continue;
		}
		const float d = Distance( p->r.currentOrigin, self->r.currentOrigin );
		if ( !best || d < bestDist ) {
			best = p;
			bestDist = d;
		}
	}
	if ( dist ) {
		*dist = bestDist;
	}
	return best;
}

static void TieFighter_FireBolt( gentity_t *self, const vec3_t fwd, const vec3_t rt, float side ) {
	gentity_t *bolt = G_Spawn( qfalse );
	bolt->classname = "tie_proj";
	bolt->nextthink = level.time + 10000;
	bolt->think = G_FreeEntity;
	bolt->s.eType = ET_MISSILE;
	bolt->s.weapon = WP_BLASTER;
	bolt->r.ownerNum = self->s.number;
	bolt->parent = self;
	bolt->damage = 30;
	bolt->dflags = DAMAGE_NO_KNOCKBACK;
	bolt->splashDamage = 0;
	bolt->splashRadius = 0;
	bolt->methodOfDeath = MOD_TARGET_LASER;
	bolt->clipmask = MASK_SHOT;
	bolt->s.pos.trType = TR_LINEAR;
	bolt->s.pos.trTime = level.time;
	VectorCopy( self->r.currentOrigin, bolt->s.pos.trBase );
	VectorMA( bolt->s.pos.trBase, side, rt, bolt->s.pos.trBase );
	VectorScale( fwd, 3000, bolt->s.pos.trDelta );
	SnapVector( bolt->s.pos.trDelta );
	VectorCopy( bolt->s.pos.trBase, bolt->r.currentOrigin );
	trap->LinkEntity( (sharedEntity_t *)bolt );
}

static void TieFighterUse( gentity_t *self, gentity_t *other, gentity_t *activator ) {
	vec3_t fwd, rt;
	if ( !self || !other || !activator ) {
		return;
	}
	AngleVectors( self->r.currentAngles, fwd, rt, NULL );
	TieFighter_FireBolt( self, fwd, rt, -15.0f );
	TieFighter_FireBolt( self, fwd, rt, 15.0f );
}

#define	MIN_PLAYER_DIST			1600

static void TouchTieBomb( gentity_t *self, gentity_t *other, trace_t *trace ) {
	(void)other; (void)trace;
	self->think = G_FreeEntity;
	self->nextthink = level.time + FRAMETIME;
	G_PlayEffectID( G_EffectIndex( "ships/tiebomber_explosion2" ), self->r.currentOrigin, self->r.currentAngles );
	G_RadiusDamage( self->r.currentOrigin, self, 900, 500, self, NULL, MOD_UNKNOWN );
}

static void TieBomberThink( gentity_t *self ) {
	float dist;
	gentity_t *player;

	if ( self->health <= 0 ) {
		return;
	}
	self->nextthink = level.time + FRAMETIME;

	player = Breakable_NearestPlayer( self, &dist );
	if ( player && dist < MIN_PLAYER_DIST && self->attackDebounceTime < level.time ) {
		vec3_t fwd, rt;
		gentity_t *bomb = G_Spawn( qfalse );
		bomb->classname = "tie_bomb";
		bomb->s.eType = ET_GENERAL;
		bomb->r.ownerNum = self->s.number;
		bomb->parent = self;
		VectorSet( bomb->r.mins, -8, -8, -8 );
		VectorSet( bomb->r.maxs, 8, 8, 8 );
		bomb->r.contents = 0;
		bomb->clipmask = MASK_SHOT;
		AngleVectors( self->r.currentAngles, fwd, rt, NULL );
		rt[2] -= 0.5f;
		VectorCopy( self->s.pos.trBase, bomb->s.pos.trBase );
		VectorMA( bomb->s.pos.trBase, -30.0f, rt, bomb->s.pos.trBase );
		VectorScale( fwd, 300, bomb->s.pos.trDelta );
		SnapVector( bomb->s.pos.trDelta );
		bomb->s.pos.trType = TR_GRAVITY;
		bomb->s.pos.trTime = level.time;
		VectorCopy( bomb->s.pos.trBase, bomb->r.currentOrigin );
		bomb->touch = TouchTieBomb;
		bomb->think = G_RunObject;
		bomb->nextthink = level.time + FRAMETIME;
		trap->LinkEntity( (sharedEntity_t *)bomb );
		G_PlayEffectID( G_EffectIndex( "ships/tiebomber_bomb_falling" ), bomb->r.currentOrigin, bomb->r.currentAngles );
		self->attackDebounceTime = level.time + 1000;
	}
}

/*QUAKED misc_model_breakable (1 0 0) (-16 -16 -16) (16 16 16) SOLID AUTOANIMATE DEADSOLID NO_DMODEL NO_SMOKE USE_MODEL USE_NOT_BREAK PLAYER_USE NO_EXPLOSION START_OFF
SOLID - Movement is blocked by it, if not set, can still be broken by explosions and shots if it has health
AUTOANIMATE - Will cycle it's anim
DEADSOLID - Stay solid even when destroyed (in case damage model is rather large).
NO_DMODEL - Makes it NOT display a damage model when destroyed, even if one exists
USE_MODEL - When used, will toggle to it's usemodel (model + "_u1.md3")... this obviously does nothing if USE_NOT_BREAK is not checked
USE_NOT_BREAK - Using it, doesn't make it break, still can be destroyed by damage
PLAYER_USE - Player can use it with the use button
NO_EXPLOSION - By default, will explode when it dies...this is your override.
START_OFF - Will start off and will not appear until used.

"model"		arbitrary .md3 file to display
"modelscale"	"x" uniform scale
"modelscale_vec" "x y z" scale model in each axis - height, width and length - bbox will scale with it
"health"	how much health to have - default is zero (not breakable)
"targetname" when used, dies and displays damagemodel (model + "_d1.md3"), if any (if not, removes itself)
"target" What to use when it dies
"target3" What to use when it's used while it's broken
"paintarget" target to fire when hit (but not destroyed)
"radius"  scales the number of spawned chunks (default 1)
"gravity"	if set to 1, this will be affected by gravity
"throwtarget" if set (along with gravity), this thing, when used, will throw itself at the entity whose targetname matches this string
"mass"		if gravity is on, how much damage this thing does when it hits someone (default: its size)
"splashDamage" - damage to do (will make it explode on death)
"splashRadius" - radius for above damage
"team" - This cannot take damage from members of this team: "player", "neutral", "enemy"
"material" - default is "8 - MAT_NONE" (see func_breakable)
*/
void SP_misc_model_breakable( gentity_t *ent ) {
	char	damageModel[MAX_QPATH];
	char	chunkModel[MAX_QPATH];
	char	useModel[MAX_QPATH];
	int		len;
	float	grav = 0, temp = 0;
	qboolean bHasScale;
	vec3_t	scale;
	char	*s;

	G_SpawnInt( "material", "8", (int *)&ent->material );
	G_SpawnFloat( "radius", "1", &ent->radius );	// used to scale the chunk code if desired by a designer

	bHasScale = G_SpawnVector( "modelscale_vec", "0 0 0", scale );
	if ( !bHasScale ) {
		G_SpawnFloat( "modelscale", "0", &temp );
		if ( temp != 0.0f ) {
			VectorSet( scale, temp, temp, temp );
			bHasScale = qtrue;
		}
	}
	if ( bHasScale ) {
		VectorCopy( scale, ent->modelScale );
		ent->s.iModelScale = scale[0] * 100;	// MP sends one uniform scale
	}

	CacheChunkEffects( ent->material );
	misc_model_breakable_init( ent );

	len = strlen( ent->model ) - 4;
	if ( len < 0 ) {
		len = 0;
	}
	Q_strncpyz( damageModel, ent->model, sizeof( damageModel ) );
	damageModel[len] = 0;	// chop the extension
	Q_strncpyz( chunkModel, damageModel, sizeof( chunkModel ) );
	Q_strncpyz( useModel, damageModel, sizeof( useModel ) );

	if ( ent->takedamage ) {
		// dead / damaged model
		if ( !( ent->spawnflags & 8 ) ) {
			Q_strcat( damageModel, sizeof( damageModel ), "_d1.md3" );
			ent->s.modelindex2 = G_ModelIndex( damageModel );
		}
		// chunk model (MP has no modelindex3: kept server-side for the chunk event)
		Q_strcat( chunkModel, sizeof( chunkModel ), "_c1.md3" );
		ent->genericValue9 = G_ModelIndex( chunkModel );
	}

	// use model
	if ( ent->spawnflags & 32 ) {
		Q_strcat( useModel, sizeof( useModel ), "_u1.md3" );
		ent->sound1to2 = G_ModelIndex( useModel );
	}

	if ( !ent->r.mins[0] && !ent->r.mins[1] && !ent->r.mins[2] ) {
		VectorSet( ent->r.mins, -16, -16, -16 );
	}
	if ( !ent->r.maxs[0] && !ent->r.maxs[1] && !ent->r.maxs[2] ) {
		VectorSet( ent->r.maxs, 16, 16, 16 );
	}

	// scale up the tie-bomber bbox a little
	if ( ent->model && !Q_stricmp( "models/map_objects/ships/tie_bomber.md3", ent->model ) ) {
		VectorSet( ent->r.mins, -80, -80, -80 );
		VectorSet( ent->r.maxs, 80, 80, 80 );
	}

	if ( bHasScale ) {
		// scale the bbox, adjusting the origin for the height
		const float oldMins2 = ent->r.mins[2];
		ent->r.maxs[0] *= scale[0];
		ent->r.mins[0] *= scale[0];
		ent->r.maxs[1] *= scale[1];
		ent->r.mins[1] *= scale[1];
		ent->r.maxs[2] *= scale[2];
		ent->r.mins[2] *= scale[2];
		ent->s.origin[2] += ( oldMins2 - ent->r.mins[2] );
	}

	G_SetOrigin( ent, ent->s.origin );
	G_SetAngles( ent, ent->s.angles );
	trap->LinkEntity( (sharedEntity_t *)ent );

	if ( ent->spawnflags & 128 ) {
		// can be used by the player's BUTTON_USE
		ent->r.svFlags |= SVF_PLAYER_USABLE;
	}

	if ( G_SpawnString( "team", "", &s ) && s[0] ) {
		ent->teamnodmg = GetIDForString( TeamTable, s );
		if ( ent->teamnodmg == TEAM_FREE ) {
			trap->Error( ERR_DROP, "team name %s not recognized\n", s );
		}
	}
	ent->s.teamowner = 0;

	if ( ent->model && !Q_stricmp( "models/map_objects/ships/x_wing_nogear.md3", ent->model ) ) {
		if ( ent->splashDamage > 0 && ent->splashRadius > 0 ) {
			ent->s.loopSound = G_SoundIndex( "sound/vehicles/x-wing/loop.wav" );
		}
	} else if ( ent->model && !Q_stricmp( "models/map_objects/ships/tie_fighter.md3", ent->model ) ) {
		G_EffectIndex( "explosions/fighter_explosion2" );
		G_SoundIndex( "sound/weapons/tie_fighter/tiepass1.wav" );
		G_SoundIndex( "sound/weapons/tie_fighter/tie_fire.wav" );
		G_SoundIndex( "sound/weapons/tie_fighter/TIEexplode.wav" );
		if ( ent->splashDamage > 0 && ent->splashRadius > 0 ) {
			ent->s.loopSound = G_SoundIndex( "sound/vehicles/tie-bomber/loop.wav" );
			ent->use = TieFighterUse;
			ent->s.constantLight = 255 | ( 255 << 8 ) | ( 255 << 16 ) | ( 63 << 24 );
		}
	} else if ( ent->model && !Q_stricmp( "models/map_objects/ships/tie_bomber.md3", ent->model ) ) {
		G_EffectIndex( "ships/tiebomber_bomb_falling" );
		G_EffectIndex( "ships/tiebomber_explosion2" );
		G_EffectIndex( "explosions/fighter_explosion2" );
		G_SoundIndex( "sound/weapons/tie_fighter/TIEexplode.wav" );
		ent->think = TieBomberThink;
		ent->nextthink = level.time + FRAMETIME;
		ent->attackDebounceTime = level.time + 1000;
		ent->flags |= FL_DMG_BY_HEAVY_WEAP_ONLY;	// only heavy weapons hurt it
		ent->s.loopSound = G_SoundIndex( "sound/vehicles/tie-bomber/loop.wav" );
	}

	G_SpawnFloat( "gravity", "0", &grav );
	if ( grav ) {
		// affected by gravity
		G_SetAngles( ent, ent->s.angles );
		G_SetOrigin( ent, ent->r.currentOrigin );
		G_SpawnString( "throwtarget", NULL, &ent->target4 );	// used to throw itself at something
		misc_model_breakable_gravity_init( ent, qtrue );
	}

	// START_OFF
	if ( ent->spawnflags & 4096 ) {
		ent->genericValue10 = ent->r.contents;	// back on when used
		ent->s.solid = 0;
		ent->r.contents = 0;
		ent->clipmask = 0;
		ent->r.svFlags |= SVF_NOCLIENT;
		ent->s.eFlags |= EF_NODRAW;
		ent->count = 0;
		trap->LinkEntity( (sharedEntity_t *)ent );
	}
}

/*
==================
misc_exploding_crate / misc_gas_tank (SP g_misc.cpp)
==================
*/
static void misc_use( gentity_t *self, gentity_t *other, gentity_t *activator ) {
	misc_model_breakable_die( self, other, activator, 100, MOD_UNKNOWN );
}

/*QUAKED misc_exploding_crate (1 0 0.25) (-24 -24 0) (24 24 64)
model="models/map_objects/nar_shaddar/crate_xplode.md3"
Basic exploding crate
"health" - how much health the model has - default 40 (zero makes non-breakable)
"splashRadius" - radius to do damage in - default 128
"splashDamage" - amount of damage to do when it explodes - default 50
"targetname" - auto-explodes
"target" - what to use when it dies
*/
void SP_misc_exploding_crate( gentity_t *ent ) {
	G_SpawnInt( "health", "40", &ent->health );
	G_SpawnInt( "splashRadius", "128", &ent->splashRadius );
	G_SpawnInt( "splashDamage", "50", &ent->splashDamage );

	ent->s.modelindex = G_ModelIndex( "models/map_objects/nar_shaddar/crate_xplode.md3" );
	G_SoundIndex( "sound/weapons/explosions/cargoexplode.wav" );
	G_EffectIndex( "chunks/metalexplode" );

	VectorSet( ent->r.mins, -24, -24, 0 );
	VectorSet( ent->r.maxs, 24, 24, 64 );

	ent->r.contents = CONTENTS_SOLID | CONTENTS_OPAQUE | CONTENTS_BODY | CONTENTS_MONSTERCLIP | CONTENTS_BOTCLIP;
	ent->takedamage = qtrue;

	G_SetOrigin( ent, ent->s.origin );
	VectorCopy( ent->s.angles, ent->s.apos.trBase );
	trap->LinkEntity( (sharedEntity_t *)ent );

	if ( ent->targetname ) {
		ent->use = misc_use;
	}

	ent->material = MAT_CRATE1;
	ent->die = misc_model_breakable_die;
}

static void gas_random_jet( gentity_t *self ) {
	vec3_t pt;
	VectorCopy( self->r.currentOrigin, pt );
	pt[2] += 50;
	G_PlayEffectID( G_EffectIndex( "env/mini_gasjet" ), pt, self->r.currentAngles );
	self->nextthink = level.time + Q_flrand( 0.0f, 1.0f ) * 16000 + 12000;	// do this rarely
}

// a small jet of flame when hurt; it hurts whoever stands on top
static void GasBurst( gentity_t *self, gentity_t *attacker, int damage ) {
	vec3_t pt;
	(void)attacker; (void)damage;
	VectorCopy( self->r.currentOrigin, pt );
	pt[2] += 46;
	G_PlayEffectID( G_EffectIndex( "env/mini_flamejet" ), pt, self->r.currentAngles );
	pt[2] += 32;
	G_RadiusDamage( pt, self, 32, 32, self, NULL, MOD_UNKNOWN );
	self->pain = NULL;	// only one burst
}

/*QUAKED misc_gas_tank (1 0 0.25) (-4 -4 0) (4 4 40)
model="models/map_objects/imp_mine/tank.md3"
Basic exploding oxygen tank
"health" - how much health the model has - default 20 (zero makes non-breakable)
"splashRadius" - radius to do damage in - default 48
"splashDamage" - amount of damage to do when it explodes - default 32
"targetname" - auto-explodes
"target" - what to use when it dies
*/
void SP_misc_gas_tank( gentity_t *ent ) {
	G_SpawnInt( "health", "20", &ent->health );
	G_SpawnInt( "splashRadius", "48", &ent->splashRadius );
	G_SpawnInt( "splashDamage", "32", &ent->splashDamage );

	ent->s.modelindex = G_ModelIndex( "models/map_objects/imp_mine/tank.md3" );
	G_SoundIndex( "sound/weapons/explosions/cargoexplode.wav" );
	G_EffectIndex( "chunks/metalexplode" );
	G_EffectIndex( "env/mini_flamejet" );
	G_EffectIndex( "env/mini_gasjet" );

	VectorSet( ent->r.mins, -4, -4, 0 );
	VectorSet( ent->r.maxs, 4, 4, 40 );

	ent->r.contents = CONTENTS_SOLID;
	ent->takedamage = qtrue;

	G_SetOrigin( ent, ent->s.origin );
	VectorCopy( ent->s.angles, ent->s.apos.trBase );
	trap->LinkEntity( (sharedEntity_t *)ent );

	ent->pain = GasBurst;

	if ( ent->targetname ) {
		ent->use = misc_use;
	}

	ent->material = MAT_METAL3;
	ent->die = misc_model_breakable_die;
	ent->think = gas_random_jet;
	ent->nextthink = level.time + Q_flrand( 0.0f, 1.0f ) * 12000 + 6000;	// do this rarely
}
