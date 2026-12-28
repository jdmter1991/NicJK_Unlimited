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

#pragma once

#include "bg_rots.h"

// A listen server can start the local fighter's pose before the next
// render. Use the same command time on both sides when it is recent,
// and retain the engine clock for remote bodies and stale commands.
#define ROTS_POSE_COMMAND_AGE 200u

static inline int BG_RotsPoseTime( int now, int command, qboolean local )
{
	return local && command > 0 && (unsigned int)now - (unsigned int)command <= ROTS_POSE_COMMAND_AGE ? command : now;
}

// A frozen Ghoul2 pose with a blend must be started once, then left alone
// until the source motion resumes. Resetting it every tick cancels the
// blend. The client and the server keep separate histories.
typedef struct rotsPoseHistory_s {
	void		*ghoul2;
	int			slot;
	int			life;
	int			time;
	int			start;
	int			duration;
	qboolean	blending;
} rotsPoseHistory_t;

// The listen server can sample the old command again just before reading
// the next input. Keep the clock of an already accepted local pose on that
// extra sample. Jumping to level.time here would make the next command run
// backwards and discard its blend. Stale input still times out.
static inline int BG_RotsHostPoseTime( const rotsPoseHistory_t *old, void *ghoul2,
		int now, int command, qboolean local, int slot, float left )
{
	if ( local && command > 0 && old->time == command && old->ghoul2 == ghoul2 &&
			old->slot == slot && old->blending == (qboolean)( left > 0.0f ) &&
			(unsigned int)now - (unsigned int)command < 2u * ROTS_POSE_COMMAND_AGE ) {
		return command;
	}
	return BG_RotsPoseTime( now, command, local );
}

typedef struct rotsPoseStep_s {
	rotsPoseHistory_t	next;
	qboolean			known, begins, plays;
	int					msec;
} rotsPoseStep_t;

static inline rotsPoseStep_t BG_RotsPoseStep( const rotsPoseHistory_t *old, void *ghoul2, int life,
	int time, int slot, float left )
{
	rotsPoseStep_t	step;

	step.known = (qboolean)( old->ghoul2 == ghoul2 && old->life == life
			&& (unsigned int)time - (unsigned int)old->time < 500u );
	step.begins = (qboolean)( left > 0.0f && ( !old->blending || old->slot != slot ) );
	step.msec = step.known && step.begins ? (int)( left * 1000.0f / ROTS_TICKS ) : 0;
	step.plays = (qboolean)( !step.known || step.begins || left <= 0.0f ||
			(unsigned int)time - (unsigned int)old->start >= (unsigned int)old->duration );

	step.next.ghoul2 = ghoul2;
	step.next.slot = slot;
	step.next.life = life;
	step.next.time = time;
	step.next.blending = (qboolean)( left > 0.0f );
	step.next.start = step.plays ? time : old->start;
	step.next.duration = step.plays ? step.msec : old->duration;
	return step;
}
