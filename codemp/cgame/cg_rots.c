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

// The fighters of "Revenge of the Sith" on the client: the prediction of the own one, and the pose everybody is drawn with.
// How they move and fight is in bg_rots.c and bg_pmove_rots.c, the same code as on the server.

#include "cg_local.h"
#include "ui/menudef.h"
#include "game/bg_rots_body.h"
#include "game/bg_rots_pose.h"
#include "game/bg_pmove_rots.h"
#include "ghoul2/G2.h"
#include "cg_rots_show.h"

#define KEPT				1024	// states of the own fighter, one for each millisecond of command time
#define PAST_FRAMES			64
#define PAST_BODIES			64
#define PAST_STEP			8		// ms between two of them
#define SHOWN_SIMS			16
#define STANDS_STILL		ROTS_POSE_SPEED
#define TWIN_STAYS			2000	// msec
#define TWIN_MODELS			8		// so many parts a body has at most, with hilts and jetpack
#define GLIDE_MSEC			100		// a corrected direction fades in over so long

typedef struct keptState_s {
	int			time;				// command time
	rotsSim_t	sim;
	rotsMover_t	mover;
	vec3_t		origin;		// of the player state
} keptState_t;

typedef struct pastBody_s {
	int			entity;
	vec3_t		origin;				// at the floor
	vec3_t		velocity;
	float		yaw;
} pastBody_t;

static struct {
	int			time;
	int			count;
	pastBody_t	bodies[PAST_BODIES];
} past[PAST_FRAMES];				// where the others were drawn
static int	pastNewest;

static struct {
	rotsData_t	*data;
	qboolean	tried;
	keptState_t	*kept;				// KEPT of them
} files;

static struct {						// the own fighter, while it is predicted
	qboolean	on;
	rotsSim_t	sim;
	rotsMover_t	mover;
	rotsWorld_t	world;
	rotsEnv_t	env;
	rotsPm_t	pm;
	int			spawn;				// number of the life

	int			drawnTime;			// command time and direction of the last picture
	float		drawnYaw;
	float		yawError;
	int			yawErrorTime;
} own;

// What of a fighter goes into a picture.
typedef struct shown_s {
	int		slot;
	float	frame;
	float	blendLeft;				// ticks; the new clip waits at its first frame
	int		blend;					// ticks the whole change takes
} shown_t;

static struct {
	rotsPoseHistory_t	root;
	int		cueSlot;				// whose sounds have been played
	float	cueFrame;				// up to here
	int		cueTime;
	int		pose;					// frame of the skeleton file
	qboolean	layered;			// arms and torso have an animation of their own
	int		layer;					// number of the layer they show, -1 = the same as the legs, -2 = nobody knows
	int		layerEnds;				// of its blending
	const char	*cape;				// bone of his cape, which has an animation of its own; NULL = he wears none
	int		capePose;
} drawn[MAX_GENTITIES];

static struct {						// bodies that are only asked: CG_RotsTwin
	void	*ghoul2;
	void	*of;					// the one that is drawn
	const rotsBody_t	*wears;
	int		serial;
	int		asked;					// time
} twins[MAX_GENTITIES];

static void Twin_Free( int number )
{
	if ( twins[number].ghoul2 )
	{
		trap->G2API_CleanGhoul2Models( &twins[number].ghoul2 );
		twins[number].ghoul2 = NULL;
	}
}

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

static const rotsData_t *Own_File( void )
{
	if ( !files.tried )
	{
		files.tried = qtrue;
		files.data = Data_Read();
		files.kept = files.data ? (keptState_t *)calloc( KEPT, sizeof( keptState_t ) ) : NULL;
		if ( files.data && !files.kept )
		{
			BG_RotsFree( files.data );
			files.data = NULL;
		}
	}
	return files.data;
}

// The data, if it is the server's too. Otherwise its numbers would mean other moves here.
static const rotsData_t *Data( void )
{
	const rotsData_t	*data = BG_RotsRulesOn() ? Own_File() : NULL;

	return data && (int)data->crc == cgs.rotsDataSum ? data : NULL;
}

// For the userinfo: the sum of the own file, 0 = there is none.
int CG_RotsDataSum( void )
{
	const rotsData_t	*data = Own_File();

	return data ? (int)data->crc : 0;
}

// A snapshot can acknowledge a command already predicted in the old
// life. Check a new spawn once, then discard *all* old command times so
// that processing that snapshot twice cannot restore the old input history.
static void Own_ForgetCommands( void )
{
	int	i;

	own.drawnTime = 0;
	own.yawError = 0.0f;
	for ( i = 0; files.kept && i < KEPT; i++ )
	{
		files.kept[i].time = 0;
	}
}

void CG_RotsRestart( void )
{
	int	i;

	own.on = qfalse;
	Own_ForgetCommands();
	memset( past, 0, sizeof( past ) );
	CG_RotsForgetCapes();
	CG_RotsShowRestart();
	for ( i = 0; i < MAX_GENTITIES; i++ )
	{	// the players keep their bodies, and those bodies the animations of their upper halves
		void			*ghoul2 = drawn[i].root.ghoul2 == cg_entities[i].ghoul2 ? drawn[i].root.ghoul2 : NULL;
		const qboolean	layered = (qboolean)( ghoul2 && drawn[i].layered );

		Twin_Free( i );
		memset( &drawn[i], 0, sizeof( drawn[i] ) );
		drawn[i].root.ghoul2 = ghoul2;
		drawn[i].layered = layered;
		drawn[i].layer = -2;
	}
}

void CG_RotsShutdown( void )
{
	CG_RotsArmsShutdown();
	CG_RotsRestart();
	memset( drawn, 0, sizeof( drawn ) );
	BG_RotsFree( files.data );
	free( files.kept );
	memset( &files, 0, sizeof( files ) );
	BG_RotsFreeRigs();
}

/*
===============================================================================

THE OTHERS, AS THE OWN FIGHTER SEES THEM

===============================================================================
*/

// cg_forceModel changes the body that is shown, not the one that says how he fights.
static const rotsBody_t *Body_OfPath( const char *path )
{	// models/players/<name>/model.glm
	return Q_stricmpn( path, "models/players/", 15 ) ? NULL : BG_RotsBody( path + 15 );
}

// An NPC whose skeleton is not installed is shown as the character that his rots.cfg names, like a player.
void CG_RotsNPCModel( char *path, int size )
{
	const rotsBody_t	*body = Body_OfPath( path );

	if ( body && !BG_RotsBody_HasSkeleton( body ) )
	{
		Com_sprintf( path, size, "models/players/%s/model.glm", body->standIn );
	}
}

static const rotsBody_t *Body_Of( const centity_t *cent, qboolean shown )
{
	if ( cent->currentState.eType == ET_NPC )
	{
		const rotsBody_t	*body = Body_OfPath( CG_ConfigString( CS_MODELS + cent->currentState.modelindex ) );

		return ( body && shown && !BG_RotsBody_HasSkeleton( body ) ) ? NULL : body;
	}
	if ( cent->currentState.eType != ET_PLAYER || cent->currentState.number >= MAX_CLIENTS )
	{
		return NULL;
	}
	return BG_RotsBody( shown ? cgs.clientinfo[cent->currentState.number].modelName : cgs.clientinfo[cent->currentState.number].rotsModel );
}

const rotsBody_t *CG_RotsBodyOf( const centity_t *cent )
{
	return Body_Of( cent, qtrue );
}

static int Class_Of( const centity_t *cent )
{
	const rotsData_t	*data = Data();
	const rotsBody_t	*body = data ? Body_Of( cent, qfalse ) : NULL;

	return body ? BG_RotsClassByName( data, body->className ) : -1;
}

qboolean CG_IsRots( const centity_t *cent )
{
	return (qboolean)( ( cent->currentState.eFlags & EF_ROTS_COMBAT ) && Class_Of( cent ) >= 0 );
}

// As much of the state of another fighter as the server sends to everybody.
static const rotsSim_t *Others_Sim( const centity_t *cent, int cls, float yaw )
{
	static rotsSim_t	sims[SHOWN_SIMS];
	static unsigned int	next;
	const rotsData_t	*data = Data();
	rotsSim_t			*sim = &sims[next++ % SHOWN_SIMS];
	const rotsSlot_t	*slot;
	qboolean			critical;
	int					number, blend, blendLeft;
	const float			frame = BG_RotsUnpackObserver( cent->currentState.pos.trDuration, &number, &critical, &blend, &blendLeft );

	slot = BG_RotsSlot( data, cls, number );
	if ( !slot )
	{
		return NULL;
	}
	memset( sim, 0, sizeof( *sim ) );
	sim->entity = (uint16_t)cent->currentState.number;
	sim->cls = (uint8_t)cls;
	sim->size = (uint16_t)cent->currentState.iModelScale;
	sim->slot = (uint16_t)number;
	sim->clip = slot->clip;
	sim->row = slot->row;
	sim->flags[0] = data->seqs[slot->seq].flags[0];
	sim->flags[1] = data->seqs[slot->seq].flags[1];
	sim->critical = (uint8_t)critical;
	sim->dead = ( cent->currentState.eFlags & EF_DEAD ) ? 1 : 0;
	sim->collides = !sim->dead;
	sim->healthMax = data->classes[cls].health;
	sim->health = critical ? 0.0f : sim->healthMax;		// all that is asked is whether he can be finished
	sim->frame = sim->frameBefore = frame;
	sim->blend = (int16_t)blend;
	sim->blendLeft = (int16_t)blendLeft;
	sim->bodyRadius = data->classes[cls].bodyRadius;
	sim->bodyHeight = data->classes[cls].bodyHeight;
	sim->yaw = sim->yawBefore = yaw;
	sim->airborne = cent->currentState.groundEntityNum == ENTITYNUM_NONE;
	sim->target = sim->chosenTarget = sim->partner = -1;
	return sim;
}

static qboolean Is_Body( const centity_t *cent )
{
	return (qboolean)( cent->currentValid && cent->currentState.number != cg.predictedPlayerState.clientNum
		&& ( cent->currentState.eType == ET_PLAYER || cent->currentState.eType == ET_NPC ) );
}

// As G_RotsMayHurt.
static qboolean Is_Enemy( const centity_t *cent )
{
	const playerState_t	*ps = &cg.predictedPlayerState;
	const entityState_t	*s = &cent->currentState;

	if ( ps->duelInProgress || s->bolt1 == 1 )
	{
		return (qboolean)( ps->duelInProgress && ps->duelIndex == s->number );
	}
	if ( s->eFlags & EF_INVULNERABLE )
	{
		return qfalse;
	}
	if ( s->eType == ET_NPC && !( cgs.rotsRules & ROTS_RULE_FRIENDLY_FIRE ) )
	{
		const int	mine = cgs.gametype == GT_SIEGE && ps->persistant[PERS_TEAM] == TEAM_RED ? NPCTEAM_ENEMY : NPCTEAM_PLAYER;

		return (qboolean)( s->teamowner != mine || s->NPC_class == CLASS_VEHICLE );
	}
	return (qboolean)( cgs.gametype < GT_TEAM || s->number >= MAX_CLIENTS || ( cgs.rotsRules & ROTS_RULE_FRIENDLY_FIRE )
		|| cgs.clientinfo[s->number].team != ps->persistant[PERS_TEAM] );
}

static void Ask_Server( void );

// The interpolation origin already includes the display lift after CG_Player.
// Undo it only on drawn native fighters. Snapshot origins have no such lift.
static float Drawn_Floor( const centity_t *cent )
{
	if ( ( cent->currentState.eFlags & EF_ROTS_COMBAT ) && cent->currentState.NPC_class != CLASS_VEHICLE )
	{
		return MINS_Z - BG_RotsModelLift( cent->modelScale[2], MINS_Z );
	}
	return MINS_Z;
}

// At the end of a picture: where everybody was drawn. The server goes back to the same places (Trail_At).
void CG_RotsEndFrame( void )
{
	int	slot, i;

	Ask_Server();
	if ( !own.on || ( past[pastNewest].time <= cg.time && cg.time - past[pastNewest].time < PAST_STEP ) )
	{
		return;
	}
	if ( past[pastNewest].time > cg.time )
	{
		memset( past, 0, sizeof( past ) );
	}
	slot = pastNewest = ( pastNewest + 1 ) % PAST_FRAMES;
	past[slot].time = cg.time;
	past[slot].count = 0;
	for ( i = 0; i < cg.snap->numEntities && past[slot].count < PAST_BODIES; i++ )
	{
		const centity_t	*cent = &cg_entities[cg.snap->entities[i].number];
		pastBody_t		*body = &past[slot].bodies[past[slot].count];

		if ( !Is_Body( cent ) )
			continue;
		body->entity = cent->currentState.number;
		VectorCopy( cent->lerpOrigin, body->origin );
		body->origin[2] += Drawn_Floor( cent );
		VectorCopy( cent->currentState.pos.trDelta, body->velocity );
		body->yaw = cent->lerpAngles[YAW];
		past[slot].count++;
	}
}

static const pastBody_t *Past_Find( int frame, int entity )
{
	int	i;

	for ( i = 0; i < past[frame].count; i++ )
	{
		if ( past[frame].bodies[i].entity == entity )
		{
			return &past[frame].bodies[i];
		}
	}
	return NULL;
}

static qboolean Past_At( int entity, int time, pastBody_t *out )
{
	const pastBody_t	*from, *to = NULL;
	int					i, frame, later = -1;
	float				part;

	for ( i = 0; i < PAST_FRAMES; i++ )
	{
		frame = ( pastNewest + PAST_FRAMES - i ) % PAST_FRAMES;
		if ( !past[frame].time )
			break;
		if ( past[frame].time <= time )
		{
			from = Past_Find( frame, entity );
			to = later >= 0 ? Past_Find( later, entity ) : NULL;
			if ( !from )
				break;
			*out = *from;
			if ( to )
			{
				part = (float)( time - past[frame].time ) / ( past[later].time - past[frame].time );
				VectorSubtract( to->origin, from->origin, out->origin );
				VectorMA( from->origin, part, out->origin, out->origin );
				out->yaw = from->yaw + AngleSubtract( to->yaw, from->yaw ) * part;
			}
			return qtrue;
		}
		later = frame;
	}
	return qfalse;
}

// The own fighter: the rules ask for his place in the same way as for that of the others.
static void Env_Self( int entity, rotsOther_t *out )
{
	const playerState_t	*ps = &cg.predictedPlayerState;
	const float			scale = BG_RotsSize( own.pm.data, &own.sim ) * ROTS_UNIT;

	memset( out, 0, sizeof( *out ) );
	out->entity = entity;
	VectorCopy( ps->origin, out->origin );
	out->origin[2] += MINS_Z;
	VectorCopy( ps->velocity, out->velocity );
	out->yaw = own.sim.yaw;
	out->radius = own.sim.bodyRadius * scale;
	out->height = own.sim.bodyHeight * scale;
	out->alive = ps->stats[STAT_HEALTH] > 0;
	out->airborne = own.sim.airborne;
	out->sim = &own.sim;
}

static qboolean Env_Other( void *user, int entity, rotsOther_t *out )
{
	const rotsWorld_t	*world = (const rotsWorld_t *)user;
	const centity_t		*cent;
	pastBody_t			body;
	int					cls;

	if ( entity == world->entity )
	{
		Env_Self( entity, out );
		return qtrue;
	}
	if ( entity < 0 || entity >= ENTITYNUM_WORLD || !Is_Body( &cg_entities[entity] ) )
	{
		return qfalse;
	}
	cent = &cg_entities[entity];
	if ( !Past_At( entity, world->time, &body ) )
	{
		VectorCopy( cent->currentState.pos.trBase, body.origin );
		body.origin[2] += MINS_Z;
		VectorCopy( cent->currentState.pos.trDelta, body.velocity );
		body.yaw = cent->currentState.apos.trBase[YAW];
	}
	memset( out, 0, sizeof( *out ) );
	out->entity = entity;
	VectorCopy( body.origin, out->origin );
	VectorCopy( body.velocity, out->velocity );
	out->yaw = body.yaw;
	out->radius = ( cent->currentState.solid & 255 ) ? ( cent->currentState.solid & 255 ) : ROTS_BOX;
	out->height = ( ( cent->currentState.solid >> 16 ) & 255 ) - 32 - MINS_Z;
	out->alive = !( cent->currentState.eFlags & EF_DEAD );
	out->airborne = cent->currentState.groundEntityNum == ENTITYNUM_NONE;
	out->enemy = Is_Enemy( cent );
	cls = ( cent->currentState.eFlags & EF_ROTS_COMBAT ) ? Class_Of( cent ) : -1;
	if ( cls >= 0 )
	{
		const rotsClass_t	*c = &Data()->classes[cls];

		const float			size = cent->currentState.iModelScale ? cent->currentState.iModelScale * 0.01f : c->scale;

		out->sim = Others_Sim( cent, cls, body.yaw );
		out->radius = c->bodyRadius * size * ROTS_UNIT;
		out->height = c->bodyHeight * size * ROTS_UNIT;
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
	for ( i = 0; i < cg.snap->numEntities; i++ )
	{
		const int	entity = cg.snap->entities[i].number;
		rotsOther_t	other;
		float		distance;

		if ( entity == world->entity || !Env_Other( user, entity, &other ) )
			continue;
		distance = DistanceSquared( origin, other.origin );
		if ( distance > range * range || ( count == most && ( !most || distance >= distances[count - 1] ) ) )
			continue;
		if ( count < most )
			count++;
		for ( k = count - 1; k > 0 && distances[k - 1] > distance; k-- )
		{
			distances[k] = distances[k - 1];
			entities[k] = entities[k - 1];
		}
		distances[k] = distance;
		entities[k] = entity;
	}
	return count;
}

static void Env_Print( void *user, const char *text )
{
	if ( cg_showMiss.integer )
	{
		trap->Print( S_COLOR_YELLOW "ROTS fighter: %s\n", text );
	}
}

/*
===============================================================================

PREDICTION

===============================================================================
*/

const rotsPm_t *BG_RotsFighter( int entity )
{
	return own.on && entity == cg.predictedPlayerState.clientNum ? &own.pm : NULL;
}

static qboolean Holds_Partner( const playerState_t *ps )
{
	rotsWire_t	wire;

	if ( !( ps->eFlags & EF_ROTS_COMBAT ) )
	{
		return qfalse;
	}
	BG_RotsUnpackWire( &ps->ammo[ROTS_WIRE_FIRST], &wire );
	return (qboolean)( wire.partner >= 0 );
}

// At the start of the prediction. qtrue: the own fighter cannot be predicted. He is in a paired move, where the server
// places both of them, or this game does not know how he moves. Then he is drawn between two snapshots like everybody else.
qboolean CG_RotsBeginPrediction( void )
{
	own.on = qfalse;
	if ( !cg.snap || !BG_IsRots( &cg.snap->ps ) )
	{
		return qfalse;
	}
	if ( !Data() || Class_Of( &cg_entities[cg.snap->ps.clientNum] ) < 0 )
	{
		return qtrue;
	}
	return (qboolean)( Holds_Partner( &cg.snap->ps ) && ( !cg.nextSnap || Holds_Partner( &cg.nextSnap->ps ) ) );
}

static void Own_Prepare( const rotsData_t *data, int mask )
{
	own.world.trace = CG_Trace;
	own.world.entity = cg.predictedPlayerState.clientNum;
	own.world.mask = mask;
	own.world.top = cg.predictedPlayerState.standheight;
	own.world.time = cg.predictedPlayerState.commandTime;
	own.env.user = &own.world;
	own.env.ground = BG_RotsGround;
	own.env.blocked = BG_RotsBlocked;
	own.env.other = Env_Other;
	own.env.others = Env_Others;
	own.env.print = Env_Print;
	own.env.rules = 0;
	own.pm.data = data;
	own.pm.sim = &own.sim;
	own.pm.mover = &own.mover;
	own.pm.ticks = NULL;
	own.pm.env = &own.env;
}

// The newest state of this life that is not later than a command. The commands behind it run again, and a later state
// would count what was pressed in them twice. It may be old: nothing is kept during a paired move, and what is held down
// since then must not count as pressed again.
static const keptState_t *Kept_Until( int time, int cls, int spawn )
{
	const keptState_t	*newest = NULL;
	int					i;

	for ( i = 0; i < KEPT && own.spawn == spawn; i++ )
	{
		const keptState_t	*kept = &files.kept[i];

		if ( kept->time > 0 && kept->time <= time && kept->sim.cls == cls && ( !newest || kept->time > newest->time ) )
		{
			newest = kept;
		}
	}
	return newest;
}

// Nothing here fits the server's state: a new life, a blow, a lost connection.
static void Own_Rebuild( const rotsData_t *data, const playerState_t *ps, int cls )
{
	const int64_t		tick = BG_RotsTickAt( ps->commandTime );
	const int			spawn = ps->persistant[PERS_SPAWN_COUNT];
	const keptState_t	*known = Kept_Until( ps->commandTime, cls, spawn );
	vec3_t				thrown;

	if ( known )
	{
		own.sim = known->sim;
		own.mover = known->mover;
	}
	else
	{
		BG_RotsClearMover( &own.mover );
		memset( &own.sim, 0, sizeof( own.sim ) );
		BG_RotsSpawn( data, &own.sim, &own.env, cls, ps->clientNum, ps->viewangles[YAW], tick );
	}
	own.spawn = spawn;
	VectorCopy( ps->velocity, own.mover.velocity );
	VectorClear( own.mover.push );
	BG_RotsRebuild( data, &own.sim, &own.env, &ps->ammo[ROTS_WIRE_FIRST], tick );
	if ( known && own.sim.airborne && !known->sim.airborne && VectorCompare( own.sim.velocity, known->sim.velocity ) )
	{	// where only a switch differs, the rebuild leaves the velocity alone. But something has thrown him in this very tick
		VectorSubtract( ps->velocity, known->mover.velocity, thrown );
		VectorMA( own.sim.velocity, 1.0f / ROTS_UNIT, thrown, own.sim.velocity );
	}
}

// The movement step takes every difference between ps.velocity and what the last step left there for a push from outside.
// The small ones are only errors of the prediction. A jump pad or an explosion that the server's next step will find has to
// be found here too. kept: what was predicted for this moment, or NULL when it was wrong. If the place is right, the server
// has written the difference after its step: a shove that the next step will find.
static void Own_Velocity( const playerState_t *ps, const keptState_t *kept )
{
	vec3_t	foreign;

	if ( kept && DistanceSquared( ps->origin, kept->origin ) < 0.01f )
	{
		return;
	}
	VectorSubtract( ps->velocity, own.mover.velocity, foreign );
	if ( !kept || ( foreign[2] <= ROTS_FOREIGN_UP
		&& foreign[0] * foreign[0] + foreign[1] * foreign[1] <= ROTS_FOREIGN_SIDE * ROTS_FOREIGN_SIDE ) )
	{
		VectorCopy( ps->velocity, own.mover.velocity );
	}
}

// The server starts deflections; this game only learns of them.
static void Own_Layer( const playerState_t *ps )
{
	rotsLayer_t	layer;

	BG_RotsUnpackLayer( BG_RotsLayerFromState( ps ), &layer );
	if ( layer.starts == ( own.sim.layerStarts & 31 ) && ( layer.clip >= 0 ) == ( own.sim.layerClip != ROTS_NONE ) )
	{
		return;
	}
	own.sim.layerStarts = (uint8_t)layer.starts;
	own.sim.layerClip = layer.clip >= 0 && layer.clip < own.pm.data->num[ROTSL_CLIPS] ? (uint16_t)layer.clip : ROTS_NONE;
	own.sim.layerFrame = layer.frame;
	own.sim.layerSpeed = layer.speed;
	own.sim.layerBlend = (uint8_t)layer.blend;
	own.sim.layerOut = 2;
	own.sim.layerHead = layer.head ? 1 : 0;
}

// The state of the fighter that belongs to the player state of the newest snapshot, before the commands since then run.
void CG_RotsSetPrediction( pmove_t *move )
{
	const playerState_t	*ps = &cg.predictedPlayerState;
	const rotsData_t	*data = Data();
	const keptState_t	*kept;
	rotsCompare_t		result = ROTSCMP_REBUILD;
	int					cls;

	move->rots = NULL;
	if ( !data || !BG_IsRots( ps ) || ( cls = Class_Of( &cg_entities[ps->clientNum] ) ) < 0 )
	{
		return;
	}
	Own_Prepare( data, move->tracemask );
	own.on = qtrue;
	if ( own.spawn != ps->persistant[PERS_SPAWN_COUNT] )
	{
		Own_ForgetCommands();
		// The snapshot can change lives without toggling EF_TELEPORT_BIT.
		// Mark the discontinuity before prediction compares two positions.
		cg.thisFrameTeleport = qtrue;
	}
	kept = &files.kept[ps->commandTime % KEPT];
	if ( kept->time == ps->commandTime && kept->sim.cls == cls && own.spawn == ps->persistant[PERS_SPAWN_COUNT] )
	{
		result = BG_RotsCompare( data, &kept->sim, &ps->ammo[ROTS_WIRE_FIRST] );
	}
	if ( result == ROTSCMP_REBUILD )
	{
		Own_Rebuild( data, ps, cls );
	}
	else
	{
		own.sim = kept->sim;
		own.mover = kept->mover;
		if ( result == ROTSCMP_CORRECT )
		{
			BG_RotsCorrect( data, &own.sim, &ps->ammo[ROTS_WIRE_FIRST] );
		}
		Own_Velocity( ps, result == ROTSCMP_CORRECT ? NULL : kept );
	}
	if ( cg.thisFrameTeleport )
	{	// G_RotsTeleported aligns these on the server. An old wanted
		// direction would turn the prediction back on every following
		// tick, including after a correction of the packed yaw.
		// A frame with no pending command can skip the prediction comparison.
		// Never carry the previous fighter's camera or body offset into it.
		VectorClear( cg.predictedError );
		cg.predictedErrorTime = 0;
		own.sim.yawBefore = own.sim.stickYaw = own.sim.wantYaw = own.sim.yaw;
		own.drawnTime = 0;
		own.yawError = 0.0f;
	}
	if ( result != ROTSCMP_SAME && cg_showMiss.integer )
	{
		trap->Print( "ROTS fighter %s at %d\n", result == ROTSCMP_REBUILD ? "rebuilt" : "corrected", ps->commandTime );
	}
	own.sim.health = ps->stats[STAT_HEALTH] * 10.0f;
	own.sim.dead = ps->stats[STAT_HEALTH] <= 0;
	Own_Layer( ps );
	if ( result == ROTSCMP_REBUILD )
	{	// only orders of the past tell it
		BG_RotsReadShow( data, &own.sim, BG_RotsShowFromState( ps ) );
	}
	move->rots = &own.pm;
	CG_RotsKeepPrediction();
}

// After every predicted command.
void CG_RotsKeepPrediction( void )
{
	const int	time = cg.predictedPlayerState.commandTime;
	keptState_t	*kept;

	if ( !own.on )
	{
		return;
	}
	kept = &files.kept[time % KEPT];
	kept->time = time;
	kept->sim = own.sim;
	kept->mover = own.mover;
	VectorCopy( cg.predictedPlayerState.origin, kept->origin );
	if ( time == own.drawnTime )
	{	// the last picture showed this moment: does it still look the same?
		const float	yaw = BG_RotsShownYaw( &own.sim, BG_RotsTickPart( &own.sim, time ) );
		const float	off = AngleSubtract( own.drawnYaw, yaw );

		if ( fabsf( off ) > 0.1f )
		{
			own.yawError = off;
			own.yawErrorTime = cg.oldTime;
		}
		own.drawnTime = 0;
	}
}

static float Glide( float error, int since, float msec )
{
	const float	left = 1.0f - ( cg.time - since ) / msec;

	return left > 0.0f && left <= 1.0f ? error * left : 0.0f;
}

// Where the own fighter is drawn: errors of the prediction glide away, as they do for the camera.
void CG_RotsGlide( vec3_t origin )
{
	int	i;

	if ( !own.on || cg_errorDecay.value <= 0.0f )
	{
		return;
	}
	for ( i = 0; i < 3; i++ )
	{
		origin[i] += Glide( cg.predictedError[i], cg.predictedErrorTime, cg_errorDecay.value );
	}
}

// The direction of the fighter in view where nothing is predicted: following, a demo, a paired move.
static void Own_YawBetween( centity_t *cent )
{
	rotsWire_t	from, to;

	if ( !cg.nextSnap || cg.nextFrameTeleport || !BG_IsRots( &cg.snap->ps ) || !BG_IsRots( &cg.nextSnap->ps ) )
	{
		return;
	}
	BG_RotsUnpackWire( &cg.snap->ps.ammo[ROTS_WIRE_FIRST], &from );
	BG_RotsUnpackWire( &cg.nextSnap->ps.ammo[ROTS_WIRE_FIRST], &to );
	cent->currentState.apos.trBase[YAW] = LerpAngle( from.yaw * ( 360.0f / 65536.0f ), to.yaw * ( 360.0f / 65536.0f ),
		Com_Clamp( 0.0f, 1.0f, cg.frameInterpolation ) );
}

// The direction the own fighter is drawn with. A corrected one glides too.
void CG_RotsOwnEntity( centity_t *cent )
{
	const int	time = cg.predictedPlayerState.commandTime;
	float		yaw;

	if ( !own.on )
	{
		Own_YawBetween( cent );
		return;
	}
	yaw = BG_RotsShownYaw( &own.sim, BG_RotsTickPart( &own.sim, time ) ) + Glide( own.yawError, own.yawErrorTime, GLIDE_MSEC );
	cent->currentState.apos.trBase[YAW] = AngleNormalize180( yaw );
	own.drawnTime = time;
	own.drawnYaw = yaw;
}

/*
===============================================================================

THE POSE

===============================================================================
*/

static void Shown_FromWord( int word, shown_t *out )
{
	qboolean	critical;
	int			blendLeft;

	out->frame = BG_RotsUnpackObserver( word, &out->slot, &critical, &out->blend, &blendLeft );
	out->blendLeft = (float)blendLeft;
}

static qboolean Is_Looped( const rotsSeq_t *seq )
{
	return (qboolean)( seq && ( seq->flags[0] & ( 1u << ROTSQ_LOOPED ) ) );
}

static int Step_Frame( int frame, int last )
{
	if ( frame >= ROTS_BEFORE_LAST( 255 ) )
	{
		frame = last - ( ROTS_LAST - frame );
	}
	return Com_Clampi( 0, last, frame );
}

// Frames in a tick at this place of the play list, below 0 where the clip runs backwards: steps to the back and to the
// right are those to the front and to the left. start: the frame at which the sequence begins, NULL = nobody asks.
static float Shown_Speed( const rotsData_t *data, int cls, int number, float frame, float *start )
{
	const rotsSeq_t		*seq = BG_RotsSeq( data, cls, number );
	const rotsClip_t	*clip = BG_RotsClip( data, cls, number );
	qboolean			looped, begun = qfalse, back = qfalse;
	int					i, end;

	if ( start )
	{
		*start = 0.0f;
	}
	if ( !seq || !clip )
	{
		return 1.0f;
	}
	looped = Is_Looped( seq );
	end = Q_max( clip->ticks - ( looped ? 2 : 1 ), 0 );
	for ( i = 0; i < seq->numSteps; i++ )
	{
		const rotsStep_t	*step = &data->steps[seq->firstStep + i];
		int					first = Step_Frame( step->first, end ), last = Step_Frame( step->last, end );

		if ( step->last < 0 )
			continue;			// only code for the wait
		if ( looped && step->first == ROTS_LAST && !step->last && clip->ticks > 1 )
		{
			first = clip->ticks - 1;
			last = 1;
		}
		if ( start && !begun )
		{
			*start = (float)first;
		}
		begun = qtrue;
		if ( first == last )
			continue;			// it stands still
		back = (qboolean)( last < first );
		if ( frame > Q_min( first, last ) - 1.0f && frame < Q_max( first, last ) + 1.0f )
			break;
	}
	return back ? -seq->speed : seq->speed;
}

// A frame beyond one of the ends of its clip.
static float Shown_Wrap( float frame, float last, qboolean looped )
{
	if ( !looped || last <= 0.0f )
	{
		return Com_Clamp( 0.0f, Q_max( last, 0.0f ), frame );
	}
	if ( frame > last )
	{
		return fmodf( frame, last );
	}
	return frame < 0.0f ? last + fmodf( frame, last ) : frame;
}

// Some ticks later, while nothing new begins.
static void Shown_Advance( const rotsData_t *data, int cls, shown_t *shown, float ticks )
{
	const rotsSeq_t		*seq = BG_RotsSeq( data, cls, shown->slot );
	const rotsClip_t	*clip = BG_RotsClip( data, cls, shown->slot );
	const float			waits = shown->blendLeft < ticks ? shown->blendLeft : ticks;

	shown->blendLeft -= waits;
	if ( !seq || !clip )
	{
		return;
	}
	shown->frame = Shown_Wrap( shown->frame + ( ticks - waits ) * Shown_Speed( data, cls, shown->slot, shown->frame, NULL ),
		clip->ticks - 1.0f, Is_Looped( seq ) );
}

// Between two snapshots, ticks apart. Did the later one's sequence begin in between, it is shown from that moment on.
static void Shown_Between( const rotsData_t *data, int cls, const shown_t *a, const shown_t *b, float part, float ticks, shown_t *out )
{
	const rotsClip_t	*clip = BG_RotsClip( data, cls, b->slot );
	const qboolean		looped = Is_Looped( BG_RotsSeq( data, cls, b->slot ) );
	const float			last = clip ? clip->ticks - 1.0f : b->frame;
	float				start;
	const float			speed = Shown_Speed( data, cls, b->slot, b->frame, &start );
	const float			way = speed < 0.0f ? -1.0f : 1.0f;
	float				since, ahead = ( b->frame - a->frame ) * way;		// the way the clip runs
	const qboolean		fresh = (qboolean)( a->slot != b->slot || b->blendLeft > a->blendLeft || ( ahead < -0.5f && !looped ) );

	*out = *a;
	if ( !fresh )
	{
		if ( looped && ahead < last * -0.5f )
		{
			ahead += last;			// it has gone round
		}
		if ( a->blendLeft <= 0.0f && ahead >= 0.0f )
		{	// also right when the script changes the speed on the way
			out->frame = Shown_Wrap( a->frame + ahead * way * part, last, looped );
			return;
		}
		Shown_Advance( data, cls, out, part * ticks );
		return;
	}
	since = b->blend;
	if ( b->blendLeft > 0.0f )
	{
		since -= b->blendLeft;
	}
	else if ( b->blend )
	{
		since += Q_max( ( b->frame - start ) * way, 0.0f );
	}
	since -= ( 1.0f - part ) * ticks;		// since it began, at the moment that is shown
	if ( since < 0.0f && part < 1.0f )
	{
		Shown_Advance( data, cls, out, part * ticks );
		return;
	}
	*out = *b;
	if ( since < b->blend )
	{
		out->blendLeft = b->blend - since;
		out->frame = b->blendLeft > 0.0f ? b->frame : start;
	}
	else if ( b->blendLeft <= 0.0f )
	{
		out->frame = Com_Clamp( 0.0f, last, b->frame - ( 1.0f - part ) * ticks * speed );
	}
}

// The word everybody gets, made of the player state: for who is followed, a demo, and the own fighter in a paired move.
static int Word_FromState( const playerState_t *ps )
{
	rotsWire_t	wire;

	BG_RotsUnpackWire( &ps->ammo[ROTS_WIRE_FIRST], &wire );
	return BG_RotsPackObserver( wire.slot, (qboolean)wire.critical, wire.blendLeft, wire.frame, wire.blendLeft );
}

static void Shown_Find( const rotsData_t *data, int cls, const centity_t *cent, shown_t *out )
{
	const int		number = cent->currentState.number;
	const qboolean	mine = (qboolean)( number == cg.predictedPlayerState.clientNum );
	shown_t			a, b;
	float			ticks;
	qboolean		later;

	if ( mine && own.on )
	{
		out->slot = own.sim.slot;
		out->frame = BG_RotsShownFrame( data, &own.sim, BG_RotsTickPart( &own.sim, cg.predictedPlayerState.commandTime ) );
		out->blend = own.sim.blend;
		out->blendLeft = own.sim.blendLeft > 0 ? (float)own.sim.blendLeft : 0.0f;
		return;
	}
	Shown_FromWord( mine ? Word_FromState( &cg.snap->ps ) : cent->currentState.pos.trDuration, &a );
	later = (qboolean)( cg.nextSnap && cg.nextSnap->serverTime > cg.snap->serverTime
		&& ( mine ? !cg.nextFrameTeleport && BG_IsRots( &cg.nextSnap->ps ) : cent->interpolate ) );
	if ( !later )
	{
		*out = a;
		Shown_Advance( data, cls, out, Com_Clamp( 0.0f, 200.0f, (float)( cg.time - cg.snap->serverTime ) ) * ROTS_TICKS / 1000.0f );
		return;
	}
	Shown_FromWord( mine ? Word_FromState( &cg.nextSnap->ps ) : cent->nextState.pos.trDuration, &b );
	ticks = ( cg.nextSnap->serverTime - cg.snap->serverTime ) * ROTS_TICKS / 1000.0f;
	Shown_Between( data, cls, &a, &b, Com_Clamp( 0.0f, 1.0f, cg.frameInterpolation ), ticks, out );
}

// The second layer between two snapshots, ticks apart. a and b: the words of both.
static void Layer_Between( const rotsData_t *data, const rotsLayer_t *a, const rotsLayer_t *b, float part, float ticks, rotsLayer_t *out )
{
	float	frame;

	*out = *b;
	if ( b->clip >= 0 && b->clip == a->clip && b->starts == a->starts )
	{
		out->frame = a->frame + ( b->frame - a->frame ) * part;
		return;
	}
	if ( b->clip >= 0 )
	{
		out->frame = b->frame - ( 1.0f - part ) * ticks * b->speed;
		if ( out->frame >= 0.0f )
		{
			return;
		}
	}
	frame = a->frame + part * ticks * a->speed;
	if ( a->clip >= 0 && a->clip < data->num[ROTSL_CLIPS] && frame < data->clips[a->clip].ticks - 1 && ( b->clip >= 0 || part < 0.5f ) )
	{
		*out = *a;
		out->frame = frame;
	}
	else if ( b->clip >= 0 )
	{	// not begun yet
		out->clip = -1;
	}
}

static void Layer_Find( const rotsData_t *data, const centity_t *cent, rotsLayer_t *out )
{
	const qboolean	mine = (qboolean)( cent->currentState.number == cg.predictedPlayerState.clientNum );
	rotsLayer_t		a, b;

	if ( mine && own.on )
	{
		BG_RotsUnpackLayer( BG_RotsPackLayer( &own.sim ), out );
		out->frame = own.sim.layerFrame + own.sim.layerSpeed * BG_RotsTickPart( &own.sim, cg.predictedPlayerState.commandTime );
		return;
	}
	BG_RotsUnpackLayer( mine ? BG_RotsLayerFromState( &cg.snap->ps ) : cent->currentState.apos.trDuration, &a );
	if ( cg.nextSnap && cg.nextSnap->serverTime > cg.snap->serverTime
		&& ( mine ? !cg.nextFrameTeleport && BG_IsRots( &cg.nextSnap->ps ) : cent->interpolate ) )
	{
		BG_RotsUnpackLayer( mine ? BG_RotsLayerFromState( &cg.nextSnap->ps ) : cent->nextState.apos.trDuration, &b );
		Layer_Between( data, &a, &b, Com_Clamp( 0.0f, 1.0f, cg.frameInterpolation ),
			( cg.nextSnap->serverTime - cg.snap->serverTime ) * ROTS_TICKS / 1000.0f, out );
		return;
	}
	*out = a;
	out->frame += Com_Clamp( 0.0f, 200.0f, (float)( cg.time - cg.snap->serverTime ) ) * ROTS_TICKS / 1000.0f * a.speed;
}

// msec: of the blend from the present pose, 0 = none. speed: Ghoul2's, only a blend needs one, everything else is set anew
// in the next picture. Below 0 the clip goes from its last frame to its first.
static void Bone_PlayAt( const centity_t *cent, const char *bone, const rotsRigClip_t *clip, float frame, int msec, float speed, int time )
{
	const qboolean	back = (qboolean)( msec > 0 && speed < 0.0f );
	void			*const twin = twins[cent->currentState.number].ghoul2;
	int				i;

	for ( i = 0; i < ( twin ? 2 : 1 ); i++ )
	{
		trap->G2API_SetBoneAnim( i ? twin : cent->ghoul2, 0, bone, back ? clip->first + clip->count - 1 : clip->first,
			back ? clip->first - 1 : clip->first + clip->count, BONE_ANIM_OVERRIDE_FREEZE | ( msec > 0 ? BONE_ANIM_BLEND : 0 ),
			msec > 0 ? speed : STANDS_STILL, time, frame, msec );
	}
}

static void Bone_Play( const centity_t *cent, const char *bone, const rotsRigClip_t *clip, float frame, int msec, float speed )
{
	Bone_PlayAt( cent, bone, clip, frame, msec, speed, cg.time );
}

/*
==================
CG_RotsTwin

A second body of a fighter tells where his bones are in this picture. It has no hilts, is never drawn and plays what the
first one plays. The first one cannot be asked: of a body that it draws, the Vulkan renderer knows the bones of the last
picture, and the cloth has turned those of a cape. It exists from the first question until nobody has asked for a while.
serial: another one has another, and its bolts have to be added again.
==================
*/
void *CG_RotsTwin( const centity_t *cent, int *serial )
{
	static int			made;
	const int			number = cent->currentState.number;
	const rotsBody_t	*wears = Body_Of( cent, qtrue );
	int					i;

	if ( twins[number].of != cent->ghoul2 || twins[number].wears != wears )
	{
		Twin_Free( number );
	}
	if ( !twins[number].ghoul2 && cent->ghoul2 )
	{
		trap->G2API_DuplicateGhoul2Instance( cent->ghoul2, &twins[number].ghoul2 );
		if ( !twins[number].ghoul2 )
		{
			return NULL;
		}
		for ( i = 1; i < TWIN_MODELS; i++ )
		{
			if ( trap->G2API_HasGhoul2ModelOnIndex( &twins[number].ghoul2, i ) )
			{
				trap->G2API_RemoveGhoul2Model( &twins[number].ghoul2, i );
			}
		}
		trap->G2API_ClearSkinGore( twins[number].ghoul2 );
		twins[number].of = cent->ghoul2;
		twins[number].wears = wears;
		twins[number].serial = ++made;
	}
	twins[number].asked = cg.time;
	*serial = twins[number].serial;
	return twins[number].ghoul2;
}

/*
==================
Layer_Set

The original gives arms and torso to the second layer and leaves the head to the first, except for the throw in the air.
Ghoul2 cannot take an animation from a bone again. So once a body has shown a layer, its upper half is always told what to
play, mostly the same as the legs. The blend into a layer and out of it is Ghoul2's, but the clips do not wait for it as
those of the legs do. So they run meanwhile. baseSpeed: Ghoul2's speed of the legs.
==================
*/
static void Layer_Set( const centity_t *cent, const rotsRig_t *rig, const rotsData_t *data, const rotsLayer_t *layer,
	const rotsRigClip_t *base, float baseFrame, int baseBlend, qboolean basePlays, float baseSpeed, int baseTime )
{
	static const char	*bones[2] = { "spine1_g", "neck_g" };
	const int			number = cent->currentState.number;
	const rotsRigClip_t	*clip = layer->clip >= 0 && layer->clip < data->num[ROTSL_CLIPS]
							? BG_RotsRigClip( rig, ROTS_STRING( data, data->clips[layer->clip].name ) ) : NULL;
	const int			show = clip ? layer->starts : -1;
	const float			frame = clip ? BG_RotsRigFrame( rig, clip, layer->frame ) : baseFrame;
	int					i;

	if ( drawn[number].root.ghoul2 != cent->ghoul2 )
	{
		drawn[number].layered = qfalse;
		drawn[number].layer = -1;
	}
	if ( !clip && !drawn[number].layered )
	{
		return;
	}
	if ( !drawn[number].layered )
	{	// Ghoul2 blends only from an animation of the bone's own
		for ( i = 0; i < 2; i++ )
		{
			Bone_PlayAt( cent, bones[i], base, baseFrame, 0, STANDS_STILL, baseTime );
		}
	}
	drawn[number].layered = qtrue;
	if ( show != drawn[number].layer )
	{
		const int	msec = (int)( layer->blend * 1000.0f / ROTS_TICKS );

		for ( i = 0; i < 2; i++ )
		{
			if ( i && clip && !layer->head )
			{
				if ( basePlays )
				{
					Bone_PlayAt( cent, bones[i], base, baseFrame, baseBlend, STANDS_STILL, baseTime );
				}
				continue;
			}
			Bone_Play( cent, bones[i], clip ? clip : base, frame, msec, clip ? BG_RotsRigSpeed( rig, clip, layer->speed ) : baseSpeed );
		}
		drawn[number].layer = show;
		drawn[number].layerEnds = cg.time + msec;
		return;
	}
	for ( i = 0; i < 2; i++ )
	{
		if ( clip && ( !i || layer->head ) )
		{
			if ( cg.time >= drawn[number].layerEnds )
			{
				Bone_Play( cent, bones[i], clip, frame, 0, STANDS_STILL );
			}
		}
		else if ( basePlays && ( clip || cg.time >= drawn[number].layerEnds || baseBlend ) )
		{
			Bone_PlayAt( cent, bones[i], base, baseFrame, baseBlend, STANDS_STILL, baseTime );
		}
	}
}

/*
==================
Cape_Set

The animations of the bodies leave the bones of a cape alone, it has animations of its own. Such a clip has no clock: it
always shows the tick of the body's, so it also waits while that one waits, and blends in over the same time. For moves
without one the bones rest and cloth takes over (cg_rots_cape.c).
==================
*/
static void Cape_Set( centity_t *cent, const char *bone, const rotsRig_t *rig, const rotsData_t *data, const rotsSlot_t *slot,
	const rotsRigClip_t *base, float tick, int msec, qboolean plays, int baseTime )
{
	const int			number = cent->currentState.number;
	const rotsRigClip_t	*clip = slot->cape != ROTS_NONE ? BG_RotsRigClip( rig, ROTS_STRING( data, data->clips[slot->cape].name ) ) : NULL;
	float				frame;

	if ( !clip )
	{
		clip = base;
	}
	else if ( slot->capeFromEnd )
	{
		tick = clip->ticks - 1 - tick;
	}
	frame = BG_RotsRigFrame( rig, clip, tick );
	if ( plays )
	{
		Bone_PlayAt( cent, bone, clip, frame, msec, STANDS_STILL, baseTime );
	}
	drawn[number].cape = bone;
	drawn[number].capePose = (int)frame;
}

/*
==================
Pose_Set

Every picture sets the frame by hand, so the animation cannot drift away from the rules. Only a change to another clip is
left to Ghoul2, which blends from the last pose; meanwhile the new clip stands still in the original too.
speed: from Shown_Speed.
==================
*/
static int Pose_Set( centity_t *cent, const rotsRig_t *rig, const rotsRigClip_t *clip, const shown_t *shown, float speed,
	const rotsData_t *data, const rotsSlot_t *slot, const rotsLayer_t *layer )
{
	const int		number = cent->currentState.number;
	const rotsBody_t	*body = Body_Of( cent, qtrue );
	const float		frame = BG_RotsRigFrame( rig, clip, shown->frame );
	const qboolean			ownBody = (qboolean)( number == cg.predictedPlayerState.clientNum );
	const int				life = ownBody ? cg.predictedPlayerState.persistant[PERS_SPAWN_COUNT] : 0;
	const int				poseTime = BG_RotsPoseTime( cg.time, cg.predictedPlayerState.commandTime,
										(qboolean)( cgs.localServer && ownBody ) );
	const rotsPoseStep_t	step = BG_RotsPoseStep( &drawn[number].root, cent->ghoul2, life,
										poseTime, shown->slot, shown->blendLeft );
	const int				msec = step.msec;
	const qboolean			plays = step.plays;

	if ( twins[number].ghoul2 && ( twins[number].of != cent->ghoul2 || twins[number].wears != body
		|| abs( cg.time - twins[number].asked ) > TWIN_STAYS ) )
	{
		Twin_Free( number );
	}
	if ( plays )
	{
		Bone_PlayAt( cent, "model_root", clip, frame, msec, STANDS_STILL, poseTime );
	}
	// Ghoul2 keeps a spine and neck override even after the layer has
	// finished. On a new life restore both bones immediately. Between
	// layers their clock and the cape clock must follow model_root.
	if ( !step.known && drawn[number].layered )
	{
		drawn[number].layer = -1;
		drawn[number].layerEnds = cg.time;
	}
	Layer_Set( cent, rig, data, layer, clip, frame, msec, plays,
			shown->blendLeft > 0.0f ? STANDS_STILL : BG_RotsRigSpeed( rig, clip, speed ), poseTime );
	drawn[number].cape = NULL;
	if ( body && body->cape[0] )
	{
		Cape_Set( cent, body->cape, rig, data, slot, clip, shown->frame, msec, plays, poseTime );
		CG_RotsCape( cent, body, (qboolean)( slot->cape != ROTS_NONE ), (qboolean)( !step.known || step.begins || drawn[number].root.slot != shown->slot ),
			shown->blendLeft / ROTS_TICKS, (qboolean)( data->seqs[slot->seq].flags[0] >> ROTSQ_IDLE & 1 ) );
	}
	drawn[number].root = step.next;
	drawn[number].pose = (int)frame;
	return (int)frame;
}

/*
===============================================================================

SOUNDS

The original's animations say when a foot comes down, a blade swings or cloth flaps. What is heard then is Jedi Academy's:
the table is in cg_rots_show.c.

===============================================================================
*/

void CG_PlayerAnimEventDo( centity_t *cent, animevent_t *animEvent );

static void Cue_Step( centity_t *cent, qboolean left, qboolean heavy )
{
	animevent_t	step;

	memset( &step, 0, sizeof( step ) );
	step.eventType = AEV_FOOTSTEP;
	step.eventData[AED_FOOTSTEP_TYPE] = left ? ( heavy ? FOOTSTEP_HEAVY_L : FOOTSTEP_L ) : ( heavy ? FOOTSTEP_HEAVY_R : FOOTSTEP_R );
	CG_PlayerAnimEventDo( cent, &step );
}

static void Cue_Do( centity_t *cent, const rotsCue_t *cue, const char *name )
{
	const size_t	length = strlen( name );
	const qboolean	droid = (qboolean)!Q_stricmpn( name, "grievous_fs_", 12 );

	if ( cue->kind == ROTSCUE_STEP_LEFT || cue->kind == ROTSCUE_STEP_RIGHT )
	{
		Cue_Step( cent, (qboolean)( cue->kind == ROTSCUE_STEP_LEFT ), droid );
		return;
	}
	if ( cue->kind != ROTSCUE_SOUND )
	{
		return;
	}
	if ( droid || !Q_stricmpn( name, "fs_", 3 ) )
	{	// ..._l and ..._r; stops and landings have no side
		Cue_Step( cent, (qboolean)( length > 2 && !Q_stricmp( name + length - 2, "_l" ) ), droid );
		return;
	}
	CG_RotsSound( cent, name );
}

// In a private duel only the two are heard, as with Jedi Academy's own events.
static qboolean Silent( const centity_t *cent )
{
	const playerState_t	*ps = &cg.predictedPlayerState;

	return (qboolean)( ps->duelInProgress && cent->currentState.number != ps->clientNum && cent->currentState.number != ps->duelIndex );
}

// Everything between the last picture and this one. A clip that has gone round plays its end and its beginning.
// speed: from Shown_Speed.
static void Cues_Run( centity_t *cent, const rotsData_t *data, const rotsClip_t *clip, const shown_t *shown, float speed, qboolean looped )
{
	const int		number = cent->currentState.number;
	const float		now = shown->blendLeft > 0.0f ? -1.0f : shown->frame;
	const float		way = speed < 0.0f ? -1.0f : 1.0f;
	const int		msec = cg.time - drawn[number].cueTime;
	const qboolean	seen = (qboolean)( msec < 300 && msec >= 0 );
	float			before = seen && drawn[number].cueSlot == shown->slot ? drawn[number].cueFrame : -1.0f;
	qboolean		round = qfalse;
	int				i;

	drawn[number].cueSlot = shown->slot;
	drawn[number].cueTime = cg.time;
	if ( before >= 0.0f && now >= 0.0f && ( now - before ) * way < 0.0f )
	{
		if ( fabsf( now - before ) <= clip->ticks * 0.5f )
		{	// only a correction: what has been heard is not heard again
			return;
		}
		round = looped;
		if ( !looped )
		{
			before = -1.0f;		// the same sequence once more
		}
	}
	drawn[number].cueFrame = now;
	if ( now < 0.0f || !seen || Silent( cent ) )
	{
		return;
	}
	if ( before < 0.0f )
	{	// it may have begun in the middle of its clip
		before = now - speed * msec * ( ROTS_TICKS / 1000.0f );
	}
	for ( i = 0; i < clip->numCues; i++ )
	{
		const rotsCue_t	*cue = &data->cues[clip->firstCue + i];
		const qboolean	later = (qboolean)( ( cue->tick - before ) * way > 0.0f );
		const qboolean	reached = (qboolean)( ( now - cue->tick ) * way >= 0.0f );

		if ( round ? later || reached : later && reached )
		{
			Cue_Do( cent, cue, ROTS_STRING( data, cue->name ) );
		}
	}
}

// For the scripts that ask whom they strike: everybody as he is drawn.
static qboolean Env_Seen( void *user, int entity, rotsOther_t *out )
{
	const qboolean	mine = (qboolean)( entity == cg.predictedPlayerState.clientNum );
	const centity_t	*cent;
	int				cls;

	if ( entity < 0 || entity >= ENTITYNUM_WORLD || ( !mine && !Is_Body( &cg_entities[entity] ) ) )
	{
		return qfalse;
	}
	if ( mine && own.on )
	{
		Env_Self( entity, out );
		return qtrue;
	}
	cent = &cg_entities[entity];
	memset( out, 0, sizeof( *out ) );
	out->entity = entity;
	VectorCopy( cent->lerpOrigin, out->origin );
	out->origin[2] += Drawn_Floor( cent );
	out->yaw = cent->lerpAngles[YAW];
	out->radius = ROTS_BOX;
	out->alive = !( cent->currentState.eFlags & EF_DEAD );
	cls = ( cent->currentState.eFlags & EF_ROTS_COMBAT ) ? Class_Of( cent ) : -1;
	out->sim = cls >= 0 ? Others_Sim( cent, cls, out->yaw ) : NULL;
	return qtrue;
}

// Which arms, weapons and blades he shows (ROTS_SHOW_*). 0 = nobody has said it.
int CG_RotsLooks( const centity_t *cent )
{
	if ( cent->currentState.number != cg.predictedPlayerState.clientNum )
	{
		return cent->currentState.apos.trTime;
	}
	return own.on ? BG_RotsPackShow( own.pm.data, &own.sim ) : BG_RotsShowFromState( &cg.snap->ps );
}

// Which way his script went (ROTS_SHOW_*), as far as it is about the sequence that is drawn.
static int Show_WordOf( const rotsData_t *data, const centity_t *cent, int slot )
{
	shown_t	at;
	int		word = 0;

	if ( cent->currentState.number == cg.predictedPlayerState.clientNum )
	{
		return CG_RotsLooks( cent );
	}
	Shown_FromWord( cent->currentState.pos.trDuration, &at );
	if ( at.slot == slot )
	{
		word = cent->currentState.apos.trTime;
	}
	if ( cent->interpolate )
	{
		Shown_FromWord( cent->nextState.pos.trDuration, &at );
		word |= at.slot == slot ? cent->nextState.apos.trTime : 0;
	}
	return word;
}

// Effects, trails and the glow of the blades, up to the frame that is drawn (cg_rots_show.c).
static void Orders_Run( centity_t *cent, const rotsData_t *data, int cls, const shown_t *shown, float speed, qboolean looped )
{
	const int	target = cent->currentState.lookTarget;
	rotsSeen_t	seen;

	memset( &seen, 0, sizeof( seen ) );
	seen.data = data;
	seen.other = Env_Seen;
	seen.cls = cls;
	seen.slot = shown->slot;
	seen.frame = shown->blendLeft > 0.0f ? -1.0f : shown->frame;
	seen.speed = speed;
	seen.looped = looped;
	seen.word = Show_WordOf( data, cent, shown->slot );
	seen.target = target >= 0 && target < ENTITYNUM_WORLD ? target : -1;
	seen.force = cent->currentState.number == cg.predictedPlayerState.clientNum && own.on ? own.sim.force : 1500.0f;
	seen.silent = Silent( cent );
	CG_RotsShowRun( cent, &seen );
}

// CG_Player lets lightning leave the left hand along the angles of the upper body. Here they lead to the target.
static void Aim_Lightning( centity_t *cent )
{
	const int		target = cent->currentState.lookTarget;
	const centity_t	*other = target >= 0 && target < ENTITYNUM_WORLD ? &cg_entities[target] : NULL;
	vec3_t			way, angles, hand;

	VectorSet( angles, 0.0f, cent->lerpAngles[YAW], 0.0f );
	if ( other && other->currentValid )
	{
		// from the hand at the end of the arm to the chest, which a body under current holds lower
		AngleVectors( angles, hand, NULL, NULL );
		VectorMA( cent->lerpOrigin, 28.0f, hand, hand );
		hand[2] += 24.0f;
		VectorSubtract( other->lerpOrigin, hand, way );
		way[2] += 8.0f;
		if ( VectorLengthSquared( way ) > 1.0f )
		{
			vectoangles( way, angles );
		}
	}
	cent->pe.torso.pitchAngle = AngleNormalize180( angles[PITCH] );
	cent->pe.torso.yawAngle = angles[YAW];
}

// Takes the place of CG_PlayerAnimation for these fighters. qfalse: not such a fighter.
qboolean CG_RotsAnimate( centity_t *cent )
{
	const rotsData_t	*data = Data();
	const int			cls = ( cent->currentState.eFlags & EF_ROTS_COMBAT ) ? Class_Of( cent ) : -1;
	const rotsSlot_t	*slot;
	const rotsRig_t		*rig = NULL;
	const rotsRigClip_t	*clip;
	char				gla[MAX_QPATH] = { 0 };
	shown_t				shown;
	rotsLayer_t			layer;

	if ( cls >= 0 && cent->ghoul2 )
	{
		trap->G2API_GetGLAName( cent->ghoul2, 0, gla );
		rig = BG_RotsRig( gla );
	}
	if ( !rig )
	{	// the address of his body may belong to another one the next time
		drawn[cent->currentState.number].root.ghoul2 = NULL;
		return qfalse;
	}
	if ( cent->currentState.activeForcePass )
	{
		Aim_Lightning( cent );
	}
	Shown_Find( data, cls, cent, &shown );
	Layer_Find( data, cent, &layer );
	slot = BG_RotsSlot( data, cls, shown.slot );
	clip = slot && slot->clip < data->num[ROTSL_CLIPS]
		? BG_RotsRigClip( rig, ROTS_STRING( data, data->clips[slot->clip].name ) ) : NULL;
	if ( clip )
	{
		const float	speed = Shown_Speed( data, cls, shown.slot, shown.frame, NULL );
		const int	frame = Pose_Set( cent, rig, clip, &shown, speed, data, slot, &layer );

		cent->pe.legs.frame = cent->pe.legs.oldFrame = cent->pe.torso.frame = cent->pe.torso.oldFrame = frame;
		Cues_Run( cent, data, &data->clips[slot->clip], &shown, speed, Is_Looped( &data->seqs[slot->seq] ) );
		Orders_Run( cent, data, cls, &shown, speed, Is_Looped( &data->seqs[slot->seq] ) );
	}
	return qtrue;
}

// The body that stays behind when a dead fighter comes back: it keeps the last pose. qfalse: not such a fighter.
qboolean CG_RotsCorpse( centity_t *corpse, int clientNum )
{
	const centity_t	*source = &cg_entities[clientNum];
	const int		pose = drawn[clientNum].pose;
	static const char	*bones[3] = { "model_root", "spine1_g", "neck_g" };
	int				i;

	if ( !corpse->ghoul2 || !source->ghoul2 || drawn[clientNum].root.ghoul2 != source->ghoul2 || !drawn[clientNum].root.time )
	{
		return qfalse;
	}
	for ( i = 0; i < ( drawn[clientNum].layered ? 3 : 1 ); i++ )
	{
		trap->G2API_SetBoneAnim( corpse->ghoul2, 0, bones[i], pose, pose + 1, BONE_ANIM_OVERRIDE_FREEZE, STANDS_STILL, cg.time, (float)pose, 0 );
	}
	if ( drawn[clientNum].cape )
	{
		trap->G2API_SetBoneAnim( corpse->ghoul2, 0, drawn[clientNum].cape, drawn[clientNum].capePose, drawn[clientNum].capePose + 1,
			BONE_ANIM_OVERRIDE_FREEZE, STANDS_STILL, cg.time, (float)drawn[clientNum].capePose, 0 );
	}
	return qtrue;
}

static struct {						// cg_rotsDebug: lines of the server (g_rots_log.c), parted by |
	int		asked;
	int		time;
	char	text[1024];
} told;

void CG_RotsNews_f( void )
{
	told.time = cg.time;
	Q_strncpyz( told.text, CG_Argv( 1 ), sizeof( told.text ) );
}

// Tells the server whether cg_rotsDebug is on. After a new map or vid_restart everything here begins again with 0.
static void Ask_Server( void )
{
	const int	wanted = cg_rotsDebug.integer != 0;

	if ( wanted != told.asked && cg.snap && !cg.demoPlayback )
	{
		told.asked = wanted;
		told.time = 0;
		trap->SendClientCommand( va( "rots_watch %d", wanted ) );
	}
}

// What the client works out itself about the own fighter, and below it what the server says about the fighter in view. In a
// paired move, for somebody else and in a demo only one of the two is there.
static void Draw_State( void )		// cg_rotsDebug
{
	const rotsData_t	*data = Own_File();
	const rotsSim_t		*sim = &own.sim;
	const rotsCell_t	*score;
	const rotsClip_t	*clip;
	rotsOther_t			other;
	vec4_t				colour = { 0.85f, 0.95f, 1.0f, 1.0f };
	char				names[256];
	float				y = 120.0f;
	int					i;

#define LINE( ... )		( CG_Text_Paint( 8.0f * cgs.widthRatioCoef, y, 0.42f, colour, va( __VA_ARGS__ ), 0, 0, ITEM_TEXTSTYLE_SHADOWED, FONT_SMALL ), y += 9.0f )
	if ( told.time && cg.time - told.time < 1000 && cg.time >= told.time )
	{
		const char	*from = told.text;

		while ( *from )
		{
			for ( i = 0; from[i] && from[i] != '|' && i < (int)sizeof( names ) - 1; i++ )
			{
				names[i] = from[i];
			}
			names[i] = 0;
			LINE( "%s", names );
			from += from[i] == '|' ? i + 1 : i;
		}
		y += 5.0f;
	}
	if ( !data || !own.on )
	{
		return;
	}
	clip = BG_RotsClip( data, sim->cls, sim->slot );
	score = BG_RotsVarAt( data, &own.sim, 0x364 );
	LINE( "%s, state %d, tick %d", ROTS_STRING( data, data->classes[sim->cls].name ), sim->state, (int)( sim->tick % 100000 ) );
	LINE( "%s by %s, frame %.1f of %d, blends %d", BG_RotsSequenceName( data, sim->cls, sim->slot ), BG_RotsLinkName( sim->startedBy ),
		sim->frame, clip ? clip->ticks : 0, sim->blendLeft );
	LINE( "animation %s, sequence number %d", clip ? ROTS_STRING( data, clip->name ) : "-", sim->starts );
	LINE( "attack %s, blades %d, limbs %X, recovery %d", sim->attack != ROTS_NONE ? ROTS_STRING( data, data->attacks[sim->attack] ) : "-",
		sim->bladesOn, sim->limbsOn, sim->recovery );
	LINE( "buttons %s", BG_RotsButtonNames( sim->input.down[sim->input.at], names, sizeof( names ) ) );
	for ( i = 0; i < ROTSB_COUNT; i++ )
	{	// what the scripts still take for pressed
		if ( sim->input.held[i] || sim->input.up[i] < 20 )
		{
			LINE( "  %s: down %d, up %d ticks", BG_RotsButtonNames( 1u << i, names, sizeof( names ) ), sim->input.held[i], sim->input.up[i] );
		}
	}
	LINE( "%s%s%s%s", BG_RotsHasFlag( sim, ROTSQ_BLOCK ) ? "blocks " : "", sim->airborne ? "in the air " : "", sim->critical ? "critical " : "",
		sim->bodyOn ? "" : "cannot be hit" );
	LINE( "windows open to others: %s", BG_RotsWindowNames( data, sim->windows, names, sizeof( names ) ) );
	LINE( "Force %.0f, rating %.0f", sim->force, sim->rating );
	if ( sim->partner >= 0 )
	{
		LINE( "%s %d; lock: score %.1f, window %d, %d ticks", sim->leads ? "holds" : "held by", sim->partner, score ? score->f : 0.0f,
			BG_RotsVarInt( data, sim, ROTSR_LOCK_WINDOW ), BG_RotsVarInt( data, sim, ROTSR_LOCK_TICKS ) );
	}
	if ( sim->target >= 0 && Env_Other( &own.world, sim->target, &other ) )
	{
		vec3_t	way;

		VectorSubtract( other.origin, cg.predictedPlayerState.origin, way );
		way[2] = 0.0f;
		LINE( "target %d: %.0f units, %.0f degrees to the left", sim->target, VectorLength( way ),
			BG_RotsAngle( RAD2DEG( atan2f( way[1], way[0] ) ) - sim->yaw ) );
		if ( other.sim )
		{
			LINE( "  %s, frame %.1f%s%s", BG_RotsSequenceName( data, other.sim->cls, other.sim->slot ), other.sim->frame,
				BG_RotsHasFlag( other.sim, ROTSQ_BLOCK ) ? ", blocks" : "", other.sim->critical ? ", critical" : "" );
		}
	}
#undef LINE
}

// The combat rating above the right part of the HUD, for the player in view. Full = masterful: no block stops them now.
void CG_RotsDrawHud( void )
{
	static const struct { int least; const char *name; } grades[] = { { 100, "Masterful" }, { 70, "Impressive" }, { 35, "Good" }, { 0, "Fair" } };
	const playerState_t	*ps = &cg.predictedPlayerState;
	const vec4_t		back = { 0.0f, 0.0f, 0.0f, 0.45f }, rising = { 0.45f, 0.70f, 1.0f, 0.85f }, full = { 1.0f, 0.75f, 0.2f, 0.95f };
	const float			width = 88.0f * cgs.widthRatioCoef, height = 4.0f, y = 368.0f;
	const float			x = SCREEN_WIDTH - width - 10.0f * cgs.widthRatioCoef;
	vec4_t				colour;
	rotsWire_t			wire;
	int					percent, i;

	if ( !BG_IsRots( ps ) || ps->stats[STAT_HEALTH] <= 0 || !cg.snap || cg.snap->ps.pm_type == PM_INTERMISSION )
	{
		return;
	}
	if ( cg_rotsDebug.integer )
	{
		Draw_State();
	}
	BG_RotsUnpackWire( &ps->ammo[ROTS_WIRE_FIRST], &wire );
	if ( !wire.rating )
	{
		return;
	}
	percent = wire.rating * 100 / ROTS_RATING_STEPS;
	Vector4Copy( percent >= 100 ? full : rising, colour );
	for ( i = 0; percent < grades[i].least; i++ )
	{
	}
	CG_FillRect( x - 1.0f, y - 1.0f, width + 2.0f, height + 2.0f, back );
	CG_FillRect( x, y, width * percent / 100.0f, height, colour );
	CG_Text_Paint( x, y - 14.0f, 0.5f, colour, grades[i].name, 0, 0, ITEM_TEXTSTYLE_SHADOWED, FONT_SMALL );
}

// What the scripts of the fighters let see and hear, and what of Jedi Academy it is: rots_shows
void CG_RotsShows_f( void )
{
	const rotsData_t	*data = Own_File();

	if ( data )
	{
		CG_RotsShows( data );
	}
	else
	{
		trap->Print( "%s is missing.\n", ROTS_DAT_PATH );
	}
}

// What the own fighter does, for tests: rots_state
void CG_RotsState_f( void )
{
	const rotsData_t	*data = Own_File();

	if ( !data )
	{
		trap->Print( "%s is missing.\n", ROTS_DAT_PATH );
		return;
	}
	trap->Print( "rots.dat %08X, the server's %08X, rules %d\n", data->crc, (unsigned)cgs.rotsDataSum, cgs.rotsRules );
	if ( own.on )
	{
		const rotsSlot_t	*slot = BG_RotsSlot( data, own.sim.cls, own.sim.slot );

		trap->Print( "%s: %s, frame %.1f, %d ticks, yaw %.0f, Force %.0f, target %d, partner %d\n",
			ROTS_STRING( data, data->classes[own.sim.cls].name ), slot ? ROTS_STRING( data, data->seqs[slot->seq].name ) : "-",
			own.sim.frame, own.sim.ticks, own.sim.yaw, own.sim.force, own.sim.target, own.sim.partner );
	}
}
