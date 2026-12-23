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

// What the fighters of "Revenge of the Sith" do, tick by tick, as two tables: "rots log NAME" begins them, "rots log" ends
// them. The columns follow those of the recordings of the original, so that both can be laid side by side. Off, it costs
// one comparison a tick.

#include "g_local.h"
#include "bg_pmove_rots.h"

#define WATCH_MSEC		100			// so often those who watch get new lines
#define WATCH_NEWS		4			// blows and shots they are told about
#define WATCH_NEWS_MSEC	4000

static fileHandle_t	stateFile, eventFile;
static int64_t		firstTick;		// the tables count from here

static struct {						// cg_rotsDebug
	qboolean	on;
	int			next;
} watching[MAX_CLIENTS];
static int			numWatching;
static struct {
	int		time;
	char	text[160];
} news[WATCH_NEWS];					// the newest is the last
static struct {						// where in a combination somebody is
	int		slot;
	int		starts;
	int		count;					// attacks since the last sequence that is none
	qboolean	attacks;
} combos[MAX_GENTITIES];

static void QDECL Log( fileHandle_t file, const char *format, ... )
{
	char	line[1024];
	va_list	args;

	va_start( args, format );
	Q_vsnprintf( line, sizeof( line ), format, args );
	va_end( args );
	trap->FS_Write( line, (int)strlen( line ), file );
}

const rotsFight_t *G_RotsFight( int entity );		// g_rots.c

static const char *Clip_Name( const rotsData_t *data, int cls, int number )
{
	const rotsClip_t	*clip = BG_RotsClip( data, cls, number );

	return clip ? ROTS_STRING( data, clip->name ) : "-";
}

static const char *Place_Of( uint32_t location, char *out, int size )
{
	static const char *const	names[] = { "", "block", "air", "", "mid", "low", "high", "head", "front", "left", "right", "back" };	// ROTSLOC_*
	int							i;

	out[0] = 0;
	for ( i = 0; i < (int)ARRAY_LEN( names ); i++ )
	{
		if ( ( location >> i & 1 ) && names[i][0] )
		{
			Q_strcat( out, size, va( "%s%s", out[0] ? " " : "", names[i] ) );
		}
	}
	return out[0] ? out : "-";
}

qboolean G_RotsLogs( void )
{
	return (qboolean)( stateFile != 0 || numWatching );
}

static void QDECL News( const char *format, ... )
{
	va_list	args;
	int		i;

	for ( i = 0; i < WATCH_NEWS - 1; i++ )
	{
		news[i] = news[i + 1];
	}
	news[WATCH_NEWS - 1].time = level.time;
	va_start( args, format );
	Q_vsnprintf( news[WATCH_NEWS - 1].text, sizeof( news[0].text ), format, args );
	va_end( args );
}

// An attack that follows an attack, also one that was thrown back by a block, is the next of the combination.
static void Combo_Count( const rotsData_t *data, const rotsSim_t *sim, const rotsTick_t *tick )
{
	const qboolean	attacks = (qboolean)( tick->flags[0] >> ROTSQ_ATTACK & 1 );

	if ( combos[sim->entity].slot == tick->slot && combos[sim->entity].starts == tick->starts )
	{
		combos[sim->entity].attacks = (qboolean)( combos[sim->entity].attacks || attacks );
		return;
	}
	if ( attacks )
	{
		combos[sim->entity].count++;
	}
	else if ( Q_stricmpn( BG_RotsSequenceName( data, sim->cls, tick->slot ), "Attack_Deflect", 14 ) )
	{
		combos[sim->entity].count = 0;
	}
	combos[sim->entity].slot = tick->slot;
	combos[sim->entity].starts = tick->starts;
	combos[sim->entity].attacks = attacks;
}

// Everything the scripts can ask about, at the end of a tick. Health, Force and what stands behind them are those of the
// moment the rules ran, up to one server frame later.
void G_RotsLogTick( const rotsData_t *data, const rotsFight_t *fight, const rotsTick_t *tick )
{
	const rotsSim_t		*sim = &fight->sim;
	const rotsTracker_t	*input = &sim->input;
	const rotsCell_t	*score = BG_RotsVarAt( data, (rotsSim_t *)sim, 0x364 );
	const gentity_t		*target = sim->target >= 0 ? &g_entities[sim->target] : NULL;
	const float			ahead = input->stick[input->at][0], left = input->stick[input->at][1];
	const float			stick = Q_min( sqrtf( ahead * ahead + left * left ) / ROTS_STICK_ONE, 1.0f ), way = AngleNormalize360( RAD2DEG( atan2f( left, ahead ) ) );
	char				open[256], down[128];
	float				distance = 0.0f, angle = 0.0f;

	if ( numWatching )
	{
		Combo_Count( data, sim, tick );
	}
	if ( !stateFile || tick->tick < firstTick )
	{
		return;
	}
	if ( target )
	{
		const float	x = target->r.currentOrigin[0] - tick->origin[0], y = target->r.currentOrigin[1] - tick->origin[1];

		distance = sqrtf( x * x + y * y );
		angle = AngleNormalize180( RAD2DEG( atan2f( y, x ) ) - tick->yaw );
	}
	Log( stateFile, "%d,%d,%s,%d,%s,%s,%d,%s,%.3f,%d,%.2f,%.2f,%.2f,%.1f,%.1f,%.1f,%.0f,%d,%.1f,%.0f,%d,%d,%d,%d,%d,%d,%d,%d,%s,%X,%X,%d,%d,%.1f,%d,%d,%s,%.2f,%.0f\n",
		(int)( tick->tick - firstTick ), sim->entity, ROTS_STRING( data, data->classes[sim->cls].name ), sim->state,
		BG_RotsSequenceName( data, sim->cls, tick->slot ), Clip_Name( data, sim->cls, tick->slot ), tick->starts, BG_RotsLinkName( sim->startedBy ),
		tick->frame, sim->blendLeft, tick->origin[0], tick->origin[1], tick->origin[2], tick->yaw, sim->health, sim->force, sim->rating,
		sim->target, distance, angle, sim->partner, sim->leads, sim->held, sim->heldBy, BG_RotsHasFlag( sim, ROTSQ_BLOCK ),
		sim->airborne, sim->critical, sim->recovery, BG_RotsWindowNames( data, tick->windows, open, sizeof( open ) ), sim->bladesOn, sim->limbsOn,
		tick->bodyOn, sim->layerClip != ROTS_NONE, score ? score->f : 0.0f, BG_RotsVarInt( data, sim, ROTSR_LOCK_WINDOW ),
		BG_RotsVarInt( data, sim, ROTSR_LOCK_TICKS ), BG_RotsButtonNames( input->down[input->at], down, sizeof( down ) ),
		stick, way );
}

// A blow, with what both do about it.
void G_RotsLogHit( const rotsData_t *data, const rotsHit_t *hit, int64_t tick, const rotsFight_t *attacker, const rotsFight_t *victim, float left )
{
	char	place[64];

	if ( numWatching )
	{
		News( "%s of %d %s %d (%s), power %d, damage %.0f, left %.0f: %s", hit->attack != ROTS_NONE ? ROTS_STRING( data, data->attacks[hit->attack] ) : "blow",
			hit->attacker, hit->blocked ? "is blocked by" : "hits", hit->victim, Place_Of( hit->location, place, sizeof( place ) ), hit->power, hit->damage, left,
			victim ? BG_RotsSequenceName( data, victim->sim.cls, hit->victimSlot ) : "no fighter of ours" );
	}
	if ( !eventFile || tick < firstTick )
	{
		return;
	}
	Log( eventFile, "%d,%s,%d,%d,%s,%s,%d,%d,%.1f,%.1f,%s,%s,%.1f,%.1f,%.1f\n", (int)( tick - firstTick ), hit->blocked ? "blocked" : "hit",
		hit->attacker, hit->victim, hit->attack != ROTS_NONE ? ROTS_STRING( data, data->attacks[hit->attack] ) : "-",
		Place_Of( hit->location, place, sizeof( place ) ), hit->power, hit->damageType, hit->damage, left,
		victim ? BG_RotsSequenceName( data, victim->sim.cls, hit->victimSlot ) : "-", attacker ? BG_RotsSequenceName( data, attacker->sim.cls, hit->attackerSlot ) : "-",
		hit->point[0], hit->point[1], hit->point[2] );
}

// A bolt that reached a fighter and what he did with it: "stops", "throws back" and so on
void G_RotsLogShot( const char *answer, int shooter, int target, int64_t tick, const char *plays, const vec3_t point )
{
	if ( numWatching )
	{
		News( "shot of %d: %d %s, plays %s", shooter, target, answer, plays );
	}
	if ( eventFile && tick >= firstTick )
	{
		Log( eventFile, "%d,shot,%d,%d,%s,-,0,4,0.0,%.1f,%s,-,%.1f,%.1f,%.1f\n", (int)( tick - firstTick ), shooter, target, answer,
			(float)g_entities[target].health, plays, point[0], point[1], point[2] );
	}
}

void G_RotsLogEnd( void )
{
	if ( stateFile )
	{
		trap->FS_Close( stateFile );
		trap->FS_Close( eventFile );
		trap->Print( "rots log: ended.\n" );
	}
	stateFile = eventFile = 0;
}

void G_RotsLogBegin( const char *name )
{
	const char	*c;

	G_RotsLogEnd();
	for ( c = name; *c; c++ )
	{
		if ( !isalnum( (unsigned char)*c ) && *c != '_' && *c != '-' )
		{
			trap->Print( "rots log: a name has only letters, digits, _ and -.\n" );
			return;
		}
	}
	trap->FS_Open( va( "rots_logs/%s.csv", name ), &stateFile, FS_WRITE );
	trap->FS_Open( va( "rots_logs/%s_events.csv", name ), &eventFile, FS_WRITE );
	if ( !stateFile || !eventFile )
	{
		trap->Print( "rots log: cannot write rots_logs/%s.csv.\n", name );
		if ( stateFile )
		{
			trap->FS_Close( stateFile );
		}
		stateFile = eventFile = 0;
		return;
	}
	firstTick = BG_RotsTickAt( level.time );
	Log( stateFile, "tick,who,class,state,sequence,animation,starts,why,frame,blend_left,x,y,z,yaw,health,force,rating,target,distance,target_angle,"
		"partner,leads,holds,held_by,blocks,airborne,critical,recovery,windows,blades,limbs,body_on,second_layer,lock_score,lock_window,"
		"lock_ticks,buttons,stick,stick_angle\n" );
	Log( eventFile, "tick,kind,attacker,victim,attack,place,power,type,damage,health_left,victim_plays,attacker_plays,x,y,z\n" );
	trap->Print( "rots log: writing rots_logs/%s.csv.\n", name );
}

/*
===============================================================================

WHO WATCHES

With cg_rotsDebug the client asks for lines about the fighter in view. The server knows what a client cannot: who touched whom,
both halves of a paired move and the values of a saber lock. As they would help in a fight, only the host gets them, or
everybody on a server with cheats.

===============================================================================
*/

void Cmd_RotsWatch_f( gentity_t *ent )
{
	const int	client = ent->s.number;
	char		on[4];
	int			i;

	trap->Argv( 1, on, sizeof( on ) );
	watching[client].on = (qboolean)( atoi( on ) != 0 );
	if ( watching[client].on && !ent->client->pers.localClient && !sv_cheats.integer )
	{
		watching[client].on = qfalse;
		trap->SendServerCommand( client, "print \"cg_rotsDebug: this server tells its values only with cheats.\n\"" );
	}
	for ( i = numWatching = 0; i < MAX_CLIENTS; i++ )
	{
		numWatching += watching[i].on;
	}
}

static const char *Kinds( const rotsSim_t *sim, char *out, int size )
{
	static const struct { int flag; const char *name; } kinds[] = { { ROTSQ_ATTACK, "attack" }, { ROTSQ_BLOCK, "block" }, { ROTSQ_COUNTER, "counter" },
		{ ROTSQ_GRAB, "holds" }, { ROTSQ_GRAB_REACT, "is held" }, { ROTSQ_REACTION, "reaction" }, { ROTSQ_KNOCKDOWN, "down" }, { ROTSQ_FORCE_ATTACK, "Force" },
		{ ROTSQ_IN_AIR, "in the air" }, { ROTSQ_COMMITTED, "bound" } };
	int	i;

	out[0] = 0;
	for ( i = 0; i < (int)ARRAY_LEN( kinds ); i++ )
	{
		if ( BG_RotsHasFlag( sim, kinds[i].flag ) )
		{
			Q_strcat( out, size, va( "%s%s", out[0] ? ", " : "", kinds[i].name ) );
		}
	}
	return out[0] ? out : "free";
}

// The lines, parted by |
static void Watch_Text( const rotsData_t *data, const rotsFight_t *fight, const rotsFight_t *partner, char *out, int size )
{
	const rotsSim_t		*sim = &fight->sim;
	const rotsCell_t	*score = BG_RotsVarAt( data, (rotsSim_t *)sim, 0x364 );
	char				names[256];
	int					i;

	Com_sprintf( out, size, "server: %s %d, %s, frame %.0f, by %s, state %d", ROTS_STRING( data, data->classes[sim->cls].name ), sim->entity,
		BG_RotsSequenceName( data, sim->cls, sim->slot ), sim->frame, BG_RotsLinkName( sim->startedBy ), sim->state );
	Q_strcat( out, size, va( "|%s; combination %d, recovery %d, blades %d, limbs %X", Kinds( sim, names, sizeof( names ) ), combos[sim->entity].count,
		sim->recovery, sim->bladesOn, sim->limbsOn ) );
	Q_strcat( out, size, va( "|health %.0f of %.0f, Force %.0f, rating %.0f", sim->health, sim->healthMax, sim->force, sim->rating ) );
	if ( partner )
	{
		Q_strcat( out, size, va( "|%s %d: %s, frame %.0f", sim->leads ? "leads" : "follows", partner->sim.entity,
			BG_RotsSequenceName( data, partner->sim.cls, partner->sim.slot ), partner->sim.frame ) );
		Q_strcat( out, size, va( "|struggle: score %.1f, window %d, %d ticks", score ? score->f : 0.0f, BG_RotsVarInt( data, sim, ROTSR_LOCK_WINDOW ),
			BG_RotsVarInt( data, sim, ROTSR_LOCK_TICKS ) ) );
	}
	if ( sim->windows )
	{
		Q_strcat( out, size, va( "|others may answer with: %s", BG_RotsWindowNames( data, sim->windows, names, sizeof( names ) ) ) );
	}
	for ( i = WATCH_NEWS - 1; i >= 0; i-- )
	{
		if ( news[i].time && level.time - news[i].time < WATCH_NEWS_MSEC )
		{
			Q_strcat( out, size, va( "|%.1f s ago: %s", ( level.time - news[i].time ) * 0.001f, news[i].text ) );
		}
	}
	for ( ; *out; out++ )
	{
		if ( *out == '"' || *out == '\n' )
		{
			*out = ' ';
		}
	}
}

// The end of a server frame.
void G_RotsWatchFrame( const rotsData_t *data )
{
	char	text[900];		// a command to a client has 1022 characters at most
	int		i;

	for ( i = 0; numWatching && i < level.maxclients; i++ )
	{
		const gentity_t		*ent = &g_entities[i];
		const rotsFight_t	*fight;

		if ( !watching[i].on )
		{
			continue;
		}
		if ( !ent->inuse || ent->client->pers.connected == CON_DISCONNECTED )
		{
			watching[i].on = qfalse;
			numWatching--;
			continue;
		}
		fight = level.time < watching[i].next && level.time > watching[i].next - WATCH_MSEC ? NULL : G_RotsFight( ent->client->ps.clientNum );
		if ( !fight )
		{
			continue;
		}
		watching[i].next = level.time + WATCH_MSEC;
		Watch_Text( data, fight, fight->sim.partner >= 0 ? G_RotsFight( fight->sim.partner ) : NULL, text, sizeof( text ) );
		trap->SendServerCommand( i, va( "rotsd \"%s\"", text ) );
	}
}
