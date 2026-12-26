/*
===========================================================================
Copyright (C) 2026, NicJK contributors

This file is part of the NicJK source code, and is free software under the
terms of the GNU General Public License version 2.
===========================================================================
*/

// g2_bonemix.h - the pose of a bone between two frames
//
// Ghoul2 mixes the matrices of two frames number by number. A matrix of a .gla turns the bone about the origin of the model,
// so between two frames of a fast move the bones shrink and leave their joints: a saber blade of "Revenge of the Sith" at 30
// frames a second is 7 units off as a rule and 44 at worst. A skeleton whose bones carry G2BONEFLAG_TURNATJOINT is mixed as it
// moved: the joint goes straight from place to place and the bone turns about it (0.01 units off, 0.11 at worst).
// G2BONEFLAG_TURNFROM opts a bone into the same interpolation only for an
// appended set of frames. The destination animation decides how to enter it.
// Stock frames retain their original saber sweeps, including during blends.
// Unmarked bones and native TURNATJOINT rigs retain their previous behavior.

#pragma once

#include <math.h>
#include "rd-common/mdx_format.h"

// the skeleton entry of a bone that is mixed about its joint, else NULL
static inline const mdxaSkel_t *G2_TurnsAtJoint( const mdxaHeader_t *header, int bone, int frame )
{
	const mdxaSkelOffsets_t	*offsets = (const mdxaSkelOffsets_t *)( (const byte *)header + sizeof( mdxaHeader_t ) );
	const mdxaSkel_t		*skel = (const mdxaSkel_t *)( (const byte *)offsets + offsets->offsets[bone] );

	if ( skel->flags & G2BONEFLAG_TURNATJOINT )
		return skel;
	if ( skel->flags & G2BONEFLAG_TURNFROM )
	{
		const int first = (int)( skel->flags >> 16 );
		if ( first > 0 && frame >= first )
			return skel;
	}
	return NULL;
}

static inline void G2_BoneTurn( const mdxaBone_t *bone, float q[4] )
{
	const float	(*m)[4] = bone->matrix;
	const float	trace = m[0][0] + m[1][1] + m[2][2];

	if ( trace > 0.0f )
	{
		const float s = 2.0f * sqrtf( trace + 1.0f );

		q[0] = 0.25f * s;
		q[1] = ( m[2][1] - m[1][2] ) / s;
		q[2] = ( m[0][2] - m[2][0] ) / s;
		q[3] = ( m[1][0] - m[0][1] ) / s;
	}
	else
	{
		const int	i = ( m[1][1] > m[0][0] ) ? ( m[2][2] > m[1][1] ? 2 : 1 ) : ( m[2][2] > m[0][0] ? 2 : 0 );
		const int	j = ( i + 1 ) % 3, k = ( i + 2 ) % 3;
		const float	d = 1.0f + m[i][i] - m[j][j] - m[k][k];
		const float	s = 2.0f * sqrtf( d > 1e-9f ? d : 1e-9f );

		q[0] = ( m[k][j] - m[j][k] ) / s;
		q[1 + i] = 0.25f * s;
		q[1 + j] = ( m[j][i] + m[i][j] ) / s;
		q[1 + k] = ( m[k][i] + m[i][k] ) / s;
	}
}

// from (weight 0) to (weight 1); out may be one of them
static inline void G2_MixAtJoint( mdxaBone_t *out, const mdxaBone_t *from, const mdxaBone_t *to, float weight, const mdxaSkel_t *skel )
{
	const float	joint[3] = { skel->BasePoseMat.matrix[0][3], skel->BasePoseMat.matrix[1][3], skel->BasePoseMat.matrix[2][3] };
	float		a[4], b[4], q[4], place[3], dot, wa = 1.0f - weight, wb = weight, length;
	int			i;

	for ( i = 0; i < 3; i++ )
	{
		const float *f = from->matrix[i], *t = to->matrix[i];

		place[i] = ( 1.0f - weight ) * ( f[0] * joint[0] + f[1] * joint[1] + f[2] * joint[2] + f[3] )
			+ weight * ( t[0] * joint[0] + t[1] * joint[1] + t[2] * joint[2] + t[3] );
	}

	G2_BoneTurn( from, a );
	G2_BoneTurn( to, b );
	dot = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3];
	if ( dot < 0.0f )
	{//the short way round
		dot = -dot;
		wb = -wb;
	}
	if ( dot < 0.999f )
	{//at an even speed
		const float angle = acosf( dot ), s = sinf( angle );

		wa = sinf( ( 1.0f - weight ) * angle ) / s;
		wb = ( wb < 0.0f ? -1.0f : 1.0f ) * sinf( weight * angle ) / s;
	}
	for ( i = 0; i < 4; i++ )
	{
		q[i] = wa * a[i] + wb * b[i];
	}
	length = sqrtf( q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3] );
	for ( i = 0; i < 4; i++ )
	{
		q[i] /= length;
	}

	out->matrix[0][0] = 1.0f - 2.0f * ( q[2] * q[2] + q[3] * q[3] );
	out->matrix[0][1] = 2.0f * ( q[1] * q[2] - q[0] * q[3] );
	out->matrix[0][2] = 2.0f * ( q[1] * q[3] + q[0] * q[2] );
	out->matrix[1][0] = 2.0f * ( q[1] * q[2] + q[0] * q[3] );
	out->matrix[1][1] = 1.0f - 2.0f * ( q[1] * q[1] + q[3] * q[3] );
	out->matrix[1][2] = 2.0f * ( q[2] * q[3] - q[0] * q[1] );
	out->matrix[2][0] = 2.0f * ( q[1] * q[3] - q[0] * q[2] );
	out->matrix[2][1] = 2.0f * ( q[2] * q[3] + q[0] * q[1] );
	out->matrix[2][2] = 1.0f - 2.0f * ( q[1] * q[1] + q[2] * q[2] );
	for ( i = 0; i < 3; i++ )
	{
		float *r = out->matrix[i];

		r[3] = place[i] - ( r[0] * joint[0] + r[1] * joint[1] + r[2] * joint[2] );
	}
}
