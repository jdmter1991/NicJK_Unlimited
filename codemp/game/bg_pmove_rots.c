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


// bg_pmove_rots.c -- the movement step of the "Revenge of the Sith" fighters, game and cgame.
//
// This file is #included at the end of bg_pmove.c (it is not compiled on its own), like bg_pmove_jk2.c, so it can use the
// static helpers there. Nothing in it runs for a player without EF_ROTS_COMBAT.

#include "bg_pmove_rots.h"

#define ROTS_CLIMB			STEPSIZE	// stairs, up and down
#define ROTS_PUSH_MSEC		200			// a weaker one dies out in this time
#define ROTS_MAX_NEIGHBOURS	8

/*
===============================================================================

TIME

===============================================================================
*/

int64_t BG_RotsTickAt( int time )
{
	return (int64_t)time * ROTS_TICKS / 1000;
}

int BG_RotsTickTime( int64_t tick )
{
	return (int)( ( tick * 1000 + ROTS_TICKS - 1 ) / ROTS_TICKS );
}

int BG_RotsStepTime( int time, int msec )
{
	const int border = BG_RotsTickTime( BG_RotsTickAt( time ) + 1 );

	return time + msec > border ? border - time : msec;
}

float BG_RotsTickPart( const rotsSim_t *sim, int time )
{
	const int	from = BG_RotsTickTime( sim->tick ), to = BG_RotsTickTime( sim->tick + 1 );

	return Com_Clamp( 0.0f, 1.0f, (float)( time - from ) / ( to - from ) );
}

float BG_RotsShownFrame( const rotsData_t *data, const rotsSim_t *sim, float part )
{
	const int	loop = data->clips[sim->clip].ticks - 1;
	float		from = sim->frameBefore, to = sim->frame;

	if ( sim->blendLeft > 0 )
	{
		return sim->frame;
	}
	if ( BG_RotsHasFlag( sim, ROTSQ_LOOPED ) && loop > 0 && fabsf( to - from ) > loop * 0.5f )
	{	// over the end of the loop
		to += to < from ? loop : -loop;
		from += ( to - from ) * part;
		return from >= loop ? from - loop : ( from < 0.0f ? from + loop : from );
	}
	return from + ( to - from ) * part;
}

float BG_RotsShownYaw( const rotsSim_t *sim, float part )
{
	return sim->yawBefore + AngleSubtract( sim->yaw, sim->yawBefore ) * part;
}

/*
===============================================================================

INPUT

===============================================================================
*/

// The button of the pad for a Force power of Jedi Academy; 0 = these fighters have nothing like it.
static uint16_t Rots_ForceButton( int power )
{
	switch ( power )
	{
	case FP_PUSH:
	case FP_PULL:
	case FP_GRIP:
		return 1 << ROTSB_GRASP;
	case FP_LIGHTNING:
	case FP_DRAIN:
		return 1 << ROTSB_STUN;
	case FP_SABERTHROW:
		return 1 << ROTSB_THROW;
	default:
		return 0;
	}
}

static uint16_t Rots_HeldButtons( const usercmd_t *cmd )
{
	uint16_t	down = 0;

	if ( cmd->buttons & BUTTON_ATTACK )
		down |= 1 << ROTSB_FAST;
	if ( cmd->buttons & BUTTON_ALT_ATTACK )
		down |= 1 << ROTSB_STRONG;
	if ( cmd->buttons & BUTTON_USE )
		down |= 1 << ROTSB_CRITICAL;
	if ( cmd->buttons & BUTTON_FORCEGRIP )
		down |= 1 << ROTSB_GRASP;
	if ( cmd->buttons & ( BUTTON_FORCE_LIGHTNING | BUTTON_FORCE_DRAIN ) )
		down |= 1 << ROTSB_STUN;
	if ( cmd->buttons & BUTTON_FORCEPOWER )
		down |= Rots_ForceButton( cmd->forcesel );
	if ( cmd->upmove > 0 )
		down |= 1 << ROTSB_JUMP;
	if ( ( cmd->buttons & BUTTON_BLOCK ) || cmd->upmove < 0 )
		down |= 1 << ROTSB_STALK;
	return down;
}

// A full-strength flick needs a preceding neutral sample (Stick_Flicks).
// The original input history, body turn and start sequence can take up to
// 15 ticks to see both pushes, including a standing turn with no held key.
// This affects only the Force Speed shortcut. No change to a manual double
// tap, a script's eligibility check, its travel or its Force cost.
#define ROTS_DASH_TICKS 16

// The two unconditional RunF substitutes (GBG_RunF and Grievous_RunF)
// do not check for the ForceRun flick. Having an inherited ForceRun slot
// does not imply the running script actually offers it. Check once per tap.
static qboolean Rots_UsesRunF( const rotsPm_t *rots )
{
	const rotsData_t	*data = rots->data;
	const int			index = rots->sim->cls;
	const int			slot = BG_RotsSlotByName( data, index, BG_RotsNameByText( data, "RunF" ) );
	const rotsClass_t	*cls;
	int					i;

	if ( slot < 0 )
	{
		return qfalse;
	}
	cls = &data->classes[index];
	for ( i = cls->numSubs - 1; i >= 0; i-- )
	{
		const rotsSub_t	*sub = &data->subs[cls->firstSub + i];

		if ( sub->from == slot && sub->condition == ROTS_NONE )
		{
			return (qboolean)( sub->to == slot );
		}
	}
	return qtrue;
}

// A command that is given once. The client puts it into every usercmd until a packet leaves, so only a change counts.
static void Rots_ReadTap( rotsMover_t *mover, const usercmd_t *cmd )
{
	const qboolean	fresh = (qboolean)( cmd->generic_cmd != mover->genericCmd );
	uint16_t		tap = 0;

	mover->genericCmd = cmd->generic_cmd;
	if ( !fresh )
	{
		return;
	}
	switch ( cmd->generic_cmd )
	{
	case GENCMD_FORCE_THROW:
	case GENCMD_FORCE_PULL:
		tap = 1 << ROTSB_GRASP;
		break;
	case GENCMD_SABERATTACKCYCLE:
		tap = 1 << ROTSB_THROW;
		break;
	case GENCMD_FORCE_HEAL:
		mover->healing = 1;
		return;
	case GENCMD_FORCE_SPEED:
		mover->dashFlick = (uint8_t)Rots_UsesRunF( pm->rots );
		mover->dashTicks = mover->dashFlick ? ROTS_DASH_TICKS : 7;
		mover->dashForward = cmd->forwardmove;
		mover->dashRight = cmd->rightmove;
		return;
	case GENCMD_FORCE_PROTECT:
	case GENCMD_FORCE_ABSORB:
		mover->circled = 1;
		return;
	case GENCMD_ROTS_TARGET_NEXT:
		mover->choose = 1;
		return;
	case GENCMD_ROTS_TARGET_PREV:
		mover->choose = -1;
		return;
	default:
		return;
	}
	mover->tap = tap;
	mover->tapTicks = 2;
	mover->pressed |= tap;
}

// Every step: buttons may go down and up again between two ticks.
static void Rots_ReadCommand( rotsMover_t *mover, const usercmd_t *cmd )
{
	uint16_t	down = Rots_HeldButtons( cmd );

	Rots_ReadTap( mover, cmd );
	mover->pressed |= down & ~mover->down;
	mover->down = down;
	if ( ( cmd->buttons & BUTTON_FORCEPOWER ) && cmd->forcesel == FP_HEAL )
	{
		mover->healing = 1;
	}
	else if ( down || cmd->forwardmove || cmd->rightmove )
	{
		mover->healing = 0;
	}
}

static qboolean Rots_InputIsDead( const playerState_t *ps, const usercmd_t *cmd )
{
	return (qboolean)( ps->pm_type >= PM_DEAD || ps->stats[STAT_HEALTH] <= 0 || ( cmd->buttons & BUTTON_TALK )
		|| ps->pm_type == PM_FREEZE || ps->fallingToDeath
		|| ( ps->duelInProgress && ps->duelTime > cmd->serverTime ) );
}

static void Rots_ReadStick( rotsMover_t *mover, const usercmd_t *cmd, rotsPad_t *pad )
{
	const qboolean	flick = (qboolean)( mover->dashTicks && mover->dashFlick );
	float			length;

	if ( flick )
	{
		const int step = ROTS_DASH_TICKS - mover->dashTicks;

		mover->dashTicks--;
		if ( cmd->forwardmove || cmd->rightmove )
		{
			mover->dashForward = cmd->forwardmove;
			mover->dashRight = cmd->rightmove;
		}
		if ( step == 0 || step == 2 )
		{
			pad->stick[0] = pad->stick[1] = 0.0f;
			return;
		}
		pad->stick[0] = (float)mover->dashForward;
		pad->stick[1] = -(float)mover->dashRight;
	}
	else
	{
		pad->stick[0] = cmd->forwardmove / 127.0f;
		pad->stick[1] = -cmd->rightmove / 127.0f;
	}
	length = sqrtf( pad->stick[0] * pad->stick[0] + pad->stick[1] * pad->stick[1] );
	if ( length > 0.0f )
	{
		const float wanted = flick ? 1.0f : ( cmd->buttons & BUTTON_WALKING ) ? 0.5f : Q_min( length, 1.0f );

		pad->stick[0] *= wanted / length;
		pad->stick[1] *= wanted / length;
	}
	else if ( flick || mover->dashTicks )
	{
		pad->stick[0] = 1.0f;
	}
	if ( !flick && mover->dashTicks )
	{	// Keep the original short gesture on alternate running scripts.
		mover->dashTicks--;
		if ( mover->dashTicks >= 2 && mover->dashTicks < 4 )
		{
			pad->stick[0] = pad->stick[1] = 0.0f;
		}
	}
}

#define MOUSE_SLOW		0.7f	// degrees a tick; less is no movement of a stick
#define CIRCLE_TICKS	25		// 0x268BF0: beyond half on both axes and both sides within this time

// The mouse stands in for the right stick. It chooses a target only while the key for that is held, so that looking around
// does not change it. A quick circle counts always; the script asks for it only while the fighter blocks.
static void Rots_ReadMouse( rotsMover_t *mover, const playerState_t *ps, const usercmd_t *cmd, rotsPad_t *pad )
{
	const float	left = AngleNormalize180( ps->viewangles[YAW] - mover->view[0] );
	const float	up = AngleNormalize180( mover->view[1] - ps->viewangles[PITCH] );
	const float	size = sqrtf( left * left + up * up );
	int			i;

	mover->view[0] = ps->viewangles[YAW];
	mover->view[1] = ps->viewangles[PITCH];
	for ( i = 0; i < 4; i++ )
	{
		if ( mover->seen[i] < 255 )
		{
			mover->seen[i]++;
		}
	}
	if ( size >= MOUSE_SLOW && size < 45.0f )
	{
		if ( fabsf( left ) > size * 0.5f )
		{
			mover->seen[left > 0.0f] = 0;
		}
		if ( fabsf( up ) > size * 0.5f )
		{
			mover->seen[2 + ( up < 0.0f )] = 0;
		}
		mover->aim[0] = up / size;
		mover->aim[1] = left / size;
	}
	if ( !( cmd->buttons & BUTTON_TARGET ) )
	{
		mover->aim[0] = mover->aim[1] = 0.0f;
	}
	pad->aim[0] = mover->aim[0];
	pad->aim[1] = mover->aim[1];
	pad->circled = mover->circled;
	if ( Q_max( Q_max( mover->seen[0], mover->seen[1] ), Q_max( mover->seen[2], mover->seen[3] ) ) <= CIRCLE_TICKS )
	{
		pad->circled = 1;
	}
	mover->circled = 0;
}

void BG_RotsClearMover( rotsMover_t *mover )
{
	memset( mover, 0, sizeof( *mover ) );
	memset( mover->seen, 255, sizeof( mover->seen ) );		// the mouse has not moved for long
}

// The pad of the running tick. Uses up what was pressed since the last one.
static void Rots_ReadPad( rotsMover_t *mover, const playerState_t *ps, const usercmd_t *cmd, rotsPad_t *pad )
{
	memset( pad, 0, sizeof( *pad ) );
	pad->cameraYaw = ps->viewangles[YAW];
	if ( Rots_InputIsDead( ps, cmd ) )
	{
		pad->empty = 1;
		mover->tapTicks = mover->healing = mover->dashTicks = 0;
		mover->circled = 0;
		mover->choose = 0;
		memset( mover->seen, 255, sizeof( mover->seen ) );
	}
	else
	{
		pad->down = mover->down;
		pad->pressed = mover->pressed;
		if ( mover->tapTicks )
		{
			pad->down |= mover->tap;
			mover->tapTicks--;
		}
		if ( mover->healing )
		{
			pad->down |= ( 1 << ROTSB_L3 ) | ( 1 << ROTSB_R3 );
		}
		Rots_ReadStick( mover, cmd, pad );
		Rots_ReadMouse( mover, ps, cmd, pad );
	}
	mover->pressed = 0;
}

#define CHOOSE_RANGE	600.0f
#define CHOOSE_KEPT		( 5 * ROTS_TICKS )

static qboolean Rots_MayChoose( const rotsPm_t *rots, const vec3_t eye, int entity, float range, rotsOther_t *other )
{
	vec3_t	chest;

	if ( entity < 0 || entity == rots->sim->entity || !rots->env->other( rots->env->user, entity, other ) || !other->alive || !other->enemy
		|| Distance( pm->ps->origin, other->origin ) > range * ROTS_UNIT + other->radius )
	{
		return qfalse;
	}
	VectorCopy( other->origin, chest );
	chest[2] += other->height * 0.6f;
	return (qboolean)!rots->env->blocked( rots->env->user, eye, chest );
}

static float Rots_Bearing( const rotsOther_t *other )
{
	return RAD2DEG( atan2f( other->origin[1] - pm->ps->origin[1], other->origin[0] - pm->ps->origin[0] ) );
}

// 0x250830: every tenth of a second the enemy closest to the direction of the right stick, kept for five seconds after it
// was let go. The two commands go from one enemy to the next instead.
static void Rots_ChooseTarget( const rotsPm_t *rots, const rotsPad_t *pad )
{
	rotsSim_t	*sim = rots->sim;
	const int	step = rots->mover->choose;
	const float	stick = sqrtf( pad->aim[0] * pad->aim[0] + pad->aim[1] * pad->aim[1] );
	rotsOther_t	other;
	vec3_t		eye;
	int			near[32];
	int			count, best = -1, i;
	float		from, value, bestValue = step ? 361.0f : 0.0f;

	rots->mover->choose = 0;
	VectorCopy( pm->ps->origin, eye );
	eye[2] += pm->ps->viewheight;
	if ( sim->chosenTicks > 0 )
	{
		sim->chosenTicks--;
	}
	if ( sim->dead || sim->chosenTicks <= 0 || !Rots_MayChoose( rots, eye, sim->chosenTarget, CHOOSE_RANGE + 2.0f, &other ) )
	{
		sim->chosenTarget = -1;
		sim->chosenTicks = 0;
	}
	if ( pad->empty || sim->dead || ( !step && ( stick <= 0.2f || sim->tick % 6 ) ) )
	{
		if ( stick > 0.2f && sim->chosenTarget >= 0 )
		{
			sim->chosenTicks = CHOOSE_KEPT;
		}
		return;
	}
	from = pad->cameraYaw + ( step ? 0.0f : RAD2DEG( atan2f( pad->aim[1], pad->aim[0] ) ) );
	if ( step && rots->env->other( rots->env->user, sim->chosenTarget >= 0 ? sim->chosenTarget : sim->target, &other ) )
	{
		from = Rots_Bearing( &other );
	}
	count = rots->env->others( rots->env->user, pm->ps->origin, ( CHOOSE_RANGE + 60.0f ) * ROTS_UNIT, near, ARRAY_LEN( near ) );
	for ( i = 0; i < count; i++ )
	{
		if ( !Rots_MayChoose( rots, eye, near[i], CHOOSE_RANGE, &other ) )
		{
			continue;
		}
		if ( step )
		{	// how far round to the right (or left) until this one
			value = AngleNormalize360( ( from - Rots_Bearing( &other ) ) * step );
			if ( near[i] != sim->chosenTarget && value < bestValue )
			{
				bestValue = value;
				best = near[i];
			}
		}
		else
		{
			value = cosf( DEG2RAD( Rots_Bearing( &other ) - from ) );
			if ( value > bestValue )
			{
				bestValue = value;
				best = near[i];
			}
		}
	}
	if ( best >= 0 )
	{
		sim->chosenTarget = (int16_t)best;
		sim->chosenTicks = CHOOSE_KEPT;
	}
}

/*
===============================================================================

THE MAP AND THE OTHERS

===============================================================================
*/

int BG_RotsStandHeight( const rotsData_t *data, const rotsSim_t *sim )
{
	return (int)( data->classes[sim->cls].bodyHeight * BG_RotsSize( data, sim ) * ROTS_UNIT + 0.5f ) + MINS_Z;
}

float BG_RotsGround( void *user, const vec3_t origin, float reach )
{
	const rotsWorld_t	*world = (const rotsWorld_t *)user;
	const vec3_t		mins = { -ROTS_BOX, -ROTS_BOX, MINS_Z }, maxs = { ROTS_BOX, ROTS_BOX, world->top };
	vec3_t				start, end;
	trace_t				trace;

	VectorCopy( origin, start );
	start[2] -= MINS_Z;
	VectorCopy( start, end );
	end[2] -= reach + 0.25f;
	// nobody's head is ground: who leaps over somebody would break off his attack to land there
	world->trace( &trace, start, mins, maxs, end, world->entity, world->mask & ~CONTENTS_BODY );
	if ( trace.fraction >= 1.0f && !trace.startsolid )
	{
		return -1.0f;
	}
	return Com_Clamp( 0.0f, reach, start[2] - trace.endpos[2] - 0.25f );
}

qboolean BG_RotsBlocked( void *user, const vec3_t from, const vec3_t to )
{
	const rotsWorld_t	*world = (const rotsWorld_t *)user;
	trace_t				trace;

	world->trace( &trace, from, vec3_origin, vec3_origin, to, world->entity, world->mask & ~CONTENTS_BODY );
	return (qboolean)( trace.fraction < 1.0f || trace.startsolid );
}

// Fighters of this kind are round to each other, and the two of a pair pass through each other. Everything else stops the box.
static void Rots_Trace( trace_t *trace, const vec3_t start, const vec3_t end )
{
	const rotsPm_t	*rots = pm->rots;
	rotsOther_t		other;
	int				mask = pm->tracemask;

	if ( !rots->mover->collides )
	{
		mask &= ~CONTENTS_BODY;
	}
	pm->trace( trace, start, pm->mins, pm->maxs, end, pm->ps->clientNum, mask );
	if ( ( mask & CONTENTS_BODY ) && trace->entityNum < ENTITYNUM_WORLD && ( trace->fraction < 1.0f || trace->startsolid )
		&& ( trace->entityNum == rots->sim->partner
			|| ( rots->env->other( rots->env->user, trace->entityNum, &other ) && other.sim ) ) )
	{
		pm->trace( trace, start, pm->mins, pm->maxs, end, pm->ps->clientNum, mask & ~CONTENTS_BODY );
	}
}

// Before the move: the other fighters who are in the way.
static void Rots_KeepApart( vec3_t velocity )
{
	const rotsPm_t		*rots = pm->rots;
	const float			unit = ROTS_UNIT * BG_RotsSize( rots->data, rots->sim );
	int					list[ROTS_MAX_NEIGHBOURS], count, i;
	vec3_t				floor, way;

	if ( !rots->mover->collides )
	{
		return;
	}
	VectorCopy( pm->ps->origin, floor );
	floor[2] += MINS_Z;
	count = rots->env->others( rots->env->user, floor, 128.0f, list, ROTS_MAX_NEIGHBOURS );
	for ( i = 0; i < count; i++ )
	{
		rotsOther_t	other;

		if ( list[i] == rots->sim->partner || !rots->env->other( rots->env->user, list[i], &other ) || !other.sim || !other.alive
			|| !other.sim->collides || other.sim->partner == pm->ps->clientNum
			|| other.origin[2] > floor[2] + rots->sim->bodyHeight * unit || floor[2] > other.origin[2] + other.height )
		{
			continue;
		}
		VectorScale( velocity, pml.frametime, way );
		if ( BG_RotsKeepApart( way, floor, other.origin, rots->sim->bodyRadius * unit + other.radius, pml.frametime,
			(qboolean)( VectorLengthSquared( other.velocity ) > 1.0f ) ) )
		{
			velocity[0] = way[0] / pml.frametime;
			velocity[1] = way[1] / pml.frametime;
			PM_AddTouchEnt( list[i] );
		}
	}
}

/*
===============================================================================

THE WAY OF ONE STEP

===============================================================================
*/

#define ROTS_MAX_PLANES		5

// Turns the velocity along everything that was hit. A floor changes only the height, so the way over the ground, which is
// that of the animation, stays whole on ramps.
static void Rots_ClipVelocity( vec3_t velocity, vec3_t planes[], int numPlanes )
{
	vec3_t	wish;
	int		i, k;

	VectorCopy( velocity, wish );
	for ( i = 0; i < numPlanes; i++ )
	{
		if ( DotProduct( velocity, planes[i] ) >= 0.0f )
		{
			continue;
		}
		if ( planes[i][2] >= MIN_WALK_NORMAL )
		{
			velocity[2] = -( velocity[0] * planes[i][0] + velocity[1] * planes[i][1] ) / planes[i][2] + 0.01f;
			continue;
		}
		PM_ClipVelocity( velocity, planes[i], velocity, OVERCLIP );
		for ( k = 0; k < i; k++ )
		{
			if ( DotProduct( velocity, planes[k] ) < -0.01f )
			{	// into the corner of the two: only along it
				vec3_t	edge;

				CrossProduct( planes[i], planes[k], edge );
				VectorNormalize( edge );
				VectorScale( edge, DotProduct( edge, wish ), velocity );
			}
		}
	}
}

// qtrue: something was in the way; its normal is in wall unless it was a floor.
static qboolean Rots_Slide( vec3_t origin, vec3_t velocity, vec3_t wall )
{
	vec3_t		planes[ROTS_MAX_PLANES], end;
	float		left = pml.frametime;
	int			numPlanes = 0, bump;
	qboolean	blocked = qfalse;

	for ( bump = 0; bump < 4 && numPlanes < ROTS_MAX_PLANES; bump++ )
	{
		trace_t	trace;

		VectorMA( origin, left, velocity, end );
		Rots_Trace( &trace, origin, end );
		if ( trace.allsolid )
		{
			return qtrue;
		}
		VectorCopy( trace.endpos, origin );
		if ( trace.fraction >= 1.0f )
		{
			break;
		}
		PM_AddTouchEnt( trace.entityNum );
		left -= left * trace.fraction;
		VectorCopy( trace.plane.normal, planes[numPlanes] );
		if ( trace.plane.normal[2] < MIN_WALK_NORMAL )
		{
			blocked = qtrue;
			if ( pml.walking && trace.plane.normal[2] > 0.0f )
			{	// too steep to walk on: a wall
				planes[numPlanes][2] = 0.0f;
				VectorNormalize( planes[numPlanes] );
			}
			VectorCopy( planes[numPlanes], wall );
		}
		numPlanes++;
		Rots_ClipVelocity( velocity, planes, numPlanes );
	}
	return blocked;
}

static float Rots_FlatDistance( const vec3_t a, const vec3_t b )
{
	return ( a[0] - b[0] ) * ( a[0] - b[0] ) + ( a[1] - b[1] ) * ( a[1] - b[1] );
}

// The same way one step higher; taken when it leads farther and ends on a floor.
static qboolean Rots_ClimbStep( const vec3_t start, const vec3_t velocity )
{
	vec3_t	origin, along, wall, up;
	trace_t	trace;

	VectorCopy( start, up );
	up[2] += ROTS_CLIMB;
	Rots_Trace( &trace, start, up );
	if ( trace.allsolid )
	{
		return qfalse;
	}
	VectorCopy( trace.endpos, origin );
	VectorCopy( velocity, along );
	along[2] = 0.0f;
	Rots_Slide( origin, along, wall );
	VectorCopy( origin, up );
	up[2] = start[2] - ROTS_CLIMB;
	Rots_Trace( &trace, origin, up );
	if ( trace.allsolid || trace.fraction >= 1.0f || trace.plane.normal[2] < MIN_WALK_NORMAL
		|| Rots_FlatDistance( trace.endpos, start ) <= Rots_FlatDistance( pm->ps->origin, start ) + 0.01f )
	{
		return qfalse;
	}
	VectorCopy( trace.endpos, pm->ps->origin );
	return qtrue;
}

// Stairs and ramps down: who walks stays on the ground.
static void Rots_StayOnGround( void )
{
	vec3_t	down;
	trace_t	trace;

	VectorCopy( pm->ps->origin, down );
	down[2] -= ROTS_CLIMB;
	Rots_Trace( &trace, pm->ps->origin, down );
	if ( !trace.allsolid && trace.fraction < 1.0f && trace.plane.normal[2] >= MIN_WALK_NORMAL )
	{
		VectorCopy( trace.endpos, pm->ps->origin );
	}
}

static void Rots_FindGround( qboolean rising )
{
	playerState_t	*ps = pm->ps;
	vec3_t			point;

	VectorCopy( ps->origin, point );
	point[2] -= 0.25f;
	Rots_Trace( &pml.groundTrace, ps->origin, point );
	if ( pml.groundTrace.allsolid && !PM_CorrectAllSolid( &pml.groundTrace ) )
	{
		pml.walking = (qboolean)( ps->groundEntityNum != ENTITYNUM_NONE );
		return;
	}
	pml.groundPlane = (qboolean)( pml.groundTrace.fraction < 1.0f );
	pml.walking = (qboolean)( pml.groundPlane && !rising && pml.groundTrace.plane.normal[2] >= MIN_WALK_NORMAL );
	if ( pml.walking )
	{
		ps->groundEntityNum = pml.groundTrace.entityNum;
		ps->lastOnGround = ps->commandTime;
		PM_AddTouchEnt( ps->groundEntityNum );
	}
	else
	{
		ps->groundEntityNum = ENTITYNUM_NONE;
	}
}

// Water carries: under it they rise, at its surface they stand on it. The original has no deep water.
static qboolean Rots_InWater( vec3_t velocity )
{
	if ( pm->waterlevel < 2 )
	{
		return qfalse;
	}
	velocity[0] *= 0.6f;
	velocity[1] *= 0.6f;
	velocity[2] = pm->waterlevel == 3 ? 120.0f : 0.0f;
	return qtrue;
}

// Moves the fighter for this step. qtrue: a wall was in the way.
static qboolean Rots_Move( vec3_t wall )
{
	playerState_t	*ps = pm->ps;
	rotsMover_t		*mover = pm->rots->mover;
	vec3_t			velocity, start;
	qboolean		blocked, walks;

	VectorCopy( mover->velocity, velocity );
	if ( mover->pushEnds > ps->commandTime )
	{
		VectorMA( velocity, (float)( mover->pushEnds - ps->commandTime ) / ROTS_PUSH_MSEC, mover->push, velocity );
	}
	walks = (qboolean)( pml.walking && !mover->flying && !pm->rots->sim->airborne && velocity[2] <= 0.0f );
	if ( Rots_InWater( velocity ) )
	{
		walks = qfalse;
	}
	Rots_KeepApart( velocity );
	if ( walks )
	{
		const float	*floor = pml.groundTrace.plane.normal;

		velocity[2] = -( velocity[0] * floor[0] + velocity[1] * floor[1] ) / floor[2];
	}
	VectorCopy( ps->origin, start );
	{
		vec3_t	along;

		VectorCopy( velocity, along );
		blocked = Rots_Slide( ps->origin, along, wall );
	}
	if ( blocked && walks && Rots_ClimbStep( start, velocity ) )
	{
		blocked = qfalse;
	}
	if ( walks )
	{
		Rots_StayOnGround();
	}
	return blocked;
}

/*
===============================================================================

FROM OUTSIDE

===============================================================================
*/

// Jump pads, explosions and pushes write into ps.velocity. The step left a known value there, so the difference is theirs.
static void Rots_ReadForeignVelocity( void )
{
	const rotsPm_t	*rots = pm->rots;
	rotsMover_t		*mover = rots->mover;
	const float		perUnit = 1.0f / ROTS_UNIT;
	vec3_t			foreign;

	VectorSubtract( pm->ps->velocity, mover->velocity, foreign );
	if ( VectorLengthSquared( foreign ) <= 1.0f )
	{
		return;
	}
	if ( foreign[2] > ROTS_FOREIGN_UP		// who stands on the ground is only shoved: friction would end a throw at once
		|| ( !pml.walking && foreign[0] * foreign[0] + foreign[1] * foreign[1] > ROTS_FOREIGN_SIDE * ROTS_FOREIGN_SIDE ) )
	{
		VectorScale( foreign, perUnit, rots->sim->velocity );
		rots->sim->airborne = 1;
		rots->sim->rootMoves = rots->sim->rootRises = 0;
		mover->flying = 0;
		VectorCopy( foreign, mover->velocity );
		pm->ps->groundEntityNum = ENTITYNUM_NONE;
		pml.walking = qfalse;
	}
	else
	{
		VectorCopy( foreign, mover->push );
		mover->push[2] = 0.0f;
		mover->pushEnds = pm->ps->commandTime + ROTS_PUSH_MSEC;
	}
}

// A body that flies or staggers into a wall. Hips and head are asked apart, as the rules of the classes do.
static void Rots_HitWall( const vec3_t wall, rotsTick_t *record )
{
	const rotsPm_t		*rots = pm->rots;
	const rotsClass_t	*cls = &rots->data->classes[rots->sim->cls];
	const float			height = cls->bodyHeight * BG_RotsSize( rots->data, rots->sim ) * ROTS_UNIT;
	const vec3_t		*velocity = &rots->sim->velocity;
	const float			speed = sqrtf( (*velocity)[0] * (*velocity)[0] + (*velocity)[1] * (*velocity)[1] );
	vec3_t				start, end, into;
	qboolean			low, high;

	if ( speed < 1.0f || fabsf( wall[2] ) > MIN_WALK_NORMAL )
	{
		return;
	}
	VectorSet( into, -wall[0], -wall[1], 0.0f );
	VectorNormalize( into );
	VectorCopy( pm->ps->origin, start );
	start[2] += MINS_Z + height * 0.5f;
	VectorMA( start, ROTS_BOX * 2.0f + 8.0f, into, end );
	low = BG_RotsBlocked( rots->env->user, start, end );
	start[2] = end[2] = pm->ps->origin[2] + MINS_Z + height * 0.95f;
	high = BG_RotsBlocked( rots->env->user, start, end );
	BG_RotsWall( rots->data, rots->sim, rots->env, record, AngleSubtract( vectoyaw( into ), rots->sim->yaw ), speed, low, high );
}

/*
===============================================================================

THE STEP

===============================================================================
*/

static void Rots_SetBox( const rotsPm_t *rots )
{
	playerState_t	*ps = pm->ps;

	VectorSet( pm->mins, -ROTS_BOX, -ROTS_BOX, MINS_Z );
	VectorSet( pm->maxs, ROTS_BOX, ROTS_BOX, ps->standheight );
	if ( ps->pm_type == PM_DEAD )
	{
		pm->maxs[2] = -8.0f;
		ps->viewheight = DEAD_VIEWHEIGHT;
	}
	else
	{
		ps->standheight = ps->crouchheight = BG_RotsStandHeight( rots->data, rots->sim );
		pm->maxs[2] = ps->standheight;
		ps->viewheight = ps->standheight + STANDARD_VIEWHEIGHT_OFFSET;
	}
}

// What code that knows nothing of these fighters may see: how they stand, walk, fall, fight and lie.
static void Rots_WriteStandIns( const rotsPm_t *rots, playerState_t *ps )
{
	const rotsSim_t	*sim = rots->sim;
	const float		speed = VectorLength( ps->velocity );
	int				anim = BOTH_STAND2, move = LS_READY;

	if ( sim->dead )
		anim = BOTH_DEATH1;
	else if ( BG_RotsHasFlag( sim, ROTSQ_KNOCKDOWN ) || BG_RotsHasFlag( sim, ROTSQ_FACE_DOWN ) )
		anim = BOTH_KNOCKDOWN1;
	else if ( BG_RotsHasFlag( sim, ROTSQ_ATTACK ) )
		anim = BOTH_A2_T__B_, move = LS_A_T2B;
	else if ( BG_RotsHasFlag( sim, ROTSQ_BLOCK ) || BG_RotsVarInt( rots->data, sim, ROTSR_BLOCK_UP ) )
		anim = BOTH_P1_S1_T_;
	else if ( sim->airborne )
		anim = BOTH_INAIR1;
	else if ( speed > 150.0f )
		anim = BOTH_RUN1;
	else if ( speed > 5.0f )
		anim = BOTH_WALK1;
	ps->legsAnim = ps->torsoAnim = anim;
	ps->legsTimer = ps->torsoTimer = 0;
	ps->saberMove = move;
	ps->saberBlocked = BLOCKED_NONE;
	ps->weaponTime = 0;
	ps->weaponstate = WEAPON_READY;
}

void BG_RotsWriteState( const rotsPm_t *rots, playerState_t *ps )
{
	const rotsSim_t	*sim = rots->sim;

	BG_RotsPack( rots->data, sim, &ps->ammo[ROTS_WIRE_FIRST] );
	BG_RotsLayerToState( BG_RotsPackLayer( sim ), ps );
	BG_RotsShowToState( BG_RotsPackShow( rots->data, sim ), ps );
	ps->lookTarget = sim->target >= 0 ? sim->target : ENTITYNUM_NONE;
	ps->hasLookTarget = qfalse;		// the head follows the animation, not the target
	ps->userInt3 = BG_RotsVarInt( rots->data, sim, ROTSR_BLOCK_UP ) ? 1 : 0;
	ps->fd.forcePower = sim->forceMax > 0.0f ? (int)( 100.0f * sim->force / sim->forceMax ) : 0;
	if ( !ps->saberInFlight )
	{
		ps->saberHolstered = sim->bladesOut ? 0 : 2;
	}
	Rots_WriteStandIns( rots, ps );
}

void BG_RotsSendState( const playerState_t *ps, entityState_t *s )
{
	const rotsPm_t	*rots = BG_RotsFighter( ps->clientNum );

	if ( rots )
	{
		const rotsSim_t	*sim = rots->sim;
		const float		part = BG_RotsTickPart( sim, ps->commandTime );

		s->pos.trDuration = BG_RotsPackObserver( sim->slot, (qboolean)sim->critical, sim->blend,
			BG_RotsShownFrame( rots->data, sim, part ), sim->blendLeft );
		s->apos.trDuration = BG_RotsPackLayer( sim );
		s->apos.trTime = BG_RotsPackShow( rots->data, sim );
		s->apos.trBase[YAW] = AngleNormalize180( BG_RotsShownYaw( sim, part ) );
	}
	else
	{
		rotsWire_t	wire;

		BG_RotsUnpackWire( &ps->ammo[ROTS_WIRE_FIRST], &wire );
		s->pos.trDuration = BG_RotsPackObserver( wire.slot, (qboolean)wire.critical, 0, wire.frame, wire.blendLeft );
		s->apos.trDuration = BG_RotsLayerFromState( ps );
		s->apos.trTime = BG_RotsShowFromState( ps );
		s->apos.trBase[YAW] = AngleNormalize180( wire.yaw * ( 360.0f / 65536.0f ) );
	}
	s->apos.trBase[PITCH] = s->apos.trBase[ROLL] = 0.0f;
}

// Landing hurts by the depth of the fall, as it hurts everybody: the speed that gravity 800 gives on that way.
static void Rots_Land( playerState_t *ps )
{
	float	depth = ps->fd.forceJumpZStart - ps->origin[2];
	int		strength = depth > 0.0f ? (int)( 2.0f * 800.0f * depth * 0.0001f ) : 0;

	ps->fd.forceJumpZStart = 0.0f;
	if ( strength > 7 && pm->waterlevel < 3 && !( pml.groundTrace.surfaceFlags & SURF_NODAMAGE ) )
	{
		PM_AddEventWithParm( EV_FALL, strength < 600 ? strength >> pm->waterlevel : 600 );
	}
}

// Who is held in a paired move stands where the move wants it, not where his own way would lead. On the ground he stays on it.
static void Rots_FollowHolder( const rotsPm_t *rots, const vec3_t floor, float perSecond )
{
	rotsSim_t	*sim = rots->sim;
	rotsMover_t	*mover = rots->mover;
	rotsOther_t	holder;
	vec3_t		place;
	float		yaw;

	if ( sim->partner < 0 || sim->leads || !rots->env->other( rots->env->user, sim->partner, &holder )
		|| !BG_RotsPairPlace( rots->data, sim, &holder, place, &yaw ) )
	{
		return;
	}
	sim->yaw = yaw;
	VectorClear( sim->velocity );
	VectorSubtract( place, floor, mover->velocity );
	mover->collides = 0;
	mover->flying = (uint8_t)( !pml.walking || fabsf( mover->velocity[2] ) > ROTS_CLIMB || fabsf( holder.origin[2] - place[2] ) > 2.0f );
	if ( !mover->flying )
	{
		mover->velocity[2] = 0.0f;
	}
	VectorScale( mover->velocity, perSecond, mover->velocity );
}

// One tick: ends the last one where the fighter has come to, asks for the next, and spreads its way over the time it has.
static void Rots_RunTick( const usercmd_t *cmd, int64_t tick, qboolean blocked, const vec3_t wall )
{
	const rotsPm_t	*rots = pm->rots;
	rotsSim_t		*sim = rots->sim;
	playerState_t	*ps = pm->ps;
	rotsTick_t		*record;
	rotsPad_t		pad;
	rotsMove_t		move;
	vec3_t			floor;
	const float		perSecond = 1000.0f / ( BG_RotsTickTime( tick + 1 ) - BG_RotsTickTime( tick ) );
	int				i;

	VectorCopy( ps->origin, floor );
	floor[2] += MINS_Z;
	record = rots->ticks ? &rots->ticks[(uint64_t)sim->tick % ROTS_KEPT_TICKS] : NULL;
	BG_RotsEndTick( rots->data, sim, floor, (qboolean)( pml.walking || pm->waterlevel >= 2 ), record );
	if ( blocked )
	{
		Rots_HitWall( wall, record );
	}

	sim->tick = tick - 1;		// the time may have been set anew from outside
	Rots_ReadPad( rots->mover, ps, cmd, &pad );
	Rots_ChooseTarget( rots, &pad );
	memset( &move, 0, sizeof( move ) );
	record = rots->ticks ? &rots->ticks[(uint64_t)tick % ROTS_KEPT_TICKS] : NULL;
	BG_RotsTick( rots->data, sim, rots->env, &pad, &move, record );
	for ( i = 0; i < 3; i++ )
	{
		rots->mover->velocity[i] = ( move.step[i] + move.velocity[i] / ROTS_TICKS ) * perSecond;
	}
	rots->mover->collides = move.collides;
	rots->mover->flying = move.flying;
	Rots_FollowHolder( rots, floor, perSecond );
}

static void Rots_ClearLeftovers( playerState_t *ps, const usercmd_t *cmd )
{
	ps->pm_flags &= ~( PMF_JUMP_HELD | PMF_DUCKED | PMF_ROLLING | PMF_BACKWARDS_RUN | PMF_BACKWARDS_JUMP | PMF_ALL_TIMES );
	if ( ps->stats[STAT_HEALTH] > 0 && !( cmd->buttons & ( BUTTON_ATTACK | BUTTON_USE_HOLDABLE ) ) )
	{
		ps->pm_flags &= ~PMF_RESPAWNED;
	}
	ps->pm_time = 0;
	ps->eFlags &= ~( EF_FIRING | EF_ALT_FIRING | EF_JETPACK_ACTIVE );
	ps->fd.forcePowerSelected = cmd->forcesel;
}

void PM_RotsMove( pmove_t *pmove )
{
	const usercmd_t	cmd = pmove->cmd;	// Pmove hands the same command to every step: it must stay as it is
	playerState_t	*ps = pmove->ps;
	const rotsPm_t	*rots = pmove->rots;
	const int64_t	tick = BG_RotsTickAt( cmd.serverTime );
	vec3_t			wall = { 0.0f, 0.0f, 0.0f };
	qboolean		blocked, wasWalking;
	rotsWorld_t		*world;

	pm = pmove;
	pm_entSelf = PM_BGEntForNum( ps->clientNum );
	pm_entVeh = NULL;
	c_pmove++;
	pm->numtouch = 0;

	memset( &pml, 0, sizeof( pml ) );
	pml.msec = Com_Clampi( 1, 200, cmd.serverTime - ps->commandTime );
	pml.frametime = pml.msec * 0.001f;
#ifdef _GAME
	( (gentity_t *)pm_entSelf )->client->pmoveMsec = pml.msec;
#endif
	ps->commandTime = cmd.serverTime;
	VectorCopy( ps->origin, pml.previous_origin );
	VectorCopy( ps->velocity, pml.previous_velocity );

	PM_UpdateViewAngles( ps, &cmd );
	AngleVectors( ps->viewangles, pml.forward, pml.right, pml.up );
	Rots_ClearLeftovers( ps, &cmd );
	if ( !rots || !rots->data )
	{	// nothing is known about this fighter yet
		return;
	}
	rots->sim->size = (uint16_t)Q_max( ps->iModelScale, 0 );
	Rots_SetBox( rots );
	world = (rotsWorld_t *)rots->env->user;
	world->time = cmd.serverTime;
	world->mask = pm->tracemask;
	world->top = pm->maxs[2];
	PM_SetWaterLevel();
	pml.previous_waterlevel = pm->waterlevel;
	Rots_FindGround( (qboolean)( rots->mover->velocity[2] > 0.0f && ( rots->sim->airborne || rots->mover->flying ) ) );
	wasWalking = pml.walking;

	Rots_ReadCommand( rots->mover, &cmd );
	Rots_ReadForeignVelocity();
	if ( ps->pm_type == PM_FREEZE )
	{	// time stands still for the fighter; the ticks go on from where they are
		rots->sim->tick = tick;
		VectorClear( ps->velocity );
		VectorClear( rots->mover->velocity );
		BG_RotsWriteState( rots, ps );
		return;
	}
	blocked = Rots_Move( wall );
	Rots_FindGround( (qboolean)( rots->mover->velocity[2] > 0.0f && ( rots->sim->airborne || rots->mover->flying ) ) );
	PM_SetWaterLevel();
	PM_WaterEvents();
	if ( !pml.walking && !ps->fd.forceJumpZStart )
	{
		ps->fd.forceJumpZStart = pml.previous_origin[2];
	}
	else if ( !wasWalking && pml.walking )
	{
		Rots_Land( ps );
	}

	if ( tick != rots->sim->tick )
	{
		Rots_RunTick( &cmd, tick, blocked, wall );
	}
	VectorCopy( rots->mover->velocity, ps->velocity );
	BG_RotsWriteState( rots, ps );
}
