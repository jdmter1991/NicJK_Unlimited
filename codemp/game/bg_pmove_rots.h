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

// The movement step of the "Revenge of the Sith" fighters: takes the place of PmoveSingle for them (bg_pmove_rots.c).
//
// The interpreter (bg_rots.c) counts in ticks of 1/60 s, commands come at any time. Pmove cuts its steps at the borders of
// the ticks. The step that reaches a border runs the tick; what it wishes to move is spread evenly over the time until the
// next border. So between two ticks ps.velocity is all that is needed, and the same commands give the same way at every
// frame rate.
#pragma once

#include "bg_rots.h"

// rotsEnv_t.user: who asks, and with what. The callbacks of game and cgame get it too.
typedef struct rotsWorld_s {
	void	( *trace )( trace_t *results, const vec3_t start, const vec3_t mins, const vec3_t maxs, const vec3_t end, int passEntityNum, int contentMask );
	int		entity;
	int		mask;
	float	top;				// of the box, above the origin
	int		time;				// of the command: the others are where this player saw them
} rotsWorld_t;

// What a fighter keeps between two steps, beside the state of the interpreter. Plain data: a copy is a snapshot.
typedef struct rotsMover_s {
	vec3_t		velocity;		// as the last step left it in ps.velocity; another value there comes from outside
	vec3_t		push;			// from outside, dies out
	int			pushEnds;		// command time
	uint8_t		collides;		// of the running tick, see rotsMove_t
	uint8_t		flying;

	uint16_t	down;			// buttons of the last command, bit = rotsButton_t
	uint16_t	pressed;		// since the last tick
	uint8_t		genericCmd;		// of the last command
	uint8_t		tapTicks;		// a generic command counts as a button held for so many more ticks
	uint16_t	tap;
	uint8_t		healing;		// both sticks stay pressed until something else is done
	uint8_t		dashTicks;		// a flick of the stick that a command plays
	uint8_t		dashFlick;		// the active RunF reads the full ForceRun gesture
	int8_t		dashForward, dashRight;	// last direction for a tapped dash, server and prediction
	uint8_t		seen[4];		// ticks since the mouse went right, left, up, down; 255 = long
	int8_t		choose;			// next (1) or previous (-1) target asked for
	uint8_t		circled;
	float		view[2];		// yaw and pitch a tick ago
	float		aim[2];			// where the mouse has pointed since the target key went down
} rotsMover_t;

void BG_RotsClearMover( rotsMover_t *mover );

typedef struct rotsPm_s {		// pmove_t.rots
	const rotsData_t	*data;
	rotsSim_t			*sim;
	rotsMover_t			*mover;
	rotsTick_t			*ticks;	// ROTS_KEPT_TICKS records, tick % ROTS_KEPT_TICKS; NULL = nobody needs them
	const rotsEnv_t		*env;	// user = a rotsWorld_t
} rotsPm_t;

#define ROTS_BOX			15		// half the width of the box
#define ROTS_FOREIGN_UP		200.0f	// a velocity from outside above one of these takes the fighter off their feet
#define ROTS_FOREIGN_SIDE	300.0f

int64_t	BG_RotsTickAt( int time );				// number of the tick that runs at this time
int		BG_RotsTickTime( int64_t tick );		// when it begins
float	BG_RotsTickPart( const rotsSim_t *sim, int time );	// how much of the tick after the last one done has passed, 0 to 1
int		BG_RotsStepTime( int time, int msec );	// msec, cut at the next border

// frame and yaw between the two last ticks
float	BG_RotsShownFrame( const rotsData_t *data, const rotsSim_t *sim, float part );
float	BG_RotsShownYaw( const rotsSim_t *sim, float part );

// height of a class above the origin of the player; the box and the view are made of it
int		BG_RotsStandHeight( const rotsData_t *data, const rotsSim_t *sim );

// for rotsEnv_t
float		BG_RotsGround( void *user, const vec3_t origin, float reach );
qboolean	BG_RotsBlocked( void *user, const vec3_t from, const vec3_t to );

// Writes the state of the fighter into the player state, for the network and for the code that knows nothing of it.
void	BG_RotsWriteState( const rotsPm_t *rots, playerState_t *ps );
// What everybody but the owner gets: entityState.pos.trDuration and the yaw of the body.
void	BG_RotsSendState( const playerState_t *ps, entityState_t *s );
// g_rots.c, cg_rots.c: the fighter behind a player number. NULL: only the packed values are known (following, demos).
const rotsPm_t	*BG_RotsFighter( int entity );

void	PM_RotsMove( pmove_t *pmove );
