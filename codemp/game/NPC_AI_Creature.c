/*
===========================================================================
Copyright (C) 2026, NicJK contributors

This file is part of the NicJK source code, based on OpenJK.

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

/*
CLASS_CREATURE: a creature whose attacks its .npc file describes, so a new creature (one made in Blender, one
brought over from another game) needs no code of its own. Up to MAX_CREATURE_ATTACKS attacks, each

	attack<N>Anim		the animation it plays (BOTH_ATTACK1, BOTH_MELEE2 ... - from the model's animation.cfg)
	attack<N>Damage		damage of a hit
	attack<N>Tag		the parts it hits with: tags, up to 4 ("*r_hand,*l_hand", "*tongue,*tongue_mid"); none: a
						point just in front of it
	attack<N>Reach		how thick those parts are: what comes within this of a tag is hit (default 16; 64 without
						a tag)
	attack<N>Hit		ms after the start: its hits count from here (default 0) ...
	attack<N>HitEnd		... to here (default: the animation's end). A hit lands the moment a tag sweeps through a
						victim's box - once a blow
	attack<N>Hit2		ms after the start: a second blow - what it hit can be hit again from here
	attack<N>Path		where its tags go during the attack ("ms tag forward left up ..." - the add-on writes it):
						with it the creature only starts an attack it expects to land, the enemy's movement guessed
	attack<N>Range		a first check: further off it does not consider the attack (default: from its path)
	attack<N>MinRange	... nor nearer than this
	attack<N>Knockback	how hard a hit throws the victim (50 shoves, 150 sends it flying)
	attack<N>Chance		weight when several attacks would land (default 1)
	attack<N>Cooldown	ms before this attack again (after it ends)
	attack<N>Leap		a pounce: its greatest leap speed. It jumps at where its enemy will be when it lands - only
						when it can reach that and nothing is in the way - and hits with its body too
	attack<N>Missile	a vehicle weapon (ext_data/vehicles/weapons/*.vwp) fired from the tag at the enemy at Hit
	attack<N>Sound		a sound at a hit

Its other animations are the usual ones: BOTH_STAND1, BOTH_WALK1, BOTH_RUN1 (movement), BOTH_JUMP1 (a jump up to
its enemy), BOTH_PAIN1, BOTH_DEATH1. "wander <radius>": how far it roams from home with no enemy (0: on guard).
*/

#include "b_local.h"
#include "g_nav.h"
#include "bg_vehicles.h"

extern stringID_table_t animTable[MAX_ANIMATIONS + 1];
extern void G_GetBoltPosition( gentity_t *self, int boltIndex, vec3_t pos, int modelIndex );
extern void G_UcmdMoveForDir( gentity_t *self, usercmd_t *cmd, vec3_t dir );
extern int VEH_VehWeaponIndexForName( const char *vehWeaponName );
extern gentity_t *WP_FireVehicleWeapon( gentity_t *ent, vec3_t start, vec3_t dir, vehWeaponInfo_t *vehWeapon,
										qboolean alt_fire, qboolean isTurretWeap );

#define LSTATE_CLEAR		0
#define LSTATE_WAITING		1

#define CREATURE_DEFAULT_REACH	64.0f	// (no tag: a point in front of it)
#define CREATURE_TAG_REACH		16.0f	// (a tag: the thickness of a claw, a jaw, a tongue)
#define CREATURE_DEFAULT_HIT	300		// (a missile)
#define CREATURE_LEAP_RANGE		640.0f
#define CREATURE_HIT_SPEED		120.0f	// a part hits only moving at least this fast (units a second): a blow,
										// not a tongue resting against you
#define CREATURE_LEAP_MIN		96.0f
#define CREATURE_MISSILE_RANGE	1024.0f

// with developer 1: each attack a creature starts and each hit it lands, in the console (for tuning its .npc file)
static qboolean Creature_Debug( void )
{
	return (qboolean)( trap->Cvar_VariableIntegerValue( "developer" ) != 0 );
}

/*
-------------------------
NPC_ParseCreatureAttack

attack<N><Field> <value> from an .npc file (NPC_ParseParms). qtrue: taken (or rejected with a warning).
-------------------------
*/
qboolean NPC_ParseCreatureAttack( gentity_t *NPC, const char *token, const char **p, const char *NPCName )
{
	char				key[64];
	const char			*field;
	const char			*value;
	int					n = 0;
	creatureAttack_t	*a;

	if ( !NPC || !NPC->NPC )
	{
		return qfalse;
	}
	// (token is the parser's buffer, which the value overwrites: the key kept apart)
	Q_strncpyz( key, token, sizeof( key ) );
	token = key;
	field = key + 6;
	while ( *field >= '0' && *field <= '9' )
	{
		n = n * 10 + ( *field - '0' );
		field++;
	}
	if ( n < 1 || n > MAX_CREATURE_ATTACKS )
	{
		Com_Printf( S_COLOR_YELLOW "WARNING: %s in NPC '%s': attacks are numbered 1 to %d\n", token, NPCName,
					MAX_CREATURE_ATTACKS );
		SkipRestOfLine( p );
		return qtrue;
	}
	if ( COM_ParseString( p, &value ) )
	{
		SkipRestOfLine( p );
		return qtrue;
	}
	a = &NPC->NPC->creatureAttacks[n - 1];
	if ( n > NPC->NPC->numCreatureAttacks )
	{
		NPC->NPC->numCreatureAttacks = n;
	}

	if ( !Q_stricmp( field, "Anim" ) )
	{//one of the game's (BOTH_ATTACK1) or the model's own by name (cb_attack_1 - found at spawn)
		int anim = GetIDForString( animTable, value );

		a->animName[0] = 0;
		if ( anim <= 0 )
		{
			Q_strncpyz( a->animName, value, sizeof( a->animName ) );
			a->anim = 0;
		}
		else
		{
			a->anim = anim;
		}
	}
	else if ( !Q_stricmp( field, "Damage" ) )		a->damage = atoi( value );
	else if ( !Q_stricmp( field, "Range" ) )		a->range = atof( value );
	else if ( !Q_stricmp( field, "MinRange" ) )		a->minRange = atof( value );
	else if ( !Q_stricmp( field, "Reach" ) )		a->reach = atof( value );
	else if ( !Q_stricmp( field, "Hit" ) )			a->hit = atoi( value );
	else if ( !Q_stricmp( field, "Hit2" ) )			a->hit2 = atoi( value );
	else if ( !Q_stricmp( field, "HitEnd" ) )		a->hitEnd = atoi( value );
	else if ( !Q_stricmp( field, "Tag" ) )
	{//one or more, split by commas or spaces
		char		buf[256];
		char		*c, *start;

		Q_strncpyz( buf, value, sizeof( buf ) );
		a->numTags = 0;
		for ( c = buf; *c; )
		{
			while ( *c == ',' || *c == ' ' || *c == '\t' )
			{
				c++;
			}
			start = c;
			while ( *c && *c != ',' && *c != ' ' && *c != '\t' )
			{
				c++;
			}
			if ( *c )
			{
				*c++ = 0;
			}
			if ( *start && a->numTags < MAX_CREATURE_TAGS )
			{
				Q_strncpyz( a->tags[a->numTags++], start, sizeof( a->tags[0] ) );
			}
		}
	}
	else if ( !Q_stricmp( field, "Path" ) )
	{//"ms tag forward left up  ms tag forward left up ..."
		char	buf[MAX_TOKEN_CHARS];
		char	*c, *end;
		long	v[5];
		int		k;

		Q_strncpyz( buf, value, sizeof( buf ) );
		a->numPath = 0;
		for ( c = buf; a->numPath < MAX_CREATURE_PATH; )
		{
			for ( k = 0; k < 5; k++ )
			{
				v[k] = strtol( c, &end, 10 );
				if ( end == c )
				{
					break;
				}
				c = end;
			}
			if ( k < 5 )
			{
				break;
			}
			a->pathMs[a->numPath] = (short)v[0];
			a->pathTag[a->numPath] = (signed char)v[1];
			a->path[a->numPath][0] = (short)v[2];
			a->path[a->numPath][1] = (short)v[3];
			a->path[a->numPath][2] = (short)v[4];
			a->numPath++;
		}
	}
	else if ( !Q_stricmp( field, "Knockback" ) )	a->knockback = atof( value );
	else if ( !Q_stricmp( field, "Chance" ) )		a->chance = atoi( value );
	else if ( !Q_stricmp( field, "Cooldown" ) )		a->cooldown = atoi( value );
	else if ( !Q_stricmp( field, "Leap" ) )			a->leap = atof( value );
	else if ( !Q_stricmp( field, "Sound" ) )		a->sound = G_SoundIndex( value );
	else if ( !Q_stricmp( field, "Missile" ) )
	{
		int vw = VEH_VehWeaponIndexForName( value );
		if ( vw == VEH_WEAPON_NONE )
		{
			Com_Printf( S_COLOR_YELLOW "WARNING: %s in NPC '%s': no vehicle weapon named %s\n", token, NPCName, value );
		}
		else
		{
			a->missile = vw + 1;
		}
	}
	else
	{
		Com_Printf( S_COLOR_YELLOW "WARNING: unknown keyword '%s' while parsing '%s'\n", token, NPCName );
	}
	return qtrue;
}

static qboolean Creature_AttackUsable( const creatureAttack_t *a )
{
	return (qboolean)( a->anim > 0 || a->missile > 0 );
}

/* its size (the .npc file's scale): paths and reaches are in model units */
static float Creature_Scale( gentity_t *self )
{
	return self->modelScale[0] > 0.01f ? self->modelScale[0] : 1.0f;
}

/*
-------------------------
Creature_SetBolts

At spawn: its tags' bolts, the defaults of what its file left out.
-------------------------
*/
void Creature_SetBolts( gentity_t *self )
{
	int		i, t, k;
	float	scale;

	if ( !self || !self->NPC || !self->client )
	{
		return;
	}
	scale = Creature_Scale( self );
	self->NPC->creatureAttack = 0;
	if ( self->NPC->stats.yawSpeed == 90 )
	{//(the engine's default - the file gave none): an animal turns fast
		self->NPC->stats.yawSpeed = 300;
	}
	for ( i = 0; i < self->NPC->numCreatureAttacks; i++ )
	{
		creatureAttack_t *a = &self->NPC->creatureAttacks[i];

		if ( a->animName[0] )
		{//a name of the model's own
			a->anim = BG_NamedAnim( self->localAnimIndex, a->animName );
			if ( a->anim < 0 )
			{
				Com_Printf( S_COLOR_YELLOW "WARNING: NPC '%s' attack %d: its model has no animation named %s\n",
							self->NPC_type, i + 1, a->animName );
				a->anim = 0;
			}
		}
		for ( t = 0; t < a->numTags; t++ )
		{
			a->bolts[t] = self->ghoul2 ? trap->G2API_AddBolt( self->ghoul2, 0, a->tags[t] ) : -1;
			if ( a->bolts[t] < 0 )
			{
				Com_Printf( S_COLOR_YELLOW "WARNING: NPC '%s' attack %d: its model has no tag %s - that part hits "
							"in front of it\n", self->NPC_type, i + 1, a->tags[t] );
			}
		}
		if ( a->reach <= 0 )
		{
			a->reach = a->numTags ? CREATURE_TAG_REACH : CREATURE_DEFAULT_REACH;
		}
		if ( a->range <= 0 )
		{
			if ( a->missile )
			{
				a->range = CREATURE_MISSILE_RANGE;
			}
			else if ( a->leap > 0 )
			{
				a->range = CREATURE_LEAP_RANGE;
			}
			else if ( a->numPath )
			{//the furthest its parts go, its reach, and the half of an enemy plus a step it may take
				float far = 0;

				for ( k = 0; k < a->numPath; k++ )
				{
					float d = sqrt( (float)a->path[k][0] * a->path[k][0] + (float)a->path[k][1] * a->path[k][1] );

					if ( d > far )
					{
						far = d;
					}
				}
				a->range = ( far + a->reach ) * scale + 32;
			}
			else
			{
				a->range = a->reach + self->r.maxs[0];
			}
		}
		if ( a->leap > 0 && a->minRange <= 0 )
		{
			a->minRange = CREATURE_LEAP_MIN;
		}
		if ( a->missile && a->hit <= 0 )
		{
			a->hit = CREATURE_DEFAULT_HIT;
		}
		if ( a->chance <= 0 )
		{
			a->chance = 1;
		}
		a->nextTime = 0;
	}
}

/* a tag of an attack, where it is now (no such tag: just in front of the creature, at half its height) */
static void Creature_TagPoint( const creatureAttack_t *a, int t, vec3_t org )
{
	gentity_t *self = NPCS.NPC;

	if ( t < a->numTags && a->bolts[t] >= 0 )
	{
		G_GetBoltPosition( self, a->bolts[t], org, 0 );
	}
	else
	{
		vec3_t	fwd, yaw;

		VectorSet( yaw, 0, self->client->ps.viewangles[YAW], 0 );
		AngleVectors( yaw, fwd, NULL, NULL );
		VectorMA( self->r.currentOrigin, self->r.maxs[0] + a->reach * 0.5f, fwd, org );
		org[2] += ( self->r.mins[2] + self->r.maxs[2] ) * 0.5f;
	}
}

static qboolean Creature_IsAlly( gentity_t *other )
{
	gentity_t *self = NPCS.NPC;

	if ( !other->client || !self->client )
	{
		return qfalse;
	}
	return (qboolean)( self->client->playerTeam != NPCTEAM_FREE
					   && other->client->playerTeam == self->client->playerTeam );
}

/* the nearest point of a box to a point */
static float Creature_BoxDistSq( const vec3_t p, const vec3_t mins, const vec3_t maxs, vec3_t closest )
{
	int k;

	for ( k = 0; k < 3; k++ )
	{
		closest[k] = p[k] < mins[k] ? mins[k] : ( p[k] > maxs[k] ? maxs[k] : p[k] );
	}
	return DistanceSquared( closest, p );
}

/* a blow lands on a victim: damage, a throw, a sound - once a blow */
static void Creature_Strike( const creatureAttack_t *a, gentity_t *victim, const vec3_t point, const char *with )
{
	gentity_t	*self = NPCS.NPC;
	gNPC_t		*info = NPCS.NPCInfo;
	vec3_t		dir;
	int			k;

	for ( k = 0; k < info->creatureNumHit; k++ )
	{
		if ( info->creatureHitEnts[k] == victim->s.number )
		{
			return;
		}
	}
	if ( info->creatureNumHit < (int)ARRAY_LEN( info->creatureHitEnts ) )
	{
		info->creatureHitEnts[info->creatureNumHit++] = victim->s.number;
	}
	VectorSubtract( victim->r.currentOrigin, self->r.currentOrigin, dir );
	dir[2] = 0;
	VectorNormalize( dir );
	if ( Creature_Debug() )
	{
		Com_Printf( "creature %s: hits %s for %d (%s, %d ms in)\n", self->NPC_type,
					victim->NPC_type ? victim->NPC_type : victim->client->pers.netname, a->damage, with,
					level.time - info->creatureAttackStart );
	}
	G_Damage( victim, self, self, dir, (float *)point, a->damage, DAMAGE_NO_KNOCKBACK, MOD_MELEE );
	if ( a->knockback > 0 && victim->health > 0 )
	{
		dir[2] = 0.35f;
		VectorNormalize( dir );
		G_Throw( victim, dir, a->knockback );
	}
	if ( a->sound )
	{
		G_Sound( victim, CHAN_WEAPON, a->sound );
	}
}

static qboolean Creature_CanStrike( gentity_t *victim )
{
	return (qboolean)( victim->inuse && victim != NPCS.NPC && victim->client && victim->health > 0
					   && !Creature_IsAlly( victim ) );
}

/* a part's way since the last frame, from - to, as thick as radius: what it went through is hit */
static void Creature_Sweep( const creatureAttack_t *a, const vec3_t from, const vec3_t to, float radius, const char *with )
{
	int		ents[64];
	int		num, i, k, steps;
	vec3_t	mins, maxs;
	float	len = Distance( from, to );

	for ( k = 0; k < 3; k++ )
	{
		mins[k] = ( from[k] < to[k] ? from[k] : to[k] ) - radius;
		maxs[k] = ( from[k] > to[k] ? from[k] : to[k] ) + radius;
	}
	num = trap->EntitiesInBox( mins, maxs, ents, 64 );
	steps = 1 + (int)( len / ( radius > 4 ? radius * 0.5f : 2.0f ) );
	for ( i = 0; i < num; i++ )
	{
		gentity_t *victim = &g_entities[ents[i]];

		if ( !Creature_CanStrike( victim ) )
		{
			continue;
		}
		for ( k = 0; k <= steps; k++ )
		{
			vec3_t	p, closest;
			float	f = (float)k / steps;

			p[0] = from[0] + ( to[0] - from[0] ) * f;
			p[1] = from[1] + ( to[1] - from[1] ) * f;
			p[2] = from[2] + ( to[2] - from[2] ) * f;
			if ( Creature_BoxDistSq( p, victim->r.absmin, victim->r.absmax, closest ) <= radius * radius )
			{
				Creature_Strike( a, victim, closest, with );
				break;
			}
		}
	}
}

/* a pounce lands with its body: what its box (a little bigger) touches is hit */
static void Creature_BodyHit( const creatureAttack_t *a )
{
	gentity_t	*self = NPCS.NPC;
	int			ents[64];
	int			num, i, k;
	vec3_t		mins, maxs;

	for ( k = 0; k < 3; k++ )
	{
		mins[k] = self->r.absmin[k] - 8;
		maxs[k] = self->r.absmax[k] + 8;
	}
	num = trap->EntitiesInBox( mins, maxs, ents, 64 );
	for ( i = 0; i < num; i++ )
	{
		gentity_t *victim = &g_entities[ents[i]];

		if ( Creature_CanStrike( victim ) )
		{
			Creature_Strike( a, victim, victim->r.currentOrigin, "its body" );
		}
	}
}

/* a ranged attack's shot: from its tag at its enemy */
static void Creature_Fire( const creatureAttack_t *a )
{
	gentity_t	*self = NPCS.NPC;
	vec3_t		org, dir;

	Creature_TagPoint( a, 0, org );
	if ( self->enemy )
	{
		vec3_t target;

		VectorCopy( self->enemy->r.currentOrigin, target );
		target[2] += ( self->enemy->r.mins[2] + self->enemy->r.maxs[2] ) * 0.5f;
		VectorSubtract( target, org, dir );
		VectorNormalize( dir );
	}
	else
	{
		vec3_t yaw;

		VectorSet( yaw, 0, self->client->ps.viewangles[YAW], 0 );
		AngleVectors( yaw, dir, NULL, NULL );
	}
	if ( Creature_Debug() )
	{
		Com_Printf( "creature %s: fires %s\n", self->NPC_type, g_vehWeaponInfo[a->missile - 1].name );
	}
	WP_FireVehicleWeapon( self, org, dir, &g_vehWeaponInfo[a->missile - 1], qfalse, qfalse );
	if ( a->sound )
	{
		G_Sound( self, CHAN_WEAPON, a->sound );
	}
}

/*
-------------------------
Creature_LeapVelocity

A jump that lands it at its enemy: where the enemy will be when it lands (its movement led), a real arc (gravity,
the height between them), not faster than maxSpeed forward, and nothing in the way along the arc. qfalse: no such
jump. out (may be NULL): the velocity.
-------------------------
*/
#define CREATURE_JUMP_VZ		220.0f		// the least upward speed of a jump
#define CREATURE_JUMP_VZ_MAX	700.0f		// the most (about 300 units up)

static qboolean Creature_LeapVelocity( gentity_t *self, gentity_t *enemy, float maxSpeed, vec3_t out )
{
	float	g = g_gravity.value > 0 ? g_gravity.value : 800.0f;
	vec3_t	ev, target, d, from, to, mins;
	float	T = 0.5f, vz = 0, vxy = 0, h = 0, horiz;
	int		iter, k;
	trace_t	tr;

	VectorClear( ev );
	if ( enemy->client && enemy->client->ps.groundEntityNum != ENTITYNUM_NONE )
	{//(walking: where it walks to; in the air: where it is - it comes down)
		VectorCopy( enemy->client->ps.velocity, ev );
		ev[2] = 0;
	}
	for ( iter = 0; iter < 3; iter++ )
	{
		float disc;

		VectorMA( enemy->r.currentOrigin, T, ev, target );
		VectorSubtract( target, self->r.currentOrigin, d );
		h = ( target[2] + enemy->r.mins[2] ) - ( self->r.currentOrigin[2] + self->r.mins[2] );
		d[2] = 0;
		horiz = VectorNormalize( d ) - self->r.maxs[0];
		if ( horiz < 0 )
		{
			horiz = 0;
		}
		vz = CREATURE_JUMP_VZ;
		if ( h > 0 && vz * vz < 2 * g * ( h + 24 ) )
		{//up onto something: enough to clear it
			vz = sqrt( 2 * g * ( h + 24 ) );
		}
		for ( ;; )
		{
			disc = vz * vz - 2 * g * h;
			if ( disc < 0 )
			{
				return qfalse;
			}
			T = ( vz + sqrt( disc ) ) / g;
			vxy = horiz / T;
			if ( vxy <= maxSpeed || vz >= CREATURE_JUMP_VZ_MAX )
			{
				break;
			}
			vz += 80;	//(too far for a flat leap: higher, longer)
		}
		if ( vxy > maxSpeed )
		{
			return qfalse;
		}
	}
	// nothing in the way along the arc (bodies aside: the enemy is where it is meant to land)
	VectorCopy( self->r.mins, mins );
	mins[2] += 2;
	VectorCopy( self->r.currentOrigin, from );
	for ( k = 1; k <= 6; k++ )
	{
		float t = T * k / 6.0f;

		VectorMA( self->r.currentOrigin, vxy * t, d, to );
		to[2] = self->r.currentOrigin[2] + vz * t - 0.5f * g * t * t;
		trap->Trace( &tr, from, mins, self->r.maxs, to, self->s.number, MASK_NPCSOLID & ~CONTENTS_BODY, qfalse, 0, 0 );
		if ( tr.startsolid || tr.fraction < 1.0f )
		{
			if ( k < 6 || tr.plane.normal[2] < 0.7f )
			{//(the last bit may meet the floor it lands on)
				return qfalse;
			}
		}
		VectorCopy( to, from );
	}
	if ( out )
	{
		VectorScale( d, vxy, out );
		out[2] = vz;
	}
	return qtrue;
}

/*
-------------------------
Creature_WouldHit

Its guess, before it starts an attack, whether it would land: the attack's path (where its parts go, from the
add-on) played against where its enemy will be at each moment (its movement now, kept up), the creature facing the
way it faces now (it does not turn during an attack: a tail whip lands on what is behind it, a bite on what is in
front). A pounce: only facing its enemy, and only with a jump that reaches it. Without a path: within its range.
-------------------------
*/
static qboolean Creature_WouldHit( gentity_t *self, gentity_t *enemy, const creatureAttack_t *a, float dist )
{
	float	scale, reach;
	vec3_t	ev, fwd;
	int		k, end;

	if ( dist > a->range || dist < a->minRange )
	{
		return qfalse;
	}
	if ( a->missile )
	{
		return qtrue;
	}
	if ( a->leap > 0 )
	{
		vec3_t to;

		if ( self->client->ps.groundEntityNum == ENTITYNUM_NONE )
		{//(a pounce starts from the ground)
			return qfalse;
		}
		VectorSubtract( enemy->r.currentOrigin, self->r.currentOrigin, to );
		if ( fabs( AngleSubtract( vectoyaw( to ), self->client->ps.viewangles[YAW] ) ) > 30.0f )
		{
			return qfalse;
		}
		return Creature_LeapVelocity( self, enemy, a->leap, NULL );
	}
	if ( !a->numPath )
	{
		return qtrue;
	}
	scale = Creature_Scale( self );
	reach = a->reach * scale + 4;
	VectorClear( ev );
	if ( enemy->client )
	{
		VectorCopy( enemy->client->ps.velocity, ev );
		ev[2] = 0;
	}
	end = a->hitEnd > 0 ? a->hitEnd : 100000;
	{
		vec3_t yaw;

		VectorSet( yaw, 0, self->client->ps.viewangles[YAW], 0 );
		AngleVectors( yaw, fwd, NULL, NULL );
	}
	for ( k = 0; k < a->numPath; k++ )
	{
		vec3_t	ce, p, mins, maxs, closest;
		float	t;

		if ( a->pathMs[k] < a->hit || a->pathMs[k] > end )
		{
			continue;
		}
		{//only where the part moves fast (a blow - as in the game)
			int		j;
			float	speed = 0;

			for ( j = k - 1; j >= 0 && a->pathTag[j] != a->pathTag[k]; j-- )
			{
			}
			if ( j >= 0 && a->pathMs[k] > a->pathMs[j] )
			{
				float dx = a->path[k][0] - a->path[j][0], dy = a->path[k][1] - a->path[j][1];
				float dz = a->path[k][2] - a->path[j][2];

				speed = sqrt( dx * dx + dy * dy + dz * dz ) * scale * 1000.0f / ( a->pathMs[k] - a->pathMs[j] );
			}
			if ( speed < CREATURE_HIT_SPEED )
			{
				continue;
			}
		}
		t = a->pathMs[k] * 0.001f;
		VectorMA( enemy->r.currentOrigin, t, ev, ce );
		// forward, left (fwd turned a quarter left), up
		p[0] = self->r.currentOrigin[0] + scale * ( a->path[k][0] * fwd[0] - a->path[k][1] * fwd[1] );
		p[1] = self->r.currentOrigin[1] + scale * ( a->path[k][0] * fwd[1] + a->path[k][1] * fwd[0] );
		p[2] = self->r.currentOrigin[2] + scale * a->path[k][2];
		VectorAdd( ce, enemy->r.mins, mins );
		VectorAdd( ce, enemy->r.maxs, maxs );
		if ( Creature_BoxDistSq( p, mins, maxs, closest ) <= reach * reach )
		{
			return qtrue;
		}
	}
	return qfalse;
}

/*
-------------------------
Creature_PickAttack

One of the attacks it expects to land (and not resting), by their chances; -1: none.
-------------------------
*/
static int Creature_PickAttack( gentity_t *enemy, float dist )
{
	gNPC_t	*info = NPCS.NPCInfo;
	int		total = 0, i, roll;
	int		fits[MAX_CREATURE_ATTACKS];

	for ( i = 0; i < info->numCreatureAttacks; i++ )
	{
		const creatureAttack_t *a = &info->creatureAttacks[i];

		fits[i] = Creature_AttackUsable( a ) && level.time >= a->nextTime && Creature_WouldHit( NPCS.NPC, enemy, a, dist );
		if ( fits[i] )
		{
			total += a->chance;
		}
	}
	if ( total <= 0 )
	{
		return -1;
	}
	roll = Q_irand( 0, total - 1 );
	for ( i = 0; i < info->numCreatureAttacks; i++ )
	{
		if ( fits[i] )
		{
			roll -= info->creatureAttacks[i].chance;
			if ( roll < 0 )
			{
				return i;
			}
		}
	}
	return -1;
}

static void Creature_StartAttack( int index )
{
	gentity_t			*self = NPCS.NPC;
	gNPC_t				*info = NPCS.NPCInfo;
	creatureAttack_t	*a = &info->creatureAttacks[index];
	int					length = 0;

	info->creatureAttackUpper = 0;
	if ( a->anim > 0 )
	{//SWTOR's actions: an upper-body one plays there and the legs go on (not a leap: that is the whole body)
		int flags = BG_ActionFlagsOf( self->localAnimIndex, a->anim );

		if ( flags >= 0 && !( flags & BEH_ACT_FULLBODY ) && !self->noLumbar && a->leap <= 0 )
		{
			info->creatureAttackUpper = 1;
			NPC_SetAnim( self, SETANIM_TORSO, a->anim, SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD );
			length = self->client->ps.torsoTimer;
		}
		else
		{
			NPC_SetAnim( self, SETANIM_BOTH, a->anim, SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD );
			length = self->client->ps.legsTimer;
		}
	}
	if ( length <= 0 )
	{//(no such animation in its set: the attack still has its moments)
		length = a->hitEnd > a->hit ? a->hitEnd : a->hit + 500;
		if ( a->hit2 >= length )
		{
			length = a->hit2 + 300;
		}
	}
	TIMER_Set( self, "attacking", length );
	info->creatureAttack = index + 1;
	info->creatureAttackStart = level.time;
	info->creatureAttackLength = length;
	info->creatureNumHit = 0;
	info->creatureHit2Done = 0;
	info->creatureFired = 0;
	info->creaturePrevValid = 0;
	a->nextTime = level.time + length + a->cooldown;
	if ( Creature_Debug() )
	{
		Com_Printf( "creature %s: attack %d (%s, %d ms) at %.0f - it expects to land it\n", self->NPC_type, index + 1,
					a->anim > 0 ? BG_AnimNameOf( self->localAnimIndex, a->anim ) : "no animation", length,
					self->enemy ? Distance( self->r.currentOrigin, self->enemy->r.currentOrigin ) : 0.0f );
	}
	if ( a->leap > 0 && self->enemy )
	{
		vec3_t vel;

		if ( Creature_LeapVelocity( self, self->enemy, a->leap, vel ) )
		{
			VectorCopy( vel, self->client->ps.velocity );
			self->client->ps.groundEntityNum = ENTITYNUM_NONE;
		}
	}
}

/*
-------------------------
Creature_AttackThink

During an attack, every frame: its parts' way since the last frame swept through what is near (a hit the moment
one goes through a victim's box), a pounce's body, a shot at its moment; the attack's end.
-------------------------
*/
static void Creature_AttackThink( void )
{
	gentity_t			*self = NPCS.NPC;
	gNPC_t				*info = NPCS.NPCInfo;
	int					index = info->creatureAttack - 1;
	creatureAttack_t	*a;
	int					elapsed, end, t, n;
	float				radius;

	if ( index < 0 || index >= info->numCreatureAttacks )
	{
		return;
	}
	a = &info->creatureAttacks[index];
	elapsed = level.time - info->creatureAttackStart;
	if ( elapsed >= info->creatureAttackLength )
	{
		info->creatureAttack = 0;
		return;
	}
	if ( a->missile )
	{
		if ( !info->creatureFired && elapsed >= a->hit )
		{
			info->creatureFired = 1;
			Creature_Fire( a );
		}
		return;
	}
	if ( a->hit2 > 0 && !info->creatureHit2Done && elapsed >= a->hit2 )
	{//a second blow: all can be hit again
		info->creatureHit2Done = 1;
		info->creatureNumHit = 0;
	}
	end = a->hitEnd > 0 ? a->hitEnd : info->creatureAttackLength;
	if ( elapsed < a->hit || elapsed > end )
	{
		info->creaturePrevValid = 0;
		return;
	}
	radius = a->reach * Creature_Scale( self );
	n = a->numTags ? a->numTags : 1;
	for ( t = 0; t < n; t++ )
	{
		vec3_t	cur;
		int		dt = level.time - info->creaturePrevTime;

		Creature_TagPoint( a, t, cur );
		if ( info->creaturePrevValid && dt > 0
			&& Distance( info->creaturePrevTag[t], cur ) * 1000.0f / dt >= CREATURE_HIT_SPEED )
		{//a blow: the part moving
			Creature_Sweep( a, info->creaturePrevTag[t], cur, radius, t < a->numTags ? a->tags[t] : "its front" );
		}
		VectorCopy( cur, info->creaturePrevTag[t] );
	}
	info->creaturePrevValid = 1;
	info->creaturePrevTime = level.time;
	if ( a->leap > 0 )
	{
		Creature_BodyHit( a );
	}
}

/*
-------------------------
Creature_JumpUp

Its enemy up on something near (a ledge, a crate) it cannot walk up to: a jump onto it, aimed like a pounce.
-------------------------
*/
/* does it leap - a leap attack of its own (SWTOR's beasts that pounce, a leaping class) */
static qboolean Creature_CanLeap( gentity_t *self )
{
	int i;

	for ( i = 0; i < NPCS.NPCInfo->numCreatureAttacks; i++ )
	{
		if ( NPCS.NPCInfo->creatureAttacks[i].leap > 0 )
		{
			return qtrue;
		}
	}
	return qfalse;
}

static qboolean Creature_JumpUp( gentity_t *self, gentity_t *enemy )
{
	vec3_t	vel, d;
	float	h, speed;

	if ( self->client->ps.groundEntityNum == ENTITYNUM_NONE || !TIMER_Done( self, "creatureJump" ) || !Creature_CanLeap( self ) )
	{//(only what leaps in SWTOR jumps at its enemy: a soldier does not)
		return qfalse;
	}
	//(its enemy in the air too - a jump: it leaps to snatch it out of the sky; the owner liked that)
	h = ( enemy->r.currentOrigin[2] + enemy->r.mins[2] ) - ( self->r.currentOrigin[2] + self->r.mins[2] );
	VectorSubtract( enemy->r.currentOrigin, self->r.currentOrigin, d );
	d[2] = 0;
	if ( h <= STEPSIZE + 12 || VectorLength( d ) > 320 || !NPC_ClearLOS4( enemy ) )
	{
		return qfalse;
	}
	speed = NPCS.NPCInfo->stats.runSpeed * 1.5f;
	if ( speed < 350 )
	{
		speed = 350;
	}
	if ( !Creature_LeapVelocity( self, enemy, speed, vel ) )
	{
		return qfalse;
	}
	VectorCopy( vel, self->client->ps.velocity );
	self->client->ps.groundEntityNum = ENTITYNUM_NONE;
	NPC_SetAnim( self, SETANIM_BOTH, BOTH_JUMP1, SETANIM_FLAG_OVERRIDE );
	TIMER_Set( self, "creatureJump", 1200 );
	if ( Creature_Debug() )
	{
		Com_Printf( "creature %s: jumps up %.0f to its enemy\n", self->NPC_type, h );
	}
	return qtrue;
}

static int creatureMoved;
static int creatureWhy;		// (debug) why the last straight way failed: 1 starts in something, 2 blocked, 3+ no ground at that sample
static float creatureWhyFrac;

#define CREATURE_TRAIL_STEP		48		// a trail point every this far the enemy walks
#define CREATURE_PROBE			64		// how far ahead it feels its way
#define CREATURE_MAX_DROP		72		// the highest drop it walks off (more when its target is lower)
#define CREATURE_JUMP_HEIGHT	44		// the highest obstacle it jumps

/*
-------------------------
Creature_TrailRecord

The way without waypoints, part 1: it remembers where its enemy walked (by scent: seen or not). Every point is a
place someone stood, so the trail leads round corners, up stairs and through doors no straight line finds.
-------------------------
*/
static void Creature_TrailRecord( gentity_t *self, gentity_t *enemy )
{
	gNPC_t	*info = self->NPC;
	vec3_t	feet;

	if ( level.time < info->creatureTrailTime )
	{
		return;
	}
	info->creatureTrailTime = level.time + 100;
	VectorCopy( enemy->r.currentOrigin, feet );
	feet[2] += enemy->r.mins[2];
	if ( !enemy->client || enemy->client->ps.groundEntityNum == ENTITYNUM_NONE )
	{//in the air (a jump): the ground under it, if near - over a drop, no place to walk to
		trace_t	tr;
		vec3_t	end;

		VectorCopy( enemy->r.currentOrigin, end );
		end[2] -= 96;
		trap->Trace( &tr, enemy->r.currentOrigin, enemy->r.mins, enemy->r.maxs, end, enemy->s.number,
					 MASK_NPCSOLID & ~CONTENTS_BODY, qfalse, 0, 0 );
		if ( tr.startsolid || tr.fraction >= 1.0f )
		{
			return;
		}
		VectorCopy( tr.endpos, feet );
		feet[2] += enemy->r.mins[2];
	}
	if ( info->creatureTrailCount
		&& DistanceSquared( feet, info->creatureTrail[info->creatureTrailCount - 1] ) < CREATURE_TRAIL_STEP * CREATURE_TRAIL_STEP )
	{
		return;
	}
	if ( info->creatureTrailCount == CREATURE_TRAIL )
	{//full: the oldest goes
		memmove( info->creatureTrail[0], info->creatureTrail[1], sizeof( vec3_t ) * ( CREATURE_TRAIL - 1 ) );
		info->creatureTrailCount--;
	}
	VectorCopy( feet, info->creatureTrail[info->creatureTrailCount++] );
}

/* a point at the height its own origin would have standing on the given feet position */
static void Creature_OriginAt( gentity_t *self, const vec3_t feet, vec3_t out )
{
	VectorCopy( feet, out );
	out[2] -= self->r.mins[2];
}

/* ground under a point within maxDrop of its feet? */
static qboolean Creature_GroundBelow( gentity_t *self, const vec3_t org, float maxDrop )
{
	trace_t	tr;
	vec3_t	end;
	vec3_t	mins = { -4, -4, 0 }, maxs = { 4, 4, 1 };

	VectorCopy( org, end );
	end[2] += self->r.mins[2] - maxDrop;
	trap->Trace( &tr, org, mins, maxs, end, self->s.number, MASK_NPCSOLID & ~CONTENTS_BODY, qfalse, 0, 0 );
	if ( tr.startsolid || tr.fraction >= 1.0f )
	{
		return qfalse;
	}
	return (qboolean)!( tr.contents & ( CONTENTS_LAVA | CONTENTS_SLIME ) );
}

/*
-------------------------
Creature_CanWalk

Can it walk straight from where it is to a point (at its origin's height): nothing in the way its step does not
climb, and ground all along (no drop deeper than maxDrop). short: it need not get that much nearer (its body does
not fit where its enemy stands against a wall, nor need it).
-------------------------
*/
static qboolean Creature_CanWalk( gentity_t *self, const vec3_t toPoint, float maxDrop, float raise, float shortBy )
{
	trace_t	tr;
	vec3_t	mins, maxs, from, p, d, to;
	float	dist, t;

	VectorCopy( self->r.mins, mins );
	VectorCopy( self->r.maxs, maxs );
	mins[2] += raise;
	if ( mins[2] > maxs[2] - 1 )
	{
		mins[2] = maxs[2] - 1;
	}
	VectorCopy( self->r.currentOrigin, from );
	VectorCopy( toPoint, to );
	if ( shortBy > 0 )
	{
		VectorSubtract( to, from, d );
		dist = VectorNormalize( d );
		if ( dist <= shortBy )
		{
			return qtrue;
		}
		VectorMA( from, dist - shortBy, d, to );
	}
	trap->Trace( &tr, from, mins, maxs, to, self->s.number, MASK_NPCSOLID & ~CONTENTS_BODY, qfalse, 0, 0 );
	creatureWhy = 0;
	creatureWhyFrac = tr.fraction;
	if ( tr.startsolid || tr.fraction < 1.0f )
	{
		creatureWhy = tr.startsolid ? 1 : 2;
		return qfalse;
	}
	VectorSubtract( to, from, d );
	d[2] = 0;
	dist = VectorNormalize( d );
	for ( t = 32.0f; t < dist + 16.0f; t += 48.0f )
	{//(ground under the way, the end point included)
		float k = t > dist ? dist : t;

		VectorMA( from, k, d, p );
		p[2] = from[2] + ( to[2] - from[2] ) * ( dist > 0 ? k / dist : 1.0f );
		if ( !Creature_GroundBelow( self, p, maxDrop ) )
		{
			creatureWhy = 3 + (int)( t / 48.0f );
			return qfalse;
		}
	}
	return qtrue;
}

static float Creature_DropFor( gentity_t *self, const vec3_t to )
{
	float lower = self->r.currentOrigin[2] - to[2];

	return CREATURE_MAX_DROP + ( lower > 0 ? lower : 0 );
}

/*
-------------------------
Creature_WalkYaw

A step towards a direction the way an animal moves: where its body points - it turns, and only walks once it
faces near enough that way (far off to its side: it turns in place first), slower the more it still has to turn.
No sliding sideways towards something it does not face.
-------------------------
*/
static qboolean creatureWalking;	// (this step a walk, not a run: Creature_Wander)

/* SWTOR's lock-on: fighting, close, its enemy in sight - it keeps its enemy before it (it has a run-back loop of its
   own: it backs off facing it; a beast without one turns where it goes) */
static qboolean Creature_LockOn( gentity_t *self )
{
	gNPC_t *info = NPCS.NPCInfo;

	if ( !info->creatureStrafe )
	{
		info->creatureStrafe = BG_BehaviorCanStrafe( self->localAnimIndex ) ? 2 : 1;
	}
	return (qboolean)( info->creatureStrafe == 2 && self->enemy && self->enemy->inuse && self->enemy->health > 0
					   && DistanceSquared( self->r.currentOrigin, self->enemy->r.currentOrigin ) < 640 * 640
					   && NPC_ClearLOS4( self->enemy ) );
}

static void Creature_WalkYaw( gentity_t *self, float yaw )
{
	vec3_t	ang, fwd;
	float	delta = fabs( AngleSubtract( yaw, self->client->ps.viewangles[YAW] ) );
	float	pace = 1.0f;

	// (SWTOR's lock-on, as its locomotion network does it: it faces the way it goes - its legs - and its upper body turns
	// back to its enemy, the client's ad_mv_*_yaw layers. Backing off facing its enemy only when it means to back off:
	// taken as "the way it goes points away" it turned round and stood still whenever its steering swung - it shook)
	(void)Creature_LockOn;
	// (it paces itself - slower in turns, its walk, its closing in: the game's own NPC brakes - stopped dead when its
	// way is 45 degrees off where it faces, crawling near its goal - made it stop and go; combatMove keeps them off)
	NPCS.NPCInfo->combatMove = qtrue;
	NPCS.NPCInfo->desiredYaw = AngleNormalize360( yaw );
	NPCS.ucmd.rightmove = 0;
	if ( delta > 100.0f )
	{//(far off its side: it turns where it stands first)
		NPCS.ucmd.forwardmove = 0;
		return;
	}
	VectorSet( ang, 0, self->client->ps.viewangles[YAW], 0 );
	AngleVectors( ang, fwd, NULL, NULL );
	G_UcmdMoveForDir( self, &NPCS.ucmd, fwd );
	if ( creatureWalking && NPCS.NPCInfo->stats.runSpeed > 0 )
	{//a walk at its walk speed: a share of a run (the walk button would halve it once more in multiplayer - g_active.c)
		pace = (float)NPCS.NPCInfo->stats.walkSpeed / NPCS.NPCInfo->stats.runSpeed;
		if ( pace > 1.0f )
		{
			pace = 1.0f;
		}
	}
	{//(slower the more it still has to turn - fading to a stand at 100 degrees, not stopping dead at a line: a stop
	 //and go when the way it goes swings about that line)
		float fade = delta <= 40.0f ? 1.0f : ( 100.0f - delta ) / 60.0f;
		NPCS.ucmd.forwardmove = (signed char)( 127.0f * pace * fade * ( 0.35f + 0.65f * cos( DEG2RAD( delta ) ) ) );
	}
	NPCS.ucmd.buttons &= ~BUTTON_WALKING;
}

/*
-------------------------
Creature_Steer

The way without waypoints, part 2: towards a point, feeling its way - straight if it can, else the nearest way
round (left and right, its last side first), else a jump over what is in the way; stuck: it tries another way a
moment. qfalse: no step to take.
-------------------------
*/
static qboolean Creature_Steer( const vec3_t target )
{
	gentity_t	*self = NPCS.NPC;
	gNPC_t		*info = NPCS.NPCInfo;
	vec3_t		dir, test, angles;
	float		yaw, maxDrop = Creature_DropFor( self, target );
	static const float turns[] = { 0, 30, 60, 90, 120 };
	int			i, side;

	VectorSubtract( target, self->r.currentOrigin, dir );
	dir[2] = 0;
	info->distToGoal = VectorNormalize( dir );		//(the engine slows an NPC near its goal by this - set by its
	if ( info->distToGoal < 1.0f )					// own route code only, so set here too)
	{
		return qfalse;
	}
	yaw = vectoyaw( dir );
	if ( level.time >= info->creatureNavTime )
	{//stuck: it has not got anywhere in a while - the other side a moment, with a jump
		if ( info->creatureNavTime && DistanceSquared( self->r.currentOrigin, info->creatureNavPos ) < 12 * 12
			&& level.time >= info->creatureDodgeUntil )
		{
			info->creatureSide = info->creatureSide ? -info->creatureSide : 1;
			info->creatureDodgeUntil = level.time + 700;
		}
		VectorCopy( self->r.currentOrigin, info->creatureNavPos );
		info->creatureNavTime = level.time + 1000;
	}
	if ( level.time < info->creatureDodgeUntil )
	{//getting unstuck: off to its side
		yaw += 90.0f * ( info->creatureSide ? info->creatureSide : 1 );
	}
	if ( !info->creatureSide )
	{
		info->creatureSide = Q_irand( 0, 1 ) ? 1 : -1;
	}

	for ( i = 0; i < (int)ARRAY_LEN( turns ); i++ )
	{
		for ( side = 0; side < ( turns[i] ? 2 : 1 ); side++ )
		{
			int		s = side ? -info->creatureSide : info->creatureSide;
			float	tryYaw = yaw + turns[i] * s;

			VectorSet( angles, 0, tryYaw, 0 );
			AngleVectors( angles, test, NULL, NULL );
			VectorMA( self->r.currentOrigin, CREATURE_PROBE, test, test );
			test[2] = self->r.currentOrigin[2];
			if ( Creature_CanWalk( self, test, maxDrop, STEPSIZE, 0 ) )
			{
				if ( turns[i] )
				{
					info->creatureSide = s;
				}
				Creature_WalkYaw( self, tryYaw );
				return qtrue;
			}
			if ( !turns[i] && Creature_CanWalk( self, test, maxDrop, CREATURE_JUMP_HEIGHT, 0 ) )
			{//a low obstacle: over it
				Creature_WalkYaw( self, tryYaw );
				if ( self->client->ps.groundEntityNum != ENTITYNUM_NONE )
				{
					NPCS.ucmd.upmove = 127;
				}
				return qtrue;
			}
		}
	}
	return qfalse;
}

/*
-------------------------
Creature_Chase

After its enemy until within stopAt: straight when the way is clear; else the map's waypoints if it has them;
else its enemy's trail (the newest point it can walk straight to - older ones are behind it then); else feeling
its way towards the enemy.
-------------------------
*/
static int Creature_Chase( float stopAt )
{
	gentity_t	*self = NPCS.NPC;
	gentity_t	*enemy = self->enemy;
	gNPC_t		*info = NPCS.NPCInfo;
	vec3_t		target;
	int			i;

	if ( Distance( self->r.currentOrigin, enemy->r.currentOrigin ) <= stopAt )
	{
		return 0;
	}
	if ( Creature_JumpUp( self, enemy ) )
	{
		return 5;
	}
	if ( enemy->client && NPC_ClearLOS4( enemy ) )
	{//it cuts its enemy off: where its enemy will be by the time it gets there (as far as it can see it going), not
	 //where it is - it does not walk the way its enemy went
		vec3_t	vel, lead;
		float	speed = NPCS.NPCInfo->stats.runSpeed > 0 ? NPCS.NPCInfo->stats.runSpeed : 200.0f;
		float	t = Distance( self->r.currentOrigin, enemy->r.currentOrigin ) / speed;

		VectorCopy( enemy->client->ps.velocity, vel );
		vel[2] = 0;
		if ( t > 1.5f )
		{
			t = 1.5f;
		}
		VectorMA( enemy->r.currentOrigin, t, vel, lead );
		if ( Distance( lead, enemy->r.currentOrigin ) > 320.0f )
		{//(not further on than it can trust)
			vec3_t d;
			VectorSubtract( lead, enemy->r.currentOrigin, d );
			VectorNormalize( d );
			VectorMA( enemy->r.currentOrigin, 320.0f, d, lead );
		}
		if ( VectorLengthSquared( vel ) > 40 * 40 )
		{
			Creature_OriginAt( self, lead, target );
			target[2] += enemy->r.mins[2];
			if ( Creature_CanWalk( self, target, Creature_DropFor( self, target ), STEPSIZE, self->r.maxs[0] + 8 )
				&& Creature_Steer( target ) )
			{
				return 1;
			}
		}
	}
	Creature_OriginAt( self, enemy->r.currentOrigin, target );
	target[2] += enemy->r.mins[2];
	if ( Creature_CanWalk( self, target, Creature_DropFor( self, target ), STEPSIZE, self->r.maxs[0] + enemy->r.maxs[0] + 8 )
		&& Creature_Steer( target ) )
	{
		return 1;
	}

	NPCS.NPCInfo->goalEntity = enemy;
	NPCS.NPCInfo->goalRadius = (int)stopAt;
	if ( NPC_MoveToGoal( qtrue ) )
	{
		return 2;
	}

	for ( i = info->creatureTrailCount - 1; i >= 0; i-- )
	{
		Creature_OriginAt( self, info->creatureTrail[i], target );
		if ( DistanceSquared( target, self->r.currentOrigin ) < 24 * 24 )
		{//there: what came before is behind it
			break;
		}
		if ( Creature_CanWalk( self, target, Creature_DropFor( self, target ), STEPSIZE, self->r.maxs[0] ) )
		{
			break;
		}
	}
	if ( i >= 0 )
	{
		if ( i > 0 )
		{//(the older points: behind it now)
			memmove( info->creatureTrail[0], info->creatureTrail[i], sizeof( vec3_t ) * ( info->creatureTrailCount - i ) );
			info->creatureTrailCount -= i;
		}
		Creature_OriginAt( self, info->creatureTrail[0], target );
		if ( DistanceSquared( target, self->r.currentOrigin ) < 24 * 24 && info->creatureTrailCount > 1 )
		{
			memmove( info->creatureTrail[0], info->creatureTrail[1], sizeof( vec3_t ) * ( info->creatureTrailCount - 1 ) );
			info->creatureTrailCount--;
			Creature_OriginAt( self, info->creatureTrail[0], target );
		}
		if ( Creature_Steer( target ) )
		{
			return 3;
		}
	}

	Creature_OriginAt( self, enemy->r.currentOrigin, target );
	target[2] += enemy->r.mins[2];
	return Creature_Steer( target ) ? 4 : 0;
}

static void Creature_Move( float stopAt )
{
	if ( NPCS.NPCInfo->localState == LSTATE_WAITING || !NPCS.NPC->enemy )
	{
		creatureMoved = -1;
		return;
	}
	NPCS.ucmd.buttons &= ~BUTTON_WALKING;
	creatureMoved = Creature_Chase( stopAt );
	if ( creatureMoved != 2 )
	{//chasing: full speed up to its enemy (the waypoint route sets its own)
		NPCS.NPCInfo->distToGoal = 4096;
	}
}

/*
-------------------------
Creature_ClosestRange

How close it must come for its shortest attack.
-------------------------
*/
static float Creature_ClosestRange( void )
{
	gNPC_t	*info = NPCS.NPCInfo;
	float	best = 0;
	int		i;

	for ( i = 0; i < info->numCreatureAttacks; i++ )
	{
		const creatureAttack_t *a = &info->creatureAttacks[i];
		if ( Creature_AttackUsable( a ) && ( best <= 0 || a->range < best ) )
		{
			best = a->range;
		}
	}
	return best > 0 ? best : CREATURE_DEFAULT_REACH;
}

/*
-------------------------
Creature_Wander

No enemy: it roams round its home (where it spawned) - walks to a spot it can reach, rests a moment, the next one -
looking and listening for enemies all along. Having lost an enemy, it searches round where the trail ended first
(running, shorter rests), then drifts back home. "wander 0": it stands guard, looking round now and then.
-------------------------
*/
#define CREATURE_WANDER_DEFAULT	600
#define CREATURE_LOSE_TIME		10000	// out of sight this long: it gives up the chase and searches
#define CREATURE_SEARCH_TIME	20000
#define CREATURE_SEARCH_RADIUS	384

static qboolean Creature_PickWanderSpot( const vec3_t centre, float radius, vec3_t out )
{
	gentity_t	*self = NPCS.NPC;
	int			tries;

	for ( tries = 0; tries < 8; tries++ )
	{
		trace_t	tr;
		vec3_t	angles, dir, end, mins, d;
		float	len;

		VectorSet( angles, 0, flrand( 0, 360 ), 0 );
		AngleVectors( angles, dir, NULL, NULL );
		VectorMA( centre, flrand( 0.3f, 1.0f ) * radius, dir, end );
		end[2] = self->r.currentOrigin[2];
		VectorCopy( self->r.mins, mins );
		mins[2] += STEPSIZE;
		trap->Trace( &tr, self->r.currentOrigin, mins, self->r.maxs, end, self->s.number,
					 MASK_NPCSOLID & ~CONTENTS_BODY, qfalse, 0, 0 );
		if ( tr.startsolid )
		{
			continue;
		}
		VectorSubtract( tr.endpos, self->r.currentOrigin, d );
		d[2] = 0;
		len = VectorNormalize( d ) - 24.0f;		//(not up against the wall)
		if ( len < 96.0f )
		{
			continue;
		}
		VectorMA( self->r.currentOrigin, len, d, out );
		if ( Creature_CanWalk( self, out, CREATURE_MAX_DROP, STEPSIZE, 0 ) )
		{
			return qtrue;
		}
	}
	return qfalse;
}

static void Creature_Wander( void )
{
	gentity_t	*self = NPCS.NPC;
	gNPC_t		*info = NPCS.NPCInfo;
	qboolean	searching = (qboolean)( level.time < info->creatureSearchUntil );
	float		radius, dx, dy;
	vec3_t		centre;

	info->localState = LSTATE_CLEAR;
	if ( !info->creatureHomeSet )
	{
		VectorCopy( self->r.currentOrigin, info->creatureHome );
		info->creatureHomeSet = 1;
	}
	if ( UpdateGoal() )
	{//a goal the map or a script gave it comes first
		NPCS.ucmd.buttons |= BUTTON_WALKING;
		NPC_MoveToGoal( qtrue );
		return;
	}

	radius = info->creatureWanderSet ? info->creatureWander : CREATURE_WANDER_DEFAULT;
	if ( searching )
	{
		VectorCopy( info->creatureSearchPos, centre );
		radius = CREATURE_SEARCH_RADIUS;
	}
	else
	{
		VectorCopy( info->creatureHome, centre );
	}

	if ( radius <= 0 )
	{//on guard: where it stands, looking round now and then
		if ( level.time >= info->creatureWanderUntil )
		{
			info->desiredYaw = AngleNormalize360( info->desiredYaw + flrand( -100, 100 ) );
			info->creatureWanderUntil = level.time + Q_irand( 2500, 6000 );
		}
		return;
	}

	if ( Creature_Debug() && TIMER_Done( self, "creatureDebug" ) )
	{
		TIMER_Set( self, "creatureDebug", 2000 );
		Com_Printf( "creature %s: roaming at %.0f %.0f, walking %d to %.0f %.0f, %d ms left, searching %d, ground %d, "
					"plays %s at %.0f\n",
					self->NPC_type, self->r.currentOrigin[0], self->r.currentOrigin[1], info->creatureWanderGoal,
					info->creatureWanderPos[0], info->creatureWanderPos[1], info->creatureWanderUntil - level.time,
					searching, self->client->ps.groundEntityNum != ENTITYNUM_NONE,
					BG_AnimNameOf( self->localAnimIndex, self->client->ps.legsAnim ),
					VectorLength( self->client->ps.velocity ) );
	}
	if ( !info->creatureWanderGoal )
	{
		if ( level.time < info->creatureWanderUntil )
		{//resting
			return;
		}
		if ( Creature_PickWanderSpot( centre, radius, info->creatureWanderPos ) )
		{
			info->creatureWanderGoal = 1;
			info->creatureWanderUntil = level.time + 10000;
			if ( Creature_Debug() )
			{
				Com_Printf( "creature %s: %s to %.0f %.0f\n", self->NPC_type, searching ? "searches" : "wanders",
							info->creatureWanderPos[0], info->creatureWanderPos[1] );
			}
		}
		else
		{
			if ( Creature_Debug() )
			{
				Com_Printf( "creature %s: finds no spot to walk to (why %d)\n", self->NPC_type, creatureWhy );
			}
			info->creatureWanderUntil = level.time + 1000;
		}
		return;
	}

	dx = info->creatureWanderPos[0] - self->r.currentOrigin[0];
	dy = info->creatureWanderPos[1] - self->r.currentOrigin[1];
	creatureWalking = !searching;	//(roaming: a walk; searching: a run)
	if ( dx * dx + dy * dy < 32 * 32 || level.time >= info->creatureWanderUntil || !Creature_Steer( info->creatureWanderPos ) )
	{//there (or it cannot get there): a rest
		creatureWalking = qfalse;
		info->creatureWanderGoal = 0;
		info->creatureWanderUntil = level.time + ( searching ? Q_irand( 300, 1000 ) : Q_irand( 1000, 3500 ) );
		info->desiredYaw = AngleNormalize360( info->desiredYaw + flrand( -120, 120 ) );	//(a look round)
		return;
	}
	creatureWalking = qfalse;
}

/*
-------------------------
Creature_Sense

Besides what it sees in front of it (the engine's search, its file's hfov): what is close by in any direction, in
sight - it hears it, smells it.
-------------------------
*/
#define CREATURE_SENSE			320

static qboolean Creature_Sense( void )
{
	gentity_t	*self = NPCS.NPC;
	gentity_t	*best = NULL;
	int			ents[128];
	int			num, i;
	float		bestDist = CREATURE_SENSE * CREATURE_SENSE;
	vec3_t		mins, maxs;

	for ( i = 0; i < 3; i++ )
	{
		mins[i] = self->r.currentOrigin[i] - CREATURE_SENSE;
		maxs[i] = self->r.currentOrigin[i] + CREATURE_SENSE;
	}
	num = trap->EntitiesInBox( mins, maxs, ents, 128 );
	for ( i = 0; i < num; i++ )
	{
		gentity_t	*e = &g_entities[ents[i]];
		float		d;

		if ( e == self || !NPC_ValidEnemy( e ) )
		{
			continue;
		}
		d = DistanceSquared( self->r.currentOrigin, e->r.currentOrigin );
		if ( d < bestDist && NPC_ClearLOS4( e ) )
		{
			best = e;
			bestDist = d;
		}
	}
	if ( !best )
	{
		return qfalse;
	}
	G_SetEnemy( self, best );
	return qtrue;
}

/* lost: its enemy out of sight too long - it searches where the trail ended */
static qboolean Creature_LostEnemy( gentity_t *self, gentity_t *enemy )
{
	gNPC_t *info = self->NPC;

	if ( info->creatureEnemyNum != enemy->s.number + 1 )
	{//a new enemy: seen now (it noticed it somehow)
		info->creatureEnemyNum = enemy->s.number + 1;
		info->creatureSeenTime = level.time;
	}
	if ( NPC_ClearLOS4( enemy ) )
	{
		info->creatureSeenTime = level.time;
		return qfalse;
	}
	if ( level.time - info->creatureSeenTime < CREATURE_LOSE_TIME )
	{
		return qfalse;
	}
	if ( info->creatureTrailCount )
	{
		Creature_OriginAt( self, info->creatureTrail[info->creatureTrailCount - 1], info->creatureSearchPos );
	}
	else
	{
		VectorCopy( self->r.currentOrigin, info->creatureSearchPos );
	}
	info->creatureSearchUntil = level.time + CREATURE_SEARCH_TIME;
	info->creatureWanderGoal = 0;
	info->creatureWanderUntil = 0;
	info->creatureTrailCount = 0;
	info->creatureEnemyNum = 0;
	if ( Creature_Debug() )
	{
		Com_Printf( "creature %s: lost %s, searches\n", self->NPC_type, enemy->client ? enemy->client->pers.netname : "it" );
	}
	G_ClearEnemy( self );
	return qtrue;
}

/*
-------------------------
Creature_Shoot
A creature holding a gun (its .npc file's weapon / weaponOwn: a droid's blaster, as it holds it in SWTOR) shoots its
enemy in sight - in bursts, at its chest; further off than it shoots from well (1024) it comes nearer, shooting. qtrue:
its gun is what it fights with now
-------------------------
*/
static qboolean Creature_Shoot( gentity_t *enemy, float dist )
{
	gentity_t	*self = NPCS.NPC;
	int			w = self->client->ps.weapon;
	vec3_t		spot;
	qboolean	facing;

	if ( w <= WP_NONE || w >= WP_NUM_WEAPONS || w == WP_SABER || w == WP_MELEE || w == WP_STUN_BATON
		|| dist > 2048.0f )
	{
		return qfalse;
	}
	CalcEntitySpot( enemy, SPOT_CHEST, spot );
	facing = NPC_FacePosition( spot, qtrue );
	if ( TIMER_Done( self, "creatureGunRest" ) )
	{//(a burst, then a rest)
		int burst = Q_irand( 600, 1400 );

		TIMER_Set( self, "creatureGunBurst", burst );
		TIMER_Set( self, "creatureGunRest", burst + Q_irand( 500, 1500 ) );
	}
	if ( facing && !TIMER_Done( self, "creatureGunBurst" ) )
	{
		NPCS.ucmd.buttons |= BUTTON_ATTACK;
	}
	if ( dist > 1024.0f )
	{
		NPCS.NPCInfo->combatMove = qtrue;
		Creature_Move( 768.0f );
	}
	return qtrue;
}

static void Creature_Combat( void )
{
	gentity_t	*self = NPCS.NPC;
	gentity_t	*enemy = self->enemy;
	float		dist;
	int			index;

	if ( !enemy->inuse || enemy->health <= 0 || !NPC_ValidEnemy( enemy ) )
	{//(dead, gone, or no longer an enemy - notarget, another team)
		NPCS.NPCInfo->creatureEnemyNum = 0;
		NPCS.NPCInfo->creatureTrailCount = 0;
		G_ClearEnemy( self );
		return;
	}
	if ( Creature_LostEnemy( self, enemy ) )
	{
		return;
	}
	if ( Creature_Debug() && TIMER_Done( self, "creatureDebug" ) )
	{
		TIMER_Set( self, "creatureDebug", 1000 );
		Com_Printf( "creature %s: enemy %s at %.0f, sees it %d, goal %d, state %d, closest %.0f, moved %d (1 straight 2 waypoints 3 trail 4 feeling 5 jump), trail %d, why %d %.2f, plays %s at %.0f\n", self->NPC_type,
					enemy->NPC_type ? enemy->NPC_type : "player", Distance( self->r.currentOrigin, enemy->r.currentOrigin ),
					NPC_ClearLOS4( enemy ), NPCS.NPCInfo->goalEntity ? NPCS.NPCInfo->goalEntity->s.number : -1,
					NPCS.NPCInfo->localState, Creature_ClosestRange(), creatureMoved, NPCS.NPCInfo->creatureTrailCount, creatureWhy, creatureWhyFrac,
					BG_AnimNameOf( self->localAnimIndex, self->client->ps.legsAnim ), VectorLength( self->client->ps.velocity ) );
	}
	if ( !NPC_ClearLOS4( enemy ) )
	{//out of sight: after it
		NPCS.NPCInfo->combatMove = qtrue;
		Creature_Move( Creature_ClosestRange() * 0.8f );
		return;
	}

	{//it turns to where its enemy will be when its blow lands (its attacks' moment of contact, and a moment to
	 //react), not where it is: a blow aimed at where it was misses one on the move
		vec3_t	lead, vel;
		float	t = 0, n = 0, d = Distance( self->r.currentOrigin, enemy->r.currentOrigin );
		int		k;

		for ( k = 0; k < NPCS.NPCInfo->numCreatureAttacks; k++ )
		{
			const creatureAttack_t *a = &NPCS.NPCInfo->creatureAttacks[k];
			if ( Creature_AttackUsable( a ) && !a->missile && a->leap <= 0 && d <= a->range * 1.5f )
			{
				t += a->hit;
				n++;
			}
		}
		CalcEntitySpot( enemy, SPOT_HEAD_LEAN, lead );
		if ( n > 0 && enemy->client && g_npcSmart.integer )
		{
			VectorCopy( enemy->client->ps.velocity, vel );
			vel[2] = 0;
			VectorMA( lead, ( t / n ) * 0.001f + 0.1f, vel, lead );
		}
		NPC_FacePosition( lead, qtrue );
	}
	if ( TIMER_Done2( self, "takingPain", qtrue ) )
	{
		NPCS.NPCInfo->localState = LSTATE_CLEAR;
	}
	if ( NPCS.NPCInfo->localState == LSTATE_WAITING )
	{
		return;
	}

	dist = Distance( self->r.currentOrigin, enemy->r.currentOrigin );
	index = Creature_PickAttack( enemy, dist );
	if ( index >= 0 && Q_irand( 0, 3 ) )
	{//(not every think: a moment between attacks)
		Creature_StartAttack( index );
		return;
	}
	if ( Creature_Shoot( enemy, dist ) )
	{//(a gun in its hand: what it fights with when no attack of its own would land)
		return;
	}
	{//nothing it has would land from here: in closer - smoothly. It stopped dead at the line and ran again the moment its
	 //enemy stepped off it; then, faster than its enemy, it ran into its back - its box against the other's, stopped dead,
	 //off again: stop, run, stop a few times a second. Now it holds just off where their boxes meet (that is further off
	 //across a corner) and goes at its enemy's own pace, plus what is left to close - it walks with its enemy, no sprints
		vec3_t	to, ev;
		float	sum = self->r.maxs[0] + enemy->r.maxs[0], m, touch, hold, closeAt, pull = 0;
		qboolean closing = !TIMER_Done( self, "creatureClosing" );

		VectorSubtract( enemy->r.currentOrigin, self->r.currentOrigin, to );
		to[2] = 0;
		VectorNormalize( to );
		m = fabs( to[0] ) > fabs( to[1] ) ? fabs( to[0] ) : fabs( to[1] );
		touch = m > 0.5f ? sum / m : sum;				// (where the boxes meet, this way round)
		hold = touch + 4.0f;
		closeAt = touch + 12.0f;
		if ( enemy->client )
		{
			VectorCopy( enemy->client->ps.velocity, ev );
			ev[2] = 0;
			pull = DotProduct( ev, to );					// (+: it pulls away)
		}
		if ( dist > closeAt || ( closing && ( dist > hold || pull > 20.0f ) ) )
		{
			float	run = NPCS.NPCInfo->stats.runSpeed > 0 ? NPCS.NPCInfo->stats.runSpeed : 200.0f, want, pace;

			TIMER_Set( self, "creatureClosing", 300 );
			NPCS.NPCInfo->combatMove = qtrue;
			Creature_Move( touch );
			if ( g_npcSmart.integer && enemy->client )
			{
				want = ( pull > 0 ? pull : 0 ) + ( dist - hold ) * 5.0f;	// (the gap closed in a fifth of a second)
				pace = want / run;
				if ( pace < 0 ) pace = 0;
				if ( pace > 1.0f ) pace = 1.0f;
				NPCS.ucmd.forwardmove = (signed char)( NPCS.ucmd.forwardmove * pace );
				NPCS.ucmd.rightmove = (signed char)( NPCS.ucmd.rightmove * pace );
			}
		}
	}
}

/*
-------------------------
NPC_Creature_Pain
-------------------------
*/
void NPC_Creature_Pain( gentity_t *self, gentity_t *attacker, int damage )
{
	if ( attacker && attacker->inuse && attacker != self->enemy && attacker->client
		&& !( attacker->flags & FL_NOTARGET ) && attacker->health > 0
		&& ( !self->enemy || self->enemy->health <= 0 || !Q_irand( 0, 3 ) ) )
	{//turn on whoever hurts it
		G_SetEnemy( self, attacker );
	}
	if ( damage >= 10 && TIMER_Done( self, "attacking" ) && TIMER_Done( self, "takingPain" ) )
	{
		int flags = BEH_ACT_FULLBODY, crit = self->health * 10 < self->client->ps.stats[STAT_MAX_HEALTH] * 3;
		int pain = BG_ActionAnim( self->localAnimIndex, crit ? "CritDamage" : "Damage", &self->client->ps,
								  BEH_STANCE_COMBAT, Q_irand( 0, 99 ), &flags, NULL );	// (SWTOR's actions)
		int parts = ( !( flags & BEH_ACT_FULLBODY ) && !self->noLumbar ) ? SETANIM_TORSO : SETANIM_BOTH;

		if ( pain < 0 && crit )
		{
			pain = BG_ActionAnim( self->localAnimIndex, "Damage", &self->client->ps, BEH_STANCE_COMBAT, Q_irand( 0, 99 ),
								  &flags, NULL );
		}
		NPC_SetAnim( self, parts, pain >= 0 ? pain : BOTH_PAIN1, SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD );
		TIMER_Set( self, "takingPain", parts == SETANIM_TORSO ? ( self->client->ps.torsoTimer > 0 ? self->client->ps.torsoTimer : 500 )
								  : ( self->client->ps.legsTimer > 0 ? self->client->ps.legsTimer : 500 ) );
		if ( self->NPC )
		{
			self->NPC->localState = LSTATE_WAITING;
		}
	}
}

/*
-------------------------
NPC_BSCreature_Default
-------------------------
*/
void NPC_BSCreature_Default( void )
{
	if ( NPCS.NPC->enemy )
	{//(alert: its ready stance - cb_ready_1 - when it stands)
		NPCS.NPC->client->ps.eFlags2 |= EF2_ALERTED;
	}
	else
	{
		NPCS.NPC->client->ps.eFlags2 &= ~EF2_ALERTED;
	}
	if ( NPCS.NPC->enemy )
	{
		Creature_TrailRecord( NPCS.NPC, NPCS.NPC->enemy );
		if ( !TIMER_Done( NPCS.NPC, "attacking" ) )
		{//in the middle of an attack: committed to it (no turning), its parts hit what they go through
			Creature_AttackThink();
			if ( NPCS.NPCInfo->creatureAttackUpper && NPCS.NPC->enemy )
			{//(an upper-body one: its legs keep up with its enemy)
				Creature_Move( NPCS.NPC->r.maxs[0] + NPCS.NPC->enemy->r.maxs[0] + 12 );
			}
		}
		else
		{
			Creature_AttackThink();
			Creature_Combat();
		}
	}
	else if ( !( NPCS.NPCInfo->scriptFlags & SCF_LOOK_FOR_ENEMIES )
		|| ( !NPC_CheckEnemyExt( qtrue ) && !Creature_Sense() ) || !NPCS.NPC->enemy )
	{//(it looks, listens and sniffs as it goes)
		Creature_Wander();
	}

	// what it looks at (the clients turn its head there - cg_pose.c): its enemy
	if ( NPCS.NPC->enemy && NPCS.NPC->enemy->inuse && !( NPCS.NPC->client->ps.eFlags2 & EF2_HELD_BY_MONSTER ) )
	{
		NPCS.NPC->client->ps.hasLookTarget = qtrue;
		NPCS.NPC->client->ps.lookTarget = NPCS.NPC->enemy->s.number;
	}
	else if ( !( NPCS.NPC->client->ps.eFlags2 & EF2_HELD_BY_MONSTER ) )
	{
		NPCS.NPC->client->ps.hasLookTarget = qfalse;
		NPCS.NPC->client->ps.lookTarget = ENTITYNUM_NONE;
	}

	NPC_UpdateAngles( qtrue, qtrue );
	if ( g_npcSmart.integer > 2 && NPCS.NPC->enemy )
	{//(tests: every think - how it moves when it fights)
		Com_Printf( "melee %s t %d: speed %.0f fwd %d right %d yaw %.0f wants %.0f dist %.0f attacking %d\n", NPCS.NPC->NPC_type,
			level.time, VectorLength( NPCS.NPC->client->ps.velocity ), NPCS.ucmd.forwardmove, NPCS.ucmd.rightmove,
			NPCS.NPC->client->ps.viewangles[YAW], NPCS.NPCInfo->desiredYaw,
			Distance( NPCS.NPC->r.currentOrigin, NPCS.NPC->enemy->r.currentOrigin ), !TIMER_Done( NPCS.NPC, "attacking" ) );
	}
}
