/*
===========================================================================
Copyright (C) 2026, NicJK contributors

This file is part of the NicJK source code.

NicJK is free software; you can redistribute it and/or modify it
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

// The computer fighters of ai_rots.c without the engine: their commands go through the key reading of the game
// (bg_pmove_rots.c) to the fighters of duel.c.
//
//	bots ROTS.DAT							all checks
//	bots ROTS.DAT fight CLASS CLASS [MINUTES] [SKILL] [SEED]	what the first one plays, and how it ends

#include "game/b_local.h"
#include "game/bg_local.h"

#include "../../codemp/game/ai_rots.c"

// ---- what the two files want from the engine ----

pmove_t		*pm;
pml_t		pml;
bgEntity_t	*pm_entSelf, *pm_entVeh;

int			c_pmove;

// the movement itself is never asked for
static void PM_WaterEvents( void ) {}
void PM_SetWaterLevel( void ) {}
void PM_UpdateViewAngles( playerState_t *ps, const usercmd_t *cmd ) { (void)ps; (void)cmd; }
void PM_ClipVelocity( vec3_t in, vec3_t normal, vec3_t out, float overbounce ) { (void)normal; (void)overbounce; VectorCopy( in, out ); }
void PM_AddTouchEnt( int entity ) { (void)entity; }
bgEntity_t *PM_BGEntForNum( int entity ) { (void)entity; return NULL; }
float vectoyaw( const vec3_t direction ) { return RAD2DEG( atan2f( direction[1], direction[0] ) ); }
qboolean BG_SaberInAttack( int move ) { (void)move; return qfalse; }
static void PM_AddEventWithParm( int newEvent, int parm ) { (void)newEvent; (void)parm; }
static int PM_CorrectAllSolid( trace_t *trace ) { (void)trace; return qfalse; }

#include "../../codemp/game/bg_pmove_rots.c"

#define main duel_main
#define bots duel_bots
#include "duel.c"
#undef bots
#undef main

level_locals_t	level;
gentity_t		g_entities[MAX_ENTITIESTOTAL];
npcStatic_t		NPCS;
vmCvar_t		g_npcspskill;
gameImport_t	*trap;

static gameImport_t	import;
static gclient_t	clients[MAX_BODIES];
static gNPC_t		npcs[MAX_BODIES];
static rotsPm_t		pms[MAX_BODIES];
static rotsMover_t	movers[MAX_BODIES];
static int			walks;			// how often the path finding was asked
static gentity_t	*walksTo;

// The map: a floor everywhere but between two values of x, a slope or stairs along x, and a wall that stops the eyes.
static struct {
	float		gapFrom, gapTo;
	float		slope, slopeEnds, rise;		// begins there; so many units up for each along
	float		stairs;						// height of one, 0 = smooth
	float		wall;
	qboolean	teams;
} map;

static float Floor_At( float x ) {
	const float	up = map.rise ? ( Com_Clamp( map.slope, map.slopeEnds, x ) - map.slope ) * map.rise : 0.0f;

	return FLOOR + ( map.stairs ? floorf( up / map.stairs ) * map.stairs : up );
}

static void Map_Trace( trace_t *out, const vec3_t start, const vec3_t mins, const vec3_t maxs, const vec3_t end, int pass, int mask,
	int capsule, int lod, int radius ) {
	const float	low = mins ? mins[0] : 0.0f, high = maxs ? maxs[0] : 0.0f, foot = mins ? mins[2] : 0.0f;

	const float	ground = Floor_At( start[0] );

	(void)pass; (void)mask; (void)capsule; (void)lod; (void)radius;
	memset( out, 0, sizeof( *out ) );
	VectorCopy( end, out->endpos );
	out->fraction = 1.0f;
	out->entityNum = ENTITYNUM_NONE;
	if ( map.wall && ( start[0] - map.wall ) * ( end[0] - map.wall ) < 0.0f ) {
		out->fraction = ( map.wall - start[0] ) / ( end[0] - start[0] );
		out->entityNum = ENTITYNUM_WORLD;
	}
	else if ( mins && start[2] + foot < ground ) {
		out->startsolid = qtrue;
		out->fraction = 0.0f;
		VectorCopy( start, out->endpos );
	}
	else if ( mins && end[2] + foot < ground && !( start[0] + low > map.gapFrom && start[0] + high < map.gapTo ) ) {
		out->fraction = ( start[2] + foot - ground ) / ( start[2] - end[2] );
		out->endpos[2] = ground - foot;
		out->entityNum = ENTITYNUM_WORLD;
	}
}

static void QDECL Engine_Print( const char *format, ... ) { (void)format; }

const rotsPm_t *BG_RotsFighter( int entity ) { return entity >= 0 && entity < MAX_BODIES && pms[entity].data ? &pms[entity] : NULL; }
qboolean G_RotsMayHurt( const gentity_t *attacker, const gentity_t *target ) { return (qboolean)( attacker != target ); }	// friendly fire is on
void G_RotsBringDown( int entity, qboolean lies ) { (void)entity; (void)lies; }
qboolean OnSameTeam( gentity_t *one, gentity_t *other ) { return (qboolean)( map.teams && one != other ); }
qboolean NPC_ValidEnemy( gentity_t *ent ) { return (qboolean)( ent->health > 0 ); }
void NPC_ClearGoal( void ) { NPCS.NPCInfo->goalEntity = NPCS.NPCInfo->lastGoalEntity; NPCS.NPCInfo->lastGoalEntity = NULL; }
gentity_t *UpdateGoal( void ) { return NPCS.NPCInfo->goalEntity; }
qboolean NPC_UpdateAngles( qboolean pitch, qboolean yaw ) { (void)pitch; (void)yaw; return qtrue; }
qboolean NPC_MoveToGoal( qboolean straight ) { (void)straight; walks++; walksTo = NPCS.NPCInfo->goalEntity; NPCS.ucmd.forwardmove = 127; return qtrue; }

static usercmd_t	thought;		// what an NPC has sent
void ClientThink( int clientNum, usercmd_t *cmd ) { (void)clientNum; thought = *cmd; }

// ---- the frame ----

static usercmd_t	commands[MAX_BODIES];

static void Entity_Show( int i ) {
	gentity_t		*ent = &g_entities[i];
	playerState_t	*ps = &clients[i].ps;

	VectorCopy( duel.bodies[i].origin, ps->origin );
	ps->origin[2] += 24.0f;
	ps->groundEntityNum = duel.bodies[i].origin[2] <= FLOOR + 1.0f ? ENTITYNUM_WORLD : ENTITYNUM_NONE;
	ps->stats[STAT_HEALTH] = ent->health = (int)ceilf( duel.bodies[i].fight.sim.health * 0.1f );
	ps->viewheight = 40;
}

static void Bots_Begin( rotsData_t *data, const char *one, const char *two, float distance, int seed ) {
	const int	classes[2] = { Class_ByName( data, one ), Class_ByName( data, two ) };
	int			i;

	Rand_Init( seed );
	Duel_Begin( data, classes, 2, distance );
	memset( &map, 0, sizeof( map ) );
	memset( bots, 0, sizeof( bots ) );
	memset( clients, 0, sizeof( clients ) );
	memset( npcs, 0, sizeof( npcs ) );
	memset( commands, 0, sizeof( commands ) );
	memset( g_entities, 0, sizeof( g_entities[0] ) * MAX_BODIES );
	level.time = BG_RotsTickTime( duel.tick );
	level.num_entities = 2;
	walks = 0;
	walksTo = NULL;
	import.Trace = Map_Trace;
	import.Print = Engine_Print;
	trap = &import;
	for ( i = 0; i < 2; i++ ) {
		g_entities[i].s.number = i;
		g_entities[i].s.eType = ET_PLAYER;
		g_entities[i].inuse = qtrue;
		g_entities[i].client = &clients[i];
		VectorSet( g_entities[i].r.mins, -ROTS_BOX, -ROTS_BOX, -24.0f );
		VectorSet( g_entities[i].r.maxs, ROTS_BOX, ROTS_BOX, 40.0f );
		clients[i].ps.clientNum = i;
		BG_RotsClearMover( &movers[i] );
		pms[i].data = data;
		pms[i].sim = &duel.bodies[i].fight.sim;
		pms[i].mover = &movers[i];
		Entity_Show( i );
	}
}

static qboolean Bot_Think( int i, float skill ) {
	usercmd_t	*cmd = &commands[i];

	memset( cmd, 0, sizeof( *cmd ) );
	return G_RotsBotCommand( i, skill, cmd, clients[i].ps.viewangles );
}

// A server frame of 25 ms: the commands are there, the ticks of the frame run. Who is a player presses the keys of "commands".
static void Bots_Frame( void ) {
	int	i;

	level.time += 25;
	level.framenum++;
	for ( i = 0; i < 2; i++ ) {
		clients[i].ps.viewangles[YAW] = SHORT2ANGLE( commands[i].angles[YAW] );
		Rots_ReadCommand( &movers[i], &commands[i] );
	}
	while ( duel.tick < BG_RotsTickAt( level.time ) ) {
		rotsPad_t	pads[MAX_BODIES];

		memset( pads, 0, sizeof( pads ) );
		for ( i = 0; i < 2; i++ ) {
			Rots_ReadPad( &movers[i], &clients[i].ps, &commands[i], &pads[i] );
		}
		Duel_Tick( pads );
	}
	for ( i = 0; i < 2; i++ ) {
		Entity_Show( i );
	}
}

static const char *Playing( int i ) {
	return Slot_Name( &duel.bodies[i].fight.sim, duel.bodies[i].fight.sim.slot );
}

static qboolean Starts_With( const char *text, const char *with ) {
	return (qboolean)!strncmp( text, with, strlen( with ) );
}

static void Again( int i, float distance ) {
	const rotsRulesEnv_t	rules = Duel_Rules();
	body_t					*body = &duel.bodies[i];
	const int				cls = body->fight.sim.cls;

	BG_RotsFightLeave( duel.data, &rules, &body->fight );
	VectorClear( body->step );
	VectorSet( body->origin, duel.bodies[1 - i].origin[0] + distance, duel.bodies[1 - i].origin[1], FLOOR );
	BG_RotsSpawn( duel.data, &body->fight.sim, &body->env, cls, i, 180.0f, duel.tick );
	body->fight.done = duel.tick;
	BG_RotsFightInit( &body->fight );
	BG_RotsClearMover( &movers[i] );
	memset( &bots[i], 0, sizeof( bots[i] ) );
	Entity_Show( i );
}

// ---- the checks ----

typedef struct fightResult_s {
	int		deaths[2], landed[2], blocked[2];
	int		longest;				// ticks in one sequence
	char	longestName[64];
	int		played[4096];			// by the first one
	int		early;					// finishers on somebody who was not ready
	int		parried;
	int		leaves;					// frames in which one of them gives up the fight. The floor is flat and empty
	int		tries[2], gives[2];		// charged and jump attacks: the keys pressed without a disturbance, and the moves that came
	int		lies;					// ticks on the ground, at most
} fightResult_t;

// Pressed the keys of a charged (0) or a jump attack (1)?
static int Special_Combo( const rotsBot_t *bot ) {
	return bot->combo[0] == 'S' ? 0 : bot->combo[0] == 'r' ? 1 : -1;
}

static int Special_Move( const char *name ) {
	return strstr( name, "Fury_" ) || strstr( name, "Focus_" ) || strstr( name, "Valor" ) || !strcmp( name, "Mace_Atk_Special1" ) ? 0
		: Starts_With( name, "JF" ) || Starts_With( name, "JS" ) || strstr( name, "JumpF_" ) ? 1 : -1;
}

static void Bots_Fight( rotsData_t *data, const char *one, const char *two, float minutes, float skill, int seed, fightResult_t *out ) {
	const int	frames = (int)( minutes * 2400.0f );
	uint16_t	starts[2] = { 0, 0 };
	int64_t		since[2], lives;		// the second one has been alive since then
	int			numLog, i, k, tried = -1, triedEnds = 0;

	memset( out, 0, sizeof( *out ) );
	Bots_Begin( data, one, two, 300.0f, seed );
	since[0] = since[1] = lives = duel.tick;
	numLog = duel.numLog;
	for ( i = 0; i < frames; i++ ) {
		const qboolean	ready = (qboolean)( duel.bodies[1].fight.sim.critical || duel.bodies[1].fight.sim.dead || duel.tick - lives < 60 );
		const qboolean	alive = (qboolean)( !duel.bodies[0].fight.sim.dead && !duel.bodies[1].fight.sim.dead
			&& g_entities[0].health > 0 && g_entities[1].health > 0 );
		const int		at = bots[0].at;

		for ( k = 0; k < 2; k++ ) {
			out->leaves += !Bot_Think( k, skill ) && alive;
		}
		if ( bots[0].at == 1 && !at && Special_Combo( &bots[0] ) >= 0 ) {
			tried = Special_Combo( &bots[0] );
			triedEnds = level.time + 1500;
			out->tries[tried]++;
		}
		if ( level.time < triedEnds && ( BG_RotsHasFlag( &duel.bodies[0].fight.sim, ROTSQ_REACTION ) || duel.bodies[0].fight.sim.dead
			|| ( commands[0].buttons & BUTTON_BLOCK ) || !bots[0].combo[0] ) ) {
			out->tries[tried]--;		// struck, or gone over to the block
			triedEnds = 0;
		}
		Bots_Frame();
		out->parried = Q_max( out->parried, bots[0].parried );
		for ( k = 0; k < 2; k++ ) {
			const rotsSim_t	*sim = &duel.bodies[k].fight.sim;
			const int		ticks = (int)( duel.tick - since[k] );

			if ( sim->starts != starts[k] ) {
				starts[k] = sim->starts;
				since[k] = duel.tick;
				if ( k == 0 && level.time < triedEnds && Special_Move( Playing( 0 ) ) == tried ) {
					out->gives[tried]++;
					triedEnds = 0;
				} else if ( k == 0 && level.time < triedEnds && BG_RotsHasFlag( sim, ROTSQ_ATTACK ) && getenv( "ROTS_WHY" ) ) {
					printf( "      %s %d: %s after %d ms\n", bots[0].combo, bots[0].at, Playing( 0 ), 1500 - ( triedEnds - level.time ) );
				}
				if ( k == 0 ) {
					out->played[sim->slot]++;
					out->early += !ready && !duel.bodies[1].fight.sim.critical && strstr( Playing( 0 ), "Kill_" ) && !strstr( Playing( 0 ), "_GR" );
				}
			} else if ( ticks > out->longest && !sim->dead && !BG_RotsHasFlag( sim, ROTSQ_LOOPED ) && !BG_RotsHasFlag( sim, ROTSQ_IDLE ) ) {
				out->longest = ticks;
				Q_strncpyz( out->longestName, Playing( k ), sizeof( out->longestName ) );
			}
			if ( !sim->dead && BG_RotsHasFlag( sim, ROTSQ_KNOCKDOWN ) ) {
				out->lies = Q_max( out->lies, ticks );
			}
			if ( sim->dead && ticks > 120 ) {
				out->deaths[k]++;
				Again( k, 300.0f );
				since[k] = duel.tick;
				lives = k == 1 ? duel.tick : lives;
			}
		}
		for ( ; numLog < duel.numLog; numLog++ ) {
			const rotsHit_t	*hit = &duel.log[numLog % MAX_LOG].hit;

			if ( hit->attacker == 0 || hit->attacker == 1 ) {
				( hit->blocked ? out->blocked : out->landed )[hit->attacker]++;
			}
		}
	}
}

static int Played( const fightResult_t *result, const char *part ) {
	int	i, count = 0;

	for ( i = 0; i < 4096; i++ ) {
		if ( result->played[i] && strstr( Slot_Name( &duel.bodies[0].fight.sim, i ), part ) ) {
			count += result->played[i];
		}
	}
	return count;
}

static void Check_Fights( rotsData_t *data ) {
	static const char	*names[] = { "Anakin", "Obiwan", "Dooku", "Mace", "Yoda", "Grievous", "Vader", "Serra", "CinDrallig", "OldObiwan" };
	static fightResult_t	result;
	int						i, tries[2] = { 0, 0 }, gives[2] = { 0, 0 };

	for ( i = 0; i < (int)ARRAY_LEN( names ); i++ ) {
		const char	*foe = i == 1 ? "Anakin" : "Obiwan";

		Bots_Fight( data, names[i], foe, 6.0f, 3.0f, 11 + i, &result );
		printf( "%-10s against %-6s: lost %d won %d, landed %d of %d, parried %d of %d, longest %.1f s (%s), lies %.1f s, charged %d of %d, jumps %d of %d, finishers %d, shunts %d, locks %d, defences %d, heals %d\n",
			names[i], foe, result.deaths[0], result.deaths[1], result.landed[0], result.landed[0] + result.blocked[0],
			result.blocked[1], result.landed[1] + result.blocked[1], result.longest / 60.0f, result.longestName, result.lies / 60.0f,
			result.gives[0], result.tries[0], result.gives[1], result.tries[1],
			Played( &result, "Kill_" ), Played( &result, "Shunt" ), Played( &result, "SaberLock_" ), Played( &result, "ForceDefense" ), Played( &result, "ForceHeal" ) );
		if ( i != 4 && i != 5 ) {	// Yoda and Grievous have neither
			tries[0] += result.tries[0];
			tries[1] += result.tries[1];
			gives[0] += result.gives[0];
			gives[1] += result.gives[1];
		}
		if ( result.leaves ) {
			Fail( "%s or %s gives up a fight on a flat floor (%d frames)", names[i], foe, result.leaves );
		}
		if ( !result.blocked[1] && i != 5 ) {
			Fail( "%s never blocks a blow", names[i] );
		}
		if ( result.lies > 60 * 5 ) {
			Fail( "%s or %s does not get up (%d ticks)", names[i], foe, result.lies );
		}
		if ( result.early ) {
			Fail( "%s uses a finisher on somebody who is not ready (%d times)", names[i], result.early );
		}
		if ( result.longest > 60 * 9 ) {
			Fail( "%s hangs in %s", names[i], result.longestName );
		}
		if ( !result.deaths[0] && !result.deaths[1] ) {
			Fail( "%s and %s cannot finish each other", names[i], foe );
		}
		if ( i == 5 && ( !Played( &result, "Charge" ) || !Played( &result, "Dash" ) ) ) {
			Fail( "Grievous never rolls" );
		}
	}
	printf( "charged attacks: %d of %d tries, jump attacks: %d of %d\n", gives[0], tries[0], gives[1], tries[1] );
	if ( gives[0] * 10 < tries[0] * 7 || gives[1] * 10 < tries[1] * 7 || !gives[0] || !gives[1] ) {
		Fail( "charged or jump attacks seldom come" );
	}
}

// Both press strong, the second a little later: a saber lock. Then one is a bot and the other one taps six times a second.
static void Check_Lock( rotsData_t *data ) {
	int	who, round, won[2] = { 0, 0 }, locks = 0;

	for ( who = 0; who < 2; who++ ) {
		for ( round = 0; round < 6; round++ ) {
			qboolean	locked = qfalse;
			int			i;

			Bots_Begin( data, "Anakin", "Obiwan", 60.0f, 100 + round );
			for ( i = 0; i < 500; i++ ) {
				const qboolean	lock = (qboolean)( In_Lock( &pms[0] ) && In_Lock( &pms[1] ) );

				locked |= lock;
				memset( commands, 0, sizeof( commands ) );
				commands[0].buttons = i >= 10 && i < 13 ? BUTTON_ALT_ATTACK : 0;
				commands[1].buttons = i >= 12 && i < 15 ? BUTTON_ALT_ATTACK : 0;
				commands[1].angles[YAW] = ANGLE2SHORT( 180.0f );
				if ( lock ) {
					commands[1 - who].buttons = i % 7 < 3 ? BUTTON_ATTACK : 0;
					Bot_Think( who, 3.0f );
				}
				Bots_Frame();
				if ( Starts_With( Playing( who ), "SaberLockBreak" ) ) {
					won[who] += !strstr( Playing( who ), "React" );
					break;
				}
			}
			locks += locked;
		}
	}
	printf( "saber locks: %d, won by the bot as the one who starts it %d, as the other %d of 6\n", locks, won[1], won[0] );
	if ( locks != 12 || won[0] < 5 || won[1] < 5 ) {
		Fail( "a bot does not fight in a saber lock" );
	}
}

// The other one: "distance" game units along x, "up" map units higher, on firm ground, without a key.
static void Pin( float distance, float up ) {
	VectorSet( duel.bodies[1].origin, duel.bodies[0].origin[0] + distance * ROTS_UNIT, duel.bodies[0].origin[1], FLOOR );
	VectorClear( duel.bodies[1].step );
	Entity_Show( 1 );
	clients[1].ps.origin[2] += up;
	clients[1].ps.groundEntityNum = ENTITYNUM_WORLD;
	memset( &commands[1], 0, sizeof( commands[1] ) );
	commands[1].angles[YAW] = ANGLE2SHORT( 180.0f );
}

// With the enemy far away, and with nobody in sight.
static void Check_Heal( rotsData_t *data ) {
	int	hidden;

	for ( hidden = 0; hidden < 2; hidden++ ) {
		int		i, healing = 0;
		float	most = 0.0f;

		Bots_Begin( data, "Anakin", "Obiwan", 450.0f, 5 );
		duel.bodies[0].fight.sim.health = duel.bodies[0].fight.sim.healthMax * 0.3f;
		map.wall = hidden ? duel.bodies[0].origin[0] + 100.0f : 0.0f;
		for ( i = 0; i < 1200; i++ ) {
			Pin( 450.0f, 0.0f );
			if ( !Bot_Think( 0, 3.0f ) ) {
				memset( &commands[0], 0, sizeof( commands[0] ) );
			}
			Bots_Frame();
			healing += strstr( Playing( 0 ), "ForceHeal" ) != NULL;
			most = Q_max( most, duel.bodies[0].fight.sim.health );
		}
		printf( "healing with the enemy %s: %d of %d frames, health 300 to %.0f\n", hidden ? "out of sight" : "far away", healing, i, most );
		if ( healing < 40 || most < duel.bodies[0].fight.sim.healthMax * ( hidden ? 0.6f : 0.45f ) ) {
			Fail( "a bot does not heal itself" );
		}
	}
}

// The own lightning, stun, grasp and saber throw are no obstacle, although nobody walks meanwhile.
static void Check_Own_Force( rotsData_t *data ) {
	static const char	*names[] = { "Anakin", "Obiwan", "Dooku", "Mace", "Yoda", "Grievous", "Vader", "Serra", "CinDrallig", "OldObiwan" };
	int					c, i, force = 0;

	for ( c = 0; c < (int)ARRAY_LEN( names ); c++ ) {
		int	leaves = 0;

		Bots_Begin( data, names[c], "Obiwan", 250.0f, 7 + c );
		for ( i = 0; i < 2400 * 3; i++ ) {
			for ( int k = 0; k < 2; k++ ) {
				duel.bodies[k].fight.sim.health = duel.bodies[k].fight.sim.healthMax;
				duel.bodies[k].fight.sim.force = duel.bodies[k].fight.sim.forceMax;
			}
			Pin( 250.0f, 0.0f );
			leaves += !Bot_Think( 0, 3.0f );
			force += BG_RotsHasFlag( &duel.bodies[0].fight.sim, ROTSQ_FORCE_ATTACK );
			Bots_Frame();
		}
		if ( leaves ) {
			Fail( "%s takes the own Force for an obstacle (%d frames)", names[c], leaves );
		}
	}
	printf( "fights at a distance: the Force is used in %d of %d frames\n", force, c * i );
	if ( !force ) {
		Fail( "no bot uses the Force" );
	}
}

// Dooku stands higher than a bot can climb and holds his lightning; then somebody strikes from a box beside it.
static void Check_Height( rotsData_t *data ) {
	static const float	heights[] = { 0.0f, 55.0f, 65.0f, 120.0f, 200.0f };
	static const float	boxes[] = { 0.0f, 58.0f, 62.0f, 72.0f };
	int					n, i;

	for ( n = 0; n < (int)ARRAY_LEN( heights ); n++ ) {
		int	defences = 0;

		Bots_Begin( data, "Anakin", "Dooku", 250.0f, 9 );
		for ( i = 0; i < 2400; i++ ) {
			rotsSim_t	*sim = &duel.bodies[0].fight.sim;

			duel.bodies[1].fight.sim.force = duel.bodies[1].fight.sim.forceMax;
			Pin( 250.0f, heights[n] );
			commands[1].buttons = i % 120 < 70 ? BUTTON_FORCE_LIGHTNING : 0;
			if ( !Bot_Think( 0, 5.0f ) ) {
				memset( &commands[0], 0, sizeof( commands[0] ) );
			}
			commands[0].forwardmove = commands[0].rightmove = 0;
			commands[0].buttons &= BUTTON_BLOCK;
			bots[0].holdEnds = 0;
			Bots_Frame();
			sim->health = sim->healthMax;
			sim->force = sim->forceMax;
			defences += Starts_With( Playing( 0 ), "ForceDefense" );
		}
		if ( defences < 600 ) {
			Fail( "lightning from %.0f units higher: only %d of 2400 frames of defence", heights[n], defences );
		}
	}
	for ( n = 0; n < (int)ARRAY_LEN( boxes ); n++ ) {
		int	numLog, blows = 0;

		Bots_Begin( data, "Anakin", "Obiwan", 60.0f, 21 );
		numLog = duel.numLog;
		for ( i = 0; i < 2400; i++ ) {
			Pin( 60.0f, 0.0f );
			duel.bodies[1].origin[2] = FLOOR + boxes[n];
			Entity_Show( 1 );
			clients[1].ps.groundEntityNum = ENTITYNUM_WORLD;
			if ( !Bot_Think( 0, 3.0f ) ) {
				memset( &commands[0], 0, sizeof( commands[0] ) );
			}
			Bots_Frame();
			duel.bodies[1].fight.sim.health = duel.bodies[1].fight.sim.healthMax;
			for ( ; numLog < duel.numLog; numLog++ ) {
				blows += duel.log[numLog % MAX_LOG].hit.attacker == 0;
			}
		}
		if ( blows < 10 ) {
			Fail( "somebody on a box of %.0f units is struck %d times in a minute", boxes[n], blows );
		}
	}
	printf( "higher and lower enemies looked at\n" );
}

// A gap between the two; the enemy jumps on the spot.
static void Check_Gap( rotsData_t *data ) {
	static const int	air[] = { 0, 800, 1500 }, ground[] = { 1000, 500, 1000 };
	int					n, i;

	for ( n = 0; n < (int)ARRAY_LEN( air ); n++ ) {
		float	start;

		Bots_Begin( data, "Anakin", "Obiwan", 420.0f, 3 );
		start = duel.bodies[0].origin[0];
		map.gapFrom = start + 80.0f;
		map.gapTo = start + 280.0f;
		for ( i = 0; i < 2400; i++ ) {
			Pin( 420.0f, 0.0f );
			duel.bodies[1].origin[0] = start + 360.0f;
			Entity_Show( 1 );
			if ( ( i * 25 + air[n] ) % ( air[n] + ground[n] ) < air[n] ) {
				clients[1].ps.origin[2] += 40.0f;
				clients[1].ps.groundEntityNum = ENTITYNUM_NONE;
			}
			if ( !Bot_Think( 0, 3.0f ) ) {
				memset( &commands[0], 0, sizeof( commands[0] ) );		// the normal code would go another way
			}
			Bots_Frame();
			if ( duel.bodies[0].origin[0] - ROTS_BOX > map.gapFrom ) {
				Fail( "an enemy who jumps (%d ms) lures a bot into a gap after %.1f s (%s)", air[n], i * 0.025f, Playing( 0 ) );
				break;
			}
		}
	}
	printf( "gaps looked at\n" );
}

// Somebody who is nearly dead and only holds his block.
static void Check_Last_Block( rotsData_t *data ) {
	static const char	*names[] = { "Anakin", "Obiwan", "Dooku", "Mace", "Yoda", "Grievous", "Vader", "Serra", "CinDrallig", "OldObiwan" };
	float				longest = 0.0f;
	int					c, i;

	for ( c = 0; c < (int)ARRAY_LEN( names ); c++ ) {
		Bots_Begin( data, names[c], "Obiwan", 100.0f, 270 + c );
		duel.bodies[1].fight.sim.health = duel.bodies[1].fight.sim.healthMax * 0.05f;
		for ( i = 0; i < 2400 * 5 && !duel.bodies[1].fight.sim.dead; i++ ) {
			vec3_t	way, angles;

			VectorSubtract( clients[0].ps.origin, clients[1].ps.origin, way );
			vectoangles( way, angles );
			memset( &commands[1], 0, sizeof( commands[1] ) );
			commands[1].buttons = BUTTON_BLOCK;
			commands[1].angles[YAW] = ANGLE2SHORT( angles[YAW] );
			duel.bodies[0].fight.sim.health = duel.bodies[0].fight.sim.healthMax;
			Bot_Think( 0, 3.0f );
			Bots_Frame();
		}
		longest = Q_max( longest, i * 0.025f );
		if ( i > 2400 * 1.5f ) {
			Fail( "%s needs %.0f s for somebody who is nearly dead and holds his block", names[c], i * 0.025f );
		}
	}
	printf( "nearly dead behind a block: %.0f s at most\n", longest );
}

// A defence is no attack: nobody answers it with a defence.
static void Check_Two_Defences( rotsData_t *data ) {
	rotsSim_t	*sim;
	int			i, slot;

	Bots_Begin( data, "Anakin", "Obiwan", 250.0f, 4 );
	sim = &duel.bodies[1].fight.sim;
	slot = Slot_Named( data, sim->cls, "ForceDefense_Loop" );
	sim->slot = (uint16_t)slot;
	sim->flags[0] = BG_RotsSeq( data, sim->cls, slot )->flags[0];
	sim->flags[1] = BG_RotsSeq( data, sim->cls, slot )->flags[1];
	sim->target = 0;
	if ( !BG_RotsHasFlag( sim, ROTSQ_FORCE_ATTACK ) ) {
		Fail( "ForceDefense_Loop has no flag for the Force" );
	}
	for ( i = 0; i < 400; i++ ) {
		level.time += 25;
		Think_Defence( &bots[0], Character( &pms[0] ), 5.0f, &pms[0], &pms[1] );
		if ( bots[0].blockUntil ) {
			Fail( "a bot defends against a defence" );
			break;
		}
	}
}

// The word of the second layer goes through a float; no pattern may be changed there.
static void Check_Word( void ) {
	playerState_t	ps, copy;
	uint32_t		word = 1;
	int				i;

	memset( &ps, 0, sizeof( ps ) );
	for ( i = 0; i < 100000; i++ ) {
		word = i < 256 ? 0x7F800000u + (uint32_t)i * 0x00010001u : word * 1664525u + 1013904223u;
		BG_RotsLayerToState( (int)word, &ps );
		copy = ps;
		if ( BG_RotsLayerFromState( &copy ) != (int)word ) {
			Fail( "the word %08X of the second layer is changed on its way", word );
			break;
		}
	}
}

// Dooku holds his lightning on a bot, and on somebody who does nothing.
static void Check_Lightning( rotsData_t *data ) {
	float	lost[3] = { 0, 0, 0 };
	int		defences = 0, mode, i;

	for ( mode = 0; mode < 3; mode++ ) {
		const float	skill = mode == 1 ? 1.0f : 5.0f;

		Bots_Begin( data, "Anakin", "Dooku", 250.0f, 9 );
		for ( i = 0; i < 4800; i++ ) {
			rotsSim_t	*sim = &duel.bodies[0].fight.sim;
			float		before = sim->health;

			duel.bodies[1].fight.sim.force = duel.bodies[1].fight.sim.forceMax;
			VectorSet( duel.bodies[1].origin, duel.bodies[0].origin[0] + 250.0f * ROTS_UNIT, duel.bodies[0].origin[1], FLOOR );
			Entity_Show( 1 );
			memset( commands, 0, sizeof( commands ) );
			commands[1].angles[YAW] = ANGLE2SHORT( 180.0f );
			commands[1].buttons = i % 120 < 70 ? BUTTON_FORCE_LIGHTNING : 0;
			if ( mode ) {
				Bot_Think( 0, skill );
				bots[0].holdEnds = 0;
				commands[0].buttons &= BUTTON_BLOCK;
			}
			Bots_Frame();
			lost[mode] += Q_max( 0.0f, before - sim->health );
			sim->health = sim->healthMax;
			sim->force = sim->forceMax;
			defences += Starts_With( Playing( 0 ), "ForceDefense" );
		}
	}
	printf( "lightning: %.0f health a minute without an answer, %.0f with skill 1, %.0f with skill 5\n", lost[0] / 2, lost[1] / 2, lost[2] / 2 );
	if ( !defences || lost[1] > lost[0] || lost[2] > lost[0] * 0.5f ) {
		Fail( "a bot does not defend against lightning" );
	}
}

static void Check_Parries( rotsData_t *data ) {
	int	i, most = 0;

	Bots_Begin( data, "Anakin", "Obiwan", 60.0f, 3 );
	for ( i = 0; i < 2400; i++ ) {
		memset( &commands[1], 0, sizeof( commands[1] ) );
		commands[1].buttons = BUTTON_BLOCK;
		commands[1].angles[YAW] = ANGLE2SHORT( 180.0f );
		Bot_Think( 0, 3.0f );
		Bots_Frame();
		duel.bodies[1].fight.sim.health = duel.bodies[1].fight.sim.healthMax;
		most = Q_max( most, bots[0].parried );
	}
	printf( "blows that were blocked in a row: %d counted\n", most );
	if ( most < 4 ) {
		Fail( "blocked blows are not counted" );
	}
}

// Whom a bot fights and where it goes. Nothing moves here.
static void Check_Ways( rotsData_t *data ) {
	gentity_t	goal;
	int			i;

	Bots_Begin( data, "Anakin", "Obiwan", 300.0f, 1 );
	if ( !Bot_Think( 0, 3.0f ) || commands[0].forwardmove != 127 ) {
		Fail( "a bot does not go to its enemy" );
	}
	map.teams = qtrue;
	if ( Bot_Think( 0, 3.0f ) ) {
		Fail( "a bot fights its own team" );
	}
	map.teams = qfalse;
	level.time += 100;
	map.gapFrom = clients[0].ps.origin[0] + 25.0f;
	map.gapTo = clients[1].ps.origin[0] - 40.0f;
	if ( Bot_Think( 0, 3.0f ) ) {
		Fail( "a bot runs over an edge" );
	}
	map.gapFrom = map.gapTo = 0.0f;
	level.time += 600;
	if ( !Bot_Think( 0, 3.0f ) ) {
		Fail( "a bot does not come back to the straight way" );
	}
	level.time += 100;
	clients[1].ps.origin[2] += 100.0f;
	if ( Bot_Think( 0, 3.0f ) ) {
		Fail( "a bot goes straight to somebody on the floor above" );
	}
	clients[1].ps.groundEntityNum = ENTITYNUM_NONE;
	level.time += 600;
	if ( !Bot_Think( 0, 3.0f ) ) {
		Fail( "a bot leaves somebody who jumps" );
	}
	for ( i = 0; i < 4; i++ ) {		// a slope of 27 degrees and a flight of stairs, up and down
		map.slope = clients[0].ps.origin[0] + 40.0f;
		map.slopeEnds = map.slope + 180.0f;
		map.rise = i & 1 ? -0.5f : 0.5f;
		map.stairs = i & 2 ? 8.0f : 0.0f;
		Entity_Show( 1 );
		clients[1].ps.origin[2] = Floor_At( clients[1].ps.origin[0] ) + 24.0f;
		memset( bots, 0, sizeof( bots ) );
		if ( !Bot_Think( 0, 3.0f ) ) {
			Fail( "a bot does not go %s %s", i & 1 ? "down" : "up", i & 2 ? "stairs" : "a slope" );
		}
	}
	map.rise = map.stairs = 0.0f;
	Entity_Show( 1 );
	memset( bots, 0, sizeof( bots ) );
	for ( i = 0; i < 40 && Bot_Think( 0, 3.0f ); i++ ) {
		level.time += 25;		// stays where it is
	}
	if ( i < 20 || i == 40 ) {
		Fail( "a bot that something holds up goes on (%d frames)", i );
	}

	// NPCs
	Bots_Begin( data, "Anakin", "Obiwan", 120.0f, 1 );
	memset( &goal, 0, sizeof( goal ) );
	goal.inuse = qtrue;
	g_entities[0].s.eType = ET_NPC;
	g_entities[0].NPC = &npcs[0];
	NPCS.NPC = &g_entities[0];
	NPCS.NPCInfo = &npcs[0];
	NPCS.client = &clients[0];
	G_RotsNpcThink( &g_entities[0] );
	if ( g_entities[0].enemy != &g_entities[1] || walks ) {
		Fail( "an NPC does not see its enemy" );
	}
	map.wall = ( clients[0].ps.origin[0] + clients[1].ps.origin[0] ) * 0.5f;
	G_RotsNpcThink( &g_entities[0] );
	if ( !walks || walksTo != &g_entities[1] || !thought.forwardmove ) {
		Fail( "an NPC stands still when its enemy is behind a corner" );
	}
	g_entities[1].health = 0;
	walks = 0;
	G_RotsNpcThink( &g_entities[0] );
	if ( walks || g_entities[0].enemy ) {
		Fail( "an NPC goes after a dead enemy" );
	}
	npcs[0].goalEntity = &goal;
	G_RotsNpcThink( &g_entities[0] );
	if ( walks != 1 || walksTo != &goal ) {
		Fail( "an NPC does not go where a script sends it" );
	}
	g_entities[1].health = 100;		// an enemy comes and goes behind the corner on the way there
	map.wall = 0.0f;
	level.time += 600;
	G_RotsNpcThink( &g_entities[0] );
	map.wall = ( clients[0].ps.origin[0] + clients[1].ps.origin[0] ) * 0.5f;
	G_RotsNpcThink( &g_entities[0] );
	if ( walksTo != &g_entities[1] ) {
		Fail( "an NPC does not follow an enemy who hides" );
	}
	g_entities[1].health = 0;
	G_RotsNpcThink( &g_entities[0] );
	if ( walksTo != &goal ) {
		Fail( "an NPC forgets where a script has sent it" );
	}
	npcs[0].goalEntity = NULL;
	g_entities[1].health = 100;
	clients[0].leader = &g_entities[1];
	map.wall = 0.0f;
	map.teams = qtrue;
	clients[1].ps.origin[0] += 200.0f;
	G_RotsStandStill( qfalse );
	g_entities[1].inuse = qtrue;
	level.num_entities = 1;		// it is no enemy
	G_RotsNpcThink( &g_entities[0] );
	if ( walksTo != &g_entities[1] ) {
		Fail( "an NPC does not follow its leader" );
	}
	NPCS.NPC = NULL;

	{	// a vehicle belongs to who drives it
		static gentity_t	pilot;
		static Vehicle_t	vehicle;

		memset( &pilot, 0, sizeof( pilot ) );
		memset( &vehicle, 0, sizeof( vehicle ) );
		Bots_Begin( data, "Anakin", "Obiwan", 300.0f, 1 );
		g_entities[1].s.eType = ET_NPC;
		g_entities[1].m_pVehicle = &vehicle;
		clients[1].playerTeam = NPCTEAM_FREE;
		if ( Hostile( &g_entities[0], &g_entities[1] ) ) {
			Fail( "a bot fights an empty vehicle" );
		}
		vehicle.m_pPilot = (bgEntity_t *)&pilot;
		if ( !Hostile( &g_entities[0], &g_entities[1] ) ) {
			Fail( "a bot does not fight the vehicle of an enemy" );
		}
		map.teams = qtrue;
		if ( Hostile( &g_entities[0], &g_entities[1] ) ) {
			Fail( "a bot fights the vehicle of its own team" );
		}
	}
	printf( "ways and enemies looked at\n" );
}

// An open floor.
static void Open_Trace( trace_t *out, const vec3_t start, const vec3_t mins, const vec3_t maxs, const vec3_t end, int pass, int mask,
	int capsule, int lod, int radius ) {
	(void)mins; (void)maxs; (void)pass; (void)mask; (void)capsule; (void)lod; (void)radius;
	memset( out, 0, sizeof( *out ) );
	VectorCopy( end, out->endpos );
	out->fraction = end[2] < start[2] ? 0.5f : 1.0f;
	out->entityNum = ENTITYNUM_NONE;
}

// From every side to every quarter: a fighter who only walks gets there within three seconds and never through the target.
static void Check_Walk_Round( void ) {
	int		from, place, step, worst = 0;

	import.Trace = Open_Trace;
	trap = &import;
	g_entities[1].client = &clients[1];
	g_entities[1].s.number = 1;
	for ( from = 0; from < 360; from += 5 ) {
		for ( place = 1; place <= 4; place++ ) {
			float	nearest = 1000.0f;
			vec3_t	at;

			memset( bots, 0, sizeof( bots ) );
			firstQuarter[20] = 300.0f;
			bots[1].enemy = 21;
			bots[1].place = place;
			VectorSet( at, 150.0f * cosf( DEG2RAD( (float)from ) ), 150.0f * sinf( DEG2RAD( (float)from ) ), 0.0f );
			for ( step = 0; step < 120; step++ ) {
				usercmd_t	cmd;
				float		yaw;

				memset( &cmd, 0, sizeof( cmd ) );
				VectorCopy( at, clients[1].ps.origin );
				bots[1].range = sqrtf( at[0] * at[0] + at[1] * at[1] );
				bots[1].bearing = RAD2DEG( atan2f( at[1], at[0] ) );
				nearest = Q_min( nearest, bots[1].range );
				if ( fabsf( From_Quarter( &bots[1] ) ) <= 15.0f ) {
					break;
				}
				Walk_Round( &bots[1], &cmd, 200.0f );
				yaw = DEG2RAD( bots[1].bearing + 180.0f );		// he looks at the target; right is clockwise of ahead
				at[0] += ( cosf( yaw ) * cmd.forwardmove + sinf( yaw ) * cmd.rightmove ) / 127.0f * 250.0f * 0.025f;
				at[1] += ( sinf( yaw ) * cmd.forwardmove - cosf( yaw ) * cmd.rightmove ) / 127.0f * 250.0f * 0.025f;
			}
			worst = Q_max( worst, step );
			if ( step == 120 || nearest < 50.0f ) {
				Fail( "from %d degrees to quarter %d: %.0f degrees to go after %.1f s, nearest %.0f", from, place,
					From_Quarter( &bots[1] ), step * 0.025f, nearest );
			}
		}
	}
	printf( "into the quarters from every side: at most %.1f s\n", worst * 0.025f );
	memset( bots, 0, sizeof( bots ) );
}

// Six around one target: so many at work as the class allows, each in a quarter of his own; a closer one takes over.
static void Check_Places( void ) {
	static const int	most[] = { 4, 2, 1 };
	int					m, i, step;

	for ( m = 0; m < 3; m++ ) {
		int			count = 0, quarters = 0;
		qboolean	closer;

		memset( bots, 0, sizeof( bots ) );
		level.time = 10000;
		for ( step = 0; step < 4; step++, level.time += PLACE_MSEC ) {
			for ( i = 1; i <= 6; i++ ) {
				bots[i].lastTime = level.time;
				Take_Place( i, 20, 100.0f + i, 10.0f * i, most[m], 200.0f, qfalse );
			}
		}
		for ( i = 1; i <= 6; i++ ) {
			count += bots[i].place != 0;
			quarters |= bots[i].place ? 1 << bots[i].place : 0;
		}
		bots[7].lastTime = level.time;
		Take_Place( 7, 20, 50.0f, 200.0f, most[m], 200.0f, qfalse );
		closer = (qboolean)( bots[7].place != 0 );
		for ( step = 0, i = 1; i <= 7; i++ ) {
			step += bots[i].place != 0;
		}
		Take_Place( 8, 21, 300.0f, 0.0f, most[m], 200.0f, qfalse );		// another target has quarters of its own
		printf( "around one target, %d at most: %d at work, the closest in %d, then %d\n", most[m], count, closer, step );
		if ( count != most[m] || step != most[m] || !closer || !bots[8].place || quarters != ( most[m] == 4 ? 30 : quarters ) ) {
			Fail( "the quarters around a target are wrong" );
		}
	}
	memset( bots, 0, sizeof( bots ) );
}

int main( int argc, char **argv ) {
	rotsData_t	*data = argc > 1 ? Load( argv[1] ) : NULL;

	if ( !data ) {
		printf( "bots ROTS.DAT [fight CLASS CLASS [MINUTES] [SKILL] [SEED]]\n" );
		return 2;
	}
	if ( argc > 4 && !strcmp( argv[2], "fight" ) ) {
		static fightResult_t	result;
		int						i;

		Bots_Fight( data, argv[3], argv[4], argc > 5 ? (float)atof( argv[5] ) : 5.0f, argc > 6 ? (float)atof( argv[6] ) : 3.0f,
			argc > 7 ? atoi( argv[7] ) : 1, &result );
		for ( i = 0; i < 4096; i++ ) {
			if ( result.played[i] ) {
				printf( "%6d %s\n", result.played[i], Slot_Name( &duel.bodies[0].fight.sim, i ) );
			}
		}
		printf( "lost %d won %d, landed %d %d, blocked %d %d\n", result.deaths[0], result.deaths[1], result.landed[0], result.landed[1],
			result.blocked[0], result.blocked[1] );
	} else {
		Check_Ways( data );
		Check_Lock( data );
		Check_Word();
		Check_Places();
		Check_Walk_Round();
		Check_Two_Defences( data );
		Check_Heal( data );
		Check_Own_Force( data );
		Check_Height( data );
		Check_Gap( data );
		Check_Last_Block( data );
		Check_Lightning( data );
		Check_Parries( data );
		Check_Fights( data );
	}
	printf( "%d wrong\n", duel.errors );
	return duel.errors != 0;
}
