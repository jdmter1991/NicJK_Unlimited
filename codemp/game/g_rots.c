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

// The fighters of "Revenge of the Sith" on the server: who is one, their state, and what the rest of the game does to them.
// How they move and fight is in bg_rots.c (the scripts of the original), bg_pmove_rots.c (the movement step) and
// bg_rots_rules.c (hits). Everything here ends at once for players who are no such fighter.

#include "g_local.h"
#include "w_saber.h"
#include "bg_saga.h"
#include "bg_rots_body.h"
#include "bg_rots_pose.h"
#include "bg_pmove_rots.h"
#include "bg_local.h"
#include "ghoul2/G2.h"

extern qboolean WP_SaberParseParms( const char *saberName, saberInfo_t *saber );

char *ConcatArgs( int start );

#define TRAIL_FRAMES		16
#define TRAIL_MSEC			200		// how far back the others are taken to where a player saw them
#define SAME_CLOCK			4		// ticks: so far apart are two fighters at most who move in the same server frame
#define STRUCK_KEPT			4

void WP_SaberAddG2Model( gentity_t *saberent, const char *saberModel, qhandle_t saberSkin );	// w_saber.c
// g_rots_log.c
qboolean G_RotsLogs( void );
void G_RotsLogBegin( const char *name );
void G_RotsLogTick( const rotsData_t *data, const rotsFight_t *fight, const rotsTick_t *tick );
void G_RotsLogHit( const rotsData_t *data, const rotsHit_t *hit, int64_t tick, const rotsFight_t *attacker, const rotsFight_t *victim, float left );
void G_RotsLogShot( const char *answer, int shooter, int target, int64_t tick, const char *plays, const vec3_t point );
void G_RotsLogEnd( void );
void G_RotsWatchFrame( const rotsData_t *data );

typedef struct rotsParry_s {
	int			by, time;
	int			move, anim, timer;
	qboolean	flip;
} rotsParry_t;

typedef struct rotsFighter_s {
	rotsFight_t			fight;		// with the state of the interpreter
	rotsMover_t			mover;
	rotsPm_t			pm;
	rotsWorld_t			world;
	rotsEnv_t			env;
	const rotsBody_t	*body;
	qboolean			on;			// this life is fought by the ROTS rules
	int					shownHealth;	// ent->health as it was written last; another value there is somebody else's doing
	struct {						// the last blows of other combat systems
		int				by;
		int				time;
		qboolean		blockable;
		qboolean		blocked;
	}					struck[STRUCK_KEPT];
	rotsParry_t			parries[STRUCK_KEPT];	// positive decisions for incoming JA / JK2 swings
	qboolean			saberShown;		// the clients see the saber in the air
	rotsPoseHistory_t	pose;		// last collision pose of this body
	int					balls[ROTS_MAX_SPAWNED];	// entities that show a blast on its way, 0 = none
} rotsFighter_t;

typedef struct rotsTrail_s {
	int		time;
	vec3_t	origin;					// at the floor
	vec3_t	velocity;
	float	yaw;
} rotsTrail_t;

static rotsData_t		*rotsData;
static qboolean			rotsDataTried;
static rotsFighter_t	*fighters[MAX_GENTITIES];		// made when first needed, kept until the map ends
static rotsTrail_t		trails[MAX_GENTITIES][TRAIL_FRAMES];
static int				numOn;							// fighters with a life; without one no frame costs anything
static int				standInTold[MAX_CLIENTS];		// the reason a player has read already

/*
===============================================================================

THE FILE

===============================================================================
*/

static rotsData_t *Data_Read( void )
{
	fileHandle_t	f = 0;
	const int		size = trap->FS_Open( ROTS_DAT_PATH, &f, FS_READ );
	char			error[256] = "it is empty";
	rotsData_t		*data = NULL;
	void			*file;

	if ( !f )
	{
		return NULL;
	}
	file = size > 0 ? malloc( size ) : NULL;
	if ( file )
	{
		trap->FS_Read( file, size, f );
		data = BG_RotsLoad( file, size, error, sizeof( error ) );
		free( file );
	}
	trap->FS_Close( f );
	if ( !data )
	{
		trap->Print( S_COLOR_YELLOW "%s cannot be used: %s\n", ROTS_DAT_PATH, error );
	}
	return data;
}

// g_rotsCombat counts when a map starts: fighters in the middle of a life cannot lose their rules.
static const rotsData_t *G_RotsData( void )
{
	if ( !rotsDataTried )
	{
		rotsDataTried = qtrue;
		rotsData = g_rotsCombat.integer ? Data_Read() : NULL;
	}
	return rotsData;
}

// The numbers that go to every client (njkx). 0 = there are no such fighters here.
int G_RotsRules( void )
{
	return G_RotsData() ? 1 | ( 100 << 1 ) | ( g_friendlyFire.value ? ROTS_RULE_FRIENDLY_FIRE : 0 ) : 0;
}

// Tells a client whether its file is the same.
int G_RotsDataSum( void )
{
	const rotsData_t	*data = G_RotsData();

	return data ? (int)data->crc : 0;
}

void G_RotsShutdown( void )
{
	int	i;

	G_RotsLogEnd();
	for ( i = 0; i < MAX_GENTITIES; i++ )
	{
		free( fighters[i] );
		fighters[i] = NULL;
		G_RotsKeys( i, "" );
	}
	BG_RotsFree( rotsData );
	rotsData = NULL;
	rotsDataTried = qfalse;
	numOn = 0;
	BG_RotsFreeRigs();
}

/*
===============================================================================

WHO FIGHTS WITH THESE RULES

===============================================================================
*/

/*
==================
G_RotsAllowed

May this player fight with this body by the ROTS rules now? The host allows it, the files know the class, the player's own
game can predict it (bots need nothing), and no mode is on that has a movement or a class system of its own.
==================
*/
static qboolean G_RotsAllowed( const gentity_t *ent, const rotsBody_t *body )
{
	const gclient_t		*client = ent->client;
	const rotsData_t	*data = G_RotsData();
	const qboolean		npc = (qboolean)( ent->NPC || ent->s.eType == ET_NPC );	// its body is chosen before it has its type
	int					cls;

	if ( !data || ( !npc && !( ent->r.svFlags & SVF_BOT ) && !client->pers.rotsSupport ) )
	{
		return qfalse;
	}
	cls = BG_RotsClassByName( data, body->className );
	if ( cls < 0 || !data->classes[cls].playable )
	{
		return qfalse;
	}
	if ( client->sess.raceMode || g_tribesMode.integer || g_movementStyle.integer != MV_JKA )
	{
		return qfalse;
	}
	if ( level.gametype == GT_SIEGE && !npc && client->siegeClass != -1 )
	{	// the class decides about the model and the weapons
		const siegeClass_t	*siege = &bgSiegeClasses[client->siegeClass];

		return (qboolean)( !siege->forcedModel[0] && ( siege->weapons & ( 1 << WP_SABER ) ) );
	}
	return qtrue;
}

static qboolean G_RotsInTheMiddleOfALife( const gentity_t *ent )
{
	const gclient_t	*client = ent->client;

	return (qboolean)( client->pers.rotsModel[0] && client->pers.connected == CON_CONNECTED
		&& client->sess.sessionTeam != TEAM_SPECTATOR && ent->health > 0 );
}

/*
==================
G_ClientModel

The model a player is shown with: the one they ask for, or its stand-in when it is the body of a ROTS fighter and the ROTS
rules are off for them (its own skeleton has no animations for the normal rules). A change to or from such a body changes
the rules of the fight, so it waits for the next spawn.
==================
*/
const char *G_ClientModel( gentity_t *ent, const char *userinfo )
{
	clientPersistant_t	*pers = &ent->client->pers;
	const char			*model = Info_ValueForKey( userinfo, "model" );
	const rotsBody_t	*body = BG_RotsBody( model );

	if ( !body && !pers->rotsModel[0] )
	{
		return model;
	}
	if ( body && !G_RotsAllowed( ent, body ) )
	{
		model = body->standIn;
	}
	if ( G_RotsInTheMiddleOfALife( ent ) && ( BG_RotsBody( model ) || BG_RotsBody( pers->rotsModel ) ) )
	{
		return pers->rotsModel;
	}
	Q_strncpyz( pers->rotsModel, model, sizeof( pers->rotsModel ) );
	return pers->rotsModel;
}

// The body this player fights with by the ROTS rules, or NULL.
const rotsBody_t *G_RotsBody( const gentity_t *ent )
{
	const rotsBody_t	*body;

	if ( !ent->client || !ent->client->pers.rotsModel[0] )
	{
		return NULL;
	}
	body = BG_RotsBody( ent->client->pers.rotsModel );
	return body && G_RotsAllowed( ent, body ) ? body : NULL;
}

// The model an NPC is made with: its own, or the stand-in where these fighters are off.
const char *G_RotsNpcModel( gentity_t *ent, const char *model )
{
	const rotsBody_t	*body = BG_RotsBody( model );

	ent->client->pers.rotsModel[0] = 0;
	if ( !body )
	{
		return model;
	}
	if ( !G_RotsAllowed( ent, body ) )
	{
		return body->standIn;
	}
	Q_strncpyz( ent->client->pers.rotsModel, model, sizeof( ent->client->pers.rotsModel ) );
	return model;
}

// Before a player spawns: now a model that waited for it is taken. userinfo is the spawn's own copy; a ROTS fighter gets the
// hilts of their body there, everyone else keeps the ones they chose.
void G_RotsBeforeSpawn( gentity_t *ent, char *userinfo )
{
	const rotsBody_t	*body;
	char				before[MAX_QPATH];
	int					i;

	G_RotsUserinfo( ent, userinfo );		// a map has been restarted: the rules may be on or off since then
	Q_strncpyz( before, ent->client->pers.rotsModel, sizeof( before ) );
	ent->client->pers.rotsModel[0] = 0;
	if ( before[0] && Q_stricmp( before, G_ClientModel( ent, userinfo ) ) )
	{
		ClientUserinfoChanged( ent->s.number );
	}
	body = G_RotsBody( ent );
	if ( !body && fighters[ent->s.number] && fighters[ent->s.number]->on )
	{
		ent->client->ps.fd.forceDoInit = 1;		// back to the Force powers the player has chosen
	}
	if ( !body && JK2SABER() && !Q_stricmpn( Info_ValueForKey( userinfo, "saber1" ), "rots_", 5 ) )
	{
		static saberInfo_t	hilt;

		WP_SaberParseParms( Info_ValueForKey( userinfo, "saber1" ), &hilt );
		if ( hilt.numBlades > 1 )
		{
			Info_SetValueForKey( userinfo, "saber1", DEFAULT_SABER );		// the mode has single blades only, see WP_SetSaber
		}
	}
	for ( i = 0; body && body->numHilts && i < MAX_SABERS; i++ )
	{
		Info_SetValueForKey( userinfo, va( "saber%d", i + 1 ), i < body->numHilts ? body->hilts[i] : "none" );
	}
}

// What the player's own game says about itself. Without the same rots.dat it could not predict the moves.
void G_RotsUserinfo( gentity_t *ent, const char *userinfo )
{
	ent->client->pers.rotsSupport = (qboolean)( G_RotsData()
		&& atoi( Info_ValueForKey( userinfo, "rotsdat" ) ) == G_RotsDataSum() );
}

/*
===============================================================================

THE OTHERS, AS A FIGHTER SEES THEM

===============================================================================
*/

static int	fighting[MAX_GENTITIES];	// who fights by these rules, as of the last server frame
static int	numFighting;

static rotsFighter_t *Fighter( const gentity_t *ent )
{
	rotsFighter_t	*fighter = fighters[ent->s.number];

	return fighter && fighter->on ? fighter : NULL;
}

const rotsFight_t *G_RotsFight( int entity )
{
	const rotsFighter_t	*fighter = entity >= 0 && entity < MAX_GENTITIES ? fighters[entity] : NULL;

	return fighter && fighter->on ? &fighter->fight : NULL;
}

const rotsPm_t *BG_RotsFighter( int entity )
{
	return fighters[entity] && fighters[entity]->on ? &fighters[entity]->pm : NULL;
}

// Where somebody was at a time that has passed. qfalse: nothing is written down.
static qboolean Trail_At( int entity, int time, rotsTrail_t *out )
{
	const rotsTrail_t	*trail = trails[entity], *before = NULL, *after = NULL;
	float				part;
	int					i;

	for ( i = 0; i < TRAIL_FRAMES; i++ )
	{
		if ( !trail[i].time )
			continue;
		if ( trail[i].time <= time && ( !before || trail[i].time > before->time ) )
			before = &trail[i];
		if ( trail[i].time >= time && ( !after || trail[i].time < after->time ) )
			after = &trail[i];
	}
	if ( !before || !after || after == before )
	{
		if ( !before && !after )
			return qfalse;
		*out = before ? *before : *after;
		return qtrue;
	}
	part = (float)( time - before->time ) / ( after->time - before->time );
	*out = *after;
	for ( i = 0; i < 3; i++ )
	{
		out->origin[i] = before->origin[i] + ( after->origin[i] - before->origin[i] ) * part;
	}
	out->yaw = before->yaw + AngleSubtract( after->yaw, before->yaw ) * part;
	return qtrue;
}

// At the end of a server frame: the places that go into this snapshot.
static void Trail_Store( const gentity_t *ent )
{
	rotsTrail_t	*trail = &trails[ent->s.number][level.framenum % TRAIL_FRAMES];

	trail->time = level.time;
	VectorCopy( ent->client->ps.origin, trail->origin );
	trail->origin[2] += ent->r.mins[2];
	VectorCopy( ent->client->ps.velocity, trail->velocity );
	trail->yaw = ent->s.apos.trBase[YAW];
}

static void Trail_Forget( int entity )
{
	memset( trails[entity], 0, sizeof( trails[entity] ) );
}

static qboolean G_IsBody( const gentity_t *ent )
{
	return (qboolean)( ent->inuse && ent->client && !( ent->r.svFlags & SVF_NOCLIENT )
		&& ( ent->s.eType == ET_NPC || ( ent->s.number < MAX_CLIENTS && ent->client->pers.connected == CON_CONNECTED
			&& ent->client->sess.sessionTeam != TEAM_SPECTATOR && ent->client->tempSpectate < level.time ) ) );
}

static qboolean Is_ThereAMaster( void )
{
	int	i;

	for ( i = 0; i < MAX_CLIENTS; i++ )
	{
		if ( g_entities[i].inuse && g_entities[i].client && g_entities[i].client->ps.isJediMaster )
		{
			return qtrue;
		}
	}
	return qfalse;
}

// With an NPC on one side the teams of the NPCs count, in every mode of the game: a friend is as safe as somebody of the own
// team. The game itself knows teams of players only. Who has made an NPC his enemy is no friend any more. In a scene of
// "rots scene" everybody is an opponent.
static qboolean Are_Friends( const gentity_t *one, const gentity_t *other )
{
	if ( G_RotsScene() || ( one->s.eType != ET_NPC && other->s.eType != ET_NPC ) || one->m_pVehicle || other->m_pVehicle
		|| ( one->s.eType == ET_NPC && one->enemy == other ) || ( other->s.eType == ET_NPC && other->enemy == one ) )
	{
		return qfalse;
	}
	return (qboolean)( one->client->playerTeam == other->client->playerTeam && one->client->playerTeam != NPCTEAM_FREE );
}

// May one hurt the other by the modes of the game: duels, teams, protection after a spawn?
qboolean G_RotsMayHurt( const gentity_t *attacker, const gentity_t *target )
{
	const playerState_t	*ps = &attacker->client->ps, *other = target->client ? &target->client->ps : NULL;

	if ( attacker == target || !target->takedamage )
	{
		return qfalse;
	}
	if ( !other )
	{
		return (qboolean)!ps->duelInProgress;
	}
	if ( ps->duelInProgress != other->duelInProgress || ( ps->duelInProgress && ps->duelIndex != target->s.number ) )
	{
		return qfalse;
	}
	if ( ( other->eFlags & EF_INVULNERABLE ) || target->client->noclip || target->client->sess.raceMode
		|| target->client->invincibleTime > level.time )
	{
		return qfalse;
	}
	if ( level.gametype == GT_JEDIMASTER && !g_friendlyFire.value && !ps->isJediMaster && !other->isJediMaster && Is_ThereAMaster() )
	{
		return qfalse;
	}
	return (qboolean)( g_friendlyFire.value != 0.0f
		|| ( !OnSameTeam( (gentity_t *)attacker, (gentity_t *)target ) && !Are_Friends( attacker, target ) ) );
}

// Where another fighter stood when his last tick ended. The original knows no place between two ticks: somebody who is just
// being pulled to his partner would seem to be halfway, and the pair would turn to a wrong side. qfalse: another clock.
static qboolean Place_AtTick( const rotsFighter_t *fighter, int64_t tick, rotsTrail_t *out )
{
	const int64_t		now = fighter->fight.sim.tick, last = ( now < tick ? now : tick ) - 1;
	const rotsTick_t	*ticks = fighter->fight.ticks, *ended = &ticks[(uint64_t)last % ROTS_KEPT_TICKS];

	if ( now > tick + SAME_CLOCK || now < tick - SAME_CLOCK || ended->tick != last )
	{
		return qfalse;
	}
	VectorCopy( ended->origin, out->origin );
	out->yaw = now > tick ? ticks[(uint64_t)tick % ROTS_KEPT_TICKS].yaw : fighter->fight.sim.yaw;
	return qtrue;
}

static qboolean Env_Other( void *user, int entity, rotsOther_t *out )
{
	const rotsWorld_t	*world = (const rotsWorld_t *)user;
	const rotsFighter_t	*asks = fighters[world->entity];
	const gentity_t		*ent;
	const rotsFighter_t	*fighter;
	rotsTrail_t			place;

	if ( entity < 0 || entity >= ENTITYNUM_WORLD || !G_IsBody( &g_entities[entity] ) )
	{
		return qfalse;
	}
	ent = &g_entities[entity];
	fighter = Fighter( ent );
	// himself and the partner of a paired move: where they are now
	if ( ( g_entities[world->entity].r.svFlags & SVF_BOT ) || entity == world->entity || ( asks && asks->fight.sim.partner == entity )
		|| !Trail_At( entity, Com_Clampi( level.time - TRAIL_MSEC, level.time, world->time ), &place ) )
	{
		VectorCopy( ent->client->ps.origin, place.origin );
		place.origin[2] += ent->r.mins[2];
		VectorCopy( ent->client->ps.velocity, place.velocity );
		place.yaw = ent->s.apos.trBase[YAW];
		if ( fighter && entity != world->entity )
		{
			Place_AtTick( fighter, BG_RotsTickAt( world->time ), &place );
		}
	}
	memset( out, 0, sizeof( *out ) );
	out->entity = entity;
	VectorCopy( place.origin, out->origin );
	VectorCopy( place.velocity, out->velocity );
	out->yaw = place.yaw;
	out->radius = ent->r.maxs[0];
	out->height = ent->r.maxs[2] - ent->r.mins[2];
	out->alive = ent->health > 0;
	out->airborne = ent->client->ps.groundEntityNum == ENTITYNUM_NONE;
	out->enemy = G_RotsMayHurt( &g_entities[world->entity], ent );
	if ( fighter )
	{
		const float	size = BG_RotsSize( rotsData, &fighter->fight.sim );

		out->sim = &fighter->fight.sim;
		out->radius = fighter->fight.sim.bodyRadius * size * ROTS_UNIT;
		out->height = fighter->fight.sim.bodyHeight * size * ROTS_UNIT;
		out->airborne = fighter->fight.sim.airborne;
		if ( entity == world->entity )
		{
			out->yaw = fighter->fight.sim.yaw;		// entityState_t gets it later
		}
	}
	return qtrue;
}

static int Env_Others( void *user, const vec3_t origin, float range, int *entities, int most )
{
	const rotsWorld_t	*world = (const rotsWorld_t *)user;
	float				distances[MAX_CLIENTS];
	int					count = 0, i, k;

	if ( most > MAX_CLIENTS )
	{
		most = MAX_CLIENTS;
	}
	for ( i = 0; i < level.num_entities; i++ )
	{
		rotsOther_t	other;
		float		distance;

		if ( i == world->entity || !G_IsBody( &g_entities[i] ) || !Env_Other( user, i, &other ) )
			continue;
		distance = DistanceSquared( origin, other.origin );
		if ( distance > range * range || ( count == most && distance >= distances[count - 1] ) )
			continue;
		if ( count < most )
			count++;
		for ( k = count - 1; k > 0 && distances[k - 1] > distance; k-- )
		{
			distances[k] = distances[k - 1];
			entities[k] = entities[k - 1];
		}
		distances[k] = distance;
		entities[k] = i;
	}
	return count;
}

static void Env_Print( void *user, const char *text )
{
	trap->Print( S_COLOR_YELLOW "ROTS fighter %d: %s\n", ( (const rotsWorld_t *)user )->entity, text );
}

/*
===============================================================================

A LIFE

===============================================================================
*/

static rotsRulesEnv_t Rules_Env( void );

static void Env_Asked( void *user, int entity )
{
	const rotsRulesEnv_t	rules = Rules_Env();

	(void)user;
	BG_RotsPairOrders( rotsData, &rules, &fighters[entity]->fight );
}

static void World_Trace( trace_t *results, const vec3_t start, const vec3_t mins, const vec3_t maxs, const vec3_t end, int passEntityNum, int contentMask )
{
	trap->Trace( results, start, mins, maxs, end, passEntityNum, contentMask, qfalse, 0, 10 );
}

static rotsFighter_t *Fighter_Make( gentity_t *ent )
{
	rotsFighter_t	*fighter = fighters[ent->s.number];

	if ( !fighter )
	{
		fighter = fighters[ent->s.number] = (rotsFighter_t *)malloc( sizeof( *fighter ) );
	}
	if ( !fighter )
	{
		return NULL;
	}
	memset( fighter, 0, sizeof( *fighter ) );
	BG_RotsClearMover( &fighter->mover );
	fighter->world.trace = World_Trace;
	fighter->world.entity = ent->s.number;
	fighter->world.mask = MASK_PLAYERSOLID;
	fighter->world.top = DEFAULT_MAXS_2;
	fighter->world.time = level.time;
	fighter->env.user = &fighter->world;
	fighter->env.ground = BG_RotsGround;
	fighter->env.blocked = BG_RotsBlocked;
	fighter->env.other = Env_Other;
	fighter->env.others = Env_Others;
	fighter->env.print = Env_Print;
	fighter->env.rules = ROTSX_SERVER;
	fighter->env.asked = Env_Asked;
	fighter->pm.data = rotsData;
	fighter->pm.sim = &fighter->fight.sim;
	fighter->pm.mover = &fighter->mover;
	fighter->pm.ticks = fighter->fight.ticks;
	fighter->pm.env = &fighter->env;
	return fighter;
}

// Only the saber, no armor, and the class's own strength. The Force meter shows percent.
static void Spawn_Equip( gentity_t *ent, const rotsClass_t *cls )
{
	playerState_t	*ps = &ent->client->ps;
	int				i;

	ps->stats[STAT_WEAPONS] = 1 << WP_SABER;
	ps->weapon = WP_SABER;
	ps->weaponstate = WEAPON_READY;
	ps->weaponTime = 0;
	for ( i = 0; i < MAX_WEAPONS; i++ )
	{
		ps->ammo[i] = 0;
	}
	ps->stats[STAT_HOLDABLE_ITEMS] = ps->stats[STAT_HOLDABLE_ITEM] = 0;
	ps->stats[STAT_ARMOR] = 0;
	ps->stats[STAT_MAX_HEALTH] = ent->client->pers.maxHealth = 100;
	ps->fd.forcePowersKnown = ( 1 << FP_PUSH ) | ( 1 << FP_GRIP ) | ( 1 << FP_LIGHTNING ) | ( 1 << FP_SABERTHROW )
		| ( 1 << FP_HEAL ) | ( 1 << FP_SPEED ) | ( 1 << FP_SABER_OFFENSE ) | ( 1 << FP_SABER_DEFENSE );
	ps->fd.forcePowersActive = 0;
	ps->fd.forcePowerMax = 100;
	for ( i = 0; i < NUM_FORCE_POWERS; i++ )
	{
		ps->fd.forcePowerLevel[i] = ( ps->fd.forcePowersKnown & ( 1 << i ) ) ? FORCE_LEVEL_3 : FORCE_LEVEL_0;
	}
	ps->fd.saberAnimLevel = ps->fd.saberAnimLevelBase = ps->fd.saberDrawAnimLevel = SS_MEDIUM;
	ps->fd.forceJumpZStart = 0.0f;
	ps->jetpackFuel = ps->cloakFuel = 0;
}

static void G_RotsWriteHealth( gentity_t *ent, rotsFighter_t *fighter )
{
	const int	health = (int)ceilf( fighter->fight.sim.health * 0.1f );

	ent->health = ent->client->ps.stats[STAT_HEALTH] = fighter->shownHealth = health;
}

static void Ball_Remove( const gentity_t *ent, rotsFighter_t *fighter, int index );

// A life ends: whom he held is free, who held him has empty hands, and nothing he sent out stays behind.
static void Life_End( gentity_t *ent )
{
	rotsFighter_t	*fighter = fighters[ent->s.number];
	int				i;

	if ( !fighter || !fighter->on )
	{
		return;
	}
	if ( rotsData )
	{
		const rotsRulesEnv_t	rules = Rules_Env();

		BG_RotsFightLeave( rotsData, &rules, &fighter->fight );
	}
	for ( i = 0; i < ROTS_MAX_SPAWNED; i++ )
	{
		Ball_Remove( ent, fighter, i );
	}
	fighter->on = qfalse;
	numOn--;
}

// The end of ClientSpawn and of NPC_Begin: from here on the player is a ROTS fighter, or none any more.
// Whoever asked for such a body and got the ordinary one is told why, once for each reason.
static void Explain_StandIn( gentity_t *ent )
{
	static const char *const	reasons[] = {
		"", "they are switched off here (g_rotsCombat)", "the server has no " ROTS_DAT_PATH, "your game has no " ROTS_DAT_PATH "; tools/rots makes it from your copy",
		"your " ROTS_DAT_PATH " is not the same as the server's; both need the same version of tools/rots", "this game mode does not allow them" };
	const int	client = ent->s.number;
	char		userinfo[MAX_INFO_STRING];
	int			reason;

	if ( client >= MAX_CLIENTS || ( ent->r.svFlags & SVF_BOT ) || ent->client->sess.sessionTeam == TEAM_SPECTATOR )
	{
		return;
	}
	trap->GetUserinfo( client, userinfo, sizeof( userinfo ) );
	if ( !BG_RotsBody( Info_ValueForKey( userinfo, "model" ) ) )
	{
		reason = 0;
	}
	else if ( !G_RotsData() )
	{
		reason = g_rotsCombat.integer ? 2 : 1;
	}
	else if ( !ent->client->pers.rotsSupport )
	{
		reason = atoi( Info_ValueForKey( userinfo, "rotsdat" ) ) ? 4 : 3;
	}
	else
	{
		reason = 5;
	}
	if ( reason && reason != standInTold[client] )
	{
		trap->SendServerCommand( client, va( "print \"" S_COLOR_YELLOW "You play this body as an ordinary character, without the moves of Revenge of the Sith: %s.\n\"", reasons[reason] ) );
	}
	standInTold[client] = reason;
}

// How big a body of these fighters is by itself, beside what modelscale.cfg says: Dooku 1.04, Vader 1.1.
float G_RotsModelSize( const char *model )
{
	const rotsBody_t	*body = BG_RotsBody( model );
	const int			cls = body && G_RotsData() ? BG_RotsClassByName( rotsData, body->className ) : -1;

	return cls < 0 ? 1.0f : rotsData->classes[cls].scale;
}

// A player has his size from G_ApplyPlayerModelScale. An NPC gets the same one, unless his .npc file has a "scale".
static void Spawn_Size( gentity_t *ent, rotsFighter_t *fighter )
{
	playerState_t	*ps = &ent->client->ps;

	if ( ent->s.eType == ET_NPC && !ps->iModelScale )
	{
		const char	*model = ent->client->pers.rotsModel;

		ps->iModelScale = (int)( GetModelScale( model ) * G_RotsModelSize( model ) * 100.0f + 0.5f );
		ent->modelScale[0] = ent->modelScale[1] = ent->modelScale[2] = ps->iModelScale / 100.0f;
	}
	fighter->fight.sim.size = (uint16_t)Q_max( ps->iModelScale, 0 );
	ps->standheight = ps->crouchheight = BG_RotsStandHeight( rotsData, &fighter->fight.sim );
}

void G_RotsSpawn( gentity_t *ent )
{
	const rotsBody_t	*body = ent->client->sess.sessionTeam != TEAM_SPECTATOR && !level.intermissiontime ? G_RotsBody( ent ) : NULL;
	rotsFighter_t		*fighter;
	int					cls;

	Trail_Forget( ent->s.number );
	Life_End( ent );
	fighter = body ? Fighter_Make( ent ) : NULL;
	if ( fighter )
	{
		cls = BG_RotsClassByName( rotsData, body->className );
		fighter->body = body;
		fighter->saberShown = qfalse;		// ClientSpawn has made the saber anew
		Spawn_Equip( ent, &rotsData->classes[cls] );
		VectorClear( ent->client->ps.velocity );
		BG_RotsSpawn( rotsData, &fighter->fight.sim, &fighter->env, cls, ent->s.number, ent->client->ps.viewangles[YAW],
			BG_RotsTickAt( level.time - 100 ) );
		Spawn_Size( ent, fighter );
		fighter->fight.sim.ai = ( ent->s.eType == ET_NPC || ( ent->r.svFlags & SVF_BOT ) ) ? 1 : 0;
		fighter->fight.done = fighter->fight.sim.tick;
		BG_RotsFightInit( &fighter->fight );
		memset( fighter->parries, 0, sizeof( fighter->parries ) );
		fighter->on = qtrue;
		if ( !numOn++ )
		{	// what is written there is from the last time somebody fought
			memset( trails, 0, sizeof( trails ) );
		}
		G_RotsWriteHealth( ent, fighter );
	}
	G_RotsSetFlag( ent );
	if ( fighter )
	{
		BG_RotsWriteState( &fighter->pm, &ent->client->ps );
	}
	else
	{
		Explain_StandIn( ent );
	}
}

// Sets the flag that turns the shared code to the ROTS rules, or takes it away together with the private numbers.
static void Saber_Hand( gentity_t *ent );

void G_RotsSetFlag( gentity_t *ent )
{
	playerState_t	*ps = &ent->client->ps;
	const qboolean	plays = (qboolean)( Fighter( ent ) && ent->client->sess.sessionTeam != TEAM_SPECTATOR
		&& !( ps->pm_flags & PMF_FOLLOW ) );
	int				i;

	if ( plays )
	{
		ps->eFlags |= EF_ROTS_COMBAT;
	}
	else if ( ps->eFlags & EF_ROTS_COMBAT )
	{
		ps->eFlags &= ~EF_ROTS_COMBAT;
		for ( i = 0; i < ROTS_WIRE_WORDS; i++ )
		{
			ps->ammo[ROTS_WIRE_FIRST + i] = 0;
		}
		ps->userInt3 = 0;
		ps->activeForcePass = 0;
		ps->rocketTargetTime = ps->rocketLockTime = 0;
		ent->s.pos.trDuration = ent->s.apos.trDuration = ent->s.apos.trTime = 0;
		if ( fighters[ent->s.number] && fighters[ent->s.number]->saberShown )
		{
			fighters[ent->s.number]->saberShown = qfalse;
			Saber_Hand( ent );
		}
	}
}

// A player leaves, or an NPC is taken out of the game (G_FreeEntity).
void G_RotsDisconnect( int clientNum )
{
	Life_End( &g_entities[clientNum] );
	Trail_Forget( clientNum );
	G_RotsKeys( clientNum, "" );
	standInTold[clientNum] = 0;
}

// A player who watches a ROTS fighter without the files for it sees the stand-in, and no numbers that mean nothing to them.
void G_RotsFollow( gentity_t *watcher )
{
	playerState_t	*ps = &watcher->client->ps;
	int				i;

	if ( !( ps->eFlags & EF_ROTS_COMBAT ) || watcher->client->pers.rotsSupport )
	{
		return;
	}
	ps->eFlags &= ~EF_ROTS_COMBAT;
	for ( i = 0; i < ROTS_WIRE_WORDS; i++ )
	{
		ps->ammo[ROTS_WIRE_FIRST + i] = 0;
	}
}

/*
===============================================================================

WHAT THE REST OF THE GAME DOES TO THEM

===============================================================================
*/

// Health that others took or gave.
static void Inbox_Health( gentity_t *ent, rotsFighter_t *fighter )
{
	rotsSim_t	*sim = &fighter->fight.sim;

	if ( ent->health != fighter->shownHealth )
	{
		sim->health = Com_Clamp( 0.0f, sim->healthMax, sim->health + ( ent->health - fighter->shownHealth ) * 10.0f );
		if ( ent->health <= 0 )
		{
			sim->health = 0.0f;
		}
		fighter->shownHealth = ent->health;
		ent->client->ps.stats[STAT_HEALTH] = ent->health;
	}
	sim->dead = ent->health <= 0;
}

/*
==================
G_RotsInbox

The code of Jedi Academy knocks down, chokes, stuns and stops players by writing into their player state, in more than
fifty places. Here it is read and cleared before each movement, so none of it stays in a fighter that no code of Jedi
Academy would ever let go of again.
==================
*/
static void G_RotsInbox( gentity_t *ent, rotsFighter_t *fighter )
{
	playerState_t	*ps = &ent->client->ps;

	Inbox_Health( ent, fighter );
	ps->forceHandExtend = HANDEXTEND_NONE;
	ps->forceHandExtendTime = 0;
	ps->forceDodgeAnim = 0;
	ps->saberBlocking = 0;
	ps->saberLockTime = ps->saberLockFrame = 0;
	ps->saberLockEnemy = ENTITYNUM_NONE;
	ps->saberAttackChainCount = 0;
	ps->electrifyTime = 0;
	ps->legsTimer = ps->torsoTimer = 0;
	ps->stats[STAT_WEAPONS] = 1 << WP_SABER;
	ps->weapon = WP_SABER;
	ps->fd.forcePowersActive = 0;
	ps->m_iVehicleNum = 0;
	ps->emplacedIndex = 0;
	ps->zoomMode = 0;
}

// Directly before Pmove.
void G_RotsBeforeMove( gentity_t *ent, pmove_t *move )
{
	rotsFighter_t	*fighter = Fighter( ent );

	move->rots = NULL;
	G_RotsSetFlag( ent );
	if ( !fighter || !( ent->client->ps.eFlags & EF_ROTS_COMBAT ) )
	{
		return;
	}
	G_RotsInbox( ent, fighter );
	move->rots = &fighter->pm;
}

/*
===============================================================================

THE RULES OF COMBAT

bg_rots_rules.c decides; here is what it asks and what a decision does to the players.

===============================================================================
*/

#define WAIT_TICKS			12		// so long a fight waits for the commands of a slow connection
#define ONE_SWING			300		// msec: the blades of Jedi Academy touch many times in one swing
#define SCRIPT_CUTS			100.0f	// damage: a paired move that takes so much at once does it with the blade

static qboolean		rulesHit;		// G_Damage is called from here: the number is final

void WP_SaberBlockNonRandom( gentity_t *self, vec3_t hitloc, qboolean missileBlock );
void G_ManualBlockReact( gentity_t *attacker, gentity_t *defender, vec3_t hitloc, int dmg );
void G_Knockdown( gentity_t *victim );

static rotsFight_t *Rules_Fighter( void *user, int entity )
{
	rotsFighter_t	*fighter = entity >= 0 && entity < MAX_GENTITIES && g_entities[entity].inuse && g_entities[entity].client
		? Fighter( &g_entities[entity] ) : NULL;

	return fighter ? &fighter->fight : NULL;
}

static const rotsEnv_t *Rules_Asks( void *user, int entity )
{
	return Rules_Fighter( user, entity ) ? &fighters[entity]->env : NULL;
}

static qboolean Rules_MayHurt( void *user, int attacker, int victim )
{
	const gentity_t	*target = &g_entities[victim];

	return (qboolean)( target->inuse && target->health > 0 && G_RotsMayHurt( &g_entities[attacker], target ) );
}

static int Hit_Means( const rotsHit_t *hit )
{
	return hit->damageType == 2 && !g_entities[hit->victim].client->ps.duelInProgress
		? MOD_FORCE_DARK : MOD_SABER;		// kicks too: a saber duel takes nothing else
}

// Jedi Academy's own sparks, flashes and sounds.
static void Hit_Show( const rotsHit_t *hit, const gentity_t *attacker, gentity_t *target )
{
	const rotsFighter_t	*fighter = Fighter( target );
	gentity_t			*te;
	vec3_t				point;

	VectorCopy( hit->point, point );
	if ( hit->blocked )
	{
		te = G_TempEntity( point, EV_SABER_BLOCK );
		VectorCopy( point, te->s.origin );
		te->s.eventParm = 1;
		te->s.otherEntityNum = target->s.number;
		te->s.otherEntityNum2 = attacker->s.number;
		return;
	}
	if ( hit->damage <= 0.0f || hit->damageType == 2 )
	{
		return;
	}
	if ( hit->damageType == 0 && hit->row != ROTS_NONE )		// a fist or a foot; what a script takes has its own sounds
	{
		G_Sound( target, CHAN_AUTO, G_SoundIndex( va( "sound/weapons/melee/punch%d.mp3", Q_irand( 1, 4 ) ) ) );
		return;
	}
	if ( hit->damageType == 0 && hit->damage < SCRIPT_CUTS )
	{
		return;
	}
	te = G_TempEntity( point, EV_SABER_HIT );
	VectorCopy( point, te->s.origin );
	VectorSubtract( attacker->r.currentOrigin, target->r.currentOrigin, te->s.angles );
	if ( VectorNormalize( te->s.angles ) <= 0.0f )
	{
		te->s.angles[1] = 1.0f;
	}
	te->s.otherEntityNum = target->s.number;
	te->s.otherEntityNum2 = attacker->s.number;
	if ( fighter && !Q_stricmp( ROTS_STRING( rotsData, rotsData->classes[fighter->fight.sim.cls].name ), "Grievous" ) )
	{
		te->s.eventParm = 0;		// sparks: he does not bleed
	}
	else
	{
		te->s.eventParm = hit->damage < 50.0f ? 3 : hit->damage < 200.0f ? 2 : 1;
	}
}

// The exact strength is in the fighter; G_Damage gets the whole points of Jedi Academy, for score, death and messages.
static void Take_Hit( const rotsHit_t *hit )
{
	gentity_t		*target = &g_entities[hit->victim];
	gentity_t		*attacker = hit->attacker >= 0 && hit->attacker < MAX_GENTITIES && g_entities[hit->attacker].inuse
		? &g_entities[hit->attacker] : target;
	rotsFighter_t	*fighter = Fighter( target );
	rotsSim_t		*sim;
	vec3_t			point;
	float			before;
	int				take, health;

	if ( !fighter || target->health <= 0 )
	{
		return;
	}
	Hit_Show( hit, attacker, target );
	if ( hit->damage <= 0.0f || ( target->flags & FL_GODMODE ) )
	{
		return;
	}
	sim = &fighter->fight.sim;
	Inbox_Health( target, fighter );
	before = sim->health;
	health = target->health;
	sim->health = Q_max( 0.0f, sim->health - hit->damage );
	take = fighter->shownHealth - (int)ceilf( sim->health * 0.1f );
	if ( take > 0 )
	{
		VectorCopy( hit->point, point );
		rulesHit = qtrue;
		G_Damage( target, attacker, attacker, NULL, point, take,
			DAMAGE_NO_ARMOR | DAMAGE_NO_KNOCKBACK | DAMAGE_NO_PROTECTION | DAMAGE_NO_SELF_PROTECTION | DAMAGE_NO_HIT_LOC, Hit_Means( hit ) );
		rulesHit = qfalse;
		if ( target->health == health )
		{	// a mode of the game protects him
			sim->health = before;
			return;
		}
	}
	if ( target->health > 0 )
	{
		sim->health = Q_max( sim->health, 1.0f );		// G_Damage has the last word on who dies
		G_RotsWriteHealth( target, fighter );
	}
	else
	{
		sim->health = 0.0f;
		sim->dead = qtrue;
		fighter->shownHealth = target->health;
	}
}

// A push of the Force on somebody of another combat system.
static int64_t		judged;			// the tick whose blows are being decided, 0 = none

static void Rules_Hit( void *user, const rotsHit_t *hit )
{
	const rotsFighter_t	*victim = Fighter( &g_entities[hit->victim] );
	const rotsFighter_t	*attacker = hit->attacker >= 0 && hit->attacker < MAX_GENTITIES ? Fighter( &g_entities[hit->attacker] ) : NULL;

	(void)user;
	Take_Hit( hit );
	if ( G_RotsLogs() && victim )
	{
		G_RotsLogHit( rotsData, hit, judged ? judged : victim->fight.sim.tick - 1, attacker ? &attacker->fight : NULL, &victim->fight,
			victim->fight.sim.health );
	}
}

static void Other_Pushed( gentity_t *attacker, gentity_t *target, int strength, const vec3_t dir )
{
	const float	speed = 250.0f + 150.0f * strength;

	VectorMA( target->client->ps.velocity, speed, dir, target->client->ps.velocity );
	target->client->ps.velocity[2] += 100.0f + 50.0f * strength;
	target->client->ps.otherKiller = attacker->s.number;
	target->client->ps.otherKillerTime = level.time + 5000;
	target->client->ps.otherKillerDebounceTime = level.time + 100;
	G_Knockdown( target );
}

// Fighters of Jedi Academy against these blades. Their parry takes a moment, so it begins when the blade is on its way.
#define BLADE_STEPS		4			// so many places of a blade between two ticks
#define BLADE_NEAR		5.0f		// units between the middles of two blades that touch
#define BLADE_AHEAD		7.0f		// ticks: so early a parry begins
#define BODY_AROUND		20.0f		// units from the middle of the body
#define PARRY_STANDS	400			// msec: so long the parry waits for the blow that it was meant for

static struct {
	int		by;						// attacker
	int		time;					// of the question, 0 = never
	qboolean	parries;
} parry[MAX_GENTITIES];

// The shortest way between two pieces of a line; point is in its middle.
static float Lines_Apart( const vec3_t a, const vec3_t b, const vec3_t c, const vec3_t d, vec3_t point )
{
	vec3_t	u, v, w, onA, onB;
	float	uu, vv, uv, uw, vw, below, s, t;

	VectorSubtract( b, a, u );
	VectorSubtract( d, c, v );
	VectorSubtract( a, c, w );
	uu = Q_max( DotProduct( u, u ), 0.001f );
	vv = Q_max( DotProduct( v, v ), 0.001f );
	uv = DotProduct( u, v );
	uw = DotProduct( u, w );
	vw = DotProduct( v, w );
	below = uu * vv - uv * uv;
	s = below > 0.001f * uu * vv ? Com_Clamp( 0.0f, 1.0f, ( uv * vw - vv * uw ) / below ) : 0.5f;
	t = Com_Clamp( 0.0f, 1.0f, ( uv * s + vw ) / vv );
	s = Com_Clamp( 0.0f, 1.0f, ( uv * t - uw ) / uu );
	VectorMA( a, s, u, onA );
	VectorMA( c, t, v, onB );
	VectorAdd( onA, onB, point );
	VectorScale( point, 0.5f, point );
	return Distance( onA, onB );
}

static void Between( const vec3_t from, const vec3_t to, float part, vec3_t out )		// also beyond the end
{
	int	i;

	for ( i = 0; i < 3; i++ )
	{
		out[i] = from[i] + ( to[i] - from[i] ) * part;
	}
}

static qboolean Has_Blade( const gentity_t *ent )
{
	const playerState_t	*ps = &ent->client->ps;

	return (qboolean)( ent->health > 0 && ps->weapon == WP_SABER && ps->saberEntityNum && !ps->saberInFlight && !BG_SabersOff( (playerState_t *)ps ) );
}

static void Parry_Begins( gentity_t *target, int attacker, const rotsVolume_t *before, const rotsVolume_t *now, int power )
{
	vec3_t	low, high, a, b, point;
	int		i;

	if ( parry[target->s.number].time && parry[target->s.number].by == attacker && level.time >= parry[target->s.number].time
		&& level.time - parry[target->s.number].time < PARRY_STANDS )
	{
		return;
	}
	VectorCopy( target->client->ps.origin, low );
	VectorCopy( low, high );
	low[2] += target->r.mins[2] * 0.6f;
	high[2] += target->r.maxs[2] * 0.8f;
	for ( i = 1; i <= BLADE_STEPS; i++ )
	{
		const float	ahead = 1.0f + BLADE_AHEAD * i / BLADE_STEPS;

		Between( before->a, now->a, ahead, a );
		Between( before->b, now->b, ahead, b );
		if ( Lines_Apart( a, b, low, high, point ) > BODY_AROUND + now->radius )
		{
			continue;
		}
		parry[target->s.number].by = attacker;
		parry[target->s.number].time = level.time;
		parry[target->s.number].parries = (qboolean)( !target->client->ps.userInt3		// the held block answers at the touch
			&& WP_SaberCanBlock( target, point, 0, MOD_SABER, qfalse, Com_Clampi( FORCE_LEVEL_1, FORCE_LEVEL_3, power ) ) );
		if ( parry[target->s.number].parries )
		{
			WP_SaberBlockNonRandom( target, point, qfalse );
		}
		return;
	}
}

static qboolean Rules_Meets( void *user, int attacker, int victim, const rotsVolume_t *before, const rotsVolume_t *now, int power, vec3_t point )
{
	gentity_t	*target = &g_entities[victim];
	int			i, k, step;

	(void)user;
	if ( !target->inuse || !target->client || !Has_Blade( target ) )
	{
		return qfalse;
	}
	for ( i = 0; i < MAX_SABERS; i++ )
	{
		if ( !target->client->saber[i].model[0] || ( i && target->client->ps.saberHolstered ) )
		{
			continue;
		}
		for ( k = 0; k < target->client->saber[i].numBlades; k++ )
		{
			const bladeInfo_t	*blade = &target->client->saber[i].blade[k];

			if ( ( k && target->client->ps.saberHolstered ) )
			{
				continue;
			}
			for ( step = before ? 1 : BLADE_STEPS; step <= BLADE_STEPS; step++ )
			{
				const float	part = (float)step / BLADE_STEPS;
				vec3_t		a, b, base, tip;

				VectorCopy( now->a, a );
				VectorCopy( now->b, b );
				if ( before )
				{
					Between( before->a, now->a, part, a );
					Between( before->b, now->b, part, b );
				}
				VectorCopy( blade->muzzlePoint, base );
				VectorMA( base, blade->lengthMax, blade->muzzleDir, tip );
				if ( Lines_Apart( a, b, base, tip, point ) <= BLADE_NEAR )
				{
					return qtrue;
				}
			}
		}
	}
	if ( before )
	{
		Parry_Begins( target, attacker, before, now, power );
	}
	return qfalse;
}

// Two blades have met: sparks, and his own swing goes back as after any clash.
static void Blades_Clash( const rotsHit_t *hit, const gentity_t *attacker, gentity_t *target )
{
	rotsHit_t	shown = *hit;

	shown.blocked = 1;
	Hit_Show( &shown, attacker, target );
	if ( BG_SaberInAttack( target->client->ps.saberMove ) && !BG_SaberInSpecial( target->client->ps.saberMove ) )
	{
		target->client->ps.saberBlocked = BLOCKED_ATK_BOUNCE;
	}
	else if ( target->client->ps.saberMove == LS_READY )
	{
		WP_SaberBlockNonRandom( target, (float *)hit->point, qfalse );
	}
}

// A player or NPC who fights by other rules: he defends himself by his own. qtrue: he has parried.
static qboolean Hit_Other( const rotsHit_t *hit )
{
	gentity_t	*attacker = &g_entities[hit->attacker], *target = &g_entities[hit->victim];
	vec3_t		point, dir;
	int			damage;

	if ( !target->inuse || !target->client || target->health <= 0 || !G_RotsMayHurt( attacker, target ) )
	{
		return qfalse;
	}
	VectorCopy( hit->point, point );
	VectorSubtract( target->client->ps.origin, attacker->client->ps.origin, dir );
	dir[2] = 0.0f;
	VectorNormalize( dir );
	if ( hit->damageType == 2 && hit->damage <= 0.0f )
	{
		Other_Pushed( attacker, target, hit->power, dir );
		return qfalse;
	}
	damage = (int)( hit->damage * 0.1f * g_rotsDamageToOthers.value + Q_flrand( 0.0f, 1.0f ) );		// parts of a point by chance
	if ( hit->damageType == 2 )
	{
		if ( damage > 0 )
		{
			G_Damage( target, attacker, attacker, dir, point, damage, DAMAGE_NO_HIT_LOC | DAMAGE_NO_KNOCKBACK, Hit_Means( hit ) );
		}
		return qfalse;
	}
	if ( hit->damageType == 1 && !target->client->ps.userInt3 && ( hit->met || ( parry[hit->victim].parries && parry[hit->victim].by == hit->attacker
		&& Has_Blade( target ) && level.time >= parry[hit->victim].time && level.time - parry[hit->victim].time < PARRY_STANDS ) ) )
	{
		Blades_Clash( hit, attacker, target );
		return qtrue;
	}
	if ( hit->damageType == 1 && WP_SaberCanBlock( target, point, 0, MOD_SABER, qfalse, Com_Clampi( FORCE_LEVEL_1, FORCE_LEVEL_3, hit->power ) ) )
	{
		if ( target->client->ps.userInt3 )
		{	// he holds the Manual Block: it costs him block points
			G_ManualBlockReact( attacker, target, point, damage );
			attacker->client->ps.saberBlocked = BLOCKED_NONE;
		}
		else
		{
			Blades_Clash( hit, attacker, target );
		}
		return qtrue;
	}
	if ( hit->met )
	{	// the held block was open to this one, but the blades have met
		Blades_Clash( hit, attacker, target );
		return qtrue;
	}
	if ( damage > 0 )
	{
		Hit_Show( hit, attacker, target );
		G_Damage( target, attacker, attacker, dir, point, damage, DAMAGE_NO_HIT_LOC, MOD_SABER );
	}
	if ( hit->power >= 4 && target->health > 0 )
	{
		G_Knockdown( target );
	}
	return qfalse;
}

static qboolean Rules_HitOther( void *user, const rotsHit_t *hit )
{
	const rotsFighter_t	*attacker = Fighter( &g_entities[hit->attacker] );
	const qboolean		parried = Hit_Other( hit );

	(void)user;
	if ( G_RotsLogs() && attacker )
	{	// the victim's health is Jedi Academy's here
		rotsHit_t	shown = *hit;

		shown.blocked = parried;
		G_RotsLogHit( rotsData, &shown, judged ? judged : attacker->fight.sim.tick - 1, &attacker->fight, NULL, g_entities[hit->victim].health );
	}
	return parried;
}

// The wave of a push, as Jedi Academy draws it.
static void Rules_Pushes( void *user, int entity )
{
	playerState_t	*ps = &g_entities[entity].client->ps;

	ps->powerups[PW_DISINT_4] = level.time + 1100;
	ps->powerups[PW_PULL] = 0;
}

#define BALL_NAME	"rots_ball"

static void Ball_Remove( const gentity_t *ent, rotsFighter_t *fighter, int index )
{
	gentity_t	*ball = &g_entities[fighter->balls[index]];

	if ( fighter->balls[index] && ball->inuse && ball->r.ownerNum == ent->s.number && ball->classname && !strcmp( ball->classname, BALL_NAME ) )
	{
		G_FreeEntity( ball );
	}
	fighter->balls[index] = 0;
}

// Only to be seen: the rules move the blast and find out whom it hits.
static void Ball_Show( gentity_t *ent, rotsFighter_t *fighter, int index, const rotsObject_t *object )
{
	const rotsSpawned_t	*spawned = &fighter->fight.spawned[index];
	gentity_t			*ball = G_Spawn( qtrue );

	ball->classname = BALL_NAME;
	ball->s.eType = ET_MISSILE;
	ball->s.weapon = object->type == 14 || object->type == 15 ? WP_BLASTER : WP_DEMP2;
	ball->r.svFlags = SVF_USE_CURRENT_ORIGIN;
	ball->r.ownerNum = ent->s.number;
	ball->s.pos.trType = TR_LINEAR;
	ball->s.pos.trTime = level.time;
	VectorCopy( spawned->origin, ball->s.pos.trBase );
	VectorCopy( spawned->origin, ball->r.currentOrigin );
	VectorScale( spawned->direction, object->speed * ROTS_UNIT, ball->s.pos.trDelta );
	ball->think = G_FreeEntity;
	ball->nextthink = level.time + (int)( object->seconds * 1000.0f ) + 100;
	trap->LinkEntity( (sharedEntity_t *)ball );
	fighter->balls[index] = ball->s.number;
	if ( ball->s.weapon == WP_BLASTER )
	{
		G_Sound( ent, CHAN_AUTO, G_SoundIndex( object->type == 15 ? "sound/weapons/disruptor/fire.wav" : "sound/weapons/blaster/fire.wav" ) );
	}
}

// Shock waves and blasts with effects that Jedi Academy has.
static void Rules_Spawned( void *user, int entity, int index, const rotsObject_t *object )
{
	gentity_t			*ent = &g_entities[entity];
	rotsFighter_t		*fighter = Fighter( ent );
	const rotsSpawned_t	*spawned = &fighter->fight.spawned[index];
	vec3_t				origin, up = { -90.0f, 0.0f, 0.0f };

	Ball_Remove( ent, fighter, index );
	if ( !spawned->since )
	{
		return;
	}
	VectorCopy( spawned->origin, origin );
	if ( spawned->burst )
	{
		G_PlayEffectID( G_EffectIndex( "demp2/altDetonate" ), origin, up );
	}
	else if ( object->kind == ROTSO_FLIES && object->endRadius <= object->radius )
	{
		Ball_Show( ent, fighter, index, object );
	}
	else if ( object->type == 32 )		// a sweep all round: the feet are just off the ground
	{
		trace_t	trace;
		vec3_t	below;

		VectorCopy( ent->client->ps.origin, below );
		below[2] += ent->r.mins[2] - 64.0f;
		trap->Trace( &trace, ent->client->ps.origin, NULL, NULL, below, entity, MASK_SOLID, qfalse, 0, 0 );
		if ( trace.fraction < 1.0f && !trace.startsolid )
		{
			G_PlayEffectID( G_EffectIndex( "env/impact_dust" ), trace.endpos, up );
		}
	}
	else if ( object->type == 30 || object->type == 37 )		// a slam from the air
	{
		VectorCopy( ent->client->ps.origin, origin );
		origin[2] += ent->r.mins[2];
		G_PlayEffect( EFFECT_LANDING_GRAVEL, origin, up );
		G_ScreenShake( origin, NULL, 3.0f, 300, qfalse );
	}
	else if ( object->type == 29 || object->type >= 33 )
	{
		Rules_Pushes( user, entity );
	}
}

static rotsRulesEnv_t Rules_Env( void )
{
	rotsRulesEnv_t	rules;

	memset( &rules, 0, sizeof( rules ) );
	rules.env.rules = ROTSX_SERVER | ( g_rotsRating.integer ? ROTSX_RATING : 0 );
	rules.asks = Rules_Asks;
	rules.fighter = Rules_Fighter;
	rules.mayHurt = Rules_MayHurt;
	rules.hit = Rules_Hit;
	rules.hitOther = Rules_HitOther;
	rules.meets = Rules_Meets;
	rules.pushes = Rules_Pushes;
	rules.spawned = Rules_Spawned;
	return rules;
}

// A blow, shot or blast of another combat system reaches a fighter. One reaction for each swing. qtrue = blocked.
static qboolean Struck( gentity_t *target, int attacker, const vec3_t from, int power, float damage, qboolean blockable )
{
	const rotsRulesEnv_t	rules = Rules_Env();
	rotsFighter_t			*fighter = Fighter( target );
	int						oldest = 0, i;

	for ( i = 0; i < STRUCK_KEPT; i++ )
	{
		if ( fighter->struck[i].time && fighter->struck[i].by == attacker && fighter->struck[i].blockable == blockable
			&& level.time >= fighter->struck[i].time && level.time - fighter->struck[i].time <= ONE_SWING )
		{
			return fighter->struck[i].blocked;
		}
		if ( fighter->struck[i].time < fighter->struck[oldest].time )
		{
			oldest = i;
		}
	}
	fighter->struck[oldest].by = attacker;
	fighter->struck[oldest].time = level.time;
	fighter->struck[oldest].blockable = blockable;
	fighter->struck[oldest].blocked = BG_RotsStruck( rotsData, &rules, &fighter->fight, attacker, from, power, damage * 10.0f, blockable );
	return fighter->struck[oldest].blocked;
}

// A held saber can cross the same defender many times in one server frame.
// A successful guard can also lower the block flag while its reaction plays.
// Remember that decision only for the blade and animation that earned it.
qboolean G_RotsSaberBlock( gentity_t *self, gentity_t *attacker, vec3_t point, int strength, int damage )
{
	rotsFighter_t		*fighter = Fighter( self );
	const playerState_t	*ps = &attacker->client->ps;
	int					oldest = 0, i;

	if ( !fighter || !BG_IsRots( &self->client->ps ) )
	{
		return qfalse;
	}
	for ( i = 0; i < STRUCK_KEPT; i++ )
	{
		const rotsParry_t	*p = &fighter->parries[i];

		if ( p->time && p->by == attacker->s.number && level.time >= p->time && level.time - p->time <= ONE_SWING
			&& p->move == ps->saberMove && p->anim == ps->torsoAnim && p->flip == ps->torsoFlip && ps->torsoTimer <= p->timer )
		{
			return qtrue;
		}
		if ( p->time < fighter->parries[oldest].time )
		{
			oldest = i;
		}
	}
	// As for a native primary swing, use the attacker's position to decide
	// the side. The trace end can already be in front of a victim hit in
	// the back. Keep the actual contact point for effects.
	if ( !BG_RotsCanParry( &fighter->fight, ps->origin ) )
	{
		return qfalse;
	}
	if ( strength <= 0 )
	{	// No reaction to a resting blade.
		return qtrue;
	}
	{
		const rotsRulesEnv_t	rules = Rules_Env();
		rotsParry_t				*p = &fighter->parries[oldest];

		if ( !BG_RotsStruck( rotsData, &rules, &fighter->fight, attacker->s.number, ps->origin,
			Com_Clampi( 1, 3, strength ), 0.0f, qtrue ) )
		{
			return qfalse;
		}
		p->time = level.time;
		p->by = attacker->s.number;
		p->move = ps->saberMove;
		p->anim = ps->torsoAnim;
		p->timer = ps->torsoTimer;
		p->flip = ps->torsoFlip;
	}
	G_ManualBlockReact( attacker, self, point, damage );
	return qtrue;
}

/*
==================
G_RotsBlocks

First line of WP_SaberCanBlock and its twin for JK2 1.02. -1: no such fighter, the caller goes on; else whether the
guard of the original stops the blow: held block, blows from the front, left and right.
==================
*/
int G_RotsBlocks( gentity_t *self, const vec3_t point, qboolean projectile, int means, int attackStrength )
{
	rotsFighter_t		*fighter = self && self->client ? Fighter( self ) : NULL;

	if ( !fighter || !( self->client->ps.eFlags & EF_ROTS_COMBAT ) )
	{
		return -1;
	}
	if ( projectile )
	{	// a flying shot has asked already (G_RotsShotTouches); one that needs no time to fly asks both questions now
		const rotsRulesEnv_t	rules = Rules_Env();
		vec3_t					direction;
		rotsShot_t				mode;

		if ( !means )
		{
			return 0;
		}
		VectorSubtract( self->client->ps.origin, point, direction );
		mode = BG_RotsShot( rotsData, &rules, &fighter->fight, qfalse, ROTSSHOT_HITS, direction );
		return BG_RotsShot( rotsData, &rules, &fighter->fight, qtrue, mode, direction ) != ROTSSHOT_HITS;
	}
	if ( !BG_RotsCanParry( &fighter->fight, point ) )
	{
		return 0;
	}
	if ( attackStrength <= 0 )
	{	// a blade that only touches is stopped, but starts no parry
		return 1;
	}
	return Struck( self, ENTITYNUM_NONE, point, Com_Clampi( 1, 3, attackStrength ), 0.0f, qtrue );
}

static qboolean Is_Bolt( int means )
{
	return (qboolean)( means == MOD_BRYAR_PISTOL || means == MOD_BRYAR_PISTOL_ALT || means == MOD_BLASTER || means == MOD_BOWCASTER
		|| means == MOD_REPEATER || means == MOD_FLECHETTE );
}

// A blade that rests against somebody or comes back from its swing takes some health in the systems of Jedi Academy and
// Jedi Knight 2. Many times a second: with a reaction for each touch the fighter could not move any more.
static qboolean Only_Touches( const gentity_t *attacker, int means )
{
	const playerState_t	*ps = &attacker->client->ps;

	if ( means != MOD_SABER || ps->saberInFlight )
	{
		return qfalse;
	}
	return g_jk2_102sabersystem.integer ? (qboolean)!BG_SaberInAttack_JK2( ps->saberMove )
		: (qboolean)( !BG_SaberInAttack( ps->saberMove ) && !BG_SaberInSpecial( ps->saberMove ) );
}

/*
==================
G_RotsTakes

G_Damage asks this just before it takes points from a fighter. The blow is scaled to the longer life of these fighters
and starts the reaction of the original.
==================
*/
int G_RotsTakes( gentity_t *target, const gentity_t *attacker, int take, int means )
{
	rotsFighter_t	*fighter = target->client ? Fighter( target ) : NULL;
	float			scaled;
	int				power;

	if ( rulesHit || !fighter || !attacker || !attacker->client || attacker == target )
	{
		return take;
	}
	scaled = take * g_rotsDamageFromOthers.value;
	power = take >= 80 ? 4 : take >= 45 ? 3 : take >= 20 ? 2 : 1;
	if ( means != MOD_FORCE_DARK && !Only_Touches( attacker, means ) && Struck( target, attacker->s.number, attacker->client->ps.origin, power, scaled, Is_Bolt( means ) ) )
	{	// a bolt that comes through a held block does nothing in the original
		return 0;
	}
	return (int)ceilf( scaled );
}

/*
===============================================================================

SHOTS

A shot tells the first fighter it is going to meet that it comes, a tenth of a second ahead and once in its life. The
fighter's scripts answer whether and how the blade turns it (BG_RotsShot), and it flies on along the paths of the original.
===============================================================================
*/

// gentity_t.rotsShot
#define SHOT_ASKED				1
#define SHOT_MODE( word )		( (rotsShot_t)( ( word ) >> 1 & 7 ) )
#define SHOT_BY( word )			( ( word ) >> 4 )			// who has answered
#define SHOT_WORD( mode, by )	( SHOT_ASKED | ( mode ) << 1 | ( by ) << 4 )

typedef enum {
	SHOT_BOLT,
	SHOT_HEAVY,					// only the super deflection turns it
	SHOT_NONE					// not fired by a gun, or it lies and waits
} shotKind_t;

static shotKind_t Shot_Kind( const gentity_t *shot )
{
	if ( shot->methodOfDeath == MOD_UNKNOWN )
	{	// a grappling hook, or only something to look at
		return SHOT_NONE;
	}
	switch ( shot->s.weapon )
	{
	case WP_SABER:
	case WP_THERMAL:
	case WP_TRIP_MINE:
	case WP_DET_PACK:
	case WP_STUN_BATON:
	case WP_MELEE:
	case G2_MODEL_PART:
		return SHOT_NONE;
	case WP_ROCKET_LAUNCHER:
	case WP_DEMP2:
	case WP_CONCUSSION:
		return SHOT_HEAVY;
	default:
		break;
	}
	switch ( shot->methodOfDeath )
	{
	case MOD_STUN_BATON:
	case MOD_FLECHETTE_ALT_SPLASH:
	case MOD_VEHICLE:
	case MOD_TURBLAST:
		return SHOT_NONE;
	case MOD_REPEATER_ALT:
		return SHOT_HEAVY;
	default:
		return SHOT_BOLT;
	}
}

// Before every step of a missile.
void G_RotsShotFlies( gentity_t *shot )
{
	vec3_t	way;
	int		i;

	if ( !numFighting || ( shot->rotsShot & SHOT_ASKED ) || Shot_Kind( shot ) == SHOT_NONE )
	{
		return;
	}
	BG_EvaluateTrajectoryDelta( &shot->s.pos, level.time, way );
	VectorScale( way, ROTS_SHOT_AHEAD, way );
	for ( i = 0; i < numFighting; i++ )
	{
		gentity_t		*target = &g_entities[fighting[i]];
		rotsFighter_t	*fighter = target->inuse && target->client ? Fighter( target ) : NULL;
		const gentity_t	*owner = &g_entities[shot->r.ownerNum];
		vec3_t			floor;

		if ( !fighter || target->s.number == shot->r.ownerNum || !( target->client->ps.eFlags & EF_ROTS_COMBAT )
			|| ( target->client->ps.duelInProgress && target->client->ps.duelIndex != shot->r.ownerNum )
			|| ( owner->client && owner->client->ps.duelInProgress && owner->client->ps.duelIndex != target->s.number ) )
		{
			continue;
		}
		VectorCopy( target->client->ps.origin, floor );
		floor[2] += target->r.mins[2];
		if ( BG_RotsShotMeets( rotsData, &fighter->fight.sim, floor, shot->r.currentOrigin, way ) )
		{
			const rotsRulesEnv_t	rules = Rules_Env();

			shot->rotsShot = SHOT_WORD( BG_RotsShot( rotsData, &rules, &fighter->fight, qfalse, ROTSSHOT_HITS, way ), target->s.number );
			return;
		}
	}
}

static void Shot_Turn( gentity_t *self, gentity_t *shot, rotsShot_t mode )
{
	const gentity_t	*shooter = &g_entities[shot->r.ownerNum];
	const qboolean	tall = (qboolean)( shooter->client != NULL );
	const float		random[4] = { flrand( 0.0f, 1.0f ), flrand( 0.0f, 1.0f ), flrand( 0.0f, 1.0f ), flrand( 0.0f, 1.0f ) };
	float			speed = VectorLength( shot->s.pos.trDelta );
	vec3_t			from, direction;

	VectorCopy( tall ? shooter->client->ps.origin : shooter->r.currentOrigin, from );
	from[2] += tall ? shooter->r.mins[2] : 0.0f;
	speed *= BG_RotsShotPath( &Fighter( self )->fight.sim, mode, shot->r.currentOrigin,
		shooter->inuse && shot->r.ownerNum < ENTITYNUM_WORLD ? from : NULL, tall, random, direction );
	VectorScale( direction, speed, shot->s.pos.trDelta );
	VectorCopy( shot->r.currentOrigin, shot->s.pos.trBase );
	shot->s.pos.trTime = level.time;
	vectoangles( direction, shot->s.angles );
	shot->r.ownerNum = self->s.number;
	if ( shot->s.weapon == WP_ROCKET_LAUNCHER )
	{	// it no longer follows anybody, but it still goes off some day
		shot->think = G_ExplodeMissile;
		shot->nextthink = level.time + 10000;
	}
	else if ( mode == ROTSSHOT_SUPER && Shot_Kind( shot ) == SHOT_BOLT )
	{	// the original gives it a row of its own with twice the damage of a laser bolt
		shot->damage *= 2;
	}
}

// A missile touches somebody. qtrue: it was turned and flies on.
qboolean G_RotsShotTouches( gentity_t *target, gentity_t *shot, const vec3_t normal )
{
	rotsFighter_t	*fighter = target->client && target->takedamage ? Fighter( target ) : NULL;
	const int		word = shot->rotsShot;
	rotsRulesEnv_t	rules;
	rotsShot_t		mode;
	gentity_t		*te;

	if ( !fighter )
	{
		return qfalse;
	}
	rules = Rules_Env();
	mode = ROTSSHOT_HITS;
	if ( ( word & SHOT_ASKED ) && SHOT_BY( word ) == target->s.number && SHOT_MODE( word ) != ROTSSHOT_HITS )
	{
		mode = BG_RotsShot( rotsData, &rules, &fighter->fight, qtrue, SHOT_MODE( word ), shot->s.pos.trDelta );
	}
	if ( G_RotsLogs() )
	{
		static const char	*const	answers[] = { "hits", "turned aside", "back", "perfect", "super" };

		G_RotsLogShot( mode < (int)ARRAY_LEN( answers ) ? answers[mode] : "?", shot->r.ownerNum, target->s.number, fighter->fight.sim.tick,
			BG_RotsSequenceName( rotsData, fighter->fight.sim.cls, fighter->fight.sim.slot ), shot->r.currentOrigin );
	}
	if ( mode == ROTSSHOT_HITS || ( mode != ROTSSHOT_SUPER && Shot_Kind( shot ) == SHOT_HEAVY ) )
	{
		return qfalse;
	}
	Shot_Turn( target, shot, mode );

	te = G_TempEntity( shot->r.currentOrigin, EV_SABER_BLOCK );
	VectorCopy( shot->r.currentOrigin, te->s.origin );
	VectorCopy( normal, te->s.angles );
	te->s.eventParm = mode >= ROTSSHOT_PERFECT;			// the flash of a blocked saber
	te->s.weapon = te->s.legsAnim = 0;
	te->s.otherEntityNum2 = target->s.number;
	target->client->ps.saberEventFlags |= SEF_DEFLECTED;
	return qtrue;
}

/*
==================
Rules_Run

Takes the ticks one after the other as soon as all fighters have reached them, so that the faster connection does not
win every exchange. Nobody waits longer than WAIT_TICKS; who comes later is judged against where the others were then.
==================
*/
static void Rules_Run( void )
{
	const rotsRulesEnv_t	rules = Rules_Env();
	const int64_t			now = BG_RotsTickAt( level.time );
	int						all[MAX_GENTITIES];
	int						count = 0, i;
	int64_t					tick = now + ROTS_KEPT_TICKS;

	for ( i = 0; i < level.num_entities; i++ )
	{
		rotsFight_t	*fight = Rules_Fighter( NULL, i );

		if ( fight )
		{
			all[count] = fighting[count] = i;
			count++;
			fight->done = Q_max( fight->done, now - ROTS_KEPT_TICKS );
			tick = Q_min( tick, fight->done + 1 );
		}
	}
	numFighting = count;
	for ( ; count && tick <= now + ROTS_KEPT_TICKS; tick++ )
	{
		int			ready[MAX_GENTITIES];
		int			numReady = 0;
		qboolean	waiting = qfalse;

		for ( i = 0; i < count; i++ )
		{	// in turns: at a draw nobody is always the first
			const int			entity = all[tick & 1 ? i : count - 1 - i];
			const rotsFight_t	*fight = &fighters[entity]->fight;

			if ( fight->sim.tick <= tick )
			{	// the tick that runs has no end yet; the dead may never get there
				waiting = (qboolean)( waiting || g_entities[entity].health > 0 );
			}
			else if ( fight->done < tick )
			{
				ready[numReady++] = entity;
			}
		}
		if ( waiting && ( now - tick < WAIT_TICKS || !numReady ) )
		{
			if ( now - tick < WAIT_TICKS )
			{
				return;
			}
			continue;
		}
		judged = tick;
		BG_RotsResolveTick( rotsData, &rules, ready, numReady, tick );
		judged = 0;
		for ( i = 0; i < numReady && G_RotsLogs(); i++ )
		{
			const rotsFight_t	*fight = &fighters[ready[i]]->fight;
			const rotsTick_t	*record = &fight->ticks[tick % ROTS_KEPT_TICKS];

			if ( record->tick == tick )
			{
				G_RotsLogTick( rotsData, fight, record );
			}
		}
	}
}

/*
===============================================================================

EVERY SERVER FRAME

===============================================================================
*/

/*
===============================================================================

THE FORCE, FOR THE EYES

The rules work without pictures. Here their state becomes what the clients of Jedi Academy know already: a thrown saber,
lightning from the left hand, a body under current.
===============================================================================
*/

static gentity_t *Saber_Entity( const gentity_t *ent )
{
	const int	number = ent->client->saberStoredIndex;

	return number > 0 && number < ENTITYNUM_WORLD && g_entities[number].inuse ? &g_entities[number] : NULL;
}

// Back in the hand, or gone with its owner.
static void Saber_Hand( gentity_t *ent )
{
	gentity_t	*saber = Saber_Entity( ent );

	ent->client->ps.saberInFlight = qfalse;
	ent->client->ps.saberEntityState = 0;
	if ( !saber )
	{
		return;
	}
	saber->s.eFlags |= EF_NODRAW;
	saber->r.svFlags |= SVF_NOCLIENT;
	saber->s.modelGhoul2 = 1;
	saber->s.saberInFlight = qfalse;
	saber->s.loopSound = 0;
	saber->s.apos.trType = TR_STATIONARY;
	VectorClear( saber->s.apos.trDelta );
	G_SetOrigin( saber, ent->client->ps.origin );
}

static void Saber_Throw( gentity_t *ent, gentity_t *saber )
{
	ent->client->ps.saberInFlight = qtrue;
	ent->client->ps.saberEntityState = 1;
	ent->client->ps.saberEntityNum = saber->s.number;
	saber->r.svFlags &= ~SVF_NOCLIENT;
	saber->r.contents = saber->clipmask = 0;
	saber->parent = ent;
	saber->s.eType = ET_GENERAL;
	saber->s.eFlags = 0;
	saber->s.solid = 0;
	saber->s.weapon = WP_SABER;
	saber->s.saberInFlight = qtrue;
	saber->s.genericenemyindex = ent->s.number + MAX_GENTITIES;
	WP_SaberAddG2Model( saber, ent->client->saber[0].model, ent->client->saber[0].skin );
	saber->s.modelGhoul2 = 127;
	saber->s.loopSound = G_SoundIndex( "sound/weapons/saber/saberspin.wav" );
	saber->s.loopIsSoundset = qfalse;
	VectorCopy( ent->client->ps.viewangles, saber->s.apos.trBase );
	VectorSet( saber->s.apos.trDelta, 0.0f, 800.0f, 0.0f );
	saber->s.apos.trType = TR_LINEAR;
	saber->s.apos.trTime = level.time;
}

static void Show_Saber( gentity_t *ent, rotsFighter_t *fighter )
{
	const rotsForce_t	*force = &fighter->fight.force;
	const qboolean		flies = (qboolean)( force->saber != ROTSSABER_IN_HAND && ent->health > 0 );
	gentity_t			*saber = Saber_Entity( ent );

	if ( !flies || !saber )
	{
		if ( fighter->saberShown )
		{
			fighter->saberShown = qfalse;
			Saber_Hand( ent );
			if ( ent->health > 0 )
			{
				G_Sound( ent, CHAN_AUTO, G_SoundIndex( "sound/weapons/saber/saber_catch.wav" ) );
			}
		}
		return;
	}
	if ( !fighter->saberShown )
	{
		fighter->saberShown = qtrue;
		Saber_Throw( ent, saber );
	}
	VectorCopy( force->saberOrigin, saber->r.currentOrigin );
	VectorCopy( force->saberOrigin, saber->s.pos.trBase );
	VectorScale( force->saberDirection, BG_RotsSaberSpeed( force ), saber->s.pos.trDelta );
	saber->s.pos.trType = TR_LINEAR;
	saber->s.pos.trTime = level.time - (int)( ( BG_RotsTickAt( level.time ) - fighter->fight.done ) * 1000 / ROTS_TICKS );
	trap->LinkEntity( (sharedEntity_t *)saber );
}

static void Show_Current( int entity )
{
	if ( entity >= 0 && entity < level.num_entities && G_IsBody( &g_entities[entity] ) )
	{
		g_entities[entity].client->ps.electrifyTime = Q_max( g_entities[entity].client->ps.electrifyTime, level.time + 250 );
	}
}

static void Show_Force( gentity_t *ent, rotsFighter_t *fighter )
{
	const rotsForce_t	*force = &fighter->fight.force;
	int					i;

	Show_Saber( ent, fighter );
	ent->client->ps.activeForcePass = force->lightning >= 0 && ent->health > 0 ? FORCE_LEVEL_2 : 0;
	if ( ent->client->ps.activeForcePass )
	{
		Show_Current( force->lightning );
	}
	for ( i = 0; i < force->numStunned; i++ )
	{
		if ( force->stunTicks[i] >= 0 )
		{
			Show_Current( force->stunned[i] );
		}
	}
	if ( fighter->fight.sim.stunned && ent->health > 0 )
	{
		Show_Current( ent->s.number );
	}
}

/*
==================
G_RotsSaberUpdate

Takes the place of WP_SaberPositionUpdate for these fighters: their blades hit in bg_rots_rules.c, not here. The saber
entity stays alive (the clients draw no blade without it) but nothing can touch it. qfalse: not such a fighter.
==================
*/
qboolean G_RotsSaberUpdate( gentity_t *self )
{
	gentity_t	*saber;

	if ( !self || !self->inuse || !self->client || !Fighter( self ) || !( self->client->ps.eFlags & EF_ROTS_COMBAT ) )
	{
		return qfalse;
	}
	// This path exits before WP_SaberPositionUpdate reaches its normal
	// G_UpdateClientAnims call. Other players still hit this body's mesh.
	G_RotsPose( self );
	self->client->lastSaberStorageTime = 0;		// SaberUpdateSelf: never solid
	if ( self->client->saberStoredIndex && self->client->saberStoredIndex != ENTITYNUM_NONE )
	{
		self->client->ps.saberEntityNum = self->client->saberStoredIndex;
	}
	if ( !self->client->ps.saberEntityNum || self->client->ps.saberInFlight )
	{
		return qtrue;
	}
	saber = &g_entities[self->client->ps.saberEntityNum];
	saber->r.contents = saber->clipmask = 0;
	VectorCopy( self->client->ps.origin, saber->r.currentOrigin );
	G_SetOrigin( saber, saber->r.currentOrigin );
	return qtrue;
}

// Poses the server's copy of the body, for the blades and shots of the others. qfalse: not such a fighter.
qboolean G_RotsPose( gentity_t *self )
{
	rotsFighter_t		*fighter = self->client ? Fighter( self ) : NULL;
	const rotsSim_t		*sim;
	const rotsRig_t		*rig;
	const rotsRigClip_t	*clip;
	char				gla[MAX_QPATH] = { 0 };
	float				frame;

	if ( !fighter || !BG_IsRots( &self->client->ps ) || !self->ghoul2 )
	{
		return qfalse;
	}
	sim = &fighter->fight.sim;
	trap->G2API_GetGLAName( self->ghoul2, 0, gla );
	rig = BG_RotsRig( gla );
	clip = rig && sim->clip < rotsData->num[ROTSL_CLIPS]
		? BG_RotsRigClip( rig, ROTS_STRING( rotsData, rotsData->clips[sim->clip].name ) ) : NULL;
	if ( clip )
	{
		// Match BG_RotsSendState. Freezing a one-frame range discards the
		// fractional pose and stepping to sim->frame leads the moving body.
		const int				command = self->client->ps.commandTime;
		const qboolean			local = (qboolean)( !dedicated.integer && self->client->pers.localClient );
		const int				poseTime = BG_RotsHostPoseTime( &fighter->pose, self->ghoul2,
										level.time, command, local, sim->slot, (float)sim->blendLeft );
		const float				part = BG_RotsTickPart( sim, command );
		const rotsPoseStep_t	step = BG_RotsPoseStep( &fighter->pose, self->ghoul2, 0,
										poseTime, sim->slot, (float)sim->blendLeft );

		if ( step.plays )
		{
			frame = BG_RotsRigFrame( rig, clip, BG_RotsShownFrame( rotsData, sim, part ) );
			trap->G2API_SetBoneAnim( self->ghoul2, 0, "model_root", clip->first, clip->first + clip->count,
				BONE_ANIM_OVERRIDE_FREEZE | ( step.msec ? BONE_ANIM_BLEND : 0 ), ROTS_POSE_SPEED, poseTime, frame, step.msec );
		}
		fighter->pose = step.next;
	}
	return qtrue;
}

// The contact resolver keeps this sequence number stable while resolving
// a swing, even if an impact already changed the attacker's visible pose.
int G_RotsSwingNumber( const gentity_t *ent )
{
	const rotsFighter_t *fighter = Fighter( ent );
	return fighter ? fighter->fight.swing : 0;
}

// The way the body faces; the view of these fighters is only their camera.
float G_RotsYaw( const gentity_t *ent )
{
	const rotsFighter_t	*fighter = ent->client ? Fighter( ent ) : NULL;

	if ( fighter && BG_IsRots( &ent->client->ps ) )
	{
		const rotsSim_t *sim = &fighter->fight.sim;
		return BG_RotsShownYaw( sim, BG_RotsTickPart( sim, ent->client->ps.commandTime ) );
	}
	return ent->client ? ent->client->ps.viewangles[YAW] : ent->r.currentAngles[YAW];
}

// Somebody has been put elsewhere: he looks where the new place turns him, lets go of everybody, and his blades cut nothing
// on the way there.
void G_RotsTeleported( gentity_t *ent )
{
	rotsFighter_t	*fighter = Fighter( ent );

	if ( fighter && rotsData )
	{
		const rotsRulesEnv_t	rules = Rules_Env();
		rotsSim_t				*sim = &fighter->fight.sim;

		BG_RotsFightLeave( rotsData, &rules, &fighter->fight );
		memset( fighter->parries, 0, sizeof( fighter->parries ) );
		sim->yaw = sim->yawBefore = sim->stickYaw = sim->wantYaw = ent->client->ps.viewangles[YAW];
		sim->bladesFresh |= sim->bladesOn;
		sim->limbsFresh |= sim->limbsOn;
		Trail_Forget( ent->s.number );
	}
}

// Who strikes gives up the protection he has had since he appeared, as with the weapons of Jedi Academy.
static void Protection_End( gentity_t *ent, const rotsSim_t *sim )
{
	if ( BG_RotsHasFlag( sim, ROTSQ_ATTACK ) || BG_RotsHasFlag( sim, ROTSQ_FORCE_ATTACK ) )
	{
		ent->client->dangerTime = level.time;
		ent->client->ps.eFlags &= ~EF_INVULNERABLE;
		ent->client->invulnerableTimer = 0;
	}
}

// The end of a server frame, after everybody has moved and before the snapshots go out.
void G_RotsEndFrame( void )
{
	int	i;

	if ( !rotsData || !numOn )
	{
		numFighting = 0;
		return;
	}
	for ( i = 0; i < level.num_entities; i++ )
	{
		if ( G_IsBody( &g_entities[i] ) )
		{
			Trail_Store( &g_entities[i] );
		}
		else
		{
			trails[i][level.framenum % TRAIL_FRAMES].time = 0;
		}
	}
	Rules_Run();
	for ( i = 0; i < level.num_entities; i++ )
	{
		rotsFighter_t	*fighter = G_IsBody( &g_entities[i] ) ? Fighter( &g_entities[i] ) : NULL;

		if ( fighter && ( g_entities[i].client->ps.eFlags & EF_ROTS_COMBAT ) )
		{
			Show_Force( &g_entities[i], fighter );
			Protection_End( &g_entities[i], &fighter->fight.sim );
		}
		// what the fighters healed themselves
		if ( fighter && fighter->shownHealth > 0 && g_entities[i].health == fighter->shownHealth && fighter->fight.sim.health > 0.0f )
		{
			G_RotsWriteHealth( &g_entities[i], fighter );
		}
	}
	G_RotsWatchFrame( rotsData );
}

/*
===============================================================================

DIAGNOSTICS

===============================================================================
*/

static void List_Incomplete( const char *name )
{
	const int		cls = name[0] ? BG_RotsClassByName( rotsData, name ) : -1;
	rotsMissing_t	missing;
	int				i;

	if ( name[0] && cls < 0 )
	{
		trap->Print( "There is no class %s.\n", name );
		return;
	}
	for ( i = 0; BG_RotsListIncomplete( rotsData, cls, i, &missing ); i++ )
	{
		trap->Print( "%-16s %-32s needs %s (%X)\n", ROTS_STRING( rotsData, rotsData->classes[missing.cls].name ), missing.name,
			missing.func, (unsigned)missing.address );
	}
	trap->Print( "%d entries cannot be played yet.\n", i );
}

static void List_Fighters( void )
{
	int	i;

	for ( i = 0; i < level.num_entities; i++ )
	{
		const rotsFighter_t	*fighter = g_entities[i].inuse && g_entities[i].client ? Fighter( &g_entities[i] ) : NULL;
		const rotsSim_t		*sim;

		if ( !fighter )
			continue;
		sim = &fighter->fight.sim;
		trap->Print( "%2d %-20s %-12s %-28s frame %5.1f  health %4.0f  Force %4.0f  yaw %4.0f  target %d\n", i,
			g_entities[i].client->pers.netname, ROTS_STRING( rotsData, rotsData->classes[sim->cls].name ),
			ROTS_STRING( rotsData, rotsData->seqs[rotsData->slots[rotsData->classes[sim->cls].firstSlot + sim->slot].seq].name ),
			sim->frame, sim->health, sim->force, sim->yaw, sim->target );
	}
}

// The fighter a command is meant for: a player number, or the type of an NPC. The commands that need one need cheats too.
static rotsFighter_t *Fighter_Named( const char *name )
{
	int	entity = atoi( name ), i;

	if ( !sv_cheats.integer )
	{
		trap->Print( "This needs cheats (devmap).\n" );
		return NULL;
	}
	for ( i = MAX_CLIENTS; i < level.num_entities && !Q_isanumber( name ); i++ )
	{
		if ( g_entities[i].inuse && g_entities[i].client && g_entities[i].health > 0 && g_entities[i].NPC_type
			&& !Q_stricmp( g_entities[i].NPC_type, name ) )
		{
			entity = i;
			break;
		}
	}
	if ( !name[0] || i == level.num_entities || entity < 0 || entity >= MAX_GENTITIES || !fighters[entity] || !fighters[entity]->on
		|| g_entities[entity].health <= 0 )
	{
		trap->Print( "%s is no ROTS fighter.\n", name );
		return NULL;
	}
	return fighters[entity];
}

// Starts a sequence, to look at it.
static void Play_Sequence( rotsFighter_t *fighter, const char *name )
{
	const int		number = BG_RotsNameByText( rotsData, name );
	rotsRulesEnv_t	rules;
	int				slot;

	if ( number < 0 )
	{
		trap->Print( "There is no sequence %s.\n", name );
		return;
	}
	slot = BG_RotsSlotByName( rotsData, fighter->fight.sim.cls, number );
	rules = Rules_Env();
	if ( slot < 0 || !BG_RotsFightStart( rotsData, &rules, &fighter->fight, slot, fighter->fight.sim.target ) )
	{
		trap->Print( "This class cannot play %s.\n", name );
	}
}

// For scenes: the fighter lies on the back, or one more blow ends this life.
void G_RotsBringDown( int entity, qboolean lies )
{
	rotsFighter_t	*fighter = fighters[entity];

	if ( !fighter || !fighter->on )
	{
		return;
	}
	if ( lies )
	{
		Play_Sequence( fighter, "Fall_Land_OnBack" );
	}
	else
	{
		fighter->fight.sim.health = 1.0f;
		G_RotsWriteHealth( &g_entities[entity], fighter );
	}
}

// A new life on the floor at this place, for scenes that shall begin alike.
static void Place_Fighter( int entity, float x, float y, float yaw )
{
	gentity_t	*ent = &g_entities[entity];
	vec3_t		origin, below, angles;
	trace_t		trace;

	VectorSet( origin, x, y, ent->client->ps.origin[2] + 32.0f );
	VectorSet( below, x, y, origin[2] - 1024.0f );
	VectorSet( angles, 0.0f, yaw, 0.0f );
	trap->Trace( &trace, origin, ent->r.mins, ent->r.maxs, below, entity, MASK_PLAYERSOLID, qfalse, 0, 0 );
	if ( trace.startsolid || trace.fraction >= 1.0f )
	{
		trap->Print( "There is no room at %.0f %.0f.\n", x, y );
		return;
	}
	trap->UnlinkEntity( (sharedEntity_t *)ent );
	VectorCopy( trace.endpos, ent->client->ps.origin );
	ent->client->ps.eFlags ^= EF_TELEPORT_BIT;
	SetClientViewAngle( ent, angles );
	// "rots place" creates a fresh fighter, including new script variables,
	// unlike a normal teleport. Tell prediction this is a new life too.
	ent->client->ps.persistant[PERS_SPAWN_COUNT]++;
	G_RotsSpawn( ent );
	BG_PlayerStateToEntityState( &ent->client->ps, &ent->s, qtrue );
	ent->s.eType = entity < MAX_CLIENTS ? ET_PLAYER : ET_NPC;
	VectorCopy( ent->client->ps.origin, ent->r.currentOrigin );
	trap->LinkEntity( (sharedEntity_t *)ent );
}

// Everybody but the players goes away at once, bodies too, and who comes from now on does nothing without keys.
static void Set_Scene( qboolean on )
{
	int	i;

	if ( !sv_cheats.integer )
	{
		trap->Print( "This needs cheats (devmap).\n" );
		return;
	}
	for ( i = MAX_CLIENTS; i < level.num_entities; i++ )
	{
		if ( g_entities[i].inuse && g_entities[i].client && g_entities[i].s.eType == ET_NPC && !g_entities[i].m_pVehicle )
		{
			G_FreeEntity( &g_entities[i] );
		}
	}
	G_RotsStandStill( on );
}

// rots | rots groups | rots incomplete [class] | rots log [name] | rots play <who> <sequence> | rots place <who> <x> <y> <yaw> | rots keys <who> [keys] | rots scene [0]
void Svcmd_Rots_f( void )
{
	char	what[MAX_TOKEN_CHARS], first[MAX_TOKEN_CHARS], second[MAX_TOKEN_CHARS];

	if ( !G_RotsData() )
	{
		trap->Print( "There are no ROTS fighters here: %s.\n", g_rotsCombat.integer ? ROTS_DAT_PATH " is missing" : "g_rotsCombat is 0" );
		return;
	}
	trap->Argv( 1, what, sizeof( what ) );
	trap->Argv( 2, first, sizeof( first ) );
	trap->Argv( 3, second, sizeof( second ) );
	if ( !Q_stricmp( what, "incomplete" ) )
	{
		List_Incomplete( first );
	}
	else if ( !Q_stricmp( what, "play" ) )
	{
		rotsFighter_t	*fighter = Fighter_Named( first );

		if ( fighter )
		{
			Play_Sequence( fighter, second );
		}
	}
	else if ( !Q_stricmp( what, "place" ) )
	{
		const rotsFighter_t	*fighter = Fighter_Named( first );

		if ( fighter )
		{
			char	y[MAX_TOKEN_CHARS], yaw[MAX_TOKEN_CHARS];

			trap->Argv( 4, y, sizeof( y ) );
			trap->Argv( 5, yaw, sizeof( yaw ) );
			Place_Fighter( fighter->fight.sim.entity, atof( second ), atof( y ), atof( yaw ) );
		}
	}
	else if ( !Q_stricmp( what, "keys" ) )
	{
		const rotsFighter_t	*fighter = Fighter_Named( first );

		if ( fighter )
		{
			G_RotsKeys( fighter->fight.sim.entity, ConcatArgs( 3 ) );
		}
	}
	else if ( !Q_stricmp( what, "scene" ) )
	{
		Set_Scene( (qboolean)( !first[0] || atoi( first ) ) );
	}
	else if ( !Q_stricmp( what, "groups" ) )
	{
		G_RotsListGroups();
	}
	else if ( !Q_stricmp( what, "log" ) )
	{
		if ( first[0] )
		{
			G_RotsLogBegin( first );
		}
		else
		{
			G_RotsLogEnd();
		}
	}
	else
	{
		List_Fighters();
	}
}
