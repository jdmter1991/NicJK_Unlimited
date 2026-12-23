/*
===========================================================================
Copyright (C) 2013 - 2026, NicJK contributors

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

// The powers of the Force, own part: what the script functions of the ten classes do to their own fighter. They ask the
// price, open the window for the defence and choose the victim. This runs on the client too. What happens to others are
// orders; bg_rots_rules.c carries them out.
//
// Angles of the scripts: 0 = ahead, positive = to the right.

#include "qcommon/q_shared.h"
#include "bg_rots.h"

#define VAR_FORCE_SUCCESS	0x2F2		// the grip holds somebody
#define VAR_FORCE_READY		0x2F3		// there is enough Force and, where one is needed, a victim
#define VAR_LIGHTNING		0x2F6
#define VAR_STUN			0x2F7
#define VAR_SABER_THROWN	0x2F9
#define VAR_FORCE_TARGET	0x320
#define VAR_LIGHTNING_PAID	0x344

#define FORCE_RANGE			600.0f		// game units
#define FORCE_ARC			90.0f		// degrees, whole
#define PRICE				250.0f		// Versus: push, grip, lightning, stun, throw

static rotsCell_t *Var( rotsRun_t *run, int offset )
{
	static rotsCell_t	nowhere;
	int					i;

	for ( i = 0; i < run->data->num[ROTSL_VARS]; i++ )
	{
		if ( run->data->vars[i].offset == offset )
		{
			return &run->sim->vars[i];
		}
	}
	nowhere.i = 0;
	return &nowhere;
}

static void Force_Spend( rotsRun_t *run, float points )
{
	if ( !run->silent )
	{
		run->sim->force = Com_Clamp( 0.0f, run->sim->forceMax, run->sim->force - points );
	}
}

// 0x176E70: attacks with this name may be answered by the victim's defence
static void Force_Window( rotsRun_t *run, qboolean open )
{
	int	i;

	for ( i = 0; i < run->data->num[ROTSL_WINDOWS]; i++ )
	{
		if ( !Q_stricmp( ROTS_STRING( run->data, run->data->windows[i] ), "ForceDefense" ) )
		{
			run->sim->windows = open ? run->sim->windows | ( 1u << i ) : run->sim->windows & ~( 1u << i );
			run->sim->windowTicks[i] = open ? -1 : 0;
			return;
		}
	}
}

/*
===========================================================================
VICTIMS
===========================================================================
*/

qboolean BG_RotsForceArc( const vec3_t origin, float yaw, const vec3_t point, float angle, float arc )
{
	const float	way = RAD2DEG( atan2f( point[1] - origin[1], point[0] - origin[0] ) );

	return (qboolean)( fabsf( AngleNormalize180( way - ( yaw - angle ) ) ) <= arc * 0.5f );
}

// Everybody the Force reaches from here, nearest first.
int BG_RotsForceVictims( const rotsEnv_t *env, int entity, float yaw, float angle, float arc, float range, int *victims, int most )
{
	rotsOther_t	self, other;
	int			near[32];
	int			count, number = 0, i;

	if ( !env->other( env->user, entity, &self ) )
	{
		return 0;
	}
	count = env->others( env->user, self.origin, range * ROTS_UNIT, near, ARRAY_LEN( near ) );
	for ( i = 0; i < count && number < most; i++ )
	{
		if ( near[i] != entity && env->other( env->user, near[i], &other ) && other.alive && other.enemy
			&& BG_RotsForceArc( self.origin, yaw, other.origin, angle, arc ) )
		{
			victims[number++] = near[i];
		}
	}
	return number;
}

static qboolean Force_Reaches( const rotsRun_t *run, int victim, float range )
{
	rotsOther_t	self, other;

	return (qboolean)( victim >= 0 && victim != run->sim->entity && run->env->other( run->env->user, run->sim->entity, &self )
		&& run->env->other( run->env->user, victim, &other ) && other.alive && other.enemy
		&& Distance( self.origin, other.origin ) <= range * ROTS_UNIT );
}

// First the one the player has chosen, then the target, then whoever stands there. -1 = nobody
static int Force_Victim( const rotsRun_t *run, float angle, float arc )
{
	int	victim;

	if ( Force_Reaches( run, run->sim->chosenTarget, FORCE_RANGE ) )
	{
		return run->sim->chosenTarget;
	}
	if ( Force_Reaches( run, run->sim->target, FORCE_RANGE ) )
	{
		return run->sim->target;
	}
	return BG_RotsForceVictims( run->env, run->sim->entity, run->sim->yaw, angle, arc, FORCE_RANGE, &victim, 1 ) ? victim : -1;
}

static float Angle_To( const rotsRun_t *run, int victim, float otherwise )
{
	rotsOther_t	self, other;

	if ( victim < 0 || !run->env->other( run->env->user, run->sim->entity, &self ) || !run->env->other( run->env->user, victim, &other ) )
	{
		return otherwise;
	}
	return AngleNormalize180( run->sim->yaw
		- RAD2DEG( atan2f( other.origin[1] - self.origin[1], other.origin[0] - self.origin[0] ) ) );
}

/*
===========================================================================
THE FUNCTIONS
Arguments without the script's own instance and class.
===========================================================================
*/

// 0x409530, every frame of a push: frame of the push, angle. With it the window opens: it can be held off from then on.
void BG_RotsForcePush( rotsRun_t *run, const rotsCell_t *args, rotsCell_t *result )
{
	const int	frame = BG_RotsVarInt( run->data, run->sim, ROTSR_FRAME );
	rotsCell_t	*ready = Var( run, VAR_FORCE_READY );
	rotsCell_t	angle;

	(void)result;
	if ( frame == args[0].i - 5 )
	{
		Force_Window( run, qfalse );
		if ( run->sim->force >= PRICE )
		{
			ready->i = 1;
		}
	}
	if ( frame == args[0].i && ready->i )
	{
		angle.f = Angle_To( run, Var( run, VAR_FORCE_TARGET )->i, args[1].f );
		Force_Window( run, qtrue );
		Force_Spend( run, PRICE );
		BG_RotsOrder( run, 0x2BC9D0, &angle, 1 );
	}
}

// 0x3ED2F0, start of the grip: angle
void BG_RotsForceGraspStart( rotsRun_t *run, const rotsCell_t *args, rotsCell_t *result )
{
	const int	victim = Force_Reaches( run, run->sim->chosenTarget, FORCE_RANGE ) ? run->sim->chosenTarget : BG_RotsGraspTarget( run, args[0].f );
	rotsCell_t	order[2];

	(void)result;
	Var( run, VAR_FORCE_TARGET )->i = victim;
	Var( run, VAR_FORCE_SUCCESS )->i = 0;
	Var( run, VAR_FORCE_READY )->i = victim >= 0 && run->sim->force >= PRICE;
	if ( Var( run, VAR_FORCE_READY )->i )
	{
		Force_Window( run, qtrue );
		order[0].f = 25.0f;			// 0x3ED46D: the third level of the grip in Versus
		order[1].i = 0;
		BG_RotsOrder( run, 0x2BBC10, order, 2 );
		Force_Spend( run, PRICE );
	}
}

// 0x3ED4F0: the hand closes. The server has the last word on who is held.
void BG_RotsForceGrasp( rotsRun_t *run, const rotsCell_t *args, rotsCell_t *result )
{
	const int	victim = Var( run, VAR_FORCE_TARGET )->i;
	rotsOther_t	other;
	rotsCell_t	who;

	(void)args;
	(void)result;
	Var( run, VAR_FORCE_SUCCESS )->i = 0;
	if ( !Force_Reaches( run, victim, FORCE_RANGE ) || !run->env->other( run->env->user, victim, &other ) )
	{
		return;
	}
	if ( other.sim && ( BG_RotsHasFlag( other.sim, ROTSQ_LOCKED ) || other.sim->heldBy >= 0 || other.sim->partner >= 0 ) )
	{
		return;
	}
	Var( run, VAR_FORCE_SUCCESS )->i = 1;
	run->sim->held = (int16_t)victim;
	run->sim->heldTicks = 0;
	who.i = victim;
	BG_RotsOrder( run, 0x2BCA00, &who, 1 );
}

// 0x2BC900: whom do I hold
void BG_RotsForceHeld( rotsRun_t *run, const rotsCell_t *args, rotsCell_t *result )
{
	(void)args;
	result->i = run->sim->held;
}

// 0x2BCA80: which way the held one will fly. The left stick says it (0x40AD60), else the side the move is made for; the two
// moves that pull him in (0x3F5838, 0x3F5C28) do not ask the stick.
void BG_RotsForceFlingAngle( rotsRun_t *run, const rotsCell_t *args, rotsCell_t *result )
{
	static const char	thrown[] = "ForceGrasp_Throw";
	const char			*name = ROTS_STRING( run->data, BG_RotsSeq( run->data, run->sim->cls, run->sim->slot )->name );
	const float			stick = BG_RotsVarFloat( run->data, run->sim, ROTSR_STICK );
	const char			side = Q_stricmpn( name, thrown, sizeof( thrown ) - 1 ) ? 'B' : name[sizeof( thrown ) - 1];

	(void)args;
	(void)result;
	run->sim->pushAngle = side == 'B' ? 180.0f : side == 'L' ? -90.0f : side == 'R' ? 90.0f : 0.0f;
	if ( stick >= 0.3f && !Q_stricmpn( name, thrown, sizeof( thrown ) - 1 ) )
	{
		run->sim->pushAngle = BG_RotsVarFloat( run->data, run->sim, ROTSR_STICK_ANGLE );
	}
}

// 0x2BCB80: the held one flies. How far, in game units; does he turn his back if he flies that way
void BG_RotsForceFling( rotsRun_t *run, const rotsCell_t *args, rotsCell_t *result )
{
	rotsCell_t	order[3];

	(void)result;
	order[0].f = args[0].f;
	order[1].f = AngleMod( run->sim->yaw - run->sim->pushAngle );
	order[2].i = args[2].i;
	run->sim->held = -1;
	BG_RotsOrder( run, 0x2BCB80, order, 3 );
}

// 0x3EEF90: how far. By the strength of the victim; the third level of the grip, which Versus gives everybody.
void BG_RotsForceFlingSpeed( rotsRun_t *run, const rotsCell_t *args, rotsCell_t *result )
{
	rotsOther_t	other;

	(void)args;
	result->f = 360.0f;
	if ( run->sim->held >= 0 && run->env->other( run->env->user, run->sim->held, &other ) && other.sim
		&& run->data->classes[other.sim->cls].forceClass == 2 )
	{
		result->f = 180.0f;
	}
}

// 0x2BB600: this fighter is stunned
void BG_RotsForceSetStunned( rotsRun_t *run, const rotsCell_t *args, rotsCell_t *result )
{
	(void)result;
	run->sim->stunned = args[0].i != 0;
}

// 0x3EF900 and 0x2BCC00: whom the lightning looks for
void BG_RotsForceLightningTarget( rotsRun_t *run, const rotsCell_t *args, rotsCell_t *result )
{
	const float	stick = BG_RotsVarFloat( run->data, run->sim, ROTSR_STICK );

	(void)args;
	(void)result;
	Var( run, VAR_FORCE_TARGET )->i = Force_Victim( run, stick > 0.0f ? BG_RotsVarFloat( run->data, run->sim, ROTSR_STICK_ANGLE ) : 0.0f, FORCE_ARC );
}

// 0x3EF880: its price, and the first hit
void BG_RotsForceLightningPay( rotsRun_t *run, const rotsCell_t *args, rotsCell_t *result )
{
	rotsCell_t	order[3];

	(void)args;
	(void)result;
	Var( run, VAR_LIGHTNING_PAID )->i = 1;
	Var( run, VAR_FORCE_READY )->i = run->sim->force >= PRICE;
	if ( Var( run, VAR_FORCE_READY )->i )
	{
		Force_Spend( run, PRICE );
		order[0].i = Var( run, VAR_FORCE_TARGET )->i;
		order[1].f = 25.0f;
		order[2].i = 0;
		BG_RotsOrder( run, 0x2BBD40, order, 3 );
	}
}

// 0x40BC80: it leaves the hand
void BG_RotsForceLightning( rotsRun_t *run, const rotsCell_t *args, rotsCell_t *result )
{
	rotsCell_t	who;

	(void)args;
	(void)result;
	Var( run, 0x30C )->i = 0;
	Var( run, VAR_LIGHTNING )->i = 1;
	who.i = run->sim->held >= 0 ? run->sim->held : Var( run, VAR_FORCE_TARGET )->i;
	BG_RotsOrder( run, 0x2BCD70, &who, 1 );
}

// 0x2BCDF0: is it still there
void BG_RotsForceLightningLives( rotsRun_t *run, const rotsCell_t *args, rotsCell_t *result )
{
	(void)args;
	result->i = Var( run, VAR_LIGHTNING )->i != 0;
}

// 0x284A40: as Force_Victim, but who stands stunned already counts for nothing
static int Stun_Victim( const rotsRun_t *run )
{
	int	victims[8] = { run->sim->chosenTarget, run->sim->target };
	int	count = 2 + BG_RotsForceVictims( run->env, run->sim->entity, run->sim->yaw, 0.0f, FORCE_ARC, FORCE_RANGE, victims + 2, ARRAY_LEN( victims ) - 2 );
	int	i;

	for ( i = 0; i < count; i++ )
	{
		rotsOther_t	other;

		if ( Force_Reaches( run, victims[i], FORCE_RANGE ) && run->env->other( run->env->user, victims[i], &other ) && !( other.sim && other.sim->stunned ) )
		{
			return victims[i];
		}
	}
	return -1;
}

// 0x2BCE30: is somebody there to be stunned
void BG_RotsForceStunLook( rotsRun_t *run, const rotsCell_t *args, rotsCell_t *result )
{
	(void)args;
	result->i = Stun_Victim( run ) >= 0;
}

// 0x2BCE70: stuns as many as the level allows, him first
void BG_RotsForceStun( rotsRun_t *run, const rotsCell_t *args, rotsCell_t *result )
{
	rotsCell_t	order[2];

	order[0] = args[0];
	order[1].i = Stun_Victim( run );
	result->i = order[1].i >= 0;
	if ( result->i )
	{
		BG_RotsOrder( run, 0x2BCE70, order, 2 );
	}
}

// 0x2BCEE0: until all of them stand stunned
void BG_RotsForceStunLives( rotsRun_t *run, const rotsCell_t *args, rotsCell_t *result )
{
	(void)args;
	result->i = Var( run, VAR_STUN )->i && !run->sim->stunDone;
}

// 0x2BD190: the strength of somebody against the Force
void BG_RotsForceClass( rotsRun_t *run, const rotsCell_t *args, rotsCell_t *result )
{
	rotsOther_t	other;

	result->i = 1;
	if ( args[0].i >= 0 && run->env->other( run->env->user, args[0].i, &other ) && other.sim )
	{
		result->i = (int)run->data->classes[other.sim->cls].forceClass;
	}
}

// 0x3F1390, every frame of a throw: frame in which it leaves the hand, angle
void BG_RotsForceThrow( rotsRun_t *run, const rotsCell_t *args, rotsCell_t *result )
{
	const int	frame = BG_RotsVarInt( run->data, run->sim, ROTSR_FRAME );
	rotsCell_t	order[2];

	(void)result;
	if ( frame == args[0].i - 10 )
	{
		Force_Window( run, qtrue );
	}
	if ( frame != args[0].i )
	{
		return;
	}
	Var( run, VAR_FORCE_READY )->i = run->sim->force >= PRICE;
	if ( Var( run, VAR_FORCE_READY )->i )
	{
		Var( run, VAR_SABER_THROWN )->i = 1;
		Force_Spend( run, PRICE );
		order[0].i = Var( run, VAR_FORCE_TARGET )->i;
		order[1].f = args[1].f;
		BG_RotsOrder( run, 0x2BCC80, order, 2 );
	}
}

// 0x2BBF70: levels of the powers. Versus gives everybody the third.
void BG_RotsForceLevel( rotsRun_t *run, const rotsCell_t *args, rotsCell_t *result )
{
	(void)run;
	(void)args;
	result->i = 2;
}
