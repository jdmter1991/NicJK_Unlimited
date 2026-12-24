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

// The bodies of the "Revenge of the Sith" fighters, models/players/<name>/rots.cfg, and the animations of their skeletons,
// clips.txt beside the .gla. Shared by game and cgame. The body is only what one sees; the class named in it says how it
// fights (rots.dat, bg_rots.h).
#pragma once

#include "qcommon/q_shared.h"

#define ROTS_BODY_HILTS		4		// Grievous has four sabers
#define ROTS_BODY_COPIES	40

typedef struct rotsBody_s {
	char	folder[MAX_QPATH];						// below models/players/
	char	title[64];
	char	className[32];
	char	hilts[ROTS_BODY_HILTS][MAX_QPATH];		// names of sabers, one for each hand
	int		numHilts;
	char	standIn[MAX_QPATH];						// shown instead where the ROTS rules are off
	char	cape[32];								// bone on which the cape hangs, "" = this body wears none
	struct {
		char	bone[32], copy[48];
	} copies[ROTS_BODY_COPIES];						// bones that rest elsewhere than the skeleton's have copies in it
	int		numCopies;
} rotsBody_t;

// modelName: "name" or "name/skin". NULL: not the body of a ROTS fighter. The answer stays valid.
const rotsBody_t *BG_RotsBody( const char *modelName );

// Is the skeleton that the body's model.glm names installed? The body and the skeletons are separate packs.
qboolean BG_RotsBody_HasSkeleton( const rotsBody_t *body );

// An animation of the original in the .gla of a skeleton.
typedef struct rotsRigClip_s {
	char	name[MAX_QPATH];						// as in rots.dat, "anakin/anakin_nav_walk"
	int		first, count;							// frames
	int		ticks;									// its length in the original, 60 a second
} rotsRigClip_t;

typedef struct rotsRig_s {
	char		folder[MAX_QPATH];					// "models/players/rots_rig_human"
	int			step;								// ticks from frame to frame
	int			numClips;
	rotsRigClip_t	*clips;								// sorted by name
} rotsRig_t;

// glaName: as Ghoul2 gives it. NULL: not a skeleton of these fighters. The answer stays valid until BG_RotsFreeRigs.
const rotsRig_t *BG_RotsRig( const char *glaName );
const rotsRigClip_t *BG_RotsRigClip( const rotsRig_t *rig, const char *name );
void BG_RotsFreeRigs( void );
