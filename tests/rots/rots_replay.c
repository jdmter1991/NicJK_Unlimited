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
One fighter of Revenge of the Sith without the engine: the interpreter (bg_rots.c) and the scripts' functions on an endless
floor. The input comes from a file, the result is a table that can be laid beside a recording of the original.

	rots_replay rots.dat check						what every class lacks: sequences and rules that need functions nobody has written
	rots_replay rots.dat play FILE [N [BACK]]		the file below; N: after every N ticks the state is packed for the network and made
													anew from the packed values and the state of BACK ticks ago, as a client does it. BACK less than
													0: of so many ticks later
	rots_replay rots.dat wild CLASS SEED TICKS		wild input; the same twice must end the same

The file, one word and its numbers a line (units of the game, axes of Jedi Academy, degrees):
	fighter CLASS / other CLASS			who plays; who stands there (may be left out)
	at X Y Z YAW						where the fighter stands
	enter SEQUENCE FRAME				plays already
	points HEALTH FORCE
	set OFFSET NUMBER					a variable of the scripts, by its place in the original (hexadecimal)
	quiet								in the next tick nothing may start; what starts all the same is told on stderr
	expect SEQUENCE BLEND WAITS FRAME X Y Z YAW LATE [VX VY VZ]
										this has just started, with so many ticks of the blend left, here: the place that the original
										shows and its velocity. Something else is corrected and told on stderr
	vars								prints the variables of the scripts to stderr
	t DOWN X Y YAW OX OY OZ OYAW [CX CY CZ LATE]
										a tick: buttons (hexadecimal, bits of rotsButton_t), left stick, camera, place of the other one as
										it is seen, and where that one stands at the end of the tick; how many ticks of the fighter's own
										root motion the original does not show yet. Whoever looks for the fighter finds that place
A row of the result shows the state before its tick, like the recordings.
*/

#include <stdio.h>
#include <stdarg.h>
#include "qcommon/q_shared.h"
#include "game/bg_rots.h"

#define FIGHTER		0
#define OTHER		1

typedef struct body_s {
	rotsSim_t	sim;
	rotsEnv_t	env;
	vec3_t		origin;			// map units
	vec3_t		velocity;
	vec3_t		root;			// what the clip gave in the last tick
	vec3_t		rootBefore;		// and in the one before
	float		counted;		// frame as the recordings count it
	qboolean	used;
} body_t;

#define KEPT	64

typedef struct replay_s {
	rotsData_t	*data;
	body_t		bodies[2];
	vec3_t		otherAfter;		// where the other one stands at the end of the tick
	float		late;			// ticks of root motion that the original does not show yet
	rotsTick_t	record;
	uint16_t	down;
	int64_t		tick;
	int			renew;			// ticks between two states made from the network's values
	int			back;			// ticks from there to the state that is known, less than 0 = it is of a later tick
	rotsPad_t	pad;			// of the last tick
	rotsSim_t	kept[KEPT];		// of the last ticks
	int			renewed, refused;
	qboolean	silent;
	qboolean	quiet;
	int			agreed, corrected;	// starts that the original has too, starts that had to be corrected
} replay_t;

static replay_t	replay;

// what q_shared.c wants of the engine
static void Print( const char *format, ... ) {
	va_list	list;

	va_start( list, format );
	vfprintf( stderr, format, list );
	va_end( list );
}

static void NORETURN Stop( int level, const char *format, ... ) {
	va_list	list;

	(void)level;
	va_start( list, format );
	vfprintf( stderr, format, list );
	va_end( list );
	fputc( '\n', stderr );
	exit( 2 );
}

void ( *Com_Printf )( const char *msg, ... ) = Print;
NORETURN_PTR void ( *Com_Error )( int level, const char *error, ... ) = Stop;

/*
===========================================================================
THE WORLD: a floor at height 0
===========================================================================
*/

static float World_Ground( void *user, const vec3_t origin, float reach ) {
	(void)user;
	return origin[2] <= reach ? Q_max( origin[2], 0.0f ) : -1.0f;
}

static qboolean World_Blocked( void *user, const vec3_t from, const vec3_t to ) {
	(void)user;
	(void)from;
	(void)to;
	return qfalse;
}

static void Seen_Place( const body_t *body, vec3_t place ) {
	const float	late = body == &replay.bodies[FIGHTER] ? replay.late : 0.0f;

	VectorMA( body->origin, -Q_min( late, 1.0f ), body->root, place );
	VectorMA( place, -Q_max( late - 1.0f, 0.0f ), body->rootBefore, place );
}

static qboolean World_Other( void *user, int entity, rotsOther_t *out ) {
	const body_t	*body = entity == FIGHTER || entity == OTHER ? &replay.bodies[entity] : NULL;
	float			scale;

	if ( !body || !body->used ) {
		return qfalse;
	}
	scale = replay.data->classes[body->sim.cls].scale * ROTS_UNIT;
	memset( out, 0, sizeof( *out ) );
	out->entity = entity;
	Seen_Place( body, out->origin );
	VectorCopy( body->velocity, out->velocity );
	out->yaw = body->sim.yaw;
	out->radius = body->sim.bodyRadius * scale;
	out->height = body->sim.bodyHeight * scale;
	out->alive = !body->sim.dead;
	out->airborne = body->sim.airborne;
	out->enemy = body != (const body_t *)user;
	out->sim = &body->sim;
	return qtrue;
}

static int World_Others( void *user, const vec3_t origin, float range, int *entities, int most ) {
	const int	other = user == &replay.bodies[FIGHTER] ? OTHER : FIGHTER;

	if ( most < 1 || !replay.bodies[other].used || Distance( origin, replay.bodies[other].origin ) > range ) {
		return 0;
	}
	entities[0] = other;
	return 1;
}

static void Body_Begin( int number, int cls ) {
	body_t	*body = &replay.bodies[number];

	memset( body, 0, sizeof( *body ) );
	body->used = qtrue;
	body->env.user = body;
	body->env.ground = World_Ground;
	body->env.blocked = World_Blocked;
	body->env.other = World_Other;
	body->env.others = World_Others;
	BG_RotsSpawn( replay.data, &body->sim, &body->env, cls, number, 0.0f, 0 );
}

/*
===========================================================================
ONE TICK
===========================================================================
*/

// Two who stand do not walk through each other: the one who moves slides along.
static void Keep_Apart( body_t *body, const rotsMove_t *move ) {
	const body_t	*other = &replay.bodies[OTHER];
	const float		*there = replay.otherAfter;
	const float		space = ( body->sim.bodyRadius + other->sim.bodyRadius ) * ROTS_UNIT;
	vec3_t			away;
	float			distance;

	if ( !other->used || !move->collides || fabsf( there[2] - body->origin[2] ) > body->sim.bodyHeight * ROTS_UNIT ) {
		return;
	}
	VectorSubtract( body->origin, there, away );
	away[2] = 0.0f;
	distance = VectorNormalize( away );
	if ( distance > 0.0f && distance < space ) {
		VectorMA( body->origin, space - distance, away, body->origin );
		VectorMA( body->root, space - distance, away, body->root );
	}
}

// The recordings hold the number with which the last frame of a step was reached until the next step begins.
static void Count_Frame( body_t *body, const rotsSim_t *before ) {
	const rotsSim_t	*sim = &body->sim;

	if ( sim->inPhase && before->inPhase && sim->step == before->step && sim->starts == before->starts && sim->loops == before->loops ) {
		return;
	}
	body->counted = sim->inPhase && sim->frame == sim->cursor ? sim->cursor + sim->phase : sim->frame;
}

static void Fighter_Tick( rotsPad_t *pad );

// The state that a client knows when the values of this tick come: an older one, or one that it has run ahead.
static rotsSim_t Known_State( void ) {
	static replay_t	now;
	const int		back = replay.back;
	rotsSim_t		known;
	int				i;

	if ( back >= 0 ) {
		return replay.kept[Q_max( replay.tick - back, 0 ) % KEPT];
	}
	now = replay;
	replay.renew = 0;
	for ( i = back; i < 0; i++ ) {
		rotsPad_t	pad = now.pad;

		Fighter_Tick( &pad );
	}
	known = replay.bodies[FIGHTER].sim;
	replay = now;
	return known;
}

// The state goes over the network and comes back.
static void Renew( body_t *body ) {
	const rotsSim_t	old = body->sim;
	int				words[ROTS_WIRE_WORDS];

	BG_RotsPack( replay.data, &old, words );
	replay.renewed++;
	body->sim = Known_State();
	body->sim.input = old.input;
	if ( !BG_RotsRebuild( replay.data, &body->sim, &body->env, words, old.tick ) ) {
		body->sim = old;
		replay.refused++;
	} else if ( BG_RotsCompare( replay.data, &body->sim, words ) != ROTSCMP_SAME ) {
		replay.refused++;
		fprintf( stderr, "tick %d: the state made anew packs into other values\n", (int)replay.tick );
	}
}

// Takes back what has started against the recording and does the tick again without input. The buttons stay known for later.
static void Quiet_Tick( body_t *body, const rotsSim_t *before, rotsMove_t *move ) {
	const rotsTracker_t	input = body->sim.input;
	rotsPad_t			nothing;

	memset( &nothing, 0, sizeof( nothing ) );
	nothing.empty = 1;
	nothing.cameraYaw = body->sim.cameraYaw;
	body->sim = *before;
	memset( move, 0, sizeof( *move ) );
	BG_RotsTick( replay.data, &body->sim, &body->env, &nothing, move, &replay.record );
	body->sim.input = input;
	if ( body->sim.starts != before->starts ) {
		fprintf( stderr, "tick %d: something starts without input, slot %d after %d\n", (int)replay.tick, body->sim.slot, before->slot );
	}
}

static void Fighter_Tick( rotsPad_t *pad ) {
	body_t			*body = &replay.bodies[FIGHTER];
	const rotsSim_t	old = body->sim;
	rotsMove_t	move;
	vec3_t		before;
	qboolean	onGround;
	int			i;

	pad->pressed = pad->down & ~replay.down;
	replay.down = pad->down;
	replay.pad = *pad;
	memset( &move, 0, sizeof( move ) );
	BG_RotsTick( replay.data, &body->sim, &body->env, pad, &move, &replay.record );
	if ( replay.quiet && body->sim.starts != old.starts ) {
		Quiet_Tick( body, &old, &move );
	}
	replay.quiet = qfalse;
	Count_Frame( body, &old );
	VectorCopy( body->origin, before );
	VectorCopy( body->root, body->rootBefore );
	VectorCopy( move.root, body->root );
	for ( i = 0; i < 3; i++ ) {
		body->origin[i] += move.step[i] + move.velocity[i] / ROTS_TICKS;
	}
	Keep_Apart( body, &move );
	onGround = (qboolean)( body->origin[2] <= ( move.flying || body->sim.airborne ? 0.0f : 8.0f )
		&& !( body->origin[2] > before[2] && ( move.flying || body->sim.airborne ) ) );
	if ( onGround ) {
		body->origin[2] = 0.0f;
	}
	for ( i = 0; i < 3; i++ ) {
		body->velocity[i] = ( body->origin[i] - before[i] ) * ROTS_TICKS;
	}
	BG_RotsEndTick( replay.data, &body->sim, body->origin, onGround, &replay.record );
	replay.tick++;
	replay.kept[replay.tick % KEPT] = body->sim;
	if ( replay.renew && replay.tick % replay.renew == 0 ) {
		Renew( body );
	}
}

/*
===========================================================================
THE FILE AND THE TABLE
===========================================================================
*/

// By the name of the slot, else by that of the sequence in it.
static int Slot_Named( const char *name ) {
	const rotsData_t	*data = replay.data;
	const int			cls = replay.bodies[FIGHTER].sim.cls, number = BG_RotsNameByText( data, name );
	int					slot = number < 0 ? -1 : BG_RotsSlotByName( data, cls, number );
	const rotsSlot_t	*one;

	if ( slot >= 0 && !Q_stricmp( ROTS_STRING( data, data->seqs[data->slots[data->classes[cls].firstSlot + slot].seq].name ), name ) ) {
		return slot;
	}
	for ( slot = 0; slot < data->classes[cls].numSlots; slot++ ) {
		one = BG_RotsSlot( data, cls, slot );
		if ( one && !Q_stricmp( ROTS_STRING( data, data->seqs[one->seq].name ), name ) ) {
			return slot;
		}
	}
	Stop( 0, "%s has no sequence %s", ROTS_STRING( data, data->classes[cls].name ), name );
	return -1;
}

static void Start( const char *name, int blend, int frame ) {
	body_t		*body = &replay.bodies[FIGHTER];
	rotsLink_t	link;

	memset( &link, 0, sizeof( link ) );
	link.kind = ROTSLINK_BRANCH;
	link.slot = (uint16_t)Slot_Named( name );
	link.blend = (int16_t)blend;
	link.start = (int16_t)frame;
	link.flags = ROTSLF_HOME;
	link.target = replay.bodies[OTHER].used ? OTHER : -1;
	link.speed = 1.0f;
	if ( !BG_RotsStart( replay.data, &body->sim, &body->env, &replay.record, &link ) ) {
		fprintf( stderr, "tick %d: %s does not start\n", (int)replay.tick, name );
	}
	body->counted = body->sim.frame;
}

// The name in the original's tables; the scripts know the same sequence by the name of its slot.
static const char *Playing( const rotsSim_t *sim ) {
	const rotsSlot_t	*slot = BG_RotsSlot( replay.data, sim->cls, sim->slot );

	return slot ? ROTS_STRING( replay.data, replay.data->seqs[slot->seq].name ) : "?";
}

static void Print_Row( void ) {
	const body_t		*body = &replay.bodies[FIGHTER];
	const rotsSim_t		*sim = &body->sim;

	if ( replay.silent ) {
		return;
	}
	if ( !replay.tick ) {
		printf( "tick,seq,clip,frame,speed,blend,ticks,starts,x,y,z,yaw,hp,force,vx,vy,vz,air,target,blades,limbs,windows,flags0,flags1,state,rx,ry\n" );
	}
	printf( "%d,%s,%s,%.4f,%.3f,%d,%d,%d,%.4f,%.4f,%.4f,%.3f,%.1f,%.3f,%.3f,%.3f,%.3f,%d,%d,%X,%X,%X,%X,%X,%d,%.4f,%.4f\n", (int)replay.tick,
		Playing( sim ),
		sim->clip == ROTS_NONE ? "" : ROTS_STRING( replay.data, replay.data->clips[sim->clip].name ),
		body->counted, sim->speed, sim->blendLeft, sim->ticks, sim->starts,
		body->origin[0] / ROTS_UNIT, body->origin[1] / ROTS_UNIT, body->origin[2] / ROTS_UNIT, sim->yaw, sim->health, sim->force,
		sim->velocity[0], sim->velocity[1], sim->velocity[2], sim->airborne, sim->target, sim->bladesOn, sim->limbsOn, sim->windows,
		sim->flags[0], sim->flags[1], sim->state, body->root[0] / ROTS_UNIT, body->root[1] / ROTS_UNIT );
}

static int Class_Named( const char *name ) {
	const int	cls = BG_RotsClassByName( replay.data, name );

	if ( cls < 0 || !replay.data->classes[cls].playable ) {
		Stop( 0, "no fighter is called \"%s\"", name );
	}
	return cls;
}

static void Set_Var( const char *offset, const char *number ) {
	const int		place = (int)strtol( offset, NULL, 16 );
	const int32_t	whole = (int32_t)strtoll( number, NULL, 10 );
	rotsCell_t		*var = BG_RotsVarAt( replay.data, &replay.bodies[FIGHTER].sim, place );
	int				i;

	for ( i = 0; var && i < replay.data->num[ROTSL_VARS]; i++ ) {
		if ( replay.data->vars[i].offset != place ) {
			continue;
		}
		switch ( replay.data->vars[i].type ) {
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

static void Print_Vars( void ) {
	int	i;

	for ( i = 0; i < replay.data->num[ROTSL_VARS]; i++ ) {
		const rotsCell_t	value = replay.bodies[FIGHTER].sim.vars[i];

		if ( value.i ) {
			fprintf( stderr, "%X=%d %s\n", replay.data->vars[i].offset, value.i, ROTS_STRING( replay.data, replay.data->vars[i].name ) );
		}
	}
}

static void Expect( const char *line ) {
	body_t	*body = &replay.bodies[FIGHTER];
	char	name[128];
	int		blend, waits;
	float	frame, yaw, late;
	vec3_t	place, velocity;
	const int	given = sscanf( line, "%*s %127s %d %d %f %f %f %f %f %f %f %f %f", name, &blend, &waits, &frame, &place[0], &place[1], &place[2],
					&yaw, &late, &velocity[0], &velocity[1], &velocity[2] );

	if ( given < 9 ) {
		Stop( 0, "tick %d: %s", (int)replay.tick, line );
	}
	if ( Q_stricmp( Playing( &body->sim ), name ) || body->sim.ticks > 1 ) {
		fprintf( stderr, "tick %d: %s instead of %s\n", (int)replay.tick, Playing( &body->sim ), name );
		body->sim.numQueued = 0;
		Start( name, blend, (int)frame );
		body->sim.numQueued = 0;
		body->sim.clipTicks = 1;
		replay.corrected++;
	} else {
		replay.agreed++;
	}
	body->sim.blendLeft = (int16_t)waits;
	VectorScale( place, ROTS_UNIT, body->origin );
	VectorMA( body->origin, Q_min( late, 1.0f ), body->root, body->origin );
	VectorMA( body->origin, Q_max( late - 1.0f, 0.0f ), body->rootBefore, body->origin );
	body->sim.yaw = yaw;
	if ( given == 12 ) {
		VectorCopy( velocity, body->sim.velocity );
	}
}

static void Do_Line( char *line ) {
	body_t	*body = &replay.bodies[FIGHTER], *other = &replay.bodies[OTHER];
	char	word[32] = "", name[128] = "", rest[64] = "";
	float	n[11];

	sscanf( line, "%31s %127s %63s", word, name, rest );
	if ( !strcmp( word, "fighter" ) ) {
		Body_Begin( FIGHTER, Class_Named( name ) );
	} else if ( !strcmp( word, "other" ) ) {
		Body_Begin( OTHER, Class_Named( name ) );
	} else if ( !strcmp( word, "at" ) && sscanf( line, "%*s %f %f %f %f", &n[0], &n[1], &n[2], &n[3] ) == 4 ) {
		VectorScale( n, ROTS_UNIT, body->origin );
		body->sim.yaw = body->sim.yawBefore = body->sim.stickYaw = n[3];
	} else if ( !strcmp( word, "enter" ) ) {
		Start( name, 0, atoi( rest ) );
	} else if ( !strcmp( word, "points" ) ) {
		body->sim.health = (float)atof( name );
		body->sim.force = (float)atof( rest );
	} else if ( !strcmp( word, "expect" ) ) {
		Expect( line );
	} else if ( !strcmp( word, "quiet" ) ) {
		replay.quiet = qtrue;
	} else if ( !strcmp( word, "set" ) ) {
		Set_Var( name, rest );
	} else if ( !strcmp( word, "vars" ) ) {
		Print_Vars();
	} else if ( !strcmp( word, "t" ) ) {
		rotsPad_t	pad;
		unsigned	down = 0;
		const int	given = sscanf( line, "%*s %x %f %f %f %f %f %f %f %f %f %f %f", &down, &n[0], &n[1], &n[2], &n[3], &n[4], &n[5], &n[6],
						&n[7], &n[8], &n[9], &n[10] );

		if ( given < 4 ) {
			Stop( 0, "tick %d: %s", (int)replay.tick, line );
		}
		memset( &pad, 0, sizeof( pad ) );
		pad.down = (uint16_t)down;
		pad.stick[0] = n[0];
		pad.stick[1] = n[1];
		pad.cameraYaw = n[2];
		if ( other->used ) {
			VectorScale( &n[3], ROTS_UNIT, other->origin );
			VectorScale( &n[given == 12 ? 7 : 3], ROTS_UNIT, replay.otherAfter );
			other->sim.yaw = n[6];
		}
		replay.late = given == 12 ? n[10] : 0.0f;
		Print_Row();
		Fighter_Tick( &pad );
	} else if ( word[0] && word[0] != '#' ) {
		Stop( 0, "unknown line: %s", line );
	}
}

static void Play( const char *path ) {
	FILE	*file = fopen( path, "r" );
	char	line[512];

	if ( !file ) {
		Stop( 0, "cannot read %s", path );
	}
	while ( fgets( line, sizeof( line ), file ) ) {
		Do_Line( line );
	}
	fclose( file );
	if ( replay.agreed + replay.corrected ) {
		fprintf( stderr, "%d starts as in the recording, %d corrected\n", replay.agreed, replay.corrected );
	}
	if ( replay.renew ) {
		fprintf( stderr, "%d states made anew, %d of them failed\n", replay.renewed, replay.refused );
	}
}

/*
===========================================================================
WILD INPUT
===========================================================================
*/

static uint32_t	wildSeed;

static int Wild( int range ) {
	wildSeed = wildSeed * 1664525u + 1013904223u;
	return (int)( ( wildSeed >> 16 ) % (uint32_t)range );
}

static uint32_t Sum( uint32_t sum, const void *data, size_t size ) {
	const uint8_t	*bytes = (const uint8_t *)data;

	while ( size-- ) {
		sum = ( sum ^ *bytes++ ) * 16777619u;
	}
	return sum;
}

static void Check_Numbers( void ) {
	const body_t	*body = &replay.bodies[FIGHTER];
	const rotsSim_t	*sim = &body->sim;
	const float		numbers[] = { sim->cursor, sim->frame, sim->yaw, sim->force, sim->health, body->origin[0], body->origin[1], body->origin[2],
						sim->velocity[0], sim->velocity[1], sim->velocity[2] };
	size_t			i;

	for ( i = 0; i < ARRAY_LEN( numbers ); i++ ) {
		if ( !( fabsf( numbers[i] ) < 1e7f ) ) {
			Stop( 0, "tick %d: number %d is %f", (int)replay.tick, (int)i, numbers[i] );
		}
	}
}

static uint32_t Play_Wild( int cls, uint32_t seed, int ticks ) {
	rotsPad_t	pad;
	uint32_t	sum = 2166136261u;
	int			i, starts = 0, last = -1;

	wildSeed = seed;
	replay.tick = 0;
	replay.down = 0;
	Body_Begin( FIGHTER, cls );
	Body_Begin( OTHER, cls );
	replay.bodies[OTHER].origin[0] = 100.0f * ROTS_UNIT;
	memset( &pad, 0, sizeof( pad ) );
	for ( i = 0; i < ticks; i++ ) {
		if ( !Wild( 6 ) ) {
			pad.down = Wild( 3 ) ? (uint16_t)( 1 << Wild( ROTSB_COUNT ) ) : 0;
			pad.down |= Wild( 8 ) ? 0 : (uint16_t)( 1 << Wild( ROTSB_COUNT ) );
		}
		if ( !Wild( 25 ) ) {
			const float	way = DEG2RAD( Wild( 360 ) );
			const float	size = Wild( 3 ) ? 1.0f : 0.0f;

			VectorSet2( pad.stick, cosf( way ) * size, sinf( way ) * size );
		}
		pad.cameraYaw = BG_RotsAngle( pad.cameraYaw + Wild( 5 ) - 2 );
		pad.circled = (uint8_t)!Wild( 300 );
		Fighter_Tick( &pad );
		Check_Numbers();
		starts += replay.bodies[FIGHTER].sim.starts != last;
		last = replay.bodies[FIGHTER].sim.starts;
		sum = Sum( sum, &replay.bodies[FIGHTER].sim, sizeof( rotsSim_t ) );
		sum = Sum( sum, replay.bodies[FIGHTER].origin, sizeof( vec3_t ) );
	}
	printf( "seed %u: %d ticks, %d sequences, sum %08X\n", seed, ticks, starts, sum );
	return sum;
}

/*
===========================================================================
WHAT IS MISSING
===========================================================================
*/

static int Print_Missing( void ) {
	rotsMissing_t	missing;
	int				i;

	for ( i = 0; BG_RotsListIncomplete( replay.data, -1, i, &missing ); i++ ) {
		printf( "%-12s %-36s needs %s (%X)\n", ROTS_STRING( replay.data, replay.data->classes[missing.cls].name ), missing.name, missing.func, (unsigned)missing.address );
	}
	printf( "%d entries cannot be played\n", i );
	return 0;
}

/*
===========================================================================
*/

static rotsData_t *Load( const char *path ) {
	FILE		*file = fopen( path, "rb" );
	char		error[256] = "";
	rotsData_t	*data;
	void		*bytes;
	long		size;

	if ( !file ) {
		Stop( 0, "cannot read %s", path );
	}
	fseek( file, 0, SEEK_END );
	size = ftell( file );
	fseek( file, 0, SEEK_SET );
	bytes = malloc( size );
	if ( !bytes || fread( bytes, 1, size, file ) != (size_t)size ) {
		Stop( 0, "cannot read %s", path );
	}
	fclose( file );
	data = BG_RotsLoad( bytes, size, error, sizeof( error ) );
	free( bytes );
	if ( !data ) {
		Stop( 0, "%s: %s", path, error );
	}
	return data;
}

int main( int argc, char **argv ) {
	const char	*mode = argc > 2 ? argv[2] : "";
	int			result = 0;

	if ( argc < 3 ) {
		printf( "rots_replay rots.dat check | play FILE [ticks between two rebuilds [ticks back]] | wild CLASS SEED TICKS\n" );
		return 2;
	}
	replay.data = Load( argv[1] );
	if ( !strcmp( mode, "check" ) ) {
		result = Print_Missing();
	} else if ( !strcmp( mode, "play" ) && argc > 3 ) {
		replay.renew = argc > 4 ? atoi( argv[4] ) : 0;
		replay.back = argc > 5 ? Com_Clampi( 1 - KEPT, KEPT - 1, atoi( argv[5] ) ) : 0;
		Play( argv[3] );
		result = replay.refused ? 1 : 0;
	} else if ( !strcmp( mode, "wild" ) && argc > 5 ) {
		const int		cls = Class_Named( argv[3] ), ticks = atoi( argv[5] );
		const uint32_t	seed = (uint32_t)atoi( argv[4] );

		if ( Play_Wild( cls, seed, ticks ) != Play_Wild( cls, seed, ticks ) ) {
			printf( "two equal runs end differently\n" );
			result = 1;
		}
	} else {
		printf( "unknown mode or too few arguments\n" );
		result = 2;
	}
	BG_RotsFree( replay.data );
	return result;
}
