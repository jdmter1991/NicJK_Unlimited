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

// cg_players draws a scaled body about its feet. Keep the physics origin
// (and the replay / lag compensation history) in player coordinates.
static inline float BG_RotsModelLift( float size, float minZ ) {
	return size > 0.0f ? minZ * ( 1.0f - size ) : 0.0f;
}

// origin and scale are private copies for one Ghoul2 query. A player can
// have an iModelScale without the modelScale vector used by native NPCs.
static inline void BG_RotsTraceModel( int percent, float minZ, vec3_t origin, vec3_t scale ) {
	const float size = percent > 0 ? percent / 100.0f : 1.0f;
	VectorSet( scale, size, size, size );
	origin[2] += BG_RotsModelLift( size, minZ );
}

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

// Some clips carry additional joint and attachment keys between the usual samples.
// Use the same time scale for manual poses and Ghoul2's timed layer blends.
static inline int BG_RotsRigStep( const rotsRig_t *rig, const rotsRigClip_t *clip )
{
	if ( clip->ticks == clip->count )
	{
		return 1;
	}
	// A retained endpoint can be the second and only other key.
	return clip->count == 2 && clip->ticks > 1 && clip->ticks <= rig->step ? clip->ticks - 1 : rig->step;
}

// For example 0, 2, ..., 40, 41. Only the last interval is short. Old rigs
// without the endpoint still clamp at 40. Never interpolate into the next clip.
static inline float BG_RotsRigFrame( const rotsRig_t *rig, const rotsRigClip_t *clip, float tick )
{
	const int step = BG_RotsRigStep( rig, clip );
	float frame = tick / step;
	if ( step > 1 && clip->ticks > 1 )
	{
		const int last = clip->ticks - 1;
		const int full = last / step;
		const int tail = last % step;

		if ( tail && clip->count - 2 == full && tick > last - tail )
		{
			frame = full + ( tick - ( last - tail ) ) / tail;
		}
	}
	return clip->first + Com_Clamp( 0.0f, clip->count - 1.0f, frame );
}

// Three 60 Hz ticks in one Ghoul2 interval of 50 ms.
static inline float BG_RotsRigSpeed( const rotsRig_t *rig, const rotsRigClip_t *clip, float speed )
{
	return 3.0f * speed / BG_RotsRigStep( rig, clip );
}

#define ROTS_POSE_SPEED 0.0001f // held by hand, zero is invalid for Ghoul2
void BG_RotsFreeRigs( void );
