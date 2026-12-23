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

// Between cg_rots.c, which knows what is drawn, and cg_rots_show.c. What the blades ask is in cg_local.h.
#pragma once

#include "game/bg_rots.h"

typedef struct rotsSeen_s {
	const rotsData_t	*data;
	qboolean	( *other )( void *user, int entity, rotsOther_t *out );		// as rotsEnv_t.other
	int			cls;
	int			slot;
	float		frame;			// below 0: the clip waits at its first frame
	float		speed;			// frames in a tick, below 0 = backwards
	qboolean	looped;
	int			word;			// ROTS_SHOW_*
	int			target;			// entity, -1 = none
	float		force;			// of 1500
	qboolean	silent;			// nobody is to hear and see him: a duel of two others
} rotsSeen_t;

// Once in every picture for everybody who is drawn as such a fighter.
void		CG_RotsShowRun( centity_t *cent, const rotsSeen_t *seen );
void		CG_RotsShowRestart( void );
// A sound by its name in the original. qfalse = there is no line for it.
qboolean	CG_RotsSound( centity_t *cent, const char *name );
void		CG_RotsShows( const rotsData_t *data );		// prints the tables against what the file orders
