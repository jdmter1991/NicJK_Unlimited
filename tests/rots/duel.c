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
	duel rots.dat replay FILE					a recording of the original, written by replay.py; prints a table with a row per tick and fighter
	duel rots.dat random seed ticks [fighters]	wild input; the same twice must end the same
	duel rots.dat bots							bots of every class: who presses nothing attacks nobody, and counters come by chance
	duel rots.dat shows [class [name]]			what the client lets see and hear of every sequence (cg_rots_show.c), plain and as a
												charged blow; with a name frame by frame

As in the game (bg_pmove_rots.c, g_rots.c) a tick ends only when the next one begins, and the rules look at it after that.
With "lag=6" before or after the other words every second fighter gets his ticks six at a time, as over a slow connection.
With the word "ai" every second fighter is a bot. With "look" who plays an input always looks at the other one, as in the game.
With "places" it also prints where everybody was at the end of every tick: tick, fighter, sequence, frame, place, direction.
"block" is the same button as "stalk".

The result is 0 if nothing broke a rule: numbers out of range, somebody hit twice by the same swing, lost orders, pairs
that do not belong together, a difference between two equal runs.
*/

#include <stdio.h>
#include <stdarg.h>
#include "qcommon/q_shared.h"
#include "game/bg_rots.h"
#include "game/bg_rots_body.h"
#include "game/bg_rots_pose.h"

#define MAX_BODIES		8
#define MAX_LOG			512
#define FLOOR			0.0f
#define LONGEST_WAIT	16		// ticks, more than the longest lag
#define FALL			384.0f	// game units a second each second
#define RECORDED		2		// ticks of a picture in the recordings

typedef struct logHit_s {
	int64_t		tick;
	rotsHit_t	hit;
	uint16_t	starts;			// of the attacker's sequence
	uint16_t	slot;
	float		health;			// the victim's after it
} logHit_t;

typedef struct pose_s {
	rotsSim_t	sim;
	vec3_t		origin;
} pose_t;

// The other fighter may force a new action after this fighter has already
// counted a frame. The recording samples all five clock fields together.
typedef struct replayClock_s {
	int			slot, ticks, starts, blendLeft;
	float		frame;
} replayClock_t;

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
	vec3_t		root, fall;		// of a replay: what the clip and what the velocity gave in the last tick
	vec3_t		wait, held;		// what the picture will move, and what it does not show yet
	int			waiting;		// so many ticks of velocity are in it
	qboolean	air;			// the last tick began in the air
	qboolean	touches, stirred;	// stood in the other one after the last move; the other one has moved since
	replayClock_t counted;	// animation clock at this fighter's own update
	pose_t		last, first;	// in the last tick, and in the first of the last picture
	uint32_t	fresh[2];		// limbs, blades that have gone on since the last test
	rotsSim_t	slide;			// with the slide that runs, slideTicks 0 = none
	float		slideSpeed, slideTime;
	qboolean	slideEnds;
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
	qboolean	recorded;		// a recording is replayed: the rules look at a tick at its end
	qboolean	picture;		// the tick that runs is the first of a picture
	int			pictureTicks;	// of the picture that runs
} duel_t;

static duel_t	duel;
static int		lag;
static int		playThrough;			// last completed picture requested by a scene
static qboolean	bots;					// every second fighter is a bot: his counters come by chance
static qboolean	looks;					// the camera of an input follows the other fighter
static qboolean	places_too;				// prints the place of everybody in every tick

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

static int Class_ByName( const rotsData_t *data, const char *name ) {
	const int	cls = BG_RotsClassByName( data, name );

	if ( cls < 0 || !data->classes[cls].playable ) {
		printf( "no fighter is called \"%s\"\n", name );
		exit( 2 );
	}
	return cls;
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

// Nobody walks into somebody else.
static void Body_KeepApart( const body_t *body, vec3_t way ) {
	const rotsSim_t	*sim = &body->fight.sim;
	int				i;

	for ( i = 0; i < duel.count && body->collides; i++ ) {
		const body_t	*other = &duel.bodies[i];

		if ( other == body || !other->used || other->fight.sim.dead || !other->fight.sim.collides || i == sim->partner || fabsf( other->origin[2] - body->origin[2] ) > 60.0f ) {
			continue;
		}
		BG_RotsKeepApart( way, body->origin, other->origin, ( sim->bodyRadius + other->fight.sim.bodyRadius ) * ROTS_UNIT, 1.0f / ROTS_TICKS,
			VectorLengthSquared( other->velocity ) > 1.0f ? qtrue : qfalse );
	}
}

// The way of the running tick. qtrue: into the wall.
static qboolean Body_Move( body_t *body ) {
	const rotsSim_t	*sim = &body->fight.sim;
	qboolean		blocked = qfalse;
	vec3_t			before, way;
	int				i;

	VectorCopy( body->origin, before );
	VectorCopy( body->step, way );
	Body_KeepApart( body, way );
	VectorAdd( body->origin, way, body->origin );
	if ( World_Blocked( NULL, before, body->origin ) ) {
		body->origin[0] = before[0];
		blocked = qtrue;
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

static void Body_End( body_t *body ) {
	rotsSim_t	*sim = &body->fight.sim;
	rotsTick_t	*record = &body->fight.ticks[sim->tick % ROTS_KEPT_TICKS];
	const int	entity = (int)( body - duel.bodies );
	qboolean	blocked = Body_Move( body );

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
}

static void Body_Next( body_t *body, const rotsPad_t *pad ) {
	rotsSim_t	*sim = &body->fight.sim;
	rotsMove_t	move;
	int			i;

	memset( &move, 0, sizeof( move ) );
	BG_RotsTick( duel.data, sim, &body->env, pad, &move, &body->fight.ticks[( sim->tick + 1 ) % ROTS_KEPT_TICKS] );
	for ( i = 0; i < 3; i++ ) {
		body->step[i] = move.step[i] + move.velocity[i] / ROTS_TICKS;
	}
	body->collides = move.collides;
	body->flying = move.flying;
	VectorCopy( move.root, body->root );
	VectorScale( move.velocity, 1.0f / ROTS_TICKS, body->fall );
	Body_FollowHolder( body );
}

// Rots_RunTick: ends the tick that ran and begins the next.
static void Body_Tick( body_t *body, const rotsPad_t *pad ) {
	Body_End( body );
	Body_Next( body, pad );
}

// The original looks at the pushes once for each picture, and takes all its ticks.
static int Rules_Arrives( void *user, int ticks ) {
	(void)user;
	return ticks - ticks % RECORDED + ( duel.picture ? 1 : 0 );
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
	rules.arrives = duel.recorded ? Rules_Arrives : NULL;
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
		int64_t	tick = duel.tick + duel.recorded, running = tick;
		int		count = 0, i;

		for ( i = 0; i < duel.count; i++ ) {
			running = Q_min( running, duel.bodies[i].fight.sim.tick + duel.recorded );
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
		const rotsTick_t	*record = &body->fight.ticks[duel.judged % ROTS_KEPT_TICKS];

		if ( places_too && record->tick == duel.judged ) {
			printf( "place %d %d %s %.3f %.2f %.2f %.2f %.1f\n", (int)record->tick, i, Slot_Name( sim, record->slot ), record->frame,
				record->origin[0], record->origin[1], record->origin[2], record->yaw );
		}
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

typedef struct press_s {
	int		tick;
	int		button;			// -1 = the stick
	int		way;			// 1 down, 0 up, 2 = down for four ticks
	float	angle;			// of the stick against the camera, positive = right; below -900 = let go
} press_t;

static int Read_Input( const char *text, press_t *keys, int most ) {
	int	count = 0;

	while ( *text && count < most ) {
		press_t	*key = &keys[count];
		char	word[32] = "";
		int		length = 0, i;

		if ( sscanf( text, " %d %31[^ ,]%n", &key->tick, word, &length ) == 2 ) {
			const char	*name = word[0] == '+' || word[0] == '-' ? word + 1 : word;

			text += length;
			key->way = word[0] == '+' ? 1 : word[0] == '-' ? 0 : 2;
			key->button = -2;
			key->angle = -1000.0f;
			for ( i = 0; i < ROTSB_COUNT; i++ ) {
				key->button = !Q_stricmp( !Q_stricmp( name, "block" ) ? "stalk" : name, buttonNames[i] ) ? i : key->button;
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

static void Use_Input( const press_t *keys, int count, int tick, rotsPad_t *pad ) {
	int	i;

	pad->pressed = 0;
	for ( i = 0; i < count; i++ ) {
		const press_t	*key = &keys[i];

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

static void Run_Play( rotsData_t *data, const int classes[2], const char *first, const char *second, float distance ) {
	static press_t	keys[2][128];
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
	Duel_Begin( data, classes, 2, distance );
	memset( pads, 0, sizeof( pads ) );
	pads[1].cameraYaw = 180.0f;
	// Body_End closes the preceding tick. Include the step that seals the last requested picture.
	last = Q_max( last + 180, playThrough + 1 );
	for ( i = 1; i <= last; i++ ) {
		Use_Input( keys[0], counts[0], i, &pads[0] );
		Use_Input( keys[1], counts[1], i, &pads[1] );
		for ( k = 0; k < 2; k++ ) {
			const float	*from = duel.bodies[k].origin, *to = duel.bodies[1 - k].origin;
			int			at;

			if ( looks ) {
				pads[k].cameraYaw = RAD2DEG( atan2f( to[1] - from[1], to[0] - from[0] ) );
			}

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
A RECORDING OF THE ORIGINAL

The file, one word and its numbers a line (units of the game, axes of Jedi Academy, degrees):
	fighter CLASS SEQUENCE FRAME X Y Z YAW HEALTH FORCE		plays already; first the one, then the other
	set WHO OFFSET NUMBER					a variable of the scripts, by its place in the original (hexadecimal)
	t CAMERA LATE DOWN X Y DOWN X Y			a tick: how many ticks of root motion the original does not show yet, buttons (hexadecimal, bits
											of rotsButton_t) and left stick of both
A row of the table shows the state before its tick. A tick ends here before the rules look at it, and the next one begins after
that, as in the original. In the game they look at it when the next one has begun, so a reaction comes one tick later.
===========================================================================
*/

// By the name of the slot, else by that of the sequence in it.
static int Slot_Named( const rotsData_t *data, int cls, const char *name ) {
	const int	number = BG_RotsNameByText( data, name );
	int			slot = number < 0 ? -1 : BG_RotsSlotByName( data, cls, number );

	if ( slot >= 0 && !Q_stricmp( ROTS_STRING( data, BG_RotsSeq( data, cls, slot )->name ), name ) ) {
		return slot;
	}
	for ( slot = 0; slot < data->classes[cls].numSlots; slot++ ) {
		if ( BG_RotsSlot( data, cls, slot ) && !Q_stricmp( ROTS_STRING( data, BG_RotsSeq( data, cls, slot )->name ), name ) ) {
			return slot;
		}
	}
	Stop( 0, "%s has no sequence %s\n", ROTS_STRING( data, data->classes[cls].name ), name );
	return -1;
}

static void Replay_Clock( replayClock_t *clock, const rotsSim_t *sim, float frame ) {
	clock->slot = sim->slot;
	clock->ticks = sim->ticks;
	clock->starts = sim->starts;
	clock->blendLeft = sim->blendLeft;
	clock->frame = frame;
}

static void Replay_Fighter( rotsData_t *data, const char *line, int number ) {
	static int	classes[2];
	static char	names[2][64], given[2][256];
	int			i;

	if ( number > 1 || sscanf( line, "%*s %63s", names[number] ) != 1 ) {
		Stop( 0, "two fighters are wanted: %s", line );
	}
	Q_strncpyz( given[number], line, sizeof( given[number] ) );
	classes[number] = Class_ByName( data, names[number] );
	if ( !number ) {
		return;
	}
	Duel_Begin( data, classes, 2, 60.0f );
	duel.recorded = qtrue;
	for ( i = 0; i < 2; i++ ) {
		body_t		*body = &duel.bodies[i];
		rotsSim_t	*sim = &body->fight.sim;
		rotsLink_t	link;
		char		name[64];
		float		n[7];

		if ( sscanf( given[i], "%*s %*s %63s %f %f %f %f %f %f %f", name, &n[0], &n[1], &n[2], &n[3], &n[4], &n[5], &n[6] ) != 8 ) {
			Stop( 0, "a fighter: %s", given[i] );
		}
		memset( &link, 0, sizeof( link ) );
		link.kind = ROTSLINK_BRANCH;
		link.slot = (uint16_t)Slot_Named( data, classes[i], name );
		link.start = (int16_t)n[0];
		link.target = -1;
		link.speed = 1.0f;
		VectorScale( &n[1], ROTS_UNIT, body->origin );
		sim->yaw = sim->yawBefore = sim->stickYaw = n[4];
		sim->health = n[5];
		sim->force = n[6];
		BG_RotsStart( data, sim, &body->env, &body->fight.ticks[sim->tick % ROTS_KEPT_TICKS], &link );
		Replay_Clock( &body->counted, sim, sim->frame );
	}
	printf( "tick,who,seq,frame,blend,ticks,starts,x,y,z,yaw,hp,force,air,target,partner,held,blades,limbs,windows,flags0,flags1\n" );
}

static void Replay_Set( const rotsData_t *data, const char *line ) {
	char			number[32];
	unsigned		offset;
	int				who, i;

	if ( sscanf( line, "%*s %d %x %31s", &who, &offset, number ) != 3 || who < 0 || who > 1 ) {
		Stop( 0, "a variable: %s", line );
	}
	for ( i = 0; i < data->num[ROTSL_VARS]; i++ ) {
		rotsCell_t		*var = &duel.bodies[who].fight.sim.vars[i];
		const int32_t	whole = (int32_t)strtoll( number, NULL, 10 );

		if ( data->vars[i].offset != offset ) {
			continue;
		}
		switch ( data->vars[i].type ) {
		case ROTST_F32:
			var->f = (float)atof( number );
			break;
		case ROTST_I32:
			var->i = abs( whole ) < 0x100000 ? whole : var->i;		// more: a place in the original's memory
			break;
		default:
			var->i = whole & 0xff;									// the recording holds its neighbours too
		}
	}
}

// The recordings hold the number with which the last frame of a step was reached until the next step begins. A list that runs
// backwards and a single frame at the end of the list are counted backwards.
static void Replay_Count( body_t *body, const rotsSim_t *before ) {
	const rotsSim_t	*sim = &body->fight.sim;
	const rotsSeq_t	*seq = BG_RotsSeq( duel.data, sim->cls, sim->slot );
	const rotsStep_t	*step = seq ? &duel.data->steps[seq->firstStep + sim->step] : NULL;
	const float		way = step && ( ( step->first == step->last && sim->step == seq->numSteps - 1 ) || ( step->first == ROTS_LAST && !step->last ) ) ? -1.0f : 1.0f;
	float			frame = body->counted.frame;

	if ( !sim->inPhase || !before->inPhase || sim->step != before->step || sim->starts != before->starts || sim->loops != before->loops ) {
		frame = sim->inPhase && sim->frame == sim->cursor ? sim->cursor + way * sim->phase : sim->frame;
	}
	Replay_Clock( &body->counted, sim, frame );
}

static void Replay_Rows( int tick, const rotsSim_t *shown ) {
	int	i;

	for ( i = 0; i < 2; i++ ) {
		const body_t	*body = &duel.bodies[i];
		const rotsSim_t	*sim = &shown[i];
		const replayClock_t *clock = &body->counted;

		printf( "%d,%d,%s,%.4f,%d,%d,%d,%.4f,%.4f,%.4f,%.3f,%.1f,%.3f,%d,%d,%d,%d,%X,%X,%X,%X,%X\n", tick, i + 1, Slot_Name( sim, clock->slot ), clock->frame,
			clock->blendLeft, clock->ticks, clock->starts, body->origin[0] / ROTS_UNIT, body->origin[1] / ROTS_UNIT, body->origin[2] / ROTS_UNIT, sim->yaw,
			body->fight.sim.health, body->fight.sim.force, sim->airborne, sim->target, sim->partner, sim->heldBy, sim->bladesOn, sim->limbsOn, sim->windows,
			sim->flags[0], sim->flags[1] );
	}
}

// Where that what is on now stood at the end of an older tick.
static const rotsVolume_t *Pose_Volume( const pose_t *pose, const rotsSim_t *now, const rotsVolume_t *wanted ) {
	static rotsTick_t	record;
	rotsSim_t			sim = pose->sim;
	int					i;

	record.numVolumes = 0;
	sim.bladesOn = now->bladesOn;
	sim.limbsOn = now->limbsOn;
	memcpy( sim.bladeScale, now->bladeScale, sizeof( sim.bladeScale ) );
	memcpy( sim.limbScale, now->limbScale, sizeof( sim.limbScale ) );
	BG_RotsEndTick( duel.data, &sim, pose->origin, qtrue, &record );
	for ( i = 0; i < record.numVolumes; i++ ) {
		if ( record.volumes[i].kind == wanted->kind && record.volumes[i].index == wanted->index ) {
			return &record.volumes[i];
		}
	}
	return NULL;
}

static void Pose_Now( const body_t *body, pose_t *pose ) {
	pose->sim = body->fight.sim;
	VectorAdd( body->origin, body->wait, pose->origin );
	VectorAdd( pose->origin, body->held, pose->origin );
}

// The original tests once for each picture and only where things stand, nothing between two pictures. A blade: after the
// last tick, as it is drawn then, up to a tick late, and in the tick in which it goes on, as it is drawn already.
// A limb: in the first tick, as it stood in the first of the picture before, but not in the tick in which it goes on.
static void Replay_Volumes( body_t *body, qboolean first, qboolean last, float late ) {
	rotsTick_t		*record = &body->fight.ticks[body->fight.sim.tick % ROTS_KEPT_TICKS];
	const int		count = record->numVolumes;
	int				i, k;

	record->numVolumes = 0;
	for ( i = 0; i < count; i++ ) {
		rotsVolume_t		now = record->volumes[i];
		const qboolean		blade = now.kind == ROTSV_BLADE ? qtrue : qfalse;
		const uint32_t		bit = 1u << now.index;
		const rotsVolume_t	*before;

		if ( now.fresh ) {
			body->fresh[blade] |= bit;
		}
		if ( blade ? !last && !now.fresh : !first || now.fresh ) {
			continue;
		}
		now.fresh = body->fresh[blade] & bit ? 1 : 0;		// nobody has seen it go on yet
		body->fresh[blade] &= ~bit;
		if ( blade ) {
			VectorCopy( body->origin, body->last.origin );
		}
		before = Pose_Volume( blade ? &body->last : &body->first, &body->fight.sim, &now );
		for ( k = 0; before && k < 3; k++ ) {
			now.a[k] += ( before->a[k] - now.a[k] ) * ( blade ? late : 1.0f );
			now.b[k] += ( before->b[k] - now.b[k] ) * ( blade ? late : 1.0f );
		}
		record->volumes[record->numVolumes++] = now;
	}
	Pose_Now( body, &body->last );
	if ( first ) {
		Pose_Now( body, &body->first );
	}
}

// The original moves and brakes a slide once for each picture; our rules do it in every tick, as it does with one tick a picture.
static float Slide_Lost( const rotsSim_t *slide, float time ) {
	return slide->slidePower * powf( time, slide->slidePower - 1.0f ) / powf( slide->slideTicks, slide->slidePower );
}

static void Replay_Brake( body_t *body, int ticks ) {
	if ( body->slideEnds ) {
		body->slide.slideTicks = 0;
		body->slideEnds = qfalse;
	}
	if ( body->slide.slideTicks ) {
		body->slideSpeed -= Slide_Lost( &body->slide, body->slideTime ) * ticks;
		body->slideTime += ticks;
		if ( body->slideTime > body->slide.slideTicks || body->slideSpeed <= 0.0f ) {
			body->slide.slideTicks = 0;
		}
	}
}

static void Replay_Slide( body_t *body, const rotsSim_t *before ) {
	const rotsSim_t	*sim = &body->fight.sim;
	int				i, done = before->slideDone;
	float			ours = 1.0f, whole;

	if ( sim->slideTicks && sim->slideDone == 1 ) {
		body->slide = *sim;
		body->slideSpeed = body->slideTime = 1.0f;
		body->slideEnds = qfalse;
		done = 0;
	} else if ( !sim->knockedBack ) {
		body->slideEnds = qtrue;		// with the picture
	}
	if ( !body->slide.slideTicks ) {
		return;
	}
	for ( i = 1; i <= done; i++ ) {
		ours -= Slide_Lost( &body->slide, (float)i );
	}
	if ( ours < 0.0f || ( !before->slideTicks && !sim->slideTicks ) ) {
		ours = 0.0f;
	}
	whole = ( body->slide.slidePower + 1.0f ) / ( body->slide.slidePower * body->slide.slideTicks ) * ROTS_UNIT;
	VectorMA( body->step, ( body->slideSpeed - ours ) * whole, body->slide.slide, body->step );
}

// The original moves a body once for each picture, by the whole way of its ticks. The clip's way is that between two drawn poses,
// so the part of the last tick that is not drawn yet ("late") waits for the next picture. Only who flies by himself
// (ROTSQ_MOVES_EACH_TICK, steered in the air: 0x168D90, or thrown out of the grip) moves between two ticks of a picture as well.
static void Replay_Way( body_t *body, qboolean picture, float late ) {
	rotsSim_t		*sim = &body->fight.sim;
	const qboolean	each = BG_RotsHasFlag( sim, ROTSQ_MOVES_EACH_TICK ) || BG_RotsHasFlag( sim, ROTSQ_FORCE_THROWN ) || sim->hasAirControl
		? qtrue : qfalse;
	const float		weight = sim->heldBy >= 0 ? 0.0f : FALL * sim->gravity / ( ROTS_TICKS * ROTS_TICKS ) * ROTS_UNIT;
	vec3_t			fall, way;
	int				i;

	VectorSubtract( body->step, body->fall, way );
	VectorCopy( body->fall, fall );
	fall[2] += body->air ? weight : 0.0f;
	VectorAdd( body->wait, way, body->wait );
	body->waiting++;
	VectorClear( body->step );
	if ( !picture && !each ) {
		VectorScale( fall, ROTS_TICKS / ROTS_UNIT, sim->velocity );
		return;
	}
	if ( !picture ) {
		VectorCopy( body->fall, fall );
	} else if ( each ) {
		const float	down = sim->airborne || sim->launched ? weight : 0.0f;

		way[2] = -down * ( ( 1.0f - late ) * ( 1.0f - late ) + late );		// in two parts, one of them with the picture before
		sim->velocity[2] = ( fall[2] - down ) * ROTS_TICKS / ROTS_UNIT;
		fall[2] += way[2];
	} else {
		const float	speed = sqrtf( fall[0] * fall[0] + fall[1] * fall[1] ) * ROTS_TICKS / ROTS_UNIT, ticks = (float)duel.pictureTicks;
		const float	left = sim->ownFriction && speed > 0.0f ? Q_max( speed - sim->friction * ticks / ROTS_TICKS, 0.0f ) / speed : 0.0f;

		fall[2] -= sim->airborne || sim->launched ? weight * ticks : 0.0f;
		VectorScale( fall, ROTS_TICKS / ROTS_UNIT, sim->velocity );
		sim->velocity[0] *= left;
		sim->velocity[1] *= left;
		VectorScale( fall, ticks, fall );		// also if he has moved in one of them by himself
	}
	VectorAdd( body->wait, fall, body->step );
	VectorClear( body->wait );
	body->waiting = 0;
	if ( picture ) {
		VectorAdd( body->step, body->held, body->step );
		for ( i = 0; i < 3; i++ ) {
			body->held[i] = each ? 0.0f : late * body->root[i];
		}
		VectorSubtract( body->step, body->held, body->step );
	}
}

// Nobody moves anybody else: who runs into the other one stops and slides along him. Two who stand in each other stay there until one
// of them moves. Then each goes back by himself, from the second picture on and for as long as they are deeper than DEPTH.
#define PUSH			50.0f	// units a second
#define DEPTH			1.0f	// 0.98 stays, 1.43 does not
#define GAP				0.01f
#define STILL			0.01f

static void Replay_Touch( body_t *body, body_t *other, int ticks ) {
	const float	space = ( body->fight.sim.bodyRadius + other->fight.sim.bodyRadius ) * ROTS_UNIT, gap = GAP * ROTS_UNIT;
	float		*way = body->step;
	const float	length = sqrtf( way[0] * way[0] + way[1] * way[1] );
	vec3_t		away, after;
	float		distance, ahead;

	if ( !body->collides || other->fight.sim.dead || !other->fight.sim.collides || other - duel.bodies == body->fight.sim.partner || fabsf( other->origin[2] - body->origin[2] ) > 60.0f ) {
		body->touches = qfalse;
		return;
	}
	if ( length <= STILL * ROTS_UNIT && !body->stirred && !body->touches ) {
		return;
	}
	body->stirred = qfalse;
	VectorSubtract( body->origin, other->origin, away );
	away[2] = 0.0f;
	distance = VectorNormalize( away );
	ahead = -DotProduct( way, away );
	if ( distance < space ) {
		if ( body->touches && space - distance > DEPTH * ROTS_UNIT ) {
			VectorMA( way, PUSH * ROTS_UNIT * ticks / ROTS_TICKS, away, way );
		} else if ( body->touches && ahead > 0.0f ) {
			VectorMA( way, ahead, away, way );
		}
	} else if ( ahead > 0.0f ) {
		const float	aside = distance * distance - ahead * distance / length * ahead * distance / length;
		const float	reach = ( space + gap ) * ( space + gap ) - aside;
		const float	free = reach > 0.0f ? Q_max( ahead * distance / length - sqrtf( reach ), 0.0f ) / length : 1.0f;

		if ( free < 1.0f ) {
			vec3_t	touch, rest;

			VectorMA( body->origin, free, way, touch );
			VectorSubtract( touch, other->origin, away );
			away[2] = 0.0f;
			VectorNormalize( away );
			VectorScale( way, 1.0f - free, rest );
			rest[2] = 0.0f;
			VectorMA( way, -DotProduct( rest, away ), away, way );
		}
	}
	VectorAdd( body->origin, way, after );
	other->stirred |= Distance( body->origin, after ) > STILL * ROTS_UNIT ? qtrue : qfalse;
	VectorSubtract( after, other->origin, away );
	away[2] = 0.0f;
	body->touches = VectorLength( away ) < space ? qtrue : qfalse;
}

static void Replay_Move( qboolean picture, float late ) {
	vec3_t	before[2];
	int		i;

	for ( i = 1; i >= 0; i-- ) {		// the original's order
		body_t		*body = &duel.bodies[i];
		const int	ticks = body->waiting + 1;

		Replay_Way( body, picture, late );
		if ( !body->waiting ) {
			Replay_Touch( body, &duel.bodies[!i], ticks );
		}
		VectorCopy( body->origin, before[i] );
		VectorAdd( body->origin, body->step, body->origin );
	}
	for ( i = 0; i < 2; i++ ) {
		body_t		*body = &duel.bodies[i];
		rotsSim_t	*sim = &body->fight.sim;

		if ( sim->partner >= 0 && !sim->leads ) {
			VectorCopy( before[i], body->origin );
			VectorClear( body->wait );
			VectorClear( body->held );
			body->waiting = 0;
			if ( picture ) {
				Body_FollowHolder( body );
				VectorAdd( body->origin, body->step, body->origin );
			}
		}
	}
	for ( i = 0; i < 2; i++ ) {
		body_t		*body = &duel.bodies[i];
		rotsSim_t	*sim = &body->fight.sim;
		int			k;

		if ( body->origin[2] <= FLOOR + ( body->flying || sim->airborne ? 0.0f : 8.0f ) ) {
			body->origin[2] = FLOOR;
		}
		for ( k = 0; k < 3; k++ ) {
			body->velocity[k] = ( body->origin[k] - before[i][k] ) * ROTS_TICKS / duel.pictureTicks;
		}
		BG_RotsEndTick( duel.data, sim, body->origin, body->origin[2] <= FLOOR && !( body->waiting && sim->airborne ) ? qtrue : qfalse,
			&body->fight.ticks[sim->tick % ROTS_KEPT_TICKS] );
	}
}

// The original lifts and throws in the tick of the order, our rules let the next one begin with it.
static void Replay_Grip( body_t *body, const rotsSim_t *before ) {
	rotsSim_t	*sim = &body->fight.sim;

	if ( sim->heldBy >= 0 && before->heldBy < 0 ) {
		body->origin[2] += BG_RotsHeldHeight( 1 ) * ROTS_UNIT;
		sim->heldTicks = 1;
	} else if ( sim->heldBy < 0 && before->heldBy >= 0 && sim->knockedBack ) {
		VectorMA( body->origin, ROTS_UNIT / ROTS_TICKS, sim->velocity, body->origin );
	}
}

static void Replay_Tick( const char *line, int tick ) {
	static uint16_t	down[2];
	unsigned		now[2];
	float			camera, late, x[2], y[2];
	rotsSim_t		shown[2];
	qboolean		picture;
	int				i;

	if ( sscanf( line, "%*s %f %f %x %f %f %x %f %f", &camera, &late, &now[0], &x[0], &y[0], &now[1], &x[1], &y[1] ) != 8 ) {
		Stop( 0, "tick %d: %s", tick, line );
	}
	picture = late <= 1.0f ? qtrue : qfalse;
	if ( tick ) {
		Replay_Move( picture, late );
	}
	for ( i = 0; i < 2; i++ ) {
		shown[i] = duel.bodies[i].fight.sim;
	}
	if ( tick ) {
		for ( i = 0; i < 2; i++ ) {
			Replay_Volumes( &duel.bodies[i], duel.picture, picture, late );
		}
		Duel_Judge();
		for ( i = 0; i < 2; i++ ) {
			body_t	*body = &duel.bodies[i];

			Replay_Grip( body, &shown[i] );
			body->fight.ticks[body->fight.sim.tick % ROTS_KEPT_TICKS].numVolumes = 0;
		}
	}
	for ( i = 0; !tick && i < 2; i++ ) {
		Pose_Now( &duel.bodies[i], &duel.bodies[i].last );
		Pose_Now( &duel.bodies[i], &duel.bodies[i].first );
	}
	duel.picture = picture;
	for ( i = 0; duel.picture && i < 2; i++ ) {
		Replay_Brake( &duel.bodies[i], duel.pictureTicks );
	}
	duel.pictureTicks = duel.picture ? 1 : duel.pictureTicks + 1;
	Replay_Rows( tick, shown );
	duel.tick++;
	for ( i = 1; i >= 0; i-- ) {		// the original's second fighter runs first: the other one sees what he does in the same tick
		body_t			*body = &duel.bodies[i];
		const rotsSim_t	before = body->fight.sim;
		rotsPad_t		pad;

		memset( &pad, 0, sizeof( pad ) );
		pad.down = (uint16_t)now[i];
		pad.pressed = pad.down & ( tick ? ~down[i] : 0xffff );
		down[i] = pad.down;
		VectorSet2( pad.stick, x[i], y[i] );
		pad.cameraYaw = camera;
		body->air = before.airborne ? qtrue : qfalse;
		Body_Next( body, &pad );
		Replay_Slide( body, &before );
		Replay_Count( body, &before );
	}
}

static void Run_Replay( rotsData_t *data, const char *path ) {
	FILE	*file = fopen( path, "r" );
	char	line[512];
	int		fighters = 0, tick = 0, who, i;
	float	resist;
	vec3_t	way = { 0.0f, 0.0f, 0.0f };

	if ( !file ) {
		Stop( 0, "cannot read %s\n", path );
	}
	while ( fgets( line, sizeof( line ), file ) ) {
		if ( !strncmp( line, "fighter ", 8 ) ) {
			Replay_Fighter( data, line, fighters++ );
		} else if ( !strncmp( line, "set ", 4 ) && fighters == 2 ) {
			Replay_Set( data, line );
		} else if ( sscanf( line, "shift %d %f %f", &who, &way[0], &way[1] ) == 3 && who >= 0 && who < fighters ) {
			VectorMA( duel.bodies[who].wait, ROTS_UNIT, way, duel.bodies[who].wait );
		} else if ( sscanf( line, "damage %d %f", &who, &resist ) == 2 && who >= 0 && who < fighters ) {
			for ( i = 1; i <= 6; i++ ) {
				duel.bodies[who].fight.sim.resist[i] = resist;
			}
		} else if ( !strncmp( line, "t ", 2 ) && fighters == 2 ) {
			Replay_Tick( line, tick++ );
		} else {
			Stop( 0, "unknown line: %s", line );
		}
	}
	fclose( file );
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

// Guard against speed jumps at a sparse/dense clip boundary and against
// crossing into another clip on the last short interval of a 30 Hz export.
// A copied idle direction is part of the predicted pose. An aim supplied
// independently by the stick or by a scripted turn still has to be honored.
static void Check_Heading( rotsData_t *data ) {
	static const float cases[][2] = {
		{3.98992f, -1.2854f}, {176.14413f, 175.19381f}, {-179.9f, 179.85f},
		{179.85f, -179.9f}, {0.0f, -90.0f}, {-2.0f, 0.0f}
	};
	int		i, j, flags;
	int		words[ROTS_WIRE_WORDS];

	for ( i = 0; i < data->num[ROTSL_CLASSES]; i++ ) {
		if ( !data->classes[i].playable ) {
			continue;
		}
		Duel_Begin( data, &i, 1, 0.0f );
		for ( j = 0; j < (int)ARRAY_LEN( cases ); j++ ) {
			rotsSim_t	server = duel.bodies[0].fight.sim;

			server.yaw = cases[j][1];
			BG_RotsPack( data, &server, words );
			for ( flags = 0; flags < 8; flags++ ) {
				const float	was = cases[j][0];
				rotsSim_t	local = server;

				local.yaw = was;
				local.stickYaw = flags & 1 ? 76.0f : was;
				local.wantYaw = flags & 2 ? -25.0f : was;
				local.yawBefore = flags & 4 ? -15.0f : was;
				local.turnRate = 3.75f;
				local.turnSide = (int8_t)( ( j % 3 ) - 1 );
				if ( BG_RotsCompare( data, &local, words ) != ROTSCMP_CORRECT ) {
					Fail( "yaw-only correction not recognized" );
				}
				BG_RotsCorrect( data, &local, words );
				if ( BG_RotsCompare( data, &local, words ) != ROTSCMP_SAME ||
					local.stickYaw != ( flags & 1 ? 76.0f : local.yaw ) ||
					local.wantYaw != ( flags & 2 ? -25.0f : flags & 1 ? was : local.yaw ) ||
					local.yawBefore != ( flags & 4 ? -15.0f : local.yaw ) ||
					local.turnRate != 3.75f || local.turnSide != ( j % 3 ) - 1 ) {
					Fail( "wrong direction after a heading correction, case %d, flags %d", j, flags );
				}
			}
			// A correction with no change in transmitted yaw cannot replace
			// the more precise local direction.
			server.stickYaw = server.wantYaw = server.yawBefore = server.yaw;
			BG_RotsCorrect( data, &server, words );
			if ( server.yaw != cases[j][1] || server.wantYaw != server.yaw ||
				server.stickYaw != server.yaw || server.yawBefore != server.yaw ) {
				Fail( "heading changed on an equal network sample" );
			}
		}
		break;
	}
}

static void Check_ReplayClock( void ) {
	static rotsSim_t	sim;
	replayClock_t	clock;

	sim.slot = 3;
	sim.ticks = 36;
	sim.starts = 4;
	sim.frame = 0.0f;
	sim.blendLeft = 0;
	Replay_Clock( &clock, &sim, 34.0f );

	// A partner can switch the action before Replay_Rows emits this frame.
	sim.slot = 8;
	sim.ticks = 0;
	sim.starts++;
	sim.blendLeft = 2;
	if ( clock.slot != 3 || clock.ticks != 36 || clock.starts != 4 || clock.blendLeft || clock.frame != 34.0f ) {
		Fail( "partner changed a measured frame" );
	}
	Replay_Clock( &clock, &sim, 1.0f );
	if ( clock.slot != 8 || clock.ticks != 0 || clock.starts != 5 || clock.blendLeft != 2 || clock.frame != 1.0f ) {
		Fail( "next replay clock" );
	}
}

static void Check_PoseClock( void ) {
	rotsPoseHistory_t empty = { 0 };
	rotsPoseStep_t step;
	int body, other;
	int i;

	// Both peers must accept the same recent command. Simulate a full
	// frame of client delay plus the extra server step on a listen game.
	for ( i = 0; i <= 100; ++i ) {
		if ( BG_RotsPoseTime( 1000 + i, 1000, qtrue ) != 1000 ||
			 BG_RotsPoseTime( 1000 + i, 1000, qfalse ) != 1000 + i ) {
			Fail( "local pose at %d ms", i );
		}
	}
	if ( BG_RotsPoseTime( 1000 + ROTS_POSE_COMMAND_AGE, 1000, qtrue ) != 1000 ||
		 BG_RotsPoseTime( 1000 + ROTS_POSE_COMMAND_AGE, 999, qtrue ) != 1000 + ROTS_POSE_COMMAND_AGE ||
		 BG_RotsPoseTime( 1100, 1101, qtrue ) != 1100 ||
		 BG_RotsPoseTime( 12, 0, qtrue ) != 12 ) {
		Fail( "local pose clock" );
	}

	// 10 FPS on a 40 Hz host. The last query for the dodge runs at
	// the same server time as the first command for the next idle.
	step = BG_RotsPoseStep( &empty, &body, 0, 102494, 705, 0.0f );
	for ( i = 102600; i <= 102700; i += 25 ) {
		int pose = BG_RotsHostPoseTime( &step.next, &body, i, 102494, qtrue, 705, 0.0f );
		if ( pose != 102494 ) {
			Fail( "duplicate pose advanced to %d", pose );
		}
		step = BG_RotsPoseStep( &step.next, &body, 0, pose, 705, 0.0f );
	}
	if ( BG_RotsHostPoseTime( &step.next, &body, 102700, 102494, qfalse, 705, 0.0f ) != 102700 ||
		 BG_RotsHostPoseTime( &step.next, &other, 102700, 102494, qtrue, 705, 0.0f ) != 102700 ||
		 BG_RotsHostPoseTime( &step.next, &body, 102700, 102494, qtrue, 215, 0.0f ) != 102700 ||
		 BG_RotsHostPoseTime( &step.next, &body, 102700, 102494, qtrue, 705, 2.0f ) != 102700 ||
		 BG_RotsHostPoseTime( &step.next, &body, 102894, 102494, qtrue, 705, 0.0f ) != 102894 ||
		 BG_RotsHostPoseTime( &step.next, &body, 102480, 102494, qtrue, 705, 0.0f ) != 102480 ) {
		Fail( "reused an unrelated or stale local command" );
	}
	step = BG_RotsPoseStep( &step.next, &body, 0,
			BG_RotsHostPoseTime( &step.next, &body, 102700, 102595, qtrue, 215, 7.0f ), 215, 7.0f );
	if ( !step.known || !step.plays || !step.begins || step.msec != 116 || step.next.start != 102595 ) {
		Fail( "dodge recovery lost its pose history" );
	}
	step = BG_RotsPoseStep( &step.next, &body, 0,
			BG_RotsHostPoseTime( &step.next, &body, 102800, 102595, qtrue, 215, 7.0f ), 215, 7.0f );
	if ( step.plays || step.next.duration != 116 || step.next.start != 102595 ) {
		Fail( "repeated idle expired the blend early" );
	}

	step = BG_RotsPoseStep( &empty, &body, 1, 200, 4, 3.0f );
	if ( !step.plays || step.known || step.msec ) {
		Fail( "first pose must have no previous body" );
	}
	step = BG_RotsPoseStep( &step.next, &body, 1, 205, 4, 0.0f );
	if ( !step.known || !step.plays || step.msec ) {
		Fail( "steady pose" );
	}
	step = BG_RotsPoseStep( &step.next, &body, 1, 210, 4, 3.0f );
	if ( !step.begins || !step.plays || step.msec != 50 ) {
		Fail( "same-slot restart" );
	}
	for ( i = 0; i < 50; i++ ) {
		step = BG_RotsPoseStep( &step.next, &body, 1, 210 + i, 4, 3.0f - i / 17 );
		if ( !step.known || step.begins || step.plays || step.msec || step.next.start != 210 ) {
			Fail( "restarted a blend after %d ms", i );
		}
	}
	step = BG_RotsPoseStep( &step.next, &body, 1, 260, 4, 1.0f );
	if ( !step.plays || step.begins || step.msec ) {
		Fail( "blend expiry" );
	}
	step = BG_RotsPoseStep( &step.next, &body, 1, 265, 5, 2.0f );
	if ( !step.plays || !step.begins || step.msec != 33 ) {
		Fail( "interrupted blend" );
	}
	step = BG_RotsPoseStep( &step.next, &body, 1, 266, 5, 0.0f );
	if ( !step.plays || step.next.blending || step.msec ) {
		Fail( "ended blend" );
	}
	for ( i = 0; i < 4; i++ ) {
		const rotsPoseStep_t fresh = BG_RotsPoseStep( &step.next, i == 0 ? &other : &body,
				i == 1 ? 2 : 1, i == 2 ? 265 : i == 3 ? 766 : 267, 9, 3.0f );
		if ( fresh.known || !fresh.plays || fresh.msec ) {
			Fail( "carried a blend across discontinuity %d", i );
		}
	}
}

static void Check_RigClock( void ) {
	rotsRig_t rig;
	rotsRigClip_t clip;
	int ticks, step, mode, part;
	static const int sizes[] = { 0, 40, 85, 90, 100, 104, 110, 118, 200 };
	int i;

	for ( i = 0; i < (int)( sizeof( sizes ) / sizeof( sizes[0] ) ); ++i ) {
		vec3_t origin = { 11.0f, -13.0f, 27.0f }, scale = { 0.0f, 0.0f, 0.0f };
		const float size = sizes[i] ? sizes[i] / 100.0f : 1.0f;

		BG_RotsTraceModel( sizes[i], -24.0f, origin, scale );
		if ( scale[0] != size || scale[1] != size || scale[2] != size || origin[0] != 11.0f || origin[1] != -13.0f
			|| fabsf( origin[2] - 24.0f * size - 3.0f ) > 0.00001f
			|| fabsf( origin[2] - BG_RotsModelLift( size, -24.0f ) - 27.0f ) > 0.00001f ) {
			Fail( "rig trace at %d percent", sizes[i] );
		}
	}

	memset( &rig, 0, sizeof( rig ) );
	memset( &clip, 0, sizeof( clip ) );
	clip.first = 32769;
	for ( step = 1; step <= 4; ++step ) {
		rig.step = step;
		for ( ticks = 1; ticks <= 66; ++ticks ) {
			const int last = ticks - 1;
			clip.ticks = ticks;
			for ( mode = 0; mode < 3; ++mode ) {
				const int tail = mode == 1 && last % step != 0;
				clip.count = mode == 2 ? ticks : 1 + last / step + tail;
				for ( part = -4; part <= 4 * ticks; ++part ) {
					const float tick = 0.25f * part;
					float expected = mode == 2 ? tick : tick / step;
					if ( tail && tick > last - last % step ) {
						expected = (float)( last / step ) + ( tick - ( last - last % step ) ) / ( last % step );
					}
					if ( expected < 0.0f ) {
						expected = 0.0f;
					} else if ( expected > clip.count - 1 ) {
						expected = (float)clip.count - 1.0f;
					}
					if ( BG_RotsRigFrame( &rig, &clip, tick ) != clip.first + expected ) {
						Fail( "rig clock %d/%d mode %d at %g", ticks, step, mode, tick );
					}
				}
				if ( clip.count > 1 ) {
					const float slope = BG_RotsRigFrame( &rig, &clip, 1.0f ) - clip.first;
					if ( fabsf( BG_RotsRigSpeed( &rig, &clip, -1.0f ) + 3.0f * slope ) > 0.006f ) {
						Fail( "rig blend speed %d/%d mode %d", ticks, step, mode );
					}
				}
			}
		}
	}
}

// An external melee guard must agree with the live ROTS reaction, including
// a turn or a release since the last completed body sample.
static void Check_Parry( void ) {
	static rotsFight_t	actor;
	const vec3_t		from = { 144.0f, 20.0f, 6.0f };
	const int			flags[] = { -1, ROTSQ_IN_AIR, ROTSQ_SUSPENDED, ROTSQ_LOCKED };
	rotsTick_t			*last;
	int					k, i;

	memset( &actor, 0, sizeof( actor ) );
	actor.sim.tick = ROTS_KEPT_TICKS + 7;
	actor.sim.flags[ROTSQ_BLOCK >> 5] |= 1u << ( ROTSQ_BLOCK & 31 );
	if ( BG_RotsCanParry( &actor, from ) ) {
		Fail( "a guard without a body stopped a swing" );
	}
	last = &actor.ticks[( actor.sim.tick - 1 ) % ROTS_KEPT_TICKS];
	last->tick = actor.sim.tick - 1;
	VectorSet( last->origin, 100.0f, 20.0f, 6.0f );
	last->yaw = 180.0f;
	for ( k = 0; k < (int)ARRAY_LEN( flags ); k++ ) {
		if ( flags[k] >= 0 ) {
			actor.sim.flags[flags[k] >> 5] |= 1u << ( flags[k] & 31 );
		}
		for ( i = -180; i <= 180; i++ ) {
			const qboolean expected = (qboolean)( k == 0 ? abs( i ) <= 135 : k != 3 && abs( i ) < 90 );

			actor.sim.yaw = (float)i;
			if ( BG_RotsCanParry( &actor, from ) != expected ) {
				Fail( "external parry with flag %d at yaw %d", flags[k], i );
			}
		}
		if ( flags[k] >= 0 ) {
			actor.sim.flags[flags[k] >> 5] &= ~( 1u << ( flags[k] & 31 ) );
		}
	}
	actor.sim.yaw = 0.0f;
	actor.sim.dead = 1;
	if ( BG_RotsCanParry( &actor, from ) ) {
		Fail( "dead guard" );
	}
	actor.sim.dead = 0;
	last->flags[ROTSQ_BLOCK >> 5] |= 1u << ( ROTSQ_BLOCK & 31 );
	actor.sim.flags[ROTSQ_BLOCK >> 5] &= ~( 1u << ( ROTSQ_BLOCK & 31 ) );
	if ( BG_RotsCanParry( &actor, from ) ) {
		Fail( "released guard" );
	}
}

// Who runs into another one stops at him and slides along him; two who stand in each other come apart slowly, once one moves.
static void Check_Contact( void ) {
	static const vec3_t	middle = { 0.0f, 0.0f, 0.0f };
	const float			space = 34.0f, tick = 1.0f / ROTS_TICKS;
	int					i, k;

	for ( i = 0; i < 360; i++ ) {
		const int	aside = i < 180 ? i : 360 - i;		// from 58 to 59 degrees he only just passes
		vec3_t		at = { -40.0f, 0.0f, 0.0f }, way = { 0.0f, 0.0f, 5.0f }, wish;
		qboolean	touch;

		way[0] = 20.0f * cosf( DEG2RAD( (float)i ) );
		way[1] = 20.0f * sinf( DEG2RAD( (float)i ) );
		VectorCopy( way, wish );
		touch = BG_RotsKeepApart( way, at, middle, space, tick, qfalse );
		if ( ( aside < 58 && !touch ) || ( aside > 59 && ( touch || !VectorCompare( way, wish ) ) ) ) {
			Fail( "way %d: he touches or passes the other one wrongly", i );
		}
		VectorAdd( at, way, at );
		if ( at[2] != 5.0f || sqrtf( at[0] * at[0] + at[1] * at[1] ) < space - 0.01f || ( !i && ( fabsf( at[0] + space ) > 0.02f || at[1] != 0.0f ) ) ) {
			Fail( "way %d ends at %f %f %f", i, at[0], at[1], at[2] );
		}
	}
	for ( k = 0; k < 2; k++ ) {
		vec3_t	at = { -20.0f, 0.0f, 0.0f };

		for ( i = 0; i < ROTS_TICKS; i++ ) {
			vec3_t	way = { 0.0f, 0.0f, 0.0f };

			BG_RotsKeepApart( way, at, middle, space, tick, k ? qtrue : qfalse );
			VectorAdd( at, way, at );
		}
		if ( fabsf( at[0] + ( k ? space - 0.5f * ROTS_UNIT : 20.0f ) ) > 0.5f * ROTS_UNIT || at[1] != 0.0f ) {
			Fail( "two in each other: %f %f after a second", at[0], at[1] );
		}
	}
	for ( k = 1; k < 34; k++ ) {		// a lunge at somebody who already stands in him does not go through
		vec3_t	at = { 0.0f, 0.0f, 0.0f };

		at[0] = k - space;
		for ( i = 0; i < ROTS_TICKS / 2; i++ ) {
			vec3_t		way = { 6.0f, 0.0f, 0.0f };
			const float	before = at[0];

			BG_RotsKeepApart( way, at, middle, space, tick, qtrue );
			VectorAdd( at, way, at );
			if ( at[0] > before + 0.01f && at[0] > -space ) {
				Fail( "a lunge from %d units inside goes on to %f", k, at[0] );
				break;
			}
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

// Whom somebody has just pushed does not hurt him by touching him, however close he stood (0x282C70, 0x15A482).
static void Run_Push( rotsData_t *data, int cls ) {
	const int	classes[2] = { cls, Class_ByName( data, "Obiwan" ) };
	int			distance, pushed = 0;

	for ( distance = 30; distance <= 300; distance += 10 ) {
		float	health;
		int		i;

		Duel_Begin( data, classes, 2, (float)distance );
		health = duel.bodies[1].fight.sim.health;
		for ( i = 1; i <= 150; i++ ) {
			rotsPad_t	pads[2];

			memset( pads, 0, sizeof( pads ) );
			pads[1].cameraYaw = 180.0f;
			pads[0].pressed = pads[0].down = (uint16_t)( i == 20 ? 1 << ROTSB_GRASP : 0 );
			Duel_Tick( pads );
			if ( BG_RotsHasFlag( &duel.bodies[0].fight.sim, ROTSQ_REACTION ) ) {
				Fail( "%s: pushes at %d units and is struck himself (tick %d)", ROTS_STRING( data, data->classes[cls].name ), distance, i );
				return;
			}
		}
		pushed += duel.bodies[1].fight.sim.health < health;
	}
	printf( "%-10s push: %d of 28 distances\n", ROTS_STRING( data, data->classes[cls].name ), pushed );
}

/*
===========================================================================
BOTS
===========================================================================
*/

// A bot plays on the same pad as a player. One who presses nothing, or only holds his block, attacks nobody: all that may
// come from him is a counter, and that one by chance. The saber lock and the trap shunt are what two of the counters lead to.
static void Run_Bots( rotsData_t *data, int cls ) {
	static const char	*const	ways[3] = { "both stand", "hit without block", "hit while he blocks" };
	const int			classes[2] = { Class_ByName( data, "Obiwan" ), cls };
	int					way, i;

	for ( way = 0; way < 3; way++ ) {
		int			attacks = 0, counters = 0, taken = 0, parried = 0;
		uint16_t	starts = 0;

		Duel_Begin( data, classes, 2, 80.0f );
		duel.bodies[1].fight.sim.ai = 1;
		for ( i = 0; i < 6000; i++ ) {
			const rotsSim_t	*bot = &duel.bodies[1].fight.sim;
			rotsPad_t		pads[2];

			memset( pads, 0, sizeof( pads ) );
			if ( way && i % 50 == 20 ) {
				pads[0].down = pads[0].pressed = 1 << ( i / 50 % 5 == 4 ? ROTSB_STRONG : ROTSB_FAST );
			}
			if ( way == 2 ) {
				pads[1].down = 1 << ROTSB_STALK;
			}
			Duel_Tick( pads );
			duel.bodies[0].fight.sim.health = duel.bodies[1].fight.sim.health = 1000.0f;
			if ( bot->starts != starts ) {
				starts = bot->starts;
				if ( BG_RotsHasFlag( bot, ROTSQ_COUNTER ) || !Q_strncmp( Slot_Name( bot, bot->slot ), "SaberLock", 9 )
					|| !Q_strncmp( Slot_Name( bot, bot->slot ), "TrapShunt", 9 ) ) {
					counters++;
				} else if ( BG_RotsHasFlag( bot, ROTSQ_ATTACK ) ) {
					if ( !attacks++ ) {
						Fail( "%s, %s: a bot who presses nothing plays %s", ROTS_STRING( data, data->classes[cls].name ), ways[way], Slot_Name( bot, bot->slot ) );
					}
				}
			}
		}
		for ( i = 0; i < Q_min( duel.numLog, MAX_LOG ); i++ ) {
			if ( duel.log[i].hit.victim == 1 ) {
				duel.log[i].hit.blocked ? parried++ : taken++;
			}
		}
		printf( "%-12s %-20s attacks %d, counters %d, blows %d and %d parried\n", ROTS_STRING( data, data->classes[cls].name ), ways[way], attacks, counters, taken, parried );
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

static qboolean Plays_Half( const rotsSim_t *sim ) {
	return (qboolean)( BG_RotsHasFlag( sim, ROTSQ_GRAB ) || BG_RotsHasFlag( sim, ROTSQ_GRAB_REACT ) );
}

// Whoever plays one half of a sequence made for two has the other one with him, or falls out of it after a few ticks. When
// there are only two, nobody can tear them apart: the one who has begun it with a blow never falls out, even if he kills.
static void Watch_Pairs( const rotsData_t *data, int count, int *alone ) {
	int	k;

	for ( k = 0; k < count; k++ ) {
		const rotsSim_t	*sim = &duel.bodies[k].fight.sim;
		const rotsSim_t	*other = sim->partner >= 0 ? &duel.bodies[sim->partner].fight.sim : NULL;
		const char		*name;

		if ( sim->dead || !Plays_Half( sim ) || ( other && other->partner == k && Plays_Half( other ) ) ) {
			alone[k] = 0;
			continue;
		}
		name = BG_RotsSequenceName( data, sim->cls, sim->slot );
		if ( ++alone[k] == 8 ) {
			Fail( "%s goes on alone", name );
		} else if ( alone[k] == 4 && count == 2 && strstr( name, "_GB" ) ) {
			Fail( "%s has lost the other one", name );
		}
	}
}

static uint32_t Run_Wild( rotsData_t *data, uint32_t seed, int ticks, int count ) {
	int			classes[MAX_BODIES];
	int			alone[MAX_BODIES] = { 0 };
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
				body->fight.sim.ai = bots && ( k & 1 );
				body->fight.done = duel.tick;
				BG_RotsFightInit( &body->fight );
			}
		}
		Duel_Tick( pads );
		Watch_Pairs( data, count, alone );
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

/*
===========================================================================
WHAT THE CLIENT SHOWS
===========================================================================
*/

static struct {
	const rotsData_t	*data;
	qboolean			loud;
	int					orders;
	int					warnings;		// "not enough Force"
} shows;

static void Shows_Order( void *user, const rotsFunc_t *func, const rotsCell_t *args, int frame ) {
	int	i;

	shows.orders++;
	shows.warnings += func->address == 0x2BB7E0;
	if ( func->kind != ROTSK_PRESENTATION ) {
		Fail( "%s is not to be seen", ROTS_STRING( shows.data, func->name ) );
	}
	if ( !shows.loud ) {
		return;
	}
	printf( "    %4d  %s", frame, ROTS_STRING( shows.data, func->name ) );
	for ( i = 0; i < func->cells; i++ ) {
		if ( args[i].i > -100000 && args[i].i < 100000 ) {
			printf( " %d", args[i].i );
		} else {
			printf( " %g", args[i].f );
		}
	}
	printf( "\n" );
}

static float Shows_Ground( void *user, const vec3_t origin, float reach ) {
	return 0.0f;
}

static qboolean Shows_Blocked( void *user, const vec3_t from, const vec3_t to ) {
	return qfalse;
}

static int Shows_Others( void *user, const vec3_t origin, float range, int *entities, int most ) {
	return 0;
}

static qboolean Shows_Other( void *user, int entity, rotsOther_t *out ) {
	return qfalse;
}

// One sequence from its first frame to its last. It must only show: nothing starts, nobody loses Force or health.
static int Shows_Sequence( const rotsData_t *data, int cls, int slot, int word ) {
	const rotsClip_t	*clip = BG_RotsClip( data, cls, slot );
	const char			*name = BG_RotsSequenceName( data, cls, slot );
	rotsSim_t			sim;
	rotsEnv_t			env;
	int					frame;

	memset( &env, 0, sizeof( env ) );
	env.ground = Shows_Ground;
	env.blocked = Shows_Blocked;
	env.other = Shows_Other;
	env.others = Shows_Others;
	env.shown = Shows_Order;
	memset( &sim, 0, sizeof( sim ) );
	sim.cls = (uint8_t)cls;
	sim.slot = ROTS_NONE;
	sim.partner = sim.target = sim.held = -1;
	sim.force = sim.forceMax = sim.health = sim.healthMax = 1000.0f;
	shows.orders = shows.warnings = 0;
	if ( !BG_RotsShowStart( data, &sim, &env, slot, 0, word ) ) {
		Fail( "%s cannot be shown", name );
		return 0;
	}
	for ( frame = 0; frame < clip->ticks; frame++ ) {
		BG_RotsShowFrame( data, &sim, &env, frame, word );
	}
	BG_RotsShowLeave( data, &sim, &env );
	if ( sim.slot != slot || sim.numQueued || sim.starts || sim.force != 1000.0f || sim.health != 1000.0f ) {
		Fail( "%s does more than show itself", name );
	}
	return shows.orders;
}

// These end with the warning when there is not enough Force: the first is a loop, the second ends before its clip does, the
// third goes on elsewhere in the middle.
static void Shows_Warning( const rotsData_t *data, int cls ) {
	static const char *const	names[] = { "ForceHeal", "ForceStun", "ForceLightning" };
	int							i;

	for ( i = 0; i < (int)ARRAY_LEN( names ); i++ ) {
		const int	slot = BG_RotsSlotByName( data, cls, BG_RotsNameByText( data, names[i] ) );

		if ( slot >= 0 && BG_RotsClip( data, cls, slot ) ) {
			Shows_Sequence( data, cls, slot, ROTS_SHOW_KNOWN );
			if ( shows.warnings != 1 ) {
				Fail( "%s without Force: %d warnings", names[i], shows.warnings );
			}
		}
	}
}

static void Run_Shows( const rotsData_t *data, int only, const char *sequence ) {
	int	cls, slot;

	shows.data = data;
	shows.loud = (qboolean)( sequence != NULL );
	for ( cls = 0; cls < data->num[ROTSL_CLASSES]; cls++ ) {
		int	count = 0, plain = 0, charged = 0;

		if ( !data->classes[cls].playable || ( only >= 0 && cls != only ) ) {
			continue;
		}
		for ( slot = 0; slot < data->classes[cls].numSlots; slot++ ) {
			if ( !BG_RotsClip( data, cls, slot ) || ( sequence && Q_stricmp( sequence, BG_RotsSequenceName( data, cls, slot ) ) ) ) {
				continue;
			}
			if ( sequence ) {
				printf( "  plain\n" );
			}
			count++;
			plain += Shows_Sequence( data, cls, slot, ROTS_SHOW_KNOWN | ROTS_SHOW_HOLDS );
			if ( sequence ) {
				printf( "  charged\n" );
			}
			charged += Shows_Sequence( data, cls, slot, ROTS_SHOW_KNOWN | ROTS_SHOW_HOLDS | ROTS_SHOW_ARMS | ROTS_SHOW_SHINES );
		}
		if ( !sequence ) {
			Shows_Warning( data, cls );
		}
		printf( "%-10s %d sequences, %d orders for the client, %d when charged\n", ROTS_STRING( data, data->classes[cls].name ), count, plain, charged );
	}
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

	for ( i = argc - 1; i > 1; i-- ) {
		if ( !Q_strncmp( argv[i], "lag=", 4 ) ) {
			lag = Com_Clampi( 0, 12, atoi( argv[i] + 4 ) );
		} else if ( !strcmp( argv[i], "ai" ) ) {
			bots = qtrue;
		} else if ( !strcmp( argv[i], "look" ) ) {
			looks = qtrue;
		} else if ( !Q_strncmp( argv[i], "through=", 8 ) ) {
			playThrough = Com_Clampi( 0, 36000, atoi( argv[i] + 8 ) );
		} else if ( !strcmp( argv[i], "places" ) ) {
			places_too = qtrue;
		} else {
			continue;
		}
		memmove( &argv[i], &argv[i + 1], ( argc - i ) * sizeof( argv[0] ) );
		argc--;
		mode = argc > 2 ? argv[2] : "";
	}
	if ( argc < 3 ) {
		printf( "duel rots.dat moves [class [victim]] | areas | shots [class] | play class class input [input] [through=tick] | random seed ticks [fighters]\n" );
		return 2;
	}
	data = Load( argv[1] );
	if ( !strcmp( mode, "moves" ) || !strcmp( mode, "areas" ) ) {
		const int	only = argc > 3 ? Class_ByName( data, argv[3] ) : -1;
		const int	victim = Class_ByName( data, argc > 4 ? argv[4] : "Obiwan" );

		for ( cls = 0; cls < data->num[ROTSL_CLASSES]; cls++ ) {
			if ( data->classes[cls].playable && ( only < 0 || cls == only ) ) {
				Run_Moves( data, cls, victim, (qboolean)!strcmp( mode, "areas" ) );
				if ( !strcmp( mode, "areas" ) ) {
					Run_Push( data, cls );
				}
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

		Run_Play( data, classes, argv[5], argc > 6 ? argv[6] : "", argc > 7 ? (float)atof( argv[7] ) : 60.0f );
	} else if ( !strcmp( mode, "shots" ) ) {
		const int	only = argc > 3 ? Class_ByName( data, argv[3] ) : -1;

		Check_Layer();
		Check_Meets( data, Class_ByName( data, "Obiwan" ) );
		for ( cls = 0; cls < data->num[ROTSL_CLASSES]; cls++ ) {
			if ( data->classes[cls].playable && ( only < 0 || cls == only ) ) {
				Run_Shots( data, cls );
			}
		}
	} else if ( !strcmp( mode, "bots" ) ) {
		bots = qtrue;
		for ( cls = 0; cls < data->num[ROTSL_CLASSES]; cls++ ) {
			if ( data->classes[cls].playable ) {
				Run_Bots( data, cls );
			}
		}
	} else if ( !strcmp( mode, "shows" ) ) {
		Run_Shows( data, argc > 3 ? Class_ByName( data, argv[3] ) : -1, argc > 4 ? argv[4] : NULL );
	} else if ( !strcmp( mode, "replay" ) && argc > 3 ) {
		Run_Replay( data, argv[3] );
		return 0;
	} else if ( !strcmp( mode, "random" ) && argc > 4 ) {
		const uint32_t	seed = (uint32_t)atoi( argv[3] );
		const int		ticks = Com_Clampi( 1, 1000000, atoi( argv[4] ) ), count = argc > 5 ? Com_Clampi( 2, MAX_BODIES, atoi( argv[5] ) ) : 2;

		Check_Contact();
		Check_RigClock();
		Check_ReplayClock();
		Check_PoseClock();
		Check_Heading( data );
		Check_Parry();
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
