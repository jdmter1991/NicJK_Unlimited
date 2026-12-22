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

/*
Fighters of Revenge of the Sith against each other without the engine: the interpreter (bg_rots.c), the scripts' functions
(bg_rots_script.c, bg_rots_force.c) and the rules (bg_rots_rules.c) on an endless floor.

	duel rots.dat moves [class [victim]]		every attack of a class against somebody who stands there and somebody who blocks
	duel rots.dat areas							every move that sends out a blast or a shock wave
	duel rots.dat move class victim name [blocks [distance]]	one move, with everything that happens
	duel rots.dat play class class "input"		input for the first one, "-" and another input for the second, for example
												"10 fast, 30 fast, 60 +stalk, 120 -stalk, 130 strong, 150 stick 0"
	duel rots.dat shots [class]					blaster bolts from all sides, against no block, a held one, one raised late, the super one
	duel rots.dat random seed ticks [fighters]	wild input; the same twice must end the same

As in the game (bg_pmove_rots.c, g_rots.c) a tick ends only when the next one begins, and the rules look at it after that.
With "lag=6" before or after the other words every second fighter gets his ticks six at a time, as over a slow connection.

The result is 0 if nothing broke a rule: numbers out of range, somebody hit twice by the same swing, lost orders, pairs
that do not belong together, a difference between two equal runs.
*/

#include <stdio.h>
#include <stdarg.h>
#include "qcommon/q_shared.h"
#include "game/bg_rots.h"

#define MAX_BODIES		8
#define MAX_LOG			512
#define FLOOR			0.0f
#define LONGEST_WAIT	16		// ticks, more than the longest lag

typedef struct logHit_s {
	int64_t		tick;
	rotsHit_t	hit;
	uint16_t	starts;			// of the attacker's sequence
	uint16_t	slot;
	float		health;			// the victim's after it
} logHit_t;

typedef struct body_s {
	rotsFight_t	fight;
	rotsEnv_t	env;
	vec3_t		origin;
	vec3_t		velocity;
	vec3_t		step;			// map units, the way of the tick that runs
	qboolean	collides, flying;
	int			lag;			// ticks that come at once
	int			apart, single;	// ticks that a grip or a pair has been one-sided
	rotsPad_t	pads[ROTS_KEPT_TICKS];
	qboolean	used;
	qboolean	ghost;			// strikes, but nobody hits him
	uint16_t	down;
	uint16_t	shownSlot, shownStarts;
	int			shownPartner;
} body_t;

typedef struct duel_s {
	rotsData_t	*data;
	body_t		bodies[MAX_BODIES];
	int			count;
	int64_t		tick;			// that runs
	int64_t		judged;			// the one the rules look at
	float		wall;			// nobody gets past this x, 0 = no wall
	logHit_t	log[MAX_LOG];
	int			numLog;
	int			errors;
	int			spawned;		// volumes that were sent out
	int			ordersLeft;		// orders the rules do not know
	qboolean	loud;
} duel_t;

static duel_t	duel;
static int		lag;

// what q_shared.c wants of the engine
static void Print( const char *format, ... ) {
	va_list	list;

	va_start( list, format );
	vprintf( format, list );
	va_end( list );
}

static void NORETURN Stop( int level, const char *format, ... ) {
	va_list	list;

	(void)level;
	va_start( list, format );
	vprintf( format, list );
	va_end( list );
	exit( 2 );
}

void ( *Com_Printf )( const char *msg, ... ) = Print;
NORETURN_PTR void ( *Com_Error )( int level, const char *error, ... ) = Stop;

static void Fail( const char *format, ... ) {
	va_list	list;

	if ( duel.errors++ < 40 ) {
		printf( "  WRONG at tick %d: ", (int)duel.tick );
		va_start( list, format );
		vprintf( format, list );
		va_end( list );
		printf( "\n" );
	}
}

/*
===========================================================================
THE WORLD
===========================================================================
*/

static float World_Ground( void *user, const vec3_t origin, float reach ) {
	(void)user;
	return origin[2] - FLOOR <= reach ? Q_max( origin[2] - FLOOR, 0.0f ) : -1.0f;
}

static qboolean World_Blocked( void *user, const vec3_t from, const vec3_t to ) {
	(void)user;
	return duel.wall > 0.0f && ( from[0] > duel.wall ) != ( to[0] > duel.wall ) ? qtrue : qfalse;
}

static qboolean World_Other( void *user, int entity, rotsOther_t *out ) {
	const body_t	*body = entity >= 0 && entity < duel.count ? &duel.bodies[entity] : NULL;
	const rotsSim_t	*sim;
	float			scale;

	if ( !body || !body->used ) {
		return qfalse;
	}
	sim = &body->fight.sim;
	scale = duel.data->classes[sim->cls].scale * ROTS_UNIT;
	memset( out, 0, sizeof( *out ) );
	out->entity = entity;
	VectorCopy( body->origin, out->origin );
	VectorCopy( body->velocity, out->velocity );
	out->yaw = sim->yaw;
	out->radius = sim->bodyRadius * scale;
	out->height = sim->bodyHeight * scale;
	out->alive = !sim->dead;
	out->airborne = sim->airborne;
	out->enemy = body != (const body_t *)user;
	out->sim = sim;
	return qtrue;
}

static int World_Others( void *user, const vec3_t origin, float range, int *entities, int most ) {
	float	distances[MAX_BODIES];
	int		count = 0, i, k;

	for ( i = 0; i < duel.count; i++ ) {
		const float	distance = DistanceSquared( origin, duel.bodies[i].origin );

		if ( &duel.bodies[i] == user || !duel.bodies[i].used || distance > range * range || count == most ) {
			continue;
		}
		for ( k = count++; k > 0 && distances[k - 1] > distance; k-- ) {
			distances[k] = distances[k - 1];
			entities[k] = entities[k - 1];
		}
		distances[k] = distance;
		entities[k] = i;
	}
	return count;
}

static void World_Print( void *user, const char *text ) {
	if ( duel.loud ) {
		printf( "  %5d  %d says: %s\n", (int)duel.tick, (int)( (body_t *)user - duel.bodies ), text );
	}
}

/*
===========================================================================
THE RULES
===========================================================================
*/

static const char *Slot_Name( const rotsSim_t *sim, int slot ) {
	const rotsSeq_t	*seq = slot >= 0 && slot != ROTS_NONE ? BG_RotsSeq( duel.data, sim->cls, slot ) : NULL;

	return seq ? ROTS_STRING( duel.data, seq->name ) : "-";
}

static rotsFight_t *Rules_Fighter( void *user, int entity ) {
	(void)user;
	return entity >= 0 && entity < duel.count && duel.bodies[entity].used ? &duel.bodies[entity].fight : NULL;
}

static const rotsEnv_t *Rules_Asks( void *user, int entity ) {
	(void)user;
	return &duel.bodies[entity].env;
}

static qboolean Rules_MayHurt( void *user, int attacker, int victim ) {
	(void)user;
	return attacker != victim && !duel.bodies[victim].fight.sim.dead && !duel.bodies[victim].ghost ? qtrue : qfalse;
}

static void Rules_Hit( void *user, const rotsHit_t *hit ) {
	rotsSim_t	*victim = &duel.bodies[hit->victim].fight.sim;
	logHit_t	*line = &duel.log[duel.numLog % MAX_LOG];

	(void)user;
	if ( hit->damage < 0.0f || hit->damage > 20000.0f || hit->damage != hit->damage ) {
		Fail( "damage %f", hit->damage );
	}
	if ( hit->attacker == hit->victim && hit->damageType != 2 ) {
		Fail( "%d hits himself", hit->victim );
	}
	victim->health = Q_max( 0.0f, victim->health - hit->damage );
	if ( victim->health <= 0.0f ) {
		victim->dead = 1;
	}
	line->tick = duel.judged;
	line->hit = *hit;
	line->health = victim->health;
	if ( hit->attacker >= 0 && hit->attacker < duel.count ) {
		const rotsTick_t	*swing = &duel.bodies[hit->attacker].fight.ticks[duel.judged % ROTS_KEPT_TICKS];

		line->starts = swing->starts;		// he himself is farther by now
		line->slot = swing->slot;
	}
	duel.numLog++;
	if ( duel.loud ) {
		printf( "  %5d  %d hits %d: type %d, power %d, damage %.1f, left %.1f%s, %s reacts with %s\n", (int)duel.tick, hit->attacker, hit->victim, hit->damageType,
			hit->power, hit->damage, victim->health, hit->blocked ? ", blocked" : "", ROTS_STRING( duel.data, duel.data->classes[victim->cls].name ), Slot_Name( victim, hit->victimSlot ) );
		if ( hit->reaction ) {
			const rotsReact_t	*rule = hit->reaction;

			printf( "         rule %d: %d reactions, flags %X, first %s\n", (int)( rule - duel.data->rules ), rule->numReactions, rule->flags,
				rule->numReactions && !( rule->flags & ROTSRF_EVENT ) ? ROTS_STRING( duel.data, duel.data->names[duel.data->shorts[rule->firstReaction]] ) : "-" );
		}
	}
}

static qboolean Rules_HitOther( void *user, const rotsHit_t *hit ) {
	(void)user;
	Fail( "%d is taken for somebody of another kind", hit->victim );
	return qfalse;
}

static void Rules_Spawned( void *user, int entity, int index, const rotsObject_t *object ) {
	const rotsSpawned_t	*spawned = &duel.bodies[entity].fight.spawned[index];

	(void)user;
	duel.spawned += spawned->since && !spawned->burst;
	if ( duel.loud ) {
		printf( "  %5d  %d: %s %s at %.0f %.0f %.0f\n", (int)duel.tick, entity, ROTS_STRING( duel.data, object->name ), !spawned->since ? "ends" : spawned->burst ? "bursts" : "begins",
			spawned->origin[0], spawned->origin[1], spawned->origin[2] );
	}
}

static void Rules_Order( void *user, int entity, const rotsTick_t *tick, const rotsOrder_t *order ) {
	const rotsFunc_t	*func = &duel.data->funcs[order->func];

	(void)user;
	(void)tick;
	duel.ordersLeft++;
	if ( duel.loud ) {
		printf( "  %5d  %d asks for %s (%X), which the rules do not know\n", (int)duel.tick, entity, ROTS_STRING( duel.data, func->name ), func->address );
	}
}

/*
===========================================================================
ONE TICK
===========================================================================
*/

static void Body_Check( body_t *body, int entity ) {
	const rotsSim_t	*sim = &body->fight.sim;
	const float		numbers[] = { sim->frame, sim->yaw, sim->health, sim->force, sim->rating, body->origin[0], body->origin[1], body->origin[2],
						sim->velocity[0], sim->velocity[1], sim->velocity[2] };
	const rotsClip_t	*clip = BG_RotsClip( duel.data, sim->cls, sim->slot );
	size_t			i;

	for ( i = 0; i < ARRAY_LEN( numbers ); i++ ) {
		if ( !( fabsf( numbers[i] ) < 1000000.0f ) ) {
			Fail( "%d, %s: number %d is %f", entity, Slot_Name( sim, sim->slot ), (int)i, numbers[i] );
			return;
		}
	}
	if ( sim->health < 0.0f || sim->health > sim->healthMax || sim->force < 0.0f || sim->force > sim->forceMax || sim->rating < 0.0f || sim->rating > 1000.0f ) {
		Fail( "%d, %s: health %f of %f, Force %f of %f, rating %f", entity, Slot_Name( sim, sim->slot ), sim->health, sim->healthMax, sim->force, sim->forceMax, sim->rating );
	}
	if ( !BG_RotsSlot( duel.data, sim->cls, sim->slot ) ) {
		Fail( "%d stands in slot %d, which is empty", entity, sim->slot );
	} else if ( clip && ( sim->frame < -1.0f || sim->frame > clip->ticks + 1 ) ) {
		Fail( "%d, %s: frame %f of %d", entity, Slot_Name( sim, sim->slot ), sim->frame, clip->ticks );
	}
	// what a script has just taken hold of learns of it when the rules get to that tick
	body->apart = sim->held >= 0 && duel.bodies[sim->held].fight.sim.heldBy != entity ? body->apart + 1 : 0;
	if ( body->apart == LONGEST_WAIT ) {
		Fail( "%d holds %d, who is held by %d", entity, sim->held, duel.bodies[sim->held].fight.sim.heldBy );
	}
	body->single = sim->partner >= 0 && duel.bodies[sim->partner].fight.sim.partner != entity ? body->single + 1 : 0;
	if ( body->single == LONGEST_WAIT ) {
		Fail( "%d has the partner %d, who has the partner %d", entity, sim->partner, duel.bodies[sim->partner].fight.sim.partner );
	}
}

// The way of the running tick. qtrue: into the wall.
static qboolean Body_Move( body_t *body ) {
	const rotsSim_t	*sim = &body->fight.sim;
	qboolean		blocked = qfalse;
	vec3_t			before;
	int				i;

	VectorCopy( body->origin, before );
	VectorAdd( body->origin, body->step, body->origin );
	if ( World_Blocked( NULL, before, body->origin ) ) {
		body->origin[0] = before[0];
		blocked = qtrue;
	}
	for ( i = 0; i < duel.count && body->collides; i++ ) {
		body_t	*other = &duel.bodies[i];
		vec3_t	away;
		float	space, distance;

		if ( other == body || !other->used || !other->fight.sim.collides || i == sim->partner || fabsf( other->origin[2] - body->origin[2] ) > 60.0f ) {
			continue;
		}
		VectorSubtract( body->origin, other->origin, away );
		away[2] = 0.0f;
		space = ( sim->bodyRadius + other->fight.sim.bodyRadius ) * ROTS_UNIT;
		distance = VectorNormalize( away );
		if ( distance > 0.0f && distance < space ) {
			VectorMA( body->origin, space - distance, away, body->origin );
		}
	}
	if ( body->origin[2] <= FLOOR + ( body->flying || sim->airborne ? 0.0f : 8.0f ) ) {
		body->origin[2] = FLOOR;
	}
	for ( i = 0; i < 3; i++ ) {
		body->velocity[i] = ( body->origin[i] - before[i] ) * ROTS_TICKS;
	}
	return blocked;
}

// The held one of a pair goes where the pair wants him.
static void Body_FollowHolder( body_t *body ) {
	rotsSim_t	*sim = &body->fight.sim;
	rotsOther_t	holder;
	vec3_t		place;
	float		yaw;

	if ( World_Other( body, sim->partner, &holder ) && BG_RotsPairPlace( duel.data, sim, &holder, place, &yaw ) ) {
		sim->yaw = yaw;
		VectorClear( sim->velocity );
		VectorSubtract( place, body->origin, body->step );
		body->collides = qfalse;
		body->flying = qtrue;
		if ( fabsf( yaw ) > 180.0f || VectorLength( body->step ) > 200.0f ) {
			Fail( "%d, %s: the pair wants him %.0f units away, yaw %f", (int)( body - duel.bodies ), Slot_Name( sim, sim->slot ), VectorLength( body->step ), yaw );
		}
	}
}

// Rots_RunTick: ends the tick that ran and begins the next.
static void Body_Tick( body_t *body, const rotsPad_t *pad ) {
	rotsSim_t	*sim = &body->fight.sim;
	rotsTick_t	*record = &body->fight.ticks[sim->tick % ROTS_KEPT_TICKS];
	const int	entity = (int)( body - duel.bodies );
	rotsMove_t	move;
	qboolean	blocked = Body_Move( body );
	int			i;

	BG_RotsEndTick( duel.data, sim, body->origin, body->origin[2] <= FLOOR ? qtrue : qfalse, record );
	if ( record->tick != sim->tick ) {
		Fail( "%d: the record is of tick %d, not %d", entity, (int)record->tick, (int)sim->tick );
	}
	if ( record->lost ) {
		Fail( "%d, %s: %d orders found no place", entity, Slot_Name( sim, sim->slot ), record->lost );
	}
	if ( blocked ) {
		BG_RotsWall( duel.data, sim, &body->env, record, BG_RotsAngle( sim->yaw - ( body->origin[0] < duel.wall ? 0.0f : 180.0f ) ),
			VectorLength( body->step ) * ROTS_TICKS / ROTS_UNIT, qtrue, qtrue );
	}
	memset( &move, 0, sizeof( move ) );
	BG_RotsTick( duel.data, sim, &body->env, pad, &move, &body->fight.ticks[( sim->tick + 1 ) % ROTS_KEPT_TICKS] );
	for ( i = 0; i < 3; i++ ) {
		body->step[i] = move.step[i] + move.velocity[i] / ROTS_TICKS;
	}
	body->collides = move.collides;
	body->flying = move.flying;
	Body_FollowHolder( body );
}

static rotsRulesEnv_t Duel_Rules( void ) {
	rotsRulesEnv_t	rules;

	memset( &rules, 0, sizeof( rules ) );
	rules.env.rules = ROTSX_SERVER | ROTSX_RATING;
	rules.asks = Rules_Asks;
	rules.fighter = Rules_Fighter;
	rules.mayHurt = Rules_MayHurt;
	rules.hit = Rules_Hit;
	rules.hitOther = Rules_HitOther;
	rules.spawned = Rules_Spawned;
	rules.order = Rules_Order;
	return rules;
}

static void World_Asked( void *user, int entity ) {
	const rotsRulesEnv_t	rules = Duel_Rules();

	(void)user;
	BG_RotsPairOrders( duel.data, &rules, &duel.bodies[entity].fight );
}

// Rules_Run: takes every tick that all have behind them.
static void Duel_Judge( void ) {
	const rotsRulesEnv_t	rules = Duel_Rules();

	for ( ;; ) {
		int		order[MAX_BODIES];
		int64_t	tick = duel.tick, running = duel.tick;
		int		count = 0, i;

		for ( i = 0; i < duel.count; i++ ) {
			running = Q_min( running, duel.bodies[i].fight.sim.tick );
			tick = Q_min( tick, duel.bodies[i].fight.done + 1 );
		}
		if ( tick >= running ) {
			return;
		}
		for ( i = 0; i < duel.count; i++ ) {
			const int	entity = tick & 1 ? i : duel.count - 1 - i;

			if ( duel.bodies[entity].fight.done < tick ) {
				order[count++] = entity;
			}
		}
		duel.judged = tick;
		BG_RotsResolveTick( duel.data, &rules, order, count, tick );
	}
}

static void Duel_Tick( const rotsPad_t *pads ) {
	int	i;

	duel.tick++;
	for ( i = 0; i < duel.count; i++ ) {
		body_t	*body = &duel.bodies[i];

		body->pads[duel.tick % ROTS_KEPT_TICKS] = pads[i];
		while ( body->fight.sim.tick < duel.tick && ( !body->lag || !( duel.tick % body->lag ) ) ) {
			Body_Tick( body, &body->pads[( body->fight.sim.tick + 1 ) % ROTS_KEPT_TICKS] );
		}
	}
	Duel_Judge();
	for ( i = 0; i < duel.count; i++ ) {
		body_t			*body = &duel.bodies[i];
		const rotsSim_t	*sim = &body->fight.sim;

		Body_Check( body, i );
		if ( duel.loud && ( body->shownStarts != sim->starts || body->shownSlot != sim->slot ) ) {
			printf( "  %5d  %d: %s from frame %.0f, at %.0f %.0f %.0f\n", (int)duel.tick, i, Slot_Name( sim, sim->slot ), sim->frame, body->origin[0], body->origin[1], body->origin[2] );
			body->shownStarts = sim->starts;
			body->shownSlot = sim->slot;
		}
		if ( duel.loud && ( sim->partner != body->shownPartner || ( sim->partner >= 0 && !sim->leads && !( duel.tick % 10 ) ) ) ) {
			if ( sim->partner < 0 ) {
				printf( "  %5d  %d is free of %d\n", (int)duel.tick, i, body->shownPartner );
			} else {
				const body_t	*other = &duel.bodies[sim->partner];
				const float		angle = DEG2RAD( sim->yaw );
				vec3_t			way;

				VectorSubtract( other->origin, body->origin, way );
				printf( "  %5d  %d %s %d, who is %.1f ahead, %.1f to the left, %.1f above, turned by %.0f, at frame %.0f\n", (int)duel.tick, i, sim->leads ? "holds" : "is held by",
					sim->partner, way[0] * cosf( angle ) + way[1] * sinf( angle ), way[1] * cosf( angle ) - way[0] * sinf( angle ), way[2],
					BG_RotsAngle( other->fight.sim.yaw - sim->yaw ), sim->frame );
			}
			body->shownPartner = sim->partner;
		}
	}
}

static void Duel_Begin( rotsData_t *data, const int *classes, int count, float distance ) {
	const qboolean	loud = duel.loud;
	const int		errors = duel.errors;
	int				i;

	memset( &duel, 0, sizeof( duel ) );
	duel.data = data;
	duel.count = count;
	duel.tick = 1000;
	duel.loud = loud;
	duel.errors = errors;
	for ( i = 0; i < count; i++ ) {
		body_t	*body = &duel.bodies[i];

		body->used = qtrue;
		body->shownPartner = -1;
		body->env.user = body;
		body->env.ground = World_Ground;
		body->env.blocked = World_Blocked;
		body->env.other = World_Other;
		body->env.others = World_Others;
		body->env.print = World_Print;
		body->env.rules = ROTSX_SERVER | ROTSX_RATING;
		body->env.asked = World_Asked;
		body->lag = i & 1 ? lag : 0;
		// the first stands at 0 and looks along x, the second faces him, the others stand around him
		if ( i ) {
			const float	angle = DEG2RAD( ( i - 1 ) * 360.0f / ( count - 1 ) );

			VectorSet( body->origin, cosf( angle ) * distance, sinf( angle ) * distance, FLOOR );
		}
	}
	for ( i = 0; i < count; i++ ) {
		body_t	*body = &duel.bodies[i];

		BG_RotsSpawn( data, &body->fight.sim, &body->env, classes[i], i, i ? RAD2DEG( atan2f( -body->origin[1], -body->origin[0] ) ) : 0.0f, duel.tick );
		body->fight.done = duel.tick;
		BG_RotsFightInit( &body->fight );
	}
}

/*
===========================================================================
EVERY ATTACK
===========================================================================
*/

typedef struct result_s {
	int		hits, blocked, spawned;
	float	damage, most;
	int		first;			// tick of the first hit, 0 = none
	int		reaction;
	int		power;
} result_t;

// The same swing of the same blade meets somebody once. A blade that goes on anew within the sequence may meet him again.
// Each blade has a list of its own: who holds two may hit twice at once.
static void Check_Repeats( const char *name ) {
	int	i, k;

	for ( i = 1; i < Q_min( duel.numLog, MAX_LOG ); i++ ) {
		const logHit_t	*two = &duel.log[i];
		int				hits = 1;

		for ( k = i - 1; k >= 0 && duel.log[k].tick + 1 >= two->tick; k-- ) {
			const logHit_t	*one = &duel.log[k];

			hits += one->hit.attacker == two->hit.attacker && one->hit.victim == two->hit.victim
				&& one->hit.damageType == 1 && two->hit.damageType == 1 && one->starts == two->starts;
		}
		if ( hits > Q_max( duel.data->classes[duel.bodies[two->hit.attacker].fight.sim.cls].blades, 1 ) ) {
			Fail( "%s hits %d times within two ticks", name, hits );
		}
	}
}

// Where the victim is when the attack begins: angle to the attacker's front (positive = left), distance, and how high the
// attacker is above the ground.
typedef struct place_s {
	const char	*name;
	float		angle, distance, height;
} place_t;

static const place_t	places[] = {
	{ "ahead", 0.0f, 60.0f, 0.0f },
	{ "close", 0.0f, 32.0f, 0.0f },
	{ "behind", 180.0f, 50.0f, 0.0f },
	{ "left", 90.0f, 50.0f, 0.0f },
	{ "right", -90.0f, 50.0f, 0.0f },
	{ "below, ahead", 0.0f, 50.0f, 40.0f },
	{ "below, behind", 180.0f, 50.0f, 40.0f },
	{ "below, left", 90.0f, 50.0f, 40.0f },
	{ "below, right", -90.0f, 50.0f, 40.0f },
	{ "far", 0.0f, 110.0f, 0.0f },
};

static qboolean Attack_Run( rotsData_t *data, int cls, int victim, int slot, const place_t *place, qboolean blocks, result_t *out ) {
	const int	classes[2] = { cls, victim };
	const rotsRulesEnv_t	rules = Duel_Rules();
	rotsPad_t	pads[2];
	uint16_t	starts;
	int			i;

	Duel_Begin( data, classes, 2, place->distance );
	memset( out, 0, sizeof( *out ) );
	memset( pads, 0, sizeof( pads ) );
	pads[1].cameraYaw = 180.0f;
	out->reaction = -1;
	for ( i = 0; i < 40; i++ ) {
		pads[1].pressed = blocks && !i ? 1 << ROTSB_STALK : 0;
		pads[1].down = blocks ? 1 << ROTSB_STALK : 0;
		Duel_Tick( pads );
	}
	duel.bodies[0].fight.sim.yaw = AngleNormalize180( -place->angle );
	if ( place->height ) {
		duel.bodies[0].origin[2] += place->height;
		Duel_Tick( pads );			// so that he knows that the ground is gone
	}
	duel.numLog = 0;
	if ( !BG_RotsFightStart( data, &rules, &duel.bodies[0].fight, slot, 1 ) ) {
		return qfalse;
	}
	starts = duel.bodies[0].fight.sim.starts;
	for ( i = 0; i < 600; i++ ) {
		Duel_Tick( pads );
		if ( duel.bodies[0].fight.sim.starts != starts && i > 90 ) {
			break;
		}
	}
	for ( i = 0; i < Q_min( duel.numLog, MAX_LOG ); i++ ) {
		const rotsHit_t	*hit = &duel.log[i].hit;

		if ( hit->attacker != 0 || hit->victim != 1 ) {
			continue;
		}
		if ( !out->hits++ ) {
			out->first = (int)( duel.log[i].tick - 1040 );
			out->reaction = hit->victimSlot;
			out->power = hit->power;
		}
		out->blocked += hit->blocked;
		out->damage += hit->damage;
		out->most = Q_max( out->most, hit->damage );
	}
	out->spawned = duel.spawned;
	Check_Repeats( Slot_Name( &duel.bodies[0].fight.sim, slot ) );
	return qtrue;
}

static void Print_Result( rotsData_t *data, int victim, const char *title, const result_t *result ) {
	const rotsSeq_t	*seq = result->reaction >= 0 && result->reaction != ROTS_NONE ? BG_RotsSeq( data, victim, result->reaction ) : NULL;

	if ( !result->hits ) {
		printf( " | %s: no hit", title );
		return;
	}
	printf( " | %s: %d hit%s from tick %d, damage %.0f, power %d, %s%s", title, result->hits, result->hits > 1 ? "s" : "", result->first, result->damage, result->power,
		result->blocked ? "blocked, " : "", seq ? ROTS_STRING( data, seq->name ) : "no reaction" );
}

static qboolean Sends_Something( const rotsData_t *data, int cls, int slot ) {
	const rotsClip_t	*clip = BG_RotsClip( data, cls, slot );
	int					i;

	for ( i = 0; clip && i < clip->numTracks; i++ ) {
		if ( data->tracks[clip->firstTrack + i].kind == ROTSTRACK_PLACE ) {
			return qtrue;
		}
	}
	return qfalse;
}

static void Run_Moves( rotsData_t *data, int cls, int victim, qboolean areas ) {
	const rotsClass_t	*info = &data->classes[cls];
	int					slot, tried = 0, met = 0, refused = 0, elsewhere = 0;

	printf( "\n%s against %s\n", ROTS_STRING( data, info->name ), ROTS_STRING( data, data->classes[victim].name ) );
	for ( slot = 0; slot < info->numSlots; slot++ ) {
		const rotsSlot_t	*entry = BG_RotsSlot( data, cls, slot );
		const rotsRow_t		*row = entry && entry->row != ROTS_NONE ? &data->rows[entry->row] : NULL;
		result_t			stands, blocks;
		size_t				at;

		if ( !entry || ( areas ? !Sends_Something( data, cls, slot ) : !row || row->damage <= 0.0f ) ) {
			continue;
		}
		tried++;
		if ( !Attack_Run( data, cls, victim, slot, &places[0], qfalse, &stands ) ) {
			refused++;
			printf( "  %-34s refused\n", ROTS_STRING( data, BG_RotsSeq( data, cls, slot )->name ) );
			continue;
		}
		for ( at = 0; !areas && !stands.hits && ++at < ARRAY_LEN( places ); ) {
			Attack_Run( data, cls, victim, slot, &places[at], qfalse, &stands );
		}
		at = at < ARRAY_LEN( places ) ? at : 0;
		Attack_Run( data, cls, victim, slot, &places[at], qtrue, &blocks );
		met += stands.hits > 0 && !at;
		elsewhere += stands.hits > 0 && at;
		printf( "  %-34s table %.0f, power %d", ROTS_STRING( data, BG_RotsSeq( data, cls, slot )->name ), row ? row->damage : 0.0f, row ? row->power : 0 );
		if ( at ) {
			printf( " | %s", places[at].name );
		}
		Print_Result( data, victim, "stands", &stands );
		Print_Result( data, victim, "blocks", &blocks );
		printf( stands.spawned ? " | sends %d\n" : "\n", stands.spawned );
	}
	printf( "  %d moves, %d hit somebody 60 units ahead, %d somebody elsewhere, %d nobody, %d refused\n", tried, met, elsewhere, tried - met - elsewhere - refused, refused );
}

/*
===========================================================================
INPUT
===========================================================================
*/

static const char *buttonNames[ROTSB_COUNT] = { "fast", "strong", "jump", "stalk", "grasp", "critical", "crouch", "stun", "throw", "ext2", "l3", "r3" };

typedef struct key_s {
	int		tick;
	int		button;			// -1 = the stick
	int		way;			// 1 down, 0 up, 2 = down for four ticks
	float	angle;			// of the stick against the camera, positive = right; below -900 = let go
} key_t;

static int Read_Input( const char *text, key_t *keys, int most ) {
	int	count = 0;

	while ( *text && count < most ) {
		key_t	*key = &keys[count];
		char	word[32] = "";
		int		length = 0, i;

		if ( sscanf( text, " %d %31[^ ,]%n", &key->tick, word, &length ) == 2 ) {
			const char	*name = word[0] == '+' || word[0] == '-' ? word + 1 : word;

			text += length;
			key->way = word[0] == '+' ? 1 : word[0] == '-' ? 0 : 2;
			key->button = -2;
			key->angle = -1000.0f;
			for ( i = 0; i < ROTSB_COUNT; i++ ) {
				key->button = !Q_stricmp( name, buttonNames[i] ) ? i : key->button;
			}
			if ( !Q_stricmp( name, "weak" ) ) {
				key->button = -3;			// from here on almost dead
			}
			if ( !Q_stricmp( name, "lies" ) ) {
				key->button = -4;			// falls down here
			}
			if ( !Q_stricmp( name, "stick" ) ) {
				key->button = -1;
				sscanf( text, " %f", &key->angle );
			}
			if ( key->button == -2 ) {
				printf( "unknown input \"%s\"\n", word );
				exit( 2 );
			}
			count++;
		}
		text = strchr( text, ',' );
		if ( !text ) {
			break;
		}
		text++;
	}
	return count;
}

static void Use_Input( const key_t *keys, int count, int tick, rotsPad_t *pad ) {
	int	i;

	pad->pressed = 0;
	for ( i = 0; i < count; i++ ) {
		const key_t	*key = &keys[i];

		if ( key->button >= 0 && key->way == 2 && key->tick + 4 == tick ) {
			pad->down &= ~( 1 << key->button );
		}
		if ( key->tick != tick || key->button <= -3 ) {
			continue;
		}
		if ( key->button < 0 ) {
			pad->stick[0] = key->angle < -900.0f ? 0.0f : cosf( DEG2RAD( key->angle ) );
			pad->stick[1] = key->angle < -900.0f ? 0.0f : -sinf( DEG2RAD( key->angle ) );
		} else if ( key->way ) {
			pad->down |= 1 << key->button;
			pad->pressed |= 1 << key->button;
		} else {
			pad->down &= ~( 1 << key->button );
		}
	}
}

static void Run_Play( rotsData_t *data, const int classes[2], const char *first, const char *second ) {
	static key_t	keys[2][128];
	int				counts[2], last = 0, i, k;
	rotsPad_t		pads[2];

	counts[0] = Read_Input( first, keys[0], ARRAY_LEN( keys[0] ) );
	counts[1] = Read_Input( second, keys[1], ARRAY_LEN( keys[1] ) );
	for ( k = 0; k < 2; k++ ) {
		for ( i = 0; i < counts[k]; i++ ) {
			last = Q_max( last, keys[k][i].tick );
		}
	}
	duel.loud = qtrue;
	Duel_Begin( data, classes, 2, 60.0f );
	memset( pads, 0, sizeof( pads ) );
	pads[1].cameraYaw = 180.0f;
	for ( i = 1; i <= last + 180; i++ ) {
		Use_Input( keys[0], counts[0], i, &pads[0] );
		Use_Input( keys[1], counts[1], i, &pads[1] );
		for ( k = 0; k < 2; k++ ) {
			int	at;

			for ( at = 0; at < counts[k]; at++ ) {
				if ( keys[k][at].button == -3 && keys[k][at].tick == i ) {
					duel.bodies[k].fight.sim.health = 1.0f;
				}
				if ( keys[k][at].button == -4 && keys[k][at].tick == i ) {
					const rotsRulesEnv_t	rules = Duel_Rules();

					BG_RotsFightStart( data, &rules, &duel.bodies[k].fight, BG_RotsSlotByName( data, classes[k], BG_RotsNameByText( data, "Fall_Land_OnBack" ) ), !k );
				}
			}
		}
		Duel_Tick( pads );
	}
}

/*
===========================================================================
SHOTS

A bolt that will be there in six ticks announces itself, then it is there. What must come out is what the original's
scripts ask: 60 degrees to both sides without a button, nothing in the middle of an attack, perfect with a block raised in
the last 10 ticks, super with the stick's circle.
===========================================================================
*/

#define SHOT_TICKS		6
#define SHOT_RUNS		60
#define MODE( m )		( 1 << ( m ) )

typedef struct shotCase_s {
	const char	*name;
	float		angle;			// where it comes from, 0 = ahead
	int			stalk;			// the block goes up so many ticks before it is there, 0 = never
	int			attack;			// a fast attack begins so many ticks before
	qboolean	circle;
	int			wanted;			// all modes that must come out in the runs
	int			allowed;		// and those that may
} shotCase_t;

static const shotCase_t	shotCases[] = {
	{ "from ahead", 0.0f, 0, 0, qfalse, MODE( ROTSSHOT_AWAY ), 0 },
	{ "55 to the left", 55.0f, 0, 0, qfalse, MODE( ROTSSHOT_AWAY ), 0 },
	{ "65 to the right", -65.0f, 0, 0, qfalse, MODE( ROTSSHOT_HITS ), 0 },
	{ "from behind", 180.0f, 0, 0, qfalse, MODE( ROTSSHOT_HITS ), 0 },
	{ "block held", 0.0f, 50, 0, qfalse, MODE( ROTSSHOT_AWAY ) | MODE( ROTSSHOT_BACK ), 0 },
	{ "block raised 9 before", 0.0f, 9, 0, qfalse, MODE( ROTSSHOT_PERFECT ), 0 },
	{ "block raised 2 before", 0.0f, 2, 0, qfalse, MODE( ROTSSHOT_PERFECT ), 0 },
	{ "block raised 15 before", 0.0f, 15, 0, qfalse, MODE( ROTSSHOT_AWAY ) | MODE( ROTSSHOT_BACK ), 0 },
	{ "block held, from behind", 180.0f, 50, 0, qfalse, MODE( ROTSSHOT_HITS ), 0 },
	{ "in an attack", 0.0f, 16, 16, qfalse, MODE( ROTSSHOT_HITS ), 0 },
	{ "circle, 80 to the left", 80.0f, 40, 0, qtrue, 0, 31 },
	{ "circle, from ahead", 0.0f, 40, 0, qtrue, 0, 31 }
};

static rotsShot_t Shot_Run( rotsData_t *data, int cls, const shotCase_t *shot, int wait, char *shown, size_t size ) {
	const int			classes[2] = { cls, cls }, there = 70 + wait;
	const float			angle = DEG2RAD( shot->angle );
	const vec3_t		direction = { -cosf( angle ), -sinf( angle ), 0.0f };
	rotsFight_t			*fight = &duel.bodies[0].fight;
	rotsShot_t			mode = ROTSSHOT_HITS;
	rotsPad_t			pads[2];
	int					i;

	Duel_Begin( data, classes, 2, 2000.0f );
	memset( pads, 0, sizeof( pads ) );
	for ( i = 1; i <= there; i++ ) {
		const rotsRulesEnv_t	rules = Duel_Rules();

		pads[0].pressed = 0;
		if ( shot->attack ? i == there - shot->attack : shot->stalk && i == there - shot->stalk ) {
			pads[0].pressed = pads[0].down = 1 << ( shot->attack ? ROTSB_FAST : ROTSB_STALK );
		}
		pads[0].circled = shot->circle && i == there - 16;
		Duel_Tick( pads );
		if ( i == there - SHOT_TICKS ) {
			mode = BG_RotsShot( data, &rules, fight, qfalse, ROTSSHOT_HITS, direction );
			Q_strncpyz( shown, fight->sim.layerClip != ROTS_NONE ? ROTS_STRING( data, data->clips[fight->sim.layerClip].name ) : Slot_Name( &fight->sim, fight->sim.slot ), size );
		} else if ( i == there ) {
			mode = BG_RotsShot( data, &rules, fight, qtrue, mode, direction );
		}
	}
	for ( i = 0; i < 60; i++ ) {
		pads[0].pressed = pads[0].down = 0;
		Duel_Tick( pads );
	}
	if ( fight->sim.layerClip != ROTS_NONE ) {
		Fail( "the second layer of %s does not end", ROTS_STRING( data, data->classes[cls].name ) );
	}
	return mode;
}

static void Run_Shots( rotsData_t *data, int cls ) {
	static const char	*names[] = { "hits", "away", "back", "perfect", "super" };
	const char			*who = ROTS_STRING( data, data->classes[cls].name );
	int					i, k;

	printf( "%s, catches shots within %.0f, %.0f high\n", who, data->classes[cls].deflectRadius, data->classes[cls].deflectHeight );
	for ( i = 0; i < (int)ARRAY_LEN( shotCases ); i++ ) {
		const shotCase_t	*shot = &shotCases[i];
		int					counts[5] = { 0 }, seen = 0;
		char				shown[64] = "";

		for ( k = 0; k < SHOT_RUNS; k++ ) {
			const int	mode = Shot_Run( data, cls, shot, k, shown, sizeof( shown ) );

			counts[mode]++;
			seen |= MODE( mode );
		}
		printf( "  %-26s", shot->name );
		for ( k = 0; k < 5; k++ ) {
			if ( counts[k] ) {
				printf( " %s %d", names[k], counts[k] );
			}
		}
		printf( "  (%s)\n", shown );
		if ( ( shot->wanted && ( seen & ~shot->wanted ) ) || ( seen & shot->wanted ) != shot->wanted ) {
			Fail( "%s, %s: not what the scripts ask", who, shot->name );
		}
	}
}

// The cylinder: ways that lead through it, past it, over it, and one that ends before it.
static void Check_Meets( rotsData_t *data, int cls ) {
	static const struct { vec3_t from, way; qboolean meets; } ways[] = {
		{ { 200, 0, 40 }, { -230, 0, 0 }, qtrue },
		{ { 200, 0, 40 }, { -150, 0, 0 }, qfalse },
		{ { 200, 40, 40 }, { -400, 0, 0 }, qfalse },
		{ { 200, 0, 90 }, { -400, 0, 0 }, qfalse },
		{ { 200, 0, 90 }, { -400, 0, -120 }, qtrue },
		{ { 5, 5, 200 }, { 0, 0, -190 }, qtrue },
		{ { 5, 5, 200 }, { 0, 0, 190 }, qfalse },
		{ { 5, 5, 30 }, { 0, 0, 0 }, qtrue }
	};
	const vec3_t	floor = { 0.0f, 0.0f, 0.0f };
	rotsSim_t		sim;
	int				i;

	memset( &sim, 0, sizeof( sim ) );
	sim.cls = (uint16_t)cls;
	for ( i = 0; i < (int)ARRAY_LEN( ways ); i++ ) {
		if ( BG_RotsShotMeets( data, &sim, floor, ways[i].from, ways[i].way ) != ways[i].meets ) {
			Fail( "way %d of a shot is judged wrong", i );
		}
	}
}

// The word of the second layer keeps what it is given.
static void Check_Layer( void ) {
	static const float	speeds[4] = ROTS_LAYER_SPEEDS;
	int					i;

	for ( i = 0; i < 4000; i++ ) {
		rotsSim_t	sim;
		rotsLayer_t	layer;

		memset( &sim, 0, sizeof( sim ) );
		sim.layerClip = (uint16_t)( i % 7 ? i * 2 : ROTS_NONE );
		sim.layerFrame = ( i % 250 ) * 0.5f;
		sim.layerSpeed = speeds[i & 3];
		sim.layerBlend = (uint8_t)( i % 8 );
		sim.layerHead = (uint8_t)( i / 3 & 1 );
		sim.layerStarts = (uint8_t)i;
		BG_RotsUnpackLayer( BG_RotsPackLayer( &sim ), &layer );
		if ( layer.clip != ( sim.layerClip == ROTS_NONE ? -1 : sim.layerClip ) || layer.blend != sim.layerBlend || layer.starts != ( i & 31 )
			|| ( layer.clip >= 0 && ( layer.frame != sim.layerFrame || layer.speed != sim.layerSpeed || layer.head != (qboolean)sim.layerHead ) ) ) {
			Fail( "the word of the second layer loses something (%d)", i );
			return;
		}
	}
}

/*
===========================================================================
WILD INPUT
===========================================================================
*/

static uint32_t	seedNow;

static int Wild( int range ) {
	seedNow = seedNow * 1664525u + 1013904223u;
	return (int)( ( seedNow >> 16 ) % (uint32_t)range );
}

static uint32_t Run_Wild( rotsData_t *data, uint32_t seed, int ticks, int count ) {
	int			classes[MAX_BODIES];
	rotsPad_t	pads[MAX_BODIES];
	uint32_t	sum = 2166136261u;
	int			i, k, hits = 0, deaths = 0;

	seedNow = seed;
	for ( i = 0; i < count; i++ ) {
		do {
			classes[i] = Wild( data->num[ROTSL_CLASSES] );
		} while ( !data->classes[classes[i]].playable );
	}
	Duel_Begin( data, classes, count, 80.0f );
	duel.wall = seed & 1 ? 200.0f : 0.0f;
	memset( pads, 0, sizeof( pads ) );
	for ( i = 0; i < ticks; i++ ) {
		for ( k = 0; k < count; k++ ) {
			rotsPad_t	*pad = &pads[k];
			body_t		*body = &duel.bodies[k];
			const int	other = ( k + 1 ) % count;

			pad->pressed = 0;
			if ( !Wild( 8 ) ) {
				const int	button = Wild( ROTSB_COUNT );

				pad->down ^= 1 << button;
				pad->pressed = pad->down & 1 << button;
			}
			if ( !Wild( 20 ) ) {
				const float	angle = DEG2RAD( Wild( 360 ) );

				pad->stick[0] = Wild( 3 ) ? cosf( angle ) : 0.0f;
				pad->stick[1] = pad->stick[0] != 0.0f ? sinf( angle ) : 0.0f;
			}
			pad->circled = !Wild( 200 );
			pad->cameraYaw = RAD2DEG( atan2f( duel.bodies[other].origin[1] - body->origin[1], duel.bodies[other].origin[0] - body->origin[0] ) );
			if ( body->fight.sim.dead && !Wild( 300 ) ) {
				const rotsRulesEnv_t	rules = Duel_Rules();

				deaths++;
				BG_RotsFightLeave( data, &rules, &body->fight );
				VectorClear( body->step );
				VectorSet( body->origin, Wild( 300 ) - 150.0f, Wild( 300 ) - 150.0f, FLOOR );
				BG_RotsSpawn( data, &body->fight.sim, &body->env, classes[k], k, 0.0f, duel.tick );
				body->fight.done = duel.tick;
				BG_RotsFightInit( &body->fight );
			}
		}
		Duel_Tick( pads );
		for ( k = 0; k < count; k++ ) {
			const rotsSim_t	*sim = &duel.bodies[k].fight.sim;
			const float		numbers[] = { duel.bodies[k].origin[0], duel.bodies[k].origin[1], duel.bodies[k].origin[2], sim->frame, sim->health, sim->force, (float)sim->slot };
			const uint8_t	*bytes = (const uint8_t *)numbers;
			size_t			n;

			for ( n = 0; n < sizeof( numbers ); n++ ) {
				sum = ( sum ^ bytes[n] ) * 16777619u;
			}
		}
	}
	hits = duel.numLog;
	printf( "  seed %u: %d fighters, %d ticks, %d hits, %d new lives, %d blasts, %d orders the rules do not know, sum %08X\n", seed, count, ticks, hits, deaths, duel.spawned, duel.ordersLeft, sum );
	return sum;
}

/*
===========================================================================
*/

static int Class_ByName( const rotsData_t *data, const char *name ) {
	const int	cls = BG_RotsClassByName( data, name );

	if ( cls < 0 || !data->classes[cls].playable ) {
		printf( "no fighter is called \"%s\"\n", name );
		exit( 2 );
	}
	return cls;
}

static rotsData_t *Load( const char *path ) {
	FILE		*file = fopen( path, "rb" );
	char		error[256] = "";
	rotsData_t	*data;
	void		*bytes;
	long		size;

	if ( !file ) {
		printf( "cannot read %s\n", path );
		exit( 2 );
	}
	fseek( file, 0, SEEK_END );
	size = ftell( file );
	fseek( file, 0, SEEK_SET );
	bytes = malloc( size );
	if ( !bytes || fread( bytes, 1, size, file ) != (size_t)size ) {
		printf( "cannot read %s\n", path );
		exit( 2 );
	}
	fclose( file );
	data = BG_RotsLoad( bytes, size, error, sizeof( error ) );
	free( bytes );
	if ( !data ) {
		printf( "%s: %s\n", path, error );
		exit( 2 );
	}
	return data;
}

int main( int argc, char **argv ) {
	const char	*mode = argc > 2 ? argv[2] : "";
	rotsData_t	*data;
	int			cls, i;

	for ( i = 2; i < argc; i++ ) {
		if ( !Q_strncmp( argv[i], "lag=", 4 ) ) {
			lag = Com_Clampi( 0, 12, atoi( argv[i] + 4 ) );
			memmove( &argv[i], &argv[i + 1], ( argc - i ) * sizeof( argv[0] ) );
			argc--;
			mode = argc > 2 ? argv[2] : "";
			break;
		}
	}
	if ( argc < 3 ) {
		printf( "duel rots.dat moves [class [victim]] | areas | shots [class] | play class class input [input] | random seed ticks [fighters]\n" );
		return 2;
	}
	data = Load( argv[1] );
	if ( !strcmp( mode, "moves" ) || !strcmp( mode, "areas" ) ) {
		const int	only = argc > 3 ? Class_ByName( data, argv[3] ) : -1;
		const int	victim = Class_ByName( data, argc > 4 ? argv[4] : "Obiwan" );

		for ( cls = 0; cls < data->num[ROTSL_CLASSES]; cls++ ) {
			if ( data->classes[cls].playable && ( only < 0 || cls == only ) ) {
				Run_Moves( data, cls, victim, (qboolean)!strcmp( mode, "areas" ) );
			}
		}
	} else if ( !strcmp( mode, "move" ) && argc > 5 ) {
		const int	victim = Class_ByName( data, argv[4] ), name = BG_RotsNameByText( data, argv[5] );
		place_t		place = places[0];
		result_t	result;

		cls = Class_ByName( data, argv[3] );
		duel.loud = qtrue;
		place.distance = argc > 7 ? (float)atof( argv[7] ) : place.distance;
		place.angle = argc > 8 ? (float)atof( argv[8] ) : place.angle;
		place.height = argc > 9 ? (float)atof( argv[9] ) : place.height;
		if ( name < 0 || !Attack_Run( data, cls, victim, BG_RotsSlotByName( data, cls, name ), &place, (qboolean)( argc > 6 && atoi( argv[6] ) ), &result ) ) {
			printf( "%s has no move %s, or it is refused\n", argv[3], argv[5] );
			return 2;
		}
	} else if ( !strcmp( mode, "play" ) && argc > 5 ) {
		const int	classes[2] = { Class_ByName( data, argv[3] ), Class_ByName( data, argv[4] ) };

		Run_Play( data, classes, argv[5], argc > 6 ? argv[6] : "" );
	} else if ( !strcmp( mode, "shots" ) ) {
		const int	only = argc > 3 ? Class_ByName( data, argv[3] ) : -1;

		Check_Layer();
		Check_Meets( data, Class_ByName( data, "Obiwan" ) );
		for ( cls = 0; cls < data->num[ROTSL_CLASSES]; cls++ ) {
			if ( data->classes[cls].playable && ( only < 0 || cls == only ) ) {
				Run_Shots( data, cls );
			}
		}
	} else if ( !strcmp( mode, "random" ) && argc > 4 ) {
		const uint32_t	seed = (uint32_t)atoi( argv[3] );
		const int		ticks = Com_Clampi( 1, 1000000, atoi( argv[4] ) ), count = argc > 5 ? Com_Clampi( 2, MAX_BODIES, atoi( argv[5] ) ) : 2;

		if ( Run_Wild( data, seed, ticks, count ) != Run_Wild( data, seed, ticks, count ) ) {
			Fail( "two equal runs end differently" );
		}
	} else {
		printf( "unknown mode or too few arguments\n" );
		return 2;
	}
	printf( "%d wrong\n", duel.errors );
	BG_RotsFree( data );
	return duel.errors ? 1 : 0;
}
