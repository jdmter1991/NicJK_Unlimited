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
// Filename:-	bg_rots_script.c
//
// What the scripts of the fighters can call: the script interface of "Revenge of the Sith", written anew. The table at
// the end names every function; tools/rots knows the same names. A function without a line there is not written yet, and
// a sequence that needs it never starts.
//
// Numbers in comments are addresses in the original. Angles against the body are positive to the left, like yaw; those
// of the stick, of the cones and of AngleToWho are positive to the right.

#include "qcommon/q_shared.h"
#include "bg_rots.h"

#define SCRIPT( name )	static void name( rotsRun_t *run, const rotsCell_t *args, rotsCell_t *result )

#define VAR_BLOCK_TARGET	0xA0
#define VAR_FORCE_TARGET	0x320

#define STALKING			70			// priority of the state
#define FLAG_46				46			// of a sequence, meaning not known: 0x17AA10 finds the ground although the body rises
#define VERSUS_LEVEL		2			// Versus gives everybody the third level of every skill (0x283900)
#define NOWHERE				1e38f		// distance to nobody

#define TARGET_RANGE		1500.0f		// game units. Our own number: a match of the original knows everybody
#define NEAR				200.0f		// beyond it a distance counts twice (0x1A8000)
#define LOWEST_TARGET		-32.0f		// for an attack that says nothing else (0x174F20)
#define HIGHEST_TARGET		68.0f
#define FORCE_RANGE			600.0f
#define FORCE_ARC			90.0f		// whole
#define THROW_ARC			120.0f

#define STICK_LEAST			0.1f		// 0x1F5400: a shorter push has no direction
#define STICK_SIDE			0.0f		// 0x178BC0: each of the four directions counts as soon as the dead zone leaves something of it
#define CIRCLE_LEAST		0.5f		// 0x268BF0

/*
===========================================================================
SMALL HELP
===========================================================================
*/

static rotsCell_t *Var( const rotsRun_t *run, int offset ) {
	static rotsCell_t	nowhere;
	rotsCell_t			*var = BG_RotsVarAt( run->data, run->sim, offset );

	if ( var ) {
		return var;
	}
	nowhere.i = 0;
	return &nowhere;
}

static int Frame_Now( const rotsRun_t *run ) {
	return BG_RotsVarInt( run->data, run->sim, ROTSR_FRAME );
}

static const rotsClass_t *Class_Of( const rotsRun_t *run, const rotsSim_t *sim ) {
	return &run->data->classes[sim->cls];
}

// The slot of a sequence argument; none means the running one.
static int Slot_Arg( const rotsRun_t *run, rotsCell_t slot ) {
	return slot.i == ROTS_NONE ? run->sim->slot : slot.i;
}

static int Frames_In( const rotsRun_t *run, int slot ) {
	const rotsClip_t	*clip = BG_RotsClip( run->data, run->sim->cls, slot );

	return clip ? clip->ticks : 0;
}

static qboolean Mask_Has( const uint32_t flags[2], int flag ) {
	return (qboolean)( flag >= 0 && flag < 64 && ( flags[flag >> 5] >> ( flag & 31 ) & 1 ) );
}

static float Yaw_To( const vec3_t from, const vec3_t to ) {
	return RAD2DEG( atan2f( to[1] - from[1], to[0] - from[0] ) );
}

// Where an entry of the ring points to in the world. A push of some ticks ago follows the camera of now, as in the original.
static float Pushed_Yaw( const rotsSim_t *sim, int entry ) {
	return sim->cameraYaw + RAD2DEG( atan2f( sim->input.stick[entry][1], sim->input.stick[entry][0] ) );
}

static float Pushed_Size( const rotsSim_t *sim, int entry ) {
	const float	ahead = sim->input.stick[entry][0], left = sim->input.stick[entry][1];

	return sqrtf( ahead * ahead + left * left ) / ROTS_STICK_ONE;
}

// Distance over the ground in game units.
static float Way_To( const vec3_t from, const vec3_t to ) {
	const float	x = to[0] - from[0], y = to[1] - from[1];

	return sqrtf( x * x + y * y ) / ROTS_UNIT;
}

// Context+0x2A0: what the scripts are told of the body's direction is from the beginning of the tick, before it turned.
static float Facing( const rotsRun_t *run ) {
	return run->pad && !run->turned ? run->sim->yawBefore : run->sim->yaw;
}

// The original takes angles from the arc cosine of a product in single precision: below 0.014 degrees there are none, and a push
// that is longer than 1 has none near the axis. Turns, and with them the start of ForceRun, hang on that.
static float From_Cosine( float angle, float length ) {
	const float	part = (float)( length * cos( DEG2RAD( (double)angle ) ) );
	const float	size = RAD2DEG( acosf( Com_Clamp( -1.0f, 1.0f, part ) ) );

	return angle < 0.0f ? -size : size;
}

// Angle of somebody against the body, positive to the right.
static float Angle_Right( const rotsRun_t *run, const rotsOther_t *self, const rotsOther_t *other ) {
	return BG_RotsAngle( run->sim->yaw - Yaw_To( self->origin, other->origin ) );
}

static qboolean In_Arc( float angle, float middle, float arc ) {
	return (qboolean)( fabsf( BG_RotsAngle( angle - middle ) ) <= arc * 0.5f );
}

// Right, up, ahead of the body -> axes of the world.
static void To_World( float yaw, float right, float up, float ahead, vec3_t out ) {
	const float	c = cosf( DEG2RAD( yaw ) ), s = sinf( DEG2RAD( yaw ) );

	out[0] = ahead * c + right * s;
	out[1] = ahead * s - right * c;
	out[2] = up;
}

// Texts of the program for a side of the body, as an angle to the right.
static float Side_Angle( const char *side ) {
	static const struct { const char *name; float angle; } sides[] = {
		{ "front", 0.0f }, { "frontright", 45.0f }, { "right", 90.0f }, { "backright", 135.0f },
		{ "back", 180.0f }, { "backleft", 225.0f }, { "left", 270.0f }, { "frontleft", 315.0f }
	};
	size_t	i;

	for ( i = 0; i < ARRAY_LEN( sides ); i++ ) {
		if ( !Q_stricmp( side, sides[i].name ) ) {
			return sides[i].angle;
		}
	}
	return 0.0f;
}

/*
===========================================================================
TARGETS
===========================================================================
*/

// 0x1A79E0: the partner of a paired move, else the enemy of the last attack or homing. -1 = nobody
static int Target_Now( const rotsRun_t *run ) {
	return run->sim->partner >= 0 ? run->sim->partner : run->sim->target;
}

static qboolean Target_Of( const rotsRun_t *run, rotsCell_t who, rotsOther_t *self, rotsOther_t *other ) {
	return (qboolean)( BG_RotsSelf( run, self ) && BG_RotsOther( run, who.i >= 0 ? who.i : Target_Now( run ), other ) );
}

static qboolean Is_Critical( const rotsRun_t *run, const rotsSim_t *sim ) {
	return (qboolean)( sim->health <= Class_Of( run, sim )->criticalLimit + 0.001f );
}

static const rotsState_t *State_Now( const rotsRun_t *run ) {
	const rotsClass_t	*cls = Class_Of( run, run->sim );

	return run->sim->state < cls->numStates ? &run->data->states[cls->firstState + run->sim->state] : NULL;
}

static int State_Priority( const rotsRun_t *run ) {
	const rotsState_t	*state = State_Now( run );

	return state ? state->priority : 0;
}

static float Condition_Score( const rotsRun_t *run, const rotsSim_t *other ) {
	float	score = 0.0f;

	if ( Mask_Has( other->flags, ROTSQ_REACTION ) ) {
		score += 2000.0f;
	}
	if ( Mask_Has( other->flags, ROTSQ_KNOCKDOWN ) || Mask_Has( other->flags, ROTSQ_FACE_DOWN ) ) {
		score += 5000.0f;
	}
	if ( Is_Critical( run, other ) ) {
		score -= 10000.0f;
	}
	if ( Mask_Has( other->flags, ROTSQ_ATTACK ) ) {
		score -= 1000.0f;
	}
	return score;
}

// 0x1A8000: how good a target somebody is; the lowest score wins.
static float Target_Score( const rotsRun_t *run, const rotsOther_t *self, const rotsOther_t *other ) {
	const int			entry = run->sim->input.at;
	const float			distance = Distance( self->origin, other->origin ) / ROTS_UNIT;
	const float			bearing = Yaw_To( self->origin, other->origin );
	float				score = distance * distance;

	if ( distance > NEAR ) {
		score *= 2.0f;
	}
	if ( State_Priority( run ) == STALKING ) {
		score += fabsf( BG_RotsAngle( bearing - run->sim->yaw ) ) * 5000.0f;
		return other->entity == Var( run, VAR_BLOCK_TARGET )->i ? score - 2000.0f : score;
	}
	if ( Pushed_Size( run->sim, entry ) > 0.0f ) {
		const float	part = cosf( DEG2RAD( Pushed_Yaw( run->sim, entry ) - bearing ) );

		if ( part > 0.0f ) {
			return score - 8000.0f - 8000.0f * part;
		}
	}
	return other->sim ? score + Condition_Score( run, other->sim ) : score;
}

// 0x1A9130, 0x1A8EA0: the enemies, once a tick.
static void Targets_Find( rotsRun_t *run ) {
	rotsOther_t	self, other;
	float		scores[ROTS_MAX_TARGETS], score;
	int			near[ROTS_MAX_TARGETS], count, i, at;

	if ( run->targetsKnown || !BG_RotsSelf( run, &self ) || !run->env->others ) {
		return;
	}
	run->targetsKnown = 1;
	run->numTargets = 0;
	count = run->env->others( run->env->user, self.origin, TARGET_RANGE * ROTS_UNIT, near, ROTS_MAX_TARGETS );
	for ( i = 0; i < count; i++ ) {
		if ( near[i] == run->sim->entity || !BG_RotsOther( run, near[i], &other ) || !other.enemy || !other.alive ) {
			continue;
		}
		score = Target_Score( run, &self, &other );
		for ( at = run->numTargets++; at > 0 && scores[at - 1] > score; at-- ) {
			scores[at] = scores[at - 1];
			run->targets[at] = run->targets[at - 1];
		}
		scores[at] = score;
		run->targets[at] = (int16_t)near[i];
	}
}

static int First_Target( rotsRun_t *run ) {
	Targets_Find( run );
	return run->numTargets ? run->targets[0] : -1;
}

// 0x174750: the nearest enemy inside an arc. range: over the ground, 0 = any
static int Nearest_Target( rotsRun_t *run, float range, float arc, float middle ) {
	rotsOther_t	self, other;
	float		best = NOWHERE, distance;
	int			found = -1, i;

	Targets_Find( run );
	if ( !BG_RotsSelf( run, &self ) ) {
		return -1;
	}
	for ( i = 0; i < run->numTargets; i++ ) {
		if ( !BG_RotsOther( run, run->targets[i], &other ) || !In_Arc( Angle_Right( run, &self, &other ), middle, arc )
			|| ( range > 0.0f && Way_To( self.origin, other.origin ) >= range ) ) {
			continue;
		}
		distance = Distance( self.origin, other.origin );
		if ( distance < best ) {
			best = distance;
			found = run->targets[i];
		}
	}
	return found;
}

// The column SeqCategory asks the sequence for what it is and the running flags for the rest.
static uint32_t Category_Of( const rotsData_t *data, const rotsSim_t *sim ) {
	static const struct { uint8_t flag; uint16_t category; } flags[] = {
		{ ROTSQ_REACTION, ROTSC_REACTION }, { ROTSQ_ALT_STANCE, ROTSC_ALT_STANCE }, { ROTSQ_KNOCKDOWN, ROTSC_KNOCKDOWN },
		{ ROTSQ_FACE_DOWN, ROTSC_FACE_DOWN }, { ROTSQ_SUSPENDED, ROTSC_SUSPENDED }, { ROTSQ_IN_AIR, ROTSC_IN_AIR },
		{ ROTSQ_BLOCK, ROTSC_BLOCK }, { ROTSQ_NON_REACTIVE, ROTSC_NON_REACTIVE }, { ROTSQ_SABER_LOCK, ROTSC_SABER_LOCK }
	};
	const rotsSeq_t	*seq = BG_RotsSeq( data, sim->cls, sim->slot );
	uint32_t		category = seq ? seq->category & ( ROTSC_ALT_STANCE - 1 ) : 0;
	size_t			i;

	for ( i = 0; i < ARRAY_LEN( flags ); i++ ) {
		category |= Mask_Has( sim->flags, flags[i].flag ) ? flags[i].category : 0;
	}
	return category;
}

/*
==================
Target_Answer

0x174F20: may this attack go to somebody. "home": are they also so near that the attack turns and draws the fighter to them.
A bot's counter (lucky) may go to a target that is too far away, anything else may not. extra: more range for the second look,
which asks for no least distance either.
==================
*/
static qboolean Target_Answer( rotsRun_t *run, const rotsRow_t *row, int target, float extra, qboolean lucky, qboolean *home ) {
	const qboolean	anyHeight = (qboolean)( !row->height[0] && !row->height[1] );
	rotsOther_t		self, other;
	float			distance, height;

	*home = qfalse;
	if ( !BG_RotsSelf( run, &self ) || !BG_RotsOther( run, target, &other ) || !other.alive ) {
		return qfalse;
	}
	if ( row->category && extra <= 0.0f && other.sim && !( row->category & Category_Of( run->data, other.sim ) ) ) {
		return qfalse;
	}
	if ( row->arc > 0 && !In_Arc( Angle_Right( run, &self, &other ), row->facing, row->arc ) ) {
		return qfalse;
	}
	distance = Way_To( self.origin, other.origin );
	height = ( other.origin[2] - self.origin[2] ) / ROTS_UNIT;
	*home = (qboolean)( distance >= ( extra > 0.0f ? 0 : row->range[0] ) && ( row->range[1] < 0 || distance <= row->range[1] + extra )
		&& height >= ( anyHeight ? LOWEST_TARGET : row->height[0] ) && height <= ( anyHeight ? HIGHEST_TARGET : row->height[1] ) );
	return (qboolean)( *home || lucky );
}

qboolean BG_RotsTargetFits( rotsRun_t *run, const rotsRow_t *row, int target ) {
	qboolean	home;

	return (qboolean)( Target_Answer( run, row, target, 0.0f, qfalse, &home ) && home );
}

/*
===========================================================================
LINKS
===========================================================================
*/

static void Link_Clear( rotsLink_t *link, rotsLinkKind_t kind, int slot, int blend, int start ) {
	memset( link, 0, sizeof( *link ) );
	link->kind = (uint8_t)kind;
	link->slot = (uint16_t)slot;
	link->blend = (int16_t)blend;
	link->start = (int16_t)start;
	link->target = -1;
	link->speed = 1.0f;
}

// Whom the attack goes to. qfalse = the offer does not count.
static qboolean Offer_Target( rotsRun_t *run, const rotsRow_t *row, int flags, qboolean lucky, rotsLink_t *link ) {
	const int	most = ( flags & ROTSLF_FIRST_ONLY ) && run->numTargets > 1 ? 1 : run->numTargets;
	qboolean	home;
	int			i;

	if ( !row ) {
		link->target = most ? run->targets[0] : -1;
		return qtrue;
	}
	for ( i = 0; i < most; i++ ) {
		if ( Target_Answer( run, row, run->targets[i], 0.0f, lucky, &home ) ) {
			link->target = run->targets[i];
			link->flags |= home ? ROTSLF_HOME : 0;
			return qtrue;
		}
	}
	if ( lucky || !( flags & ROTSLF_NO_TARGET ) ) {
		return qfalse;
	}
	if ( run->numTargets && Target_Answer( run, row, run->targets[0], 120.0f, qfalse, &home ) ) {
		link->target = run->targets[0];
		link->flags |= home ? ROTSLF_HOME : 0;
	}
	return qtrue;
}

// A bot tries its luck once for each window (0x1954C0): the tick at which the target's sequence began gives the same number as long as the window is open.
static qboolean Counter_Lucky( const rotsRun_t *run, const rotsCounter_t *counter, const rotsSim_t *opener ) {
	const float	chance = counter->variable == ROTS_NONE ? counter->chance : run->sim->vars[counter->variable].f;
	uint32_t	number;

	if ( run->env->random ) {
		number = (uint32_t)run->env->random( run->env->user, opener->tick - opener->ticks, run->sim->entity, 0xC0000000u | counter->window );
		return (qboolean)( ( number & 0x7FFF ) <= chance * 32767.0f );
	}
	number = (uint32_t)( opener->tick - opener->ticks ) * 0x9E3779B1u ^ run->sim->entity * 0x85EBCA77u ^ counter->window * 0xC2B2AE3Du;
	number = ( number ^ number >> 15 ) * 0x2C1B3C6Du;
	number = ( number ^ number >> 12 ) * 0x297A2D39u;
	number ^= number >> 15;
	return (qboolean)( ( number & 0x7FFF ) <= chance * 32767.0f );
}

// 0x1757C0 from 175C7E on: a counter needs a target that attacks us and holds a window open for this very sequence.
static qboolean Counter_Allowed( rotsRun_t *run, uint16_t slot, int target ) {
	const rotsClass_t	*cls = &run->data->classes[run->sim->cls];
	rotsOther_t			other;
	int					i;

	if ( !BG_RotsOther( run, target, &other ) || !other.sim || !other.sim->windows || other.sim->target != run->sim->entity ) {
		return qfalse;
	}
	for ( i = 0; i < cls->numCounters; i++ ) {
		const rotsCounter_t	*counter = &run->data->counters[cls->firstCounter + i];

		if ( ( other.sim->windows >> counter->window & 1 )
			&& ( counter->slot == slot || BG_RotsSubstitute( run, counter->slot ) == slot )
			&& ( !run->sim->ai || Counter_Lucky( run, counter, other.sim ) ) ) {
			return qtrue;
		}
	}
	return qfalse;
}

// 0x1757C0. In the original a bot fulfils no input: every move that fits is offered, and it chooses by weights (0x17C9D0).
// Here it presses keys like a player (ai_rots.c) and is one for the scripts too. Only its counters come by luck, as there:
// they need no input, but a line in the table and a target.
// Answers whether the offer was taken: the partner's part of a grab follow-up stands behind it.
static qboolean Offer( rotsRun_t *run, const rotsCell_t *args, int flags ) {
	const rotsSim_t		*sim = run->sim;
	const rotsSlot_t	*slot = BG_RotsSlot( run->data, sim->cls, args[1].i );
	const rotsRow_t		*row = slot && slot->row != ROTS_NONE ? &run->data->rows[slot->row] : NULL;
	const rotsState_t	*state = State_Now( run );
	const qboolean		lucky = (qboolean)( sim->ai && slot && Mask_Has( run->data->seqs[slot->seq].flags, ROTSQ_COUNTER ) );
	rotsLink_t			link;

	if ( !slot || run->silent || !Mask_Has( run->data->seqs[slot->seq].flags, ROTSQ_ATTACK ) || ( lucky ? !row : !args[0].i ) ) {
		return qfalse;
	}
	if ( row && sim->force < row->forceCost ) {
		return qfalse;
	}
	if ( row && !lucky && row->states && !BG_RotsHasFlag( sim, ROTSQ_COMMITTED ) && !( state && ( row->states & state->mask ) ) ) {
		return qfalse;
	}
	Targets_Find( run );
	Link_Clear( &link, ROTSLINK_OFFER, args[1].i, args[2].i, args[3].i );
	if ( Offer_Target( run, row, lucky ? 0 : flags, lucky, &link )
		&& ( !Mask_Has( run->data->seqs[slot->seq].flags, ROTSQ_COUNTER ) || Counter_Allowed( run, (uint16_t)args[1].i, link.target ) ) ) {
		BG_RotsOffer( run, &link );
		return qtrue;
	}
	return qfalse;
}

SCRIPT( Offer_Short ) {				// 0x175D20: input, to, blend, start
	result->i = Offer( run, args, 0 );
}

SCRIPT( Offer_Long ) {				// 0x175D60, 0x1757C0: input, to, blend, start, flags, a number that nobody uses
	result->i = Offer( run, args, args[4].i );
}

SCRIPT( Branch ) {					// 0x173DD0: to, blend, start
	const int			to = BG_RotsSubstitute( run, (uint16_t)args[0].i );
	const rotsSlot_t	*slot = BG_RotsSlot( run->data, run->sim->cls, to );
	const int			target = Target_Now( run );
	rotsLink_t			link;

	(void)result;
	if ( !slot || run->silent ) {
		return;
	}
	if ( target >= 0 && slot->row != ROTS_NONE && Mask_Has( run->data->seqs[slot->seq].flags, ROTSQ_ATTACK ) ) {
		BG_RotsHomeByRow( run, &run->data->rows[slot->row], target, qfalse );
	}
	Link_Clear( &link, ROTSLINK_BRANCH, to, args[1].i, args[2].i );
	BG_RotsRequest( run, &link );
}

SCRIPT( Set_Next_Blend ) {			// 0x172860: blend, start; -1 = leave it
	(void)result;
	if ( args[0].i != -1 ) {
		run->sim->nextBlend = (int16_t)args[0].i;
	}
	if ( args[1].i != -1 ) {
		run->sim->nextStart = (int16_t)args[1].i;
	}
}

SCRIPT( To_State ) {				// 0x38A140
	if ( !run->silent ) {
		Set_Next_Blend( run, args, result );
		BG_RotsChooseState( run, qtrue );
	}
}

SCRIPT( Force_State ) {				// 0x38A030
	(void)result;
	BG_RotsForceState( run, args[0].i, (qboolean)( args[1].i != 0 ) );
}

SCRIPT( Choose_State ) {			// 0x38A0A0
	(void)result;
	BG_RotsChooseState( run, (qboolean)( args[0].i != 0 ) );
}

SCRIPT( Run_State_Tick ) {
	(void)args;
	(void)result;
	BG_RotsRunState( run, ROTSS_TICK );
}

SCRIPT( Run_State_Tick2 ) {
	(void)args;
	(void)result;
	BG_RotsRunState( run, ROTSS_TICK2 );
}

SCRIPT( Run_State_Leave ) {
	(void)args;
	(void)result;
	BG_RotsRunState( run, ROTSS_LEAVE );
}

SCRIPT( State_Change_Allowed ) {	// 0x173D70
	(void)args;
	result->i = !BG_RotsHasFlag( run->sim, ROTSQ_COMMITTED );
}

SCRIPT( Get_State_Priority ) {
	(void)args;
	result->i = State_Priority( run );
}

/*
===========================================================================
THE RUNNING SEQUENCE
===========================================================================
*/

SCRIPT( Sequence_Speed ) {
	const rotsSeq_t	*seq = BG_RotsSeq( run->data, run->sim->cls, Slot_Arg( run, args[0] ) );

	result->f = seq ? seq->speed : 0.0f;
}

SCRIPT( Sequence_Frames ) {
	result->i = Frames_In( run, Slot_Arg( run, args[0] ) );
}

SCRIPT( Match_Frame ) {				// 0x1727D0: the same part of another clip
	const int	from = Frames_In( run, Slot_Arg( run, args[1] ) ), to = Frames_In( run, Slot_Arg( run, args[2] ) );

	result->i = from ? (int)( ( args[0].i % from ) / (float)from * to ) : 0;
}

SCRIPT( Frame_At ) {				// 0x172810
	const int	frames = Frames_In( run, Slot_Arg( run, args[1] ) );

	result->i = args[0].f <= 0.0f ? 0 : args[0].f >= 1.0f ? frames : (int)( frames * args[0].f );
}

SCRIPT( Ticks_In_Sequence ) {
	(void)args;
	result->i = run->sim->ticks;
}

SCRIPT( Last_Frame ) {				// 0x1728A0: seen at the change from IdleToRun to RunF
	const rotsClip_t	*clip = BG_RotsClip( run->data, run->sim->cls, run->sim->slot );

	(void)args;
	result->i = clip ? clip->ticks - 1 : -1;
}

SCRIPT( Call_Later ) {				// 0x172920: a handler by name; every call wants it at once
	const char			*name = ROTS_STRING( run->data, args[0].u );
	rotsEvent_t			event = ROTSH_COUNT;

	(void)result;
	if ( !Q_stricmp( name, "SetTwoArms" ) ) {
		event = ROTSH_TWO_ARMS;
	} else if ( !Q_stricmp( name, "SetFourArms" ) ) {
		event = ROTSH_FOUR_ARMS;
	}
	if ( event != ROTSH_COUNT ) {
		BG_RotsEvent( run->data, run->sim, run->env, run->silent ? NULL : run->record, event, NULL, 0 );
	}
}

SCRIPT( Set_Anim_Speed ) {
	(void)result;
	run->sim->speed = args[0].f;
}

SCRIPT( Get_Anim_Speed ) {
	(void)args;
	result->f = run->sim->speed;
}

// 0x172E20: from here on he plays alone, though his sequence was made for two. The rules do the same for the other one.
SCRIPT( Grapple_Release ) {
	run->sim->flags[0] &= ~( 1u << ROTSQ_GRAB | 1u << ROTSQ_GRAB_REACT );
	BG_RotsOrder( run, 0x172E20, args, 0 );
}

SCRIPT( Set_State_Flag ) {			// 0x172980
	const int	flag = args[0].i;

	(void)result;
	if ( flag < 0 || flag > 63 ) {
		return;
	}
	if ( args[1].i ) {
		run->sim->flags[flag >> 5] |= 1u << ( flag & 31 );
	} else {
		run->sim->flags[flag >> 5] &= ~( 1u << ( flag & 31 ) );
	}
}

SCRIPT( State_Flag ) {				// 0x1741A0: while a sequence is left the coming one answers
	const rotsSeq_t	*coming = run->pending == ROTS_NONE ? NULL : BG_RotsSeq( run->data, run->sim->cls, run->pending );

	result->i = Mask_Has( coming ? coming->flags : run->sim->flags, args[0].i );
}

SCRIPT( Is_Playing ) {				// 0x1729B0
	result->i = BG_RotsSubstitute( run, (uint16_t)args[0].i ) == ( run->pending == ROTS_NONE ? run->sim->slot : run->pending );
}

SCRIPT( Substituted ) {
	result->i = BG_RotsSubstitute( run, (uint16_t)args[0].i );
}

SCRIPT( Sine ) {
	(void)run;
	result->f = sinf( args[0].f );
}

SCRIPT( Cosine ) {
	(void)run;
	result->f = cosf( args[0].f );
}

SCRIPT( Square_Root ) {
	(void)run;
	result->f = args[0].f > 0.0f ? sqrtf( args[0].f ) : 0.0f;
}

// 0x176C00. Damage and power go with the name (0x15A12B): second blows and charged ones have rows of their own.
SCRIPT( Set_Attack_Name ) {
	(void)result;
	run->sim->attack = (uint16_t)args[0].i;
	run->sim->row = BG_RotsRowByAttack( run->data, run->sim->cls, run->sim->attack );
}

SCRIPT( Once ) {					// 0x177910: qtrue the first time in a sequence
	const uint32_t	bit = 1u << ( args[0].i & 31 );

	result->i = !( run->sim->once & bit );
	run->sim->once |= bit;
}

SCRIPT( Random_Number ) {
	result->i = BG_RotsRandom( run, args[0].i, args[1].i );
}

static int Clip_By_Name( const rotsData_t *data, const char *name ) {
	int	i;

	for ( i = 0; i < data->num[ROTSL_CLIPS]; i++ ) {
		const char	*own = ROTS_STRING( data, data->clips[i].name );
		const char	*behind = strrchr( own, '/' );

		if ( !Q_stricmp( behind ? behind + 1 : own, name ) ) {
			return i;
		}
	}
	return ROTS_NONE;
}

SCRIPT( Play_Layer ) {				// 0x173B40: clip, bones (0x2357A0), loops, speed, blend, blend out, first frame, priority, layer
	(void)result;
	run->sim->layerClip = args[7].i ? (uint16_t)Clip_By_Name( run->data, ROTS_STRING( run->data, args[0].u ) ) : ROTS_NONE;
	run->sim->layerHead = args[1].i == 0;		// 0 = UpperBody, 13 = BothArmsTorso: the scripts use no others
	run->sim->layerFrame = (float)args[6].i;
	run->sim->layerSpeed = args[3].f;
	run->sim->layerBlend = (uint8_t)args[4].i;
	run->sim->layerOut = (uint8_t)args[5].i;
	run->sim->layerStarts++;
}

SCRIPT( Stop_Layer ) {				// layer, blend out
	(void)result;
	if ( run->sim->layerClip != ROTS_NONE ) {
		run->sim->layerClip = ROTS_NONE;
		run->sim->layerBlend = (uint8_t)args[1].i;
	}
}

/*
===========================================================================
INPUT
===========================================================================
*/

typedef struct rotsStick_s {
	float	right, ahead;		// against the camera
	float	size;
	float	angle;				// against the body, positive to the right
} rotsStick_t;

static int Pad_Entry( const rotsTracker_t *input, int back ) {
	return ( input->at + ROTS_PAD_TICKS - Com_Clampi( 0, ROTS_PAD_TICKS - 1, back ) ) % ROTS_PAD_TICKS;
}

static void Read_Stick( const rotsRun_t *run, int back, rotsStick_t *stick ) {
	const int	entry = Pad_Entry( &run->sim->input, back );
	const float	length = Pushed_Size( run->sim, entry );

	memset( stick, 0, sizeof( *stick ) );
	if ( length > 0.0f ) {
		stick->size = Q_min( length, 1.0f );
		stick->right = -run->sim->input.stick[entry][1] / (float)ROTS_STICK_ONE;
		stick->ahead = run->sim->input.stick[entry][0] / (float)ROTS_STICK_ONE;
		// a short push is brought to the length 1 before, a longer one stays as it is (0x178250)
		stick->angle = From_Cosine( BG_RotsAngle( Facing( run ) - Pushed_Yaw( run->sim, entry ) ), Q_max( length, 1.0f ) );
	}
}

// 0 forward, 1 back, 2 left, 3 right
static qboolean Stick_Side( const rotsStick_t *stick, int side, float least ) {
	const float	way = side < 2 ? stick->ahead : stick->right;

	return (qboolean)( ( side == 0 || side == 3 ? way : -way ) > least );
}

SCRIPT( Read_Sticks ) {				// 0x178BC0: the stick as it was some ticks ago, and as it is now
	const rotsData_t	*data = run->data;
	rotsSim_t			*sim = run->sim;
	rotsStick_t			stick;
	int					i;

	(void)result;
	Read_Stick( run, args[0].i, &stick );
	BG_RotsSetVarFloat( data, sim, ROTSR_MOVE_X, stick.right );
	BG_RotsSetVarFloat( data, sim, ROTSR_MOVE_Y, stick.ahead );
	BG_RotsSetVarFloat( data, sim, ROTSR_MOVE, stick.size );
	BG_RotsSetVarFloat( data, sim, ROTSR_MOVE_ANGLE, stick.angle );
	Read_Stick( run, 0, &stick );
	BG_RotsSetVarFloat( data, sim, ROTSR_STICK_X, stick.right );
	BG_RotsSetVarFloat( data, sim, ROTSR_STICK_Y, stick.ahead );
	BG_RotsSetVarFloat( data, sim, ROTSR_STICK, stick.size );
	BG_RotsSetVarFloat( data, sim, ROTSR_STICK_ANGLE, stick.angle );
	BG_RotsSetVarInt( data, sim, ROTSR_STICK_ANY, 0 );
	for ( i = 0; i < 4; i++ ) {
		static const rotsRole_t	roles[4] = { ROTSR_STICK_FORWARD, ROTSR_STICK_BACK, ROTSR_STICK_LEFT, ROTSR_STICK_RIGHT };
		const qboolean			on = Stick_Side( &stick, i, STICK_SIDE );

		BG_RotsSetVarInt( data, sim, roles[i], on );
		if ( on ) {
			BG_RotsSetVarInt( data, sim, ROTSR_STICK_ANY, 1 );
		}
	}
}

SCRIPT( Stick_Axis ) {				// 0x178740: how many ticks ago
	rotsStick_t	stick;

	Read_Stick( run, args[0].i, &stick );
	result->f = stick.right;
}

SCRIPT( Stick_Axis_Ahead ) {		// 0x178900
	rotsStick_t	stick;

	Read_Stick( run, args[0].i, &stick );
	result->f = stick.ahead;
}

// Where a push of the stick points to in the world; no push = where the camera looks.
static float Stick_Yaw( const rotsRun_t *run, float right, float ahead ) {
	return BG_RotsAngle( run->sim->cameraYaw + ( right != 0.0f || ahead != 0.0f ? RAD2DEG( atan2f( -right, ahead ) ) : 0.0f ) );
}

SCRIPT( Dir_From_Stick ) {			// 0x177DB0
	result->f = Stick_Yaw( run, args[0].f, args[1].f );
}

SCRIPT( Stick_Across ) {			// 0x1781B0: the part of the push to the right of the body
	const qboolean	pushed = (qboolean)( args[0].f != 0.0f || args[1].f != 0.0f );

	result->f = pushed ? sinf( DEG2RAD( Facing( run ) - Stick_Yaw( run, args[0].f, args[1].f ) ) ) : 0.0f;
}

SCRIPT( Stick_Ahead ) {				// 0x178200
	const qboolean	pushed = (qboolean)( args[0].f != 0.0f || args[1].f != 0.0f );

	result->f = pushed ? cosf( DEG2RAD( Facing( run ) - Stick_Yaw( run, args[0].f, args[1].f ) ) ) : 0.0f;
}

// 0x1F5400 to 0x1F5640: is the stick pushed into a part of the circle around the body
static void Sector( const rotsRun_t *run, rotsCell_t *result, qboolean inside ) {
	result->i = inside && BG_RotsVarFloat( run->data, run->sim, ROTSR_STICK ) >= STICK_LEAST;
}

SCRIPT( Stick_Forward ) {
	Sector( run, result, (qboolean)( fabsf( args[0].f ) <= 45.0f ) );
}

SCRIPT( Stick_Back ) {
	Sector( run, result, (qboolean)( fabsf( args[0].f ) >= 135.0f ) );
}

SCRIPT( Stick_Left ) {
	Sector( run, result, (qboolean)( args[0].f > -135.0f && args[0].f < -45.0f ) );
}

SCRIPT( Stick_Right ) {
	Sector( run, result, (qboolean)( args[0].f > 45.0f && args[0].f < 135.0f ) );
}

SCRIPT( Stick_Forward_Narrow ) {
	Sector( run, result, (qboolean)( fabsf( args[0].f ) <= 22.5f ) );
}

SCRIPT( Stick_Back_Narrow ) {
	Sector( run, result, (qboolean)( fabsf( args[0].f ) >= 157.5f ) );
}

SCRIPT( Stick_Forward_Half ) {
	Sector( run, result, (qboolean)( fabsf( args[0].f ) <= 90.0f ) );
}

SCRIPT( Stick_Back_Half ) {
	Sector( run, result, (qboolean)( fabsf( args[0].f ) > 90.0f ) );
}

SCRIPT( Stick_Left_Half ) {
	Sector( run, result, (qboolean)( args[0].f < 0.0f ) );
}

SCRIPT( Stick_Right_Half ) {
	Sector( run, result, (qboolean)( args[0].f >= 0.0f ) );
}

SCRIPT( Held_Frames ) {				// 0x177FF0: button, how many ticks ago
	const rotsTracker_t	*input = &run->sim->input;
	const int			button = args[0].i;
	int					back = args[1].i, held = 0;

	result->i = 0;
	if ( button < 0 || button >= ROTSB_COUNT || back < 0 || back >= ROTS_PAD_TICKS ) {
		return;
	}
	if ( !back ) {
		result->i = input->held[button];
		return;
	}
	for ( ; back < ROTS_PAD_TICKS && input->down[Pad_Entry( input, back )] >> button & 1; back++ ) {
		held++;
		if ( input->went[Pad_Entry( input, back )] >> button & 1 ) {
			break;
		}
	}
	result->i = held;
}

SCRIPT( Pressed ) {					// 0x178070: did it go down within the last ticks
	const rotsTracker_t	*input = &run->sim->input;
	const int			most = Q_min( args[1].i, ROTS_PAD_TICKS - 1 );
	int					back;

	result->i = 0;
	for ( back = 0; back < most && args[0].i >= 0 && args[0].i < ROTSB_COUNT; back++ ) {
		if ( input->went[Pad_Entry( input, back )] >> args[0].i & 1 ) {
			result->i = 1;
			return;
		}
	}
}

typedef enum { PAD_UP, PAD_DOWN, PAD_AGAIN } rotsPadState_t;	// "again": let go and pressed within one tick

// 0x89540: how often something was pressed for "strength" ticks and let go for "length" ticks. states: the oldest first
static int Count_Taps( const uint8_t states[ROTS_PAD_TICKS], const rotsCell_t *args ) {
	const int		strength = args[0].i, length = args[1].i, last = ROTS_PAD_TICKS - 1 - args[4].i, first = last - args[2].i;
	int				held = 0, up = 0, count = 0, i;
	qboolean		seenUp = qfalse, tap = qfalse;

	for ( i = 0; i <= last && i < ROTS_PAD_TICKS; i++ ) {
		held = states[i] == PAD_AGAIN ? 1 : states[i] == PAD_DOWN ? held + 1 : 0;
		up = held ? 0 : up + 1;
		if ( i < first ) {
			continue;
		}
		if ( held ) {
			tap |= seenUp && held >= strength;
			continue;
		}
		seenUp = qtrue;
		if ( tap && up >= length ) {
			count++;
			tap = qfalse;
		}
	}
	return count + ( args[3].i && held && tap );
}

SCRIPT( Tap_Count ) {				// 0x1780F0: button, strength, length, ticks, does a press that still lasts count, ticks ago
	const rotsTracker_t	*input = &run->sim->input;
	uint8_t				states[ROTS_PAD_TICKS];
	int					i;

	result->i = 0;
	if ( args[0].i < 0 || args[0].i >= ROTSB_COUNT ) {
		return;
	}
	for ( i = 0; i < ROTS_PAD_TICKS; i++ ) {
		const int	entry = Pad_Entry( input, ROTS_PAD_TICKS - 1 - i );

		states[i] = input->went[entry] >> args[0].i & 1 ? PAD_AGAIN : input->down[entry] >> args[0].i & 1 ? PAD_DOWN : PAD_UP;
	}
	result->i = Count_Taps( states, args + 1 );
}

SCRIPT( Stick_Tap_Count ) {			// the same for a side of the stick
	uint8_t		states[ROTS_PAD_TICKS];
	rotsStick_t	stick;
	int			i;

	for ( i = 0; i < ROTS_PAD_TICKS; i++ ) {
		Read_Stick( run, ROTS_PAD_TICKS - 1 - i, &stick );
		states[i] = Stick_Side( &stick, args[0].i, STICK_SIDE ) ? PAD_DOWN : PAD_UP;
	}
	result->i = Count_Taps( states, args + 1 );
}

SCRIPT( Stick_Flicks ) {			// 0x178150: angle against the body, width, strength, length, ticks, does the last push count, ticks ago
	const rotsTracker_t	*input = &run->sim->input;
	const float			middle = run->sim->yaw + args[0].f;		// here the direction of now: 0x89324
	const int			end = Pad_Entry( input, args[6].i - 1 );
	float				beside;
	int					held = 0, up = 0, count = 0, back, i;
	qboolean			seenUp = qfalse, flick = qfalse, inside;

	for ( i = args[4].i; i >= 0; i-- ) {
		back = args[6].i + i;
		inside = (qboolean)( fabsf( BG_RotsAngle( input->way[Pad_Entry( input, back )] * ( 360.0f / 65536.0f ) - middle ) ) < args[1].f );
		if ( Pushed_Size( run->sim, Pad_Entry( input, back ) ) > 0.9f && inside ) {
			held += seenUp;
			flick |= seenUp && held >= args[2].i;
		} else if ( Pushed_Size( run->sim, Pad_Entry( input, back ) ) >= 0.8f ) {
			count = 0;						// pushed elsewhere: the original begins to count anew
		} else {
			seenUp = qtrue;
			if ( ++up >= args[3].i && flick ) {
				count++;
				flick = qfalse;
			}
		}
	}
	// the push that still lasts is asked one tick later, and only to one side: from 0x8951E the difference is 0 to 360
	beside = BG_RotsAngle( input->way[end] * ( 360.0f / 65536.0f ) - middle );
	result->i = count + ( args[5].i && flick && Pushed_Size( run->sim, end ) > 0.01f && beside >= 0.0f && beside < args[1].f );
}

SCRIPT( Stick_Circle ) {			// 0x2BBB00: has the stick touched all four sides within so many ticks. left, else the right stick
	rotsStick_t	stick;
	int			sides = 0, back, i;

	if ( !args[1].i ) {
		result->i = run->sim->input.sinceCircle < args[0].i;
		return;
	}
	for ( back = 0; back < args[0].i && back < ROTS_PAD_TICKS; back++ ) {
		Read_Stick( run, back, &stick );
		for ( i = 0; i < 4; i++ ) {
			sides |= Stick_Side( &stick, i, CIRCLE_LEAST ) << i;
		}
	}
	result->i = sides == 15;
}

/*
===========================================================================
DIRECTIONS, TURNING, HOMING
===========================================================================
*/

SCRIPT( Want_Dir ) {				// 0x177D70
	(void)args;
	result->f = run->sim->hasStickYaw ? run->sim->stickYaw : run->sim->yaw;
}

SCRIPT( Set_Want_Dir ) {
	(void)result;
	run->sim->stickYaw = args[0].f;
	run->sim->hasStickYaw = 1;
}

SCRIPT( Want_Own_Dir ) {			// 0x178B90
	(void)args;
	(void)result;
	run->sim->stickYaw = run->sim->yaw;
	run->sim->hasStickYaw = 1;
}

SCRIPT( Angle_To ) {				// 0x177EB0: positive to the left
	result->f = From_Cosine( BG_RotsAngle( args[0].f - Facing( run ) ), 1.0f );
}

SCRIPT( Circle_Start ) {			// 0x174600: the way of clips with ROTSQ_STALK goes around the target from now on
	(void)args;
	(void)result;
	if ( !run->sim->circles ) {
		run->sim->circles = 1;
		run->sim->stalkTarget = -1;
		run->sim->stalkAngle = 0.0f;
	}
}

SCRIPT( Circle_End ) {				// 0x1746A0
	(void)args;
	(void)result;
	run->sim->circles = 0;
}

SCRIPT( Circle_Where ) {			// 0x1746F0: angle, stick, target. The scripts leave the other three (two speeds, only near the axes) at 0
	(void)result;
	if ( args[1].f > 0.0f ) {
		run->sim->stalkAngle = args[0].f;
	}
	run->sim->stalkTarget = (int16_t)args[2].i;
}

SCRIPT( Turn_To ) {					// 0x1739D0: direction, degrees a second, only to the right, only to the left
	rotsSim_t	*sim = run->sim;

	(void)result;
	sim->wantYaw = args[0].f;
	sim->turnRate = args[1].f / ROTS_TICKS;
	sim->turnSide = args[2].i ? -1 : args[3].i ? 1 : 0;
}

SCRIPT( Set_Heading ) {				// 0x172CB0: only with WallAngle; turns the body so that the wall lies there
	(void)result;
	run->sim->yaw = BG_RotsAngle( run->sim->yaw - args[0].f );
}

SCRIPT( Wall_Angle ) {				// 0x179240
	(void)args;
	result->f = run->sim->wallAngle;
}

static void Home( rotsRun_t *run, int target, int ticks, float rate, float offset ) {
	rotsHoming_t	homing;

	memset( &homing, 0, sizeof( homing ) );
	homing.target = (int16_t)target;
	homing.ticks = (int16_t)ticks;
	homing.rate = rate;
	homing.offset = offset;
	homing.distance = -1.0f;
	BG_RotsHome( run, &homing );
}

SCRIPT( Turn_To_Target ) {			// 0x172A40: who, degrees a second, angle beside them
	const float	rate = args[1].i / (float)ROTS_TICKS;
	rotsOther_t	self, other;
	float		angle;

	if ( args[0].i < 0 || !BG_RotsSelf( run, &self ) || !BG_RotsOther( run, args[0].i, &other ) || rate <= 0.0f ) {
		return;
	}
	angle = fabsf( BG_RotsAngle( args[2].i - Angle_Right( run, &self, &other ) ) );
	Home( run, args[0].i, Q_min( (int)( angle / rate ) + 1, 254 ), rate, (float)args[2].i );
	result->i = 1;
}

SCRIPT( Turn_To_Who ) {				// 0x2BB590: who, ticks, angle beside them
	(void)result;
	if ( args[0].i >= 0 ) {
		Home( run, args[0].i, args[1].i, 0.0f, (float)args[2].i );
	}
}

SCRIPT( Turn_To_Force_Target ) {	// 0x2BC940: ticks, angle, somebody else than the target of the Force. Always answers no
	const int	who = args[2].i >= 0 ? args[2].i : Var( run, VAR_FORCE_TARGET )->i;

	result->i = 0;
	if ( who >= 0 ) {
		Home( run, who, args[0].i, 0.0f, args[1].f );
	}
}

SCRIPT( Find_Target ) {				// 0x174750: range, arc, side
	result->i = Nearest_Target( run, args[0].f, args[1].f, Side_Angle( ROTS_STRING( run->data, args[2].u ) ) );
	if ( result->i >= 0 ) {
		Home( run, result->i, 0, 0.0f, 0.0f );
	}
}

SCRIPT( Take_Nearest_Enemy ) {		// 0x175590
	(void)args;
	result->i = Nearest_Target( run, 0.0f, 360.0f, 0.0f );
	if ( result->i >= 0 ) {
		Home( run, result->i, 0, 0.0f, 0.0f );
	}
}

SCRIPT( Home_On_Target ) {			// 0x174960: ticks, degrees a second, angle beside them, range, arc, side
	const float	side = Side_Angle( ROTS_STRING( run->data, args[5].u ) );
	int			target = run->sim->target;
	rotsOther_t	self, other;

	(void)result;
	if ( target < 0 ) {
		target = Nearest_Target( run, args[3].f, args[4].f, side );
	}
	if ( !BG_RotsSelf( run, &self ) || !BG_RotsOther( run, target, &other ) ) {
		return;
	}
	if ( ( args[3].f <= 0.0f || Way_To( self.origin, other.origin ) <= args[3].f ) && In_Arc( Angle_Right( run, &self, &other ), side, args[4].f ) ) {
		Home( run, target, Q_min( args[0].i, 1000 ), args[1].i / (float)ROTS_TICKS, (float)args[2].i );
	}
}

SCRIPT( Update_Target ) {			// 0x1742D0
	(void)args;
	result->i = First_Target( run ) >= 0;
}

SCRIPT( Get_Target_Id ) {			// 0x177630: the target that the player has chosen, else the best one
	(void)args;
	result->i = run->sim->chosenTarget >= 0 ? run->sim->chosenTarget : First_Target( run );
}

SCRIPT( Clear_Target ) {			// 0x172D90
	(void)args;
	result->i = run->sim->target >= 0;
	run->sim->target = run->sim->homing.target = -1;
}

SCRIPT( Target_In_Cone ) {			// 0x174460: angle, arc, near, far, low, high
	rotsOther_t	self, other;
	int			i;

	result->i = 0;
	Targets_Find( run );
	for ( i = 0; i < run->numTargets && !result->i; i++ ) {
		if ( BG_RotsSelf( run, &self ) && BG_RotsOther( run, run->targets[i], &other ) ) {
			const float	distance = Way_To( self.origin, other.origin ), height = ( other.origin[2] - self.origin[2] ) / ROTS_UNIT;

			result->i = distance >= args[2].f && distance <= args[3].f && height >= args[4].f && height <= args[5].f
				&& In_Arc( Angle_Right( run, &self, &other ), args[0].f, args[1].f );
		}
	}
}

/*
===========================================================================
THE OTHERS
===========================================================================
*/

SCRIPT( Target_Id ) {
	(void)args;
	result->i = Target_Now( run );
}

SCRIPT( Own_Id ) {
	(void)args;
	result->i = run->sim->entity;
}

SCRIPT( Partner_Id ) {				// 0x172DC0, 0x2BD700
	(void)args;
	result->i = run->sim->partner;
}

SCRIPT( Stick_Target ) {			// 0x2BC870: chosen with the right stick
	(void)args;
	result->i = run->sim->chosenTarget;
}

SCRIPT( Drop_Stick_Target ) {		// 0x2BC0B0
	(void)args;
	(void)result;
	run->sim->chosenTarget = -1;
	run->sim->chosenTicks = 0;
}

SCRIPT( Exists ) {
	rotsOther_t	other;

	result->i = BG_RotsOther( run, args[0].i, &other );
}

// 0x173260: over the ground to a place beside somebody: right, up, ahead in their axes. NOWHERE = nobody
static float Distance_To( const rotsRun_t *run, const rotsCell_t *args ) {
	rotsOther_t	self, other;
	vec3_t		offset;

	if ( !Target_Of( run, args[0], &self, &other ) ) {
		return NOWHERE;
	}
	To_World( other.yaw, args[1].f, args[2].f, args[3].f, offset );
	VectorMA( other.origin, ROTS_UNIT, offset, other.origin );
	return Way_To( self.origin, other.origin );
}

SCRIPT( Get_Distance ) {
	result->f = Distance_To( run, args );
}

SCRIPT( Distance_Squared ) {		// 0x1733B0
	const float	distance = Distance_To( run, args );

	result->f = distance == NOWHERE ? NOWHERE : distance * distance;
}

SCRIPT( Target_Distance_Squared ) {	// 0x1771F0
	rotsOther_t	self, other;
	rotsCell_t	nobody;

	(void)args;
	nobody.i = -1;
	result->f = Target_Of( run, nobody, &self, &other ) ? Square( Way_To( self.origin, other.origin ) ) : NOWHERE;
}

SCRIPT( Distance_To_Who ) {			// 0x1743B0: over the ground, below zero when they stand behind
	rotsOther_t	self, other;

	result->f = NOWHERE;
	if ( BG_RotsSelf( run, &self ) && BG_RotsOther( run, args[0].i, &other ) ) {
		result->f = Way_To( self.origin, other.origin );
		if ( fabsf( Angle_Right( run, &self, &other ) ) > 90.0f ) {
			result->f = -result->f;
		}
	}
}

SCRIPT( Angle_To_Who ) {			// 0x173590: nobody = the target, else whom the block looks at. Positive to the right
	rotsOther_t	self, other;
	rotsCell_t	who = args[0];

	if ( who.i < 0 && Target_Now( run ) < 0 ) {
		who.i = Var( run, VAR_BLOCK_TARGET )->i;
	}
	result->f = Target_Of( run, who, &self, &other ) ? Angle_Right( run, &self, &other ) : 0.0f;
}

SCRIPT( Angle_Beside ) {			// 0x2BB6C0: the same to the left
	rotsOther_t	self, other;

	result->f = BG_RotsSelf( run, &self ) && BG_RotsOther( run, args[0].i, &other ) ? -Angle_Right( run, &self, &other ) : 0.0f;
}

SCRIPT( Pitch_To_Target ) {			// 0x1736D0: from the middle of the body to that of the target
	rotsOther_t	self, other;
	rotsCell_t	nobody;

	(void)args;
	nobody.i = -1;
	result->f = 0.0f;
	if ( Target_Of( run, nobody, &self, &other ) ) {
		const float	up = other.origin[2] + other.height * 0.5f - self.origin[2] - self.height * 0.5f;

		result->f = RAD2DEG( atan2f( up / ROTS_UNIT, Way_To( self.origin, other.origin ) ) );
	}
}

// The fighter that the scripts mean by "target". NULL = nobody, or not of this kind.
static const rotsSim_t *Target_Sim( const rotsRun_t *run ) {
	rotsOther_t	other;

	return BG_RotsOther( run, Target_Now( run ), &other ) ? other.sim : NULL;
}

SCRIPT( Target_Frame ) {			// 0x174160
	const rotsSim_t	*target = Target_Sim( run );

	(void)args;
	result->i = target ? BG_RotsVarInt( run->data, target, ROTSR_FRAME ) : -1;
}

SCRIPT( Target_Has_Flag ) {
	const rotsSim_t	*target = Target_Sim( run );

	result->i = target && Mask_Has( target->flags, args[0].i );
}

SCRIPT( Target_Plays ) {			// 0x174260: name, who
	const int			name = BG_RotsNameByText( run->data, ROTS_STRING( run->data, args[0].u ) );
	const rotsSlot_t	*slot;
	rotsOther_t			other;

	result->i = 0;
	if ( name >= 0 && BG_RotsOther( run, args[1].i >= 0 ? args[1].i : Target_Now( run ), &other ) && other.sim ) {
		slot = BG_RotsSlot( run->data, other.sim->cls, other.sim->slot );
		result->i = slot && slot->name == name;
	}
}

SCRIPT( Target_Is_Critical ) {
	const rotsSim_t	*target = Target_Sim( run );

	(void)args;
	result->i = target && Is_Critical( run, target );
}

SCRIPT( Target_Health ) {			// 0x177C50: who, nobody = the target. Of somebody of another kind only the caller knows it
	rotsOther_t	other;

	result->f = BG_RotsOther( run, args[0].i >= 0 ? args[0].i : Target_Now( run ), &other ) && other.sim ? other.sim->health : 0.0f;
}

SCRIPT( Target_Is_Class ) {			// 0x1770F0
	const rotsSim_t	*target = Target_Sim( run );

	result->i = target && BG_RotsClassByName( run->data, ROTS_STRING( run->data, args[0].u ) ) == target->cls;
}

SCRIPT( Is_Player ) {
	(void)args;
	result->i = 1;			// bots play on the same pad (Offer)
}

SCRIPT( Is_AI ) {
	(void)args;
	result->i = 0;
}

SCRIPT( Model_Is ) {				// 0x179080: in a match every class wears the body of its own name
	result->i = BG_RotsClassByName( run->data, ROTS_STRING( run->data, args[0].u ) ) == run->sim->cls;
}

/*
===========================================================================
MOVEMENT
===========================================================================
*/

SCRIPT( Set_Root_Motion ) {			// 0x173980: over the ground, in height
	(void)result;
	run->sim->rootMoves = args[0].i != 0;
	run->sim->rootRises = args[1].i != 0;
}

SCRIPT( Set_Run_Flag ) {			// 0x179270
	(void)result;
	run->sim->walksAfterSpeed = args[0].i != 0;
}

SCRIPT( Set_Collide ) {				// 0x179FA0
	(void)result;
	run->sim->collides = args[0].i != 0;
}

/*
==================
Knock_Back

0x179F60: first, launch, ticks, power, factor. Turns the blow that started this reaction into a slide. Every call has
launch 0, so the other way of the original, a flight (0x156840), is not written.
==================
*/
SCRIPT( Knock_Back ) {
	rotsSim_t	*sim = run->sim;
	vec3_t		way;
	float		length;

	(void)result;
	VectorCopy( sim->blow, way );
	length = VectorLength( way );
	if ( length <= 0.0f || args[2].i <= 0 || args[3].f <= 0.0f ) {
		return;
	}
	if ( BG_RotsHasFlag( sim, ROTSQ_BLOCK ) ) {
		VectorScale( way, sim->blowBlocked / length, way );
	}
	VectorScale( way, args[4].f, way );
	To_World( sim->blowYaw, way[0], way[1], way[2], sim->slide );
	sim->slidePower = args[3].f;
	sim->slideTicks = (int16_t)args[2].i;
	sim->slideDone = 0;
	sim->knockedBack = 1;
}

SCRIPT( End_Knock_Back ) {			// 0x17A670
	(void)args;
	(void)result;
	run->sim->slideTicks = run->sim->slideDone = 0;
	run->sim->knockedBack = 0;
}

// Right, up, ahead and a speed. local: the first three are only a direction, in the axes of the body.
static void Launch_Velocity( rotsRun_t *run, const rotsCell_t *args, vec3_t velocity ) {
	const float	length = sqrtf( Square( args[0].f ) + Square( args[1].f ) + Square( args[2].f ) );

	if ( !args[4].i ) {
		VectorSet( velocity, args[2].f, -args[0].f, args[1].f );
		VectorScale( velocity, args[3].f, velocity );
		return;
	}
	To_World( Facing( run ), args[0].f, args[1].f, args[2].f, velocity );
	VectorScale( velocity, length > 0.0f ? args[3].f / length : 0.0f, velocity );
	run->sim->launched |= args[1].f > 0.0f;
}

SCRIPT( Launch ) {					// 0x17A280
	vec3_t	velocity;

	(void)result;
	Launch_Velocity( run, args, velocity );
	VectorAdd( run->sim->velocity, velocity, run->sim->velocity );
}

SCRIPT( Launch_Along ) {			// 0x17A160: instead of what was there
	(void)result;
	Launch_Velocity( run, args, run->sim->velocity );
}

SCRIPT( Scale_Velocity ) {			// 0x17A510: right, up, ahead
	rotsSim_t	*sim = run->sim;
	const float	yaw = Facing( run ), c = cosf( DEG2RAD( yaw ) ), s = sinf( DEG2RAD( yaw ) );
	const float	ahead = sim->velocity[0] * c + sim->velocity[1] * s, right = sim->velocity[0] * s - sim->velocity[1] * c;

	(void)result;
	To_World( yaw, right * args[0].f, sim->velocity[2] * args[1].f, ahead * args[2].f, sim->velocity );
}

SCRIPT( Extra_Step ) {				// 0x17A5E0: right, up, ahead, once in this tick
	vec3_t	step;

	(void)result;
	if ( run->move ) {
		To_World( Facing( run ), args[0].f, args[1].f, args[2].f, step );
		VectorMA( run->move->step, ROTS_UNIT, step, run->move->step );
	}
}

SCRIPT( Fall_Ahead ) {				// 0x17A980: walked over an edge, so the body keeps the velocity it had, or a part of it
	rotsOther_t	self;

	(void)result;
	if ( !run->sim->ownFriction && !run->sim->hasAirControl && !run->sim->slideTicks && BG_RotsSelf( run, &self ) ) {
		VectorScale( self.velocity, args[0].f / ROTS_UNIT, run->sim->velocity );
	}
}

SCRIPT( Velocity_Up ) {
	(void)args;
	result->f = run->sim->velocity[2];
}

SCRIPT( Set_Gravity_Scale ) {		// 0x17A0C0
	result->f = run->sim->gravity;
	run->sim->gravity = args[0].f;
	if ( args[0].f == 0.0f ) {
		VectorClear( run->sim->velocity );
	}
}

SCRIPT( Set_Friction ) {			// 0x17A800
	(void)result;
	run->sim->friction = args[0].f;
	run->sim->ownFriction = 1;
}

SCRIPT( Reset_Friction ) {			// 0x17A820
	(void)args;
	(void)result;
	run->sim->ownFriction = 0;
}

SCRIPT( Air_Control ) {				// 0x2BB2B0: acceleration, highest speed, degrees a second. Ends a slide
	(void)result;
	run->sim->hasAirControl = 1;
	run->sim->airControl[0] = args[0].f;
	run->sim->airControl[1] = args[1].f;
	run->sim->airControl[2] = args[2].f;
	run->sim->slideTicks = 0;
}

#define MOVER_AIR_CONTROL	256			// 0x2B4C10

SCRIPT( End_Air_Control ) {			// 0x17A040: -1 = whatever moves the body
	(void)result;
	if ( args[0].i == MOVER_AIR_CONTROL || args[0].i == -1 ) {
		run->sim->hasAirControl = 0;
	}
}

SCRIPT( Mover_Is ) {				// 0x17A080
	result->i = args[0].i == MOVER_AIR_CONTROL && run->sim->hasAirControl;
}

SCRIPT( On_Ground ) {
	(void)args;
	result->i = !run->sim->airborne;
}

SCRIPT( Is_Falling ) {				// 0x17A970
	(void)args;
	result->i = run->sim->airborne && !BG_RotsHasFlag( run->sim, ROTSQ_SUSPENDED );
}

SCRIPT( Near_Ground ) {				// 0x17AB70: falls, and the ground is not farther away than this
	const float	reach = args[0].f + 2.0f;
	rotsOther_t	self;
	float		height;

	result->i = 1;
	if ( run->sim->launched ) {
		result->i = 0;
	} else if ( run->sim->airborne && run->sim->gravity > 0.0f ) {
		height = BG_RotsSelf( run, &self ) && run->env->ground ? run->env->ground( run->env->user, self.origin, reach * ROTS_UNIT ) : -1.0f;
		result->i = run->sim->velocity[2] <= 0.0f && height >= 0.0f && height < reach * ROTS_UNIT;
	}
}

SCRIPT( Flat_Ground ) {				// 0x17A920: the upward part of the ground's normal; whatever the map lets somebody stand on is flat enough
	(void)run;
	(void)args;
	result->f = 1.0f;
}

SCRIPT( Look_At_Ground ) {			// 0x17AA10: is the ground so near that this still counts as standing
	const rotsSim_t	*sim = run->sim;
	rotsOther_t		self;

	if ( sim->gravity <= 0.0f && args[1].i ) {
		result->i = 1;
		return;
	}
	result->i = 0;
	if ( sim->launched || BG_RotsHasFlag( sim, ROTSQ_SUSPENDED ) || ( sim->airborne && sim->velocity[2] > 0.0f && !BG_RotsHasFlag( sim, FLAG_46 ) ) ) {
		return;
	}
	if ( !sim->airborne ) {
		result->i = 1;
	} else if ( BG_RotsSelf( run, &self ) && run->env->ground ) {
		const float	reach = ( args[0].f + 0.01f ) * ROTS_UNIT;		// Grievous comes down to exactly 2.0 above it
		const float	height = run->env->ground( run->env->user, self.origin, reach );

		result->i = height >= 0.0f && height < reach;
	}
}

SCRIPT( No ) {						// things that no map of a match has: moving ground, marks of the ground, the second fight with Dooku
	(void)run;
	(void)args;
	result->i = 0;
}

SCRIPT( Yes ) {
	(void)run;
	(void)args;
	result->i = 1;
}

// Switches that mean nothing here: numbers that nobody reads, and what our own movement does in its own way (the
// cylinder that keeps two bodies apart, how it grows for somebody who lies on the ground).
SCRIPT( Nothing ) {
	(void)run;
	(void)args;
	(void)result;
}

/*
===========================================================================
THE BODY, BLADES, LIMBS, WINDOWS
===========================================================================
*/

SCRIPT( Set_Body ) {				// 0x17A7D0, 0x2BBA10
	(void)result;
	run->sim->bodyOn = args[0].i != 0;
}

SCRIPT( Set_Body_Size ) {			// 0x2BB9C0: radius, height
	(void)result;
	run->sim->bodyRadius = args[0].f;
	run->sim->bodyHeight = args[1].f;
}

SCRIPT( Set_Resistance ) {			// 0x2BBBB0: type, part of the damage that counts. The third number would leave out the original's bots
	(void)result;
	if ( args[0].i >= 0 && args[0].i < (int)ARRAY_LEN( run->sim->resist ) ) {
		run->sim->resist[args[0].i] = args[1].f;
	}
}

// Switching a blade on begins a new swing: everybody can be hit again.
// 0x11ABE0: nothing changes for a blade that is on already, so its list of victims stays.
static void Blade_Switch( rotsSim_t *sim, int hand, int on ) {
	if ( hand < 0 || hand >= ROTS_MAX_BLADES ) {
		return;
	}
	if ( on & 0xFF ) {
		sim->bladesFresh |= ~sim->bladesOn & 1 << hand;
		sim->bladesOn |= 1 << hand;
		sim->bladeAttack[hand] = sim->attack;
	} else {
		sim->bladesOn &= ~( 1 << hand );
	}
}

static void Blade_Scale( rotsSim_t *sim, int hand, float radius, float length ) {
	if ( hand >= 0 && hand < ROTS_MAX_BLADES ) {
		sim->bladeScale[hand][0] = radius;
		sim->bladeScale[hand][1] = length;
	}
}

SCRIPT( Weapon_Attack ) {			// 0x178D80: the weapon of the right hand
	(void)result;
	Blade_Switch( run->sim, 0, args[0].i );
}

SCRIPT( Weapon_Attack_Hand ) {		// 0x2BC690
	(void)result;
	Blade_Switch( run->sim, args[1].i, args[0].i );
}

SCRIPT( Blade_Restart ) {			// 0x178DD0
	(void)args;
	(void)result;
	Blade_Switch( run->sim, 0, 0 );
	Blade_Switch( run->sim, 0, 1 );
}

SCRIPT( Set_Blade_Scale ) {			// 0x178D50
	(void)result;
	Blade_Scale( run->sim, 0, args[0].f, args[1].f );
}

SCRIPT( Set_Blade_Scale_Hand ) {	// 0x2BC720
	(void)result;
	Blade_Scale( run->sim, args[2].i, args[0].f, args[1].f );
}

SCRIPT( Saber_Is_Out ) {			// 0x2BC160
	(void)args;
	result->i = run->sim->bladesOut != 0;
}

SCRIPT( Saber_Is_On ) {				// 0x2BC4F0: hand
	result->i = run->sim->bladesOut >> ( args[0].i & 7 ) & 1;
}

SCRIPT( Saber_Is_Thrown ) {			// 0x2BC4A0: hand
	result->i = args[0].i == 0 && BG_RotsVarInt( run->data, run->sim, ROTSR_SABER_THROWN );
}

SCRIPT( Saber_Id ) {				// 0x2BC450: a thrown saber has no number here, so nobody can look after it
	(void)run;
	(void)args;
	result->i = -1;
}

SCRIPT( Blade_Out ) {				// 0x2BC540: seconds, hand
	(void)result;
	run->sim->bladesOut |= ( 1 << ( args[1].i & 3 ) ) & ( ( 1 << Class_Of( run, run->sim )->blades ) - 1 );
}

SCRIPT( Blade_In ) {				// 0x2BC590
	(void)result;
	run->sim->bladesOut &= ~( 1 << ( args[1].i & 3 ) );
}

SCRIPT( All_Blades_Out ) {			// 0x389EE0
	(void)args;
	(void)result;
	run->sim->bladesOut = (uint8_t)( ( 1 << Class_Of( run, run->sim )->blades ) - 1 );
}

SCRIPT( All_Blades_In ) {			// 0x389E70
	(void)args;
	(void)result;
	run->sim->bladesOut = 0;
}

SCRIPT( Weapon_Away ) {				// 0x2BC5E0: hand
	(void)result;
	run->sim->weaponsAway |= 1 << ( args[0].i & 3 );
}

SCRIPT( Weapon_Back ) {				// 0x2BC640
	(void)result;
	run->sim->weaponsAway &= ~( 1 << ( args[0].i & 3 ) );
}

// 0x179020, 0x179050: parts of the model by the names of their materials. Only Grievous has such orders. Of his gun there
// is one at the hip and one in the hand (..GunH..); the variable of his arms says more than the names of their parts.
static void Show_Part( rotsRun_t *run, const char *name, int on ) {
	if ( !Q_stricmpn( name, "grievousGunH", 12 ) ) {
		run->sim->gunInHand = (uint8_t)on;
	}
}

SCRIPT( Part_Away ) {				// 0x179020: name
	(void)result;
	Show_Part( run, ROTS_STRING( run->data, args[0].u ), 0 );
}

SCRIPT( Part_Back ) {				// 0x179050
	(void)result;
	Show_Part( run, ROTS_STRING( run->data, args[0].u ), 1 );
}

SCRIPT( Enable_Capsule ) {			// 0x17A730: limb, on
	const int	limb = args[0].i;

	(void)result;
	if ( limb < 0 || limb >= ROTS_MAX_LIMBS ) {
		return;
	}
	if ( args[1].i ) {
		run->sim->limbsFresh |= ( ~run->sim->limbsOn ) & ( 1 << limb );
		run->sim->limbsOn |= 1 << limb;
	} else {
		run->sim->limbsOn &= ~( 1 << limb );
	}
}

SCRIPT( Scale_Capsule ) {			// 0x17A680: limb, radius, length
	(void)result;
	if ( args[0].i >= 0 && args[0].i < ROTS_MAX_LIMBS ) {
		run->sim->limbScale[args[0].i][0] = args[1].f;
		run->sim->limbScale[args[0].i][1] = args[2].f;
	}
}

SCRIPT( Reset_Capsule ) {			// 0x17A6C0
	(void)result;
	if ( args[0].i >= 0 && args[0].i < ROTS_MAX_LIMBS ) {
		run->sim->limbScale[args[0].i][0] = run->sim->limbScale[args[0].i][1] = 1.0f;
	}
}

SCRIPT( Limb_Flags ) {				// 0x17A770: can this limb of the own body be hit
	(void)result;
	if ( args[0].i < 0 || args[0].i >= ROTS_MAX_LIMBS ) {
		return;
	}
	if ( args[1].i ) {
		run->sim->limbFlags &= ~( 1 << args[0].i );
	} else {
		run->sim->limbFlags |= 1 << args[0].i;
	}
}

SCRIPT( Clear_Limb_Victims ) {		// 0x17ACA0
	(void)args;
	(void)result;
	run->sim->limbsFresh |= run->sim->limbsOn;
	BG_RotsOrder( run, 0x17ACA0, NULL, 0 );
}

SCRIPT( Set_Reaction ) {			// 0x176E70: window, on, seconds; none = until the sequence ends
	const int	window = args[0].i;

	(void)result;
	if ( window < 0 || window >= ROTS_MAX_WINDOWS ) {
		return;
	}
	if ( args[1].i ) {
		run->sim->windows |= 1u << window;
		run->sim->windowTicks[window] = args[2].f > 0.0f ? (int16_t)( args[2].f * ROTS_TICKS + 0.5f ) : -1;
	} else {
		run->sim->windows &= ~( 1u << window );
		run->sim->windowTicks[window] = 0;
	}
}

SCRIPT( Protect_Shunt ) {			// 0x176F00: two who fight only each other are left alone by everybody else
	const rotsSim_t	*target = Target_Sim( run );

	(void)result;
	run->sim->protectedStart = args[0].i && target && target->target == run->sim->entity;
}

SCRIPT( Set_Attack_Type ) {			// 0x2BB620: bits, on
	(void)result;
	if ( args[1].i ) {
		run->sim->immune |= (uint8_t)args[0].i;
	} else {
		run->sim->immune &= (uint8_t)~args[0].i;
	}
}

SCRIPT( Set_Connected ) {
	(void)result;
	run->sim->connected = args[0].i != 0;
}

SCRIPT( Has_Connected ) {			// 0x2BBEA0
	(void)args;
	result->i = run->sim->connected;
}

SCRIPT( Spawn_Attack ) {			// 0x17A850: object, place, angles, seconds. The rules make it; nobody has a number for it here
	BG_RotsOrder( run, 0x17A850, args, 8 );
	result->i = -1;
}

/*
===========================================================================
STRENGTH
===========================================================================
*/

SCRIPT( Get_Is_Critical ) {			// 0x177A80
	(void)args;
	result->i = Is_Critical( run, run->sim );
}

SCRIPT( Get_Health ) {
	(void)args;
	result->f = run->sim->health;
}

SCRIPT( Set_Health ) {
	(void)result;
	if ( !run->silent ) {
		run->sim->health = Com_Clamp( 0.0f, run->sim->healthMax, args[0].f );
	}
}

SCRIPT( Heal ) {					// 0x177B50
	(void)result;
	if ( !run->silent ) {
		run->sim->health = Com_Clamp( 0.0f, run->sim->healthMax, run->sim->health + args[0].f );
	}
}

SCRIPT( Self_Damage ) {				// 0x177B70: goes the way of all damage, so that somebody gets the kill
	rotsCell_t	order[2];

	(void)result;
	order[0] = args[0];
	order[1].i = 0;
	BG_RotsOrder( run, 0x2BB460, order, 2 );
}

SCRIPT( Force_Points ) {
	(void)args;
	result->f = run->sim->force;
}

SCRIPT( Add_Force_Points ) {		// 0x177B20
	(void)result;
	if ( !run->silent ) {
		run->sim->force = Com_Clamp( 0.0f, run->sim->forceMax, run->sim->force + args[0].f );
	}
}

SCRIPT( Set_Force ) {				// 0x177AE0: points, most
	(void)result;
	if ( !run->silent ) {
		run->sim->forceMax = args[1].f;
		run->sim->force = Com_Clamp( 0.0f, run->sim->forceMax, args[0].f );
	}
}

SCRIPT( Set_Heal_Limit ) {			// 0x2BCF20: Grievous has none, a boss may not heal back into the stage before
	(void)result;
	run->sim->healLimit = args[0].f;
}

SCRIPT( Heal_Limit ) {				// 0x2BCF60
	(void)args;
	result->f = run->sim->healLimit;
}

SCRIPT( Add_Rating ) {				// 0x2BBEE0: a gain starts the clock anew after which the rating falls
	(void)result;
	if ( run->silent || !( run->env->rules & ROTSX_RATING ) ) {
		return;
	}
	run->sim->rating = Com_Clamp( 0.0f, 1000.0f, run->sim->rating + args[0].f );
	if ( args[0].f > 0.0f ) {
		BG_RotsOrder( run, 0x2BBF30, NULL, 0 );
	}
}

SCRIPT( Skill ) {					// 0x2BBFF0
	(void)run;
	(void)args;
	result->i = VERSUS_LEVEL;
}

/*
===========================================================================
THE FORCE
bg_rots_force.c has the rest.
===========================================================================
*/

SCRIPT( Own_Force_Class ) {			// 0x2BBA60
	(void)args;
	result->i = (int32_t)Class_Of( run, run->sim )->forceClass;
}

// 0x2BC780, 0x2BC820: somebody else, alive, whom a power can take hold of
static qboolean May_Take( const rotsRun_t *run, int who, rotsOther_t *other ) {
	return (qboolean)( who != run->sim->entity && BG_RotsOther( run, who, other ) && other->alive );
}

static qboolean Graspable( const rotsRun_t *run, int who ) {
	rotsOther_t	other;

	return (qboolean)( May_Take( run, who, &other ) && ( !other.sim
		|| !( Mask_Has( other.sim->flags, ROTSQ_IN_AIR ) || Mask_Has( other.sim->flags, ROTSQ_SUSPENDED ) || other.sim->heldBy >= 0 ) ) );
}

SCRIPT( May_Grasp ) {
	result->i = Graspable( run, args[0].i );
}

SCRIPT( May_Stun ) {				// also 0x2BC7D0, for the thrown saber
	rotsOther_t	other;

	result->i = May_Take( run, args[0].i, &other );
}

// 0x283490: the nearest one there who can be taken hold of. The target means nothing here: who stands beside it grips nobody.
int BG_RotsGraspTarget( const rotsRun_t *run, float angle ) {
	int			victims[8], i;
	const int	count = BG_RotsForceVictims( run->env, run->sim->entity, run->sim->yaw, angle, FORCE_ARC, FORCE_RANGE, victims, ARRAY_LEN( victims ) );

	for ( i = 0; i < count; i++ ) {
		if ( Graspable( run, victims[i] ) ) {
			return victims[i];
		}
	}
	return -1;
}

SCRIPT( Find_Grasp_Target ) {		// 0x2BCBC0: angle
	result->i = BG_RotsGraspTarget( run, args[0].f );
}

SCRIPT( Find_Throw_Target ) {		// 0x2BCC40: the same, 0x283310
	int	victim;

	result->i = BG_RotsForceVictims( run->env, run->sim->entity, run->sim->yaw, args[0].f, THROW_ARC, FORCE_RANGE, &victim, 1 ) ? victim : -1;
}

SCRIPT( Find_Push_Targets ) {		// 0x2BC990: is there anybody; the push itself asks again
	int	victim;

	run->sim->pushAngle = args[0].f;
	result->i = BG_RotsForceVictims( run->env, run->sim->entity, run->sim->yaw, args[0].f, FORCE_ARC, FORCE_RANGE, &victim, 1 ) > 0;
}

SCRIPT( Grasp ) {					// 0x2BCA00. The server has the last word on who is held
	May_Grasp( run, args, result );
	if ( result->i ) {
		run->sim->held = (int16_t)args[0].i;
		run->sim->heldTicks = 0;
		BG_RotsOrder( run, 0x2BCA00, args, 1 );
	}
}

SCRIPT( Remember_Grasped ) {		// 0x2BCA40. Nothing in the original reads the place it writes to (verified, all of its code)
	rotsOther_t	other;

	result->i = BG_RotsOther( run, args[0].i, &other );
}

SCRIPT( Grasped_Is_Character ) {	// 0x2BCB10
	rotsOther_t	other;

	(void)args;
	result->i = BG_RotsOther( run, run->sim->held, &other );
}

SCRIPT( Is_Grasped ) {				// 0x2BD0B0
	(void)args;
	result->i = run->sim->heldBy >= 0;
}

/*
===========================================================================
THE TABLE
===========================================================================
*/

const rotsNative_t rotsNatives[] = {
	// ours: what the reader of the program finds written out in many places, or as calls through the class
	{ 0x1, "SequenceSpeed", 1, 1, 0, Sequence_Speed },
	{ 0x2, "SequenceFrames", 1, 1, 0, Sequence_Frames },
	{ 0x3, "StatePriority", 0, 1, 0, Get_State_Priority },
	{ 0x4, "RunStateTick", 0, 0, 0, Run_State_Tick },
	{ 0x5, "RunStateTick2", 0, 0, 0, Run_State_Tick2 },
	{ 0x6, "RunStateLeave", 0, 0, 0, Run_State_Leave },
	{ 0x7, "Sin", 1, 1, 0, Sine },
	{ 0x8, "Cos", 1, 1, 0, Cosine },
	{ 0x9, "SquareRoot", 1, 1, 0, Square_Root },
	{ 0xA, "StickTapCount", 6, 1, 0, Stick_Tap_Count },

	// the original's
	{ 0x1727D0, "MatchFrame", 3, 1, 0, Match_Frame },
	{ 0x172810, "FrameAt", 2, 1, 0, Frame_At },
	{ 0x172850, "OnMovingObject", 0, 1, 0, No },
	{ 0x172860, "SetNextBlend", 2, 0, 0, Set_Next_Blend },
	{ 0x172880, "TicksInSequence", 0, 1, 0, Ticks_In_Sequence },
	{ 0x1728A0, "LastFrame", 0, 1, 0, Last_Frame },
	{ 0x172920, "CallLater", 2, 0, 0, Call_Later },
	{ 0x172950, "SetAnimSpeed", 1, 0, 0, Set_Anim_Speed },
	{ 0x172970, "GetAnimSpeed", 0, 1, 0, Get_Anim_Speed },
	{ 0x172980, "SetStateFlag", 2, 0, 0, Set_State_Flag },
	{ 0x1729B0, "IsPlaying", 1, 1, 0, Is_Playing },
	{ 0x172A00, "Substituted", 1, 1, 0, Substituted },
	{ 0x172A40, "TurnToTarget", 3, 1, 0, Turn_To_Target },
	{ 0x172CB0, "SetHeading", 1, 0, 0, Set_Heading },
	{ 0x172D20, "TargetId", 0, 1, 0, Target_Id },
	{ 0x172D80, "OwnId", 0, 1, 0, Own_Id },
	{ 0x172D90, "ClearTarget", 0, 1, 0, Clear_Target },
	{ 0x172DB0, "Grapple172DB0", 0, 1, 0, No },
	{ 0x172DC0, "PartnerId", 0, 1, 0, Partner_Id },
	{ 0x172E00, "Grapple_Grab", 0, 0, 0, NULL },
	{ 0x172E20, "Grapple_Release", 0, 0, 0, Grapple_Release },
	{ 0x173260, "Distance", 4, 1, 0, Get_Distance },
	{ 0x1733B0, "DistanceSquared", 4, 1, 0, Distance_Squared },
	{ 0x173590, "AngleToWho", 1, 1, 0, Angle_To_Who },
	{ 0x1736D0, "PitchToTarget", 0, 1, 0, Pitch_To_Target },
	{ 0x173980, "SetRootMotion", 2, 0, 0, Set_Root_Motion },
	{ 0x1739D0, "TurnTo", 4, 0, 0, Turn_To },
	{ 0x173B40, "PlayLayer", 9, 0, 0, Play_Layer },
	{ 0x173B80, "StopLayer", 2, 0, 0, Stop_Layer },
	{ 0x173D70, "StateChangeAllowed", 0, 1, 0, State_Change_Allowed },
	{ 0x173DD0, "Branch", 3, 0, 0, Branch },
	{ 0x174160, "TargetFrame", 0, 1, 0, Target_Frame },
	{ 0x174180, "TargetHasFlag", 1, 1, 0, Target_Has_Flag },
	{ 0x1741A0, "StateFlag", 1, 1, 0, State_Flag },
	{ 0x174260, "TargetPlays", 2, 1, 0, Target_Plays },
	{ 0x1742D0, "UpdateTarget", 0, 1, 0, Update_Target },
	{ 0x1743B0, "DistanceTo", 1, 1, 0, Distance_To_Who },
	{ 0x174460, "TargetInCone", 6, 1, 0, Target_In_Cone },
	{ 0x174600, "StalkLegsStart", 0, 0, 0, Circle_Start },
	{ 0x1746A0, "StalkLegsEnd", 0, 0, 0, Circle_End },
	{ 0x1746F0, "StalkLegs", 6, 0, 0, Circle_Where },
	{ 0x174750, "FindTarget", 4, 1, 0, Find_Target },
	{ 0x174960, "HomeOnTarget", 6, 0, 0, Home_On_Target },
	{ 0x174B40, "PartnerPlay", 5, 0, 1, NULL },
	{ 0x175590, "TakeNearestEnemy", 0, 1, 0, Take_Nearest_Enemy },
	{ 0x1757C0, "OfferEx", 6, 1, 0, Offer_Long },
	{ 0x175D20, "OfferNoWhiff", 4, 1, 0, Offer_Short },
	{ 0x175D60, "Offer", 6, 1, 0, Offer_Long },
	{ 0x176A90, "IsPlayer", 0, 1, 0, Is_Player },
	{ 0x176B90, "LimbGroup", 2, 0, 0, Nothing },
	{ 0x176BB0, "Random", 2, 1, 0, Random_Number },
	{ 0x176C00, "SetAttackName", 1, 0, 0, Set_Attack_Name },
	{ 0x176CA0, "Exists", 1, 1, 0, Exists },
	{ 0x176E30, "IsAI", 0, 1, 0, Is_AI },
	{ 0x176E40, "LetControl", 1, 0, 0, Nothing },
	{ 0x176E70, "SetReaction", 3, 0, 0, Set_Reaction },
	{ 0x176F00, "ProtectShunt", 1, 0, 0, Protect_Shunt },
	{ 0x1770F0, "TargetIsClass", 1, 1, 0, Target_Is_Class },
	{ 0x177190, "AI177190", 0, 1, 0, No },
	{ 0x1771F0, "TargetDistanceSquared", 0, 1, 0, Target_Distance_Squared },
	{ 0x177630, "GetTargetId", 1, 1, 0, Get_Target_Id },
	{ 0x177910, "Once", 1, 1, 0, Once },
	{ 0x177960, "Unknown177960", 2, 0, 0, Nothing },
	{ 0x177A80, "IsCritical", 0, 1, 0, Get_Is_Critical },
	{ 0x177AC0, "SetHealth", 1, 0, 0, Set_Health },
	{ 0x177AE0, "SetForce", 2, 0, 0, Set_Force },
	{ 0x177B10, "ForcePoints", 0, 1, 0, Force_Points },
	{ 0x177B20, "AddForcePoints", 1, 0, 0, Add_Force_Points },
	{ 0x177B40, "Health", 0, 1, 0, Get_Health },
	{ 0x177B50, "Heal", 1, 0, 0, Heal },
	{ 0x177B70, "SelfDamage", 1, 0, 0, Self_Damage },
	{ 0x177BF0, "TargetIsCritical", 0, 1, 0, Target_Is_Critical },
	{ 0x177C50, "TargetHealth", 1, 1, 0, Target_Health },
	{ 0x177D70, "WantDir", 0, 1, 0, Want_Dir },
	{ 0x177D80, "SetWantDir", 1, 0, 0, Set_Want_Dir },
	{ 0x177DB0, "DirFromStick", 2, 1, 0, Dir_From_Stick },
	{ 0x177EB0, "AngleTo", 1, 1, 0, Angle_To },
	{ 0x177FF0, "HeldFrames", 2, 1, 0, Held_Frames },
	{ 0x178070, "Pressed", 2, 1, 0, Pressed },
	{ 0x1780F0, "TapCount", 6, 1, 0, Tap_Count },
	{ 0x178150, "StickFlicks", 7, 1, 0, Stick_Flicks },
	{ 0x1781B0, "StickAcross", 2, 1, 0, Stick_Across },
	{ 0x178200, "StickAhead", 2, 1, 0, Stick_Ahead },
	{ 0x178740, "StickAxis", 1, 1, 0, Stick_Axis },
	{ 0x178900, "StickAxisAhead", 1, 1, 0, Stick_Axis_Ahead },
	{ 0x178B90, "WantOwnDir", 0, 0, 0, Want_Own_Dir },
	{ 0x178BC0, "ReadSticks", 1, 0, 0, Read_Sticks },
	{ 0x178D50, "BladeScale", 2, 0, 0, Set_Blade_Scale },
	{ 0x178D80, "WeaponAttack", 2, 0, 0, Weapon_Attack },
	{ 0x178DD0, "BladeRestart", 0, 0, 0, Blade_Restart },
	{ 0x179020, "HideGun", 1, 0, 0, Part_Away },
	{ 0x179050, "ShowGun", 1, 0, 0, Part_Back },
	{ 0x179080, "ModelIs", 1, 1, 0, Model_Is },
	{ 0x179240, "WallAngle", 0, 1, 0, Wall_Angle },
	{ 0x179270, "SetRunFlag", 1, 0, 0, Set_Run_Flag },
	{ 0x179F60, "KnockBack", 5, 0, 0, Knock_Back },
	{ 0x179FA0, "SetCollide", 1, 0, 0, Set_Collide },
	{ 0x17A000, "Unknown17A000", 1, 0, 0, Nothing },
	{ 0x17A020, "EnablePush", 1, 0, 0, Nothing },
	{ 0x17A040, "EndAirControl", 1, 0, 0, End_Air_Control },
	{ 0x17A080, "MoverIs", 1, 1, 0, Mover_Is },
	{ 0x17A0B0, "VelocityUp", 0, 1, 0, Velocity_Up },
	{ 0x17A0C0, "SetGravityScale", 1, 1, 0, Set_Gravity_Scale },
	{ 0x17A160, "LaunchAlong", 5, 0, 1, Launch_Along },
	{ 0x17A280, "Launch", 5, 0, 1, Launch },
	{ 0x17A510, "ScaleVelocity", 3, 0, 1, Scale_Velocity },
	{ 0x17A5E0, "ExtraStep", 3, 0, 1, Extra_Step },
	{ 0x17A670, "EndKnockBack", 0, 0, 0, End_Knock_Back },
	{ 0x17A680, "ScaleCapsule", 3, 0, 0, Scale_Capsule },
	{ 0x17A6C0, "ResetCapsule", 1, 0, 0, Reset_Capsule },
	{ 0x17A6F0, "LimbReach", 2, 0, 0, Nothing },
	{ 0x17A730, "EnableCapsule", 2, 0, 0, Enable_Capsule },
	{ 0x17A770, "LimbFlags", 2, 0, 0, Limb_Flags },
	{ 0x17A7D0, "SetBody", 1, 0, 0, Set_Body },
	{ 0x17A800, "SetFriction", 1, 0, 0, Set_Friction },
	{ 0x17A820, "ResetFriction", 0, 0, 0, Reset_Friction },
	{ 0x17A850, "SpawnAttack", 8, 1, 1, Spawn_Attack },
	{ 0x17A8D0, "PushOut", 3, 0, 0, Nothing },
	{ 0x17A8F0, "OnGround", 0, 1, 0, On_Ground },
	{ 0x17A920, "GroundUp", 0, 1, 0, Flat_Ground },
	{ 0x17A930, "GroundFlag4", 0, 1, 0, No },
	{ 0x17A950, "GroundFlag5", 0, 1, 0, No },
	{ 0x17A970, "IsFalling", 0, 1, 0, Is_Falling },
	{ 0x17A980, "FallAhead", 1, 0, 1, Fall_Ahead },
	{ 0x17AA10, "LookAtGround", 2, 1, 0, Look_At_Ground },
	{ 0x17AB70, "NearGround", 1, 1, 0, Near_Ground },
	{ 0x17ACA0, "ClearLimbVictims", 0, 0, 0, Clear_Limb_Victims },
	{ 0x1F5400, "StickForward", 1, 1, 0, Stick_Forward },
	{ 0x1F5440, "StickBack", 1, 1, 0, Stick_Back },
	{ 0x1F5480, "StickLeft", 1, 1, 0, Stick_Left },
	{ 0x1F54C0, "StickRight", 1, 1, 0, Stick_Right },
	{ 0x1F5500, "StickForwardNarrow", 1, 1, 0, Stick_Forward_Narrow },
	{ 0x1F5540, "StickBackNarrow", 1, 1, 0, Stick_Back_Narrow },
	{ 0x1F5580, "ShuntStickForward", 1, 1, 0, Stick_Forward_Half },
	{ 0x1F55C0, "ShuntStickBack", 1, 1, 0, Stick_Back_Half },
	{ 0x1F5600, "StickLeftHalf", 1, 1, 0, Stick_Left_Half },
	{ 0x1F5640, "StickRightHalf", 1, 1, 0, Stick_Right_Half },
	{ 0x2BB2B0, "AirControl", 3, 0, 0, Air_Control },
	{ 0x2BB460, "Damage", 2, 0, 0, NULL },
	{ 0x2BB590, "TurnToWho", 3, 0, 0, Turn_To_Who },
	{ 0x2BB5F0, "CharacterKind", 0, 1, 0, No },			// 1 = a trooper, 2 = who falls at once; none of the ten
	{ 0x2BB600, "SetStunSuccess", 1, 0, 0, BG_RotsForceSetStunned },
	{ 0x2BB620, "SetAttackType", 2, 0, 0, Set_Attack_Type },
	{ 0x2BB6C0, "AngleBeside", 1, 1, 0, Angle_Beside },
	{ 0x2BB9C0, "SetBodySize", 3, 0, 0, Set_Body_Size },
	{ 0x2BBA10, "SetBodyVolume", 1, 0, 0, Set_Body },
	{ 0x2BBA60, "ForceClass", 0, 1, 0, Own_Force_Class },
	{ 0x2BBB00, "StickCircle", 2, 1, 0, Stick_Circle },
	{ 0x2BBBB0, "SetResistance", 3, 0, 0, Set_Resistance },
	{ 0x2BBC10, "DamageTarget", 2, 0, 0, NULL },
	{ 0x2BBD40, "DamageOther", 3, 0, 0, NULL },
	{ 0x2BBE60, "SetConnected", 1, 0, 0, Set_Connected },
	{ 0x2BBEA0, "HasConnected", 0, 1, 0, Has_Connected },
	{ 0x2BBEE0, "AddRating", 1, 0, 0, Add_Rating },
	{ 0x2BBF30, "RestartRatingClock", 0, 0, 0, NULL },
	{ 0x2BBF70, "ForceLevel", 1, 1, 0, BG_RotsForceLevel },
	{ 0x2BBFB0, "SetForceLevel", 2, 0, 0, Nothing },
	{ 0x2BBFF0, "Skill", 1, 1, 0, Skill },
	{ 0x2BC0B0, "DropStickTarget", 0, 0, 0, Drop_Stick_Target },
	{ 0x2BC120, "Skill10", 0, 1, 0, No },			// lightning instead of stun for Anakin, from the tenth mission of the story on; not in the recorded duels
	{ 0x2BC160, "SaberIsOut", 0, 1, 0, Saber_Is_Out },
	{ 0x2BC450, "SaberId", 1, 1, 0, Saber_Id },
	{ 0x2BC4A0, "SaberIsThrown", 1, 1, 0, Saber_Is_Thrown },
	{ 0x2BC4F0, "SaberIsOn", 1, 1, 0, Saber_Is_On },
	{ 0x2BC540, "BladeOut", 2, 0, 0, Blade_Out },
	{ 0x2BC590, "BladeIn", 2, 0, 0, Blade_In },
	{ 0x2BC5E0, "Blade5E0", 1, 0, 0, Weapon_Away },
	{ 0x2BC640, "Blade640", 1, 0, 0, Weapon_Back },
	{ 0x2BC690, "AttackWindowHand", 2, 0, 0, Weapon_Attack_Hand },
	{ 0x2BC720, "BladeScaleHand", 3, 0, 0, Set_Blade_Scale_Hand },
	{ 0x2BC780, "MayGrasp", 1, 1, 0, May_Grasp },
	{ 0x2BC7D0, "MayThrowSaberAt", 1, 1, 0, May_Stun },
	{ 0x2BC820, "MayStun", 1, 1, 0, May_Stun },
	{ 0x2BC870, "StickTarget", 0, 1, 0, Stick_Target },
	{ 0x2BC900, "GraspedTarget", 0, 1, 0, BG_RotsForceHeld },
	{ 0x2BC940, "TurnToForceTarget", 3, 1, 0, Turn_To_Force_Target },
	{ 0x2BC990, "FindPushTargets", 1, 1, 0, Find_Push_Targets },
	{ 0x2BC9D0, "PushEverybody", 0, 0, 0, Nothing },		// whom 0x2BC990 has found; only Yoda's scripts call it, and they look for nobody
	{ 0x2BCA00, "Grasp", 1, 1, 0, Grasp },
	{ 0x2BCA40, "SetGrasped", 1, 1, 0, Remember_Grasped },
	{ 0x2BCA80, "SetThrowDirection", 0, 0, 0, BG_RotsForceFlingAngle },
	{ 0x2BCAD0, "GraspedId", 0, 1, 0, BG_RotsForceHeld },
	{ 0x2BCB10, "GraspedIsCharacter", 0, 1, 0, Grasped_Is_Character },
	{ 0x2BCB80, "ThrowGrasped", 3, 0, 0, BG_RotsForceFling },
	{ 0x2BCBC0, "FindGraspTarget", 1, 1, 0, Find_Grasp_Target },
	{ 0x2BCC40, "FindThrowTarget", 1, 1, 0, Find_Throw_Target },
	{ 0x2BCC80, "ThrowSaber", 2, 0, 0, NULL },
	{ 0x2BCCC0, "CallSaberBack", 0, 0, 0, NULL },
	{ 0x2BCCF0, "SetThrownSaberLevel", 1, 0, 0, Nothing },
	{ 0x2BCD70, "StartLightning", 3, 0, 0, NULL },
	{ 0x2BCDC0, "StopLightning", 0, 0, 0, NULL },
	{ 0x2BCDF0, "HasLightning", 0, 1, 0, BG_RotsForceLightningLives },
	{ 0x2BCE30, "FindStunTargets", 1, 1, 0, BG_RotsForceStunLook },
	{ 0x2BCE70, "StartStun", 2, 1, 0, BG_RotsForceStun },
	{ 0x2BCEB0, "StopStun", 0, 0, 0, NULL },
	{ 0x2BCEE0, "HasStun", 0, 1, 0, BG_RotsForceStunLives },
	{ 0x2BCF20, "SetHealLimit", 1, 0, 0, Set_Heal_Limit },
	{ 0x2BCF60, "HealLimit", 0, 1, 0, Heal_Limit },
	{ 0x2BD0B0, "IsGrasped", 0, 1, 0, Is_Grasped },
	{ 0x2BD0F0, "AllowGraspBreak", 0, 0, 0, NULL },
	{ 0x2BD120, "AllowStunBreak", 0, 0, 0, NULL },
	{ 0x2BD150, "Flag2BD150", 0, 1, 0, No },
	{ 0x2BD190, "ForceClassOf", 1, 1, 0, BG_RotsForceClass },
	{ 0x2BD700, "Partner", 0, 1, 1, Partner_Id },
	{ 0x2BD770, "DeflectBolt", 4, 0, 0, NULL },
	{ 0x2BD7D0, "ForgetBolt", 1, 0, 0, NULL },
	{ 0x2BD810, "LetBoltHit", 1, 0, 0, NULL },
	{ 0x2BD880, "IsStage2", 0, 1, 0, No },
	{ 0x389E70, "AllBladesIn", 1, 0, 0, All_Blades_In },
	{ 0x389EE0, "AllBladesOut", 1, 0, 0, All_Blades_Out },
	{ 0x38A030, "ForceState", 2, 0, 0, Force_State },
	{ 0x38A0A0, "ChooseState", 1, 0, 0, Choose_State },
	{ 0x38A140, "ToState", 2, 0, 0, To_State },
	{ 0x3ED2F0, "ForceGraspStart", 1, 0, 0, BG_RotsForceGraspStart },
	{ 0x3ED4F0, "ForceGrasp", 1, 0, 0, BG_RotsForceGrasp },
	{ 0x3EEF90, "ForceFlingSpeed", 1, 1, 0, BG_RotsForceFlingSpeed },
	{ 0x3EF880, "ForceLightningPay", 0, 0, 0, BG_RotsForceLightningPay },
	{ 0x3EF900, "ForceLightningTarget", 0, 0, 0, BG_RotsForceLightningTarget },
	{ 0x3F1390, "ForceThrow", 2, 0, 0, BG_RotsForceThrow },
	{ 0x409530, "ForcePush", 2, 0, 0, BG_RotsForcePush },
	{ 0x40BC80, "ForceLightning", 1, 0, 0, BG_RotsForceLightning },
};

const int rotsNumNatives = ARRAY_LEN( rotsNatives );
