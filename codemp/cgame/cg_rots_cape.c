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

// Capes of the "Revenge of the Sith" fighters where no animation moves them. The original has an animation of the cape for
// about half of the moves (cg_rots.c plays it) and lets cloth hang from the shoulders during the others. This is that cloth
// with its rules: it has no momentum, it only sinks, is dragged along and lies on the body. Three strands of it turn the
// bones of the cape. Nothing here has an effect on the fight.

#include "cg_local.h"
#include "game/bg_rots_body.h"
#include "game/bg_rots.h"
#include "ghoul2/G2.h"

#define MAX_CAPES			32			// so many hang at a time, all others keep the pose of the animation
#define CAPE_ROWS			8			// links from the shoulders to the hem
#define CAPE_SINKS			90.0f		// units of the original in a second
#define CAPE_LEG			8.4f		// how far it keeps from the axes of the legs and of the trunk
#define CAPE_TRUNK			10.0f
#define CAPE_SHOULDERS		0.85f		// its width there and at the hem, 1 = where the bones of its sides are
#define CAPE_FLARES			1.2f
#define CAPE_LONGEST_STEP	( 1.0f / 30.0f )
#define CAPE_LOST_MSEC		300			// not drawn for so long: it begins anew
#define CAPE_JUMP			96.0f		// so does one that is suddenly somewhere else

enum { STRAND_MIDDLE, STRAND_LEFT, STRAND_RIGHT, STRANDS };
enum { CAPE_TOP, CAPE_BACK, CAPE_MIDDLE, CAPE_HEM, CAPE_LEFT, CAPE_LEFT_HEM, CAPE_RIGHT, CAPE_RIGHT_HEM, CAPE_BONES };
enum { BODY_CHEST, BODY_PELVIS, BODY_HIP_L, BODY_KNEE_L, BODY_ANKLE_L, BODY_HIP_R, BODY_KNEE_R, BODY_ANKLE_R, BODY_BONES };

static const char	*bodyBones[BODY_BONES] = { "spine3_g", "root_pelvis_g", "hip_L_g", "knee_L_g", "ankle_L_g", "hip_R_g", "knee_R_g", "ankle_R_g" };

static const struct {					// parents first
	const char	*name;
	int			parent;
	int			strand, row;			// it turns to this place of the cloth; below 0: nothing hangs on it, or the hem
} capeBones[CAPE_BONES] = {
	{ "ec_cape_01_g",	-1,				STRAND_MIDDLE,	1 },
	{ "ec_cape_02_g",	CAPE_TOP,		STRAND_MIDDLE,	2 },
	{ "ec_cape_03_g",	CAPE_BACK,		STRAND_MIDDLE,	3 },
	{ "ec_cape_04_g",	CAPE_MIDDLE,	-1,				0 },
	{ "ec_cape_03_L_g",	CAPE_BACK,		STRAND_LEFT,	3 },
	{ "ec_cape_04_L_g",	CAPE_LEFT,		-1,				0 },
	{ "ec_cape_03_R_g",	CAPE_BACK,		STRAND_RIGHT,	3 },
	{ "ec_cape_04_R_g",	CAPE_RIGHT,		-1,				0 }
};

static const int	strandBones[STRANDS][4] = {		// the sides hang from the shoulders, beside the first two
	{ CAPE_TOP, CAPE_BACK, CAPE_MIDDLE, CAPE_HEM },
	{ CAPE_TOP, CAPE_BACK, CAPE_LEFT, CAPE_LEFT_HEM },
	{ CAPE_TOP, CAPE_BACK, CAPE_RIGHT, CAPE_RIGHT_HEM }
};

typedef struct cape_s {
	int		entity;
	void	*ghoul2;
	const rotsBody_t	*body;
	int		time;						// of the last picture
	int		twin;						// serial of the body that is asked, and its bolts
	int		cape[CAPE_BONES], trunk[BODY_BONES];

	float	weight;						// 1 = only the cloth, 0 = only the animation
	float	fades;						// seconds in which most of the weight goes, 0 = it stays
	qboolean	hangs;					// the strands below are filled
	vec3_t	strands[STRANDS][CAPE_ROWS + 1];	// the first place is on the body
	vec3_t	tops[STRANDS];				// there
	float	links[STRANDS];				// length of one
	float	at[STRANDS][4];				// where the bones lie on their strand, in links
	float	wide[STRANDS][CAPE_ROWS + 1];	// from the middle
	vec3_t	origin;
} cape_t;

static cape_t	capes[MAX_CAPES];
static void		*turned[MAX_GENTITIES];		// the body whose cape is turned, NULL = none

// wanted: a new one, if there is none. NULL: none, or too many.
static cape_t *Cape_Of( const centity_t *cent, const rotsBody_t *body, qboolean wanted )
{
	const int	entity = cent->currentState.number;
	cape_t		*oldest = &capes[0];
	qboolean	old = qfalse;
	int			i;

	for ( i = 0; i < MAX_CAPES; i++ )
	{
		if ( capes[i].ghoul2 && capes[i].entity == entity )
		{
			if ( capes[i].ghoul2 == cent->ghoul2 && capes[i].body == body )
			{
				return &capes[i];
			}
			oldest = &capes[i];
			old = qtrue;
			break;
		}
		if ( capes[i].time < oldest->time )
		{
			oldest = &capes[i];
		}
	}
	if ( !wanted || ( !old && oldest->ghoul2 && oldest->time <= cg.time && cg.time - oldest->time < CAPE_LOST_MSEC ) )
	{
		return NULL;
	}
	memset( oldest, 0, sizeof( *oldest ) );
	oldest->entity = entity;
	oldest->ghoul2 = cent->ghoul2;
	oldest->body = body;
	return oldest;
}

// Ghoul2 turns a bone around its own axes, after its animation.
static void Bone_Turn( void *ghoul2, const char *bone, const vec3_t angles )
{
	trap->G2API_SetBoneAngles( ghoul2, 0, bone, angles, BONE_ANGLES_POSTMULT, POSITIVE_Z, NEGATIVE_Y, NEGATIVE_X, cgs.gameModels, 0, cg.time );
}

static void Bones_Free( const centity_t *cent )
{
	int	i;

	if ( turned[cent->currentState.number] != cent->ghoul2 )
	{
		return;
	}
	turned[cent->currentState.number] = NULL;
	for ( i = 0; i < CAPE_BONES; i++ )
	{
		if ( capeBones[i].strand >= 0 )
		{
			Bone_Turn( cent->ghoul2, capeBones[i].name, vec3_origin );
		}
	}
}

// The body that is asked for its bones. On this one the cape is as the animation has it.
static void *Twin_Get( cape_t *cape, const centity_t *cent )
{
	int		serial, i;
	void	*twin = CG_RotsTwin( cent, &serial );

	if ( twin && cape->twin != serial )
	{
		cape->twin = serial;
		for ( i = 0; i < CAPE_BONES; i++ )
		{
			cape->cape[i] = trap->G2API_AddBolt( twin, 0, capeBones[i].name );
			if ( capeBones[i].strand >= 0 )
			{
				Bone_Turn( twin, capeBones[i].name, vec3_origin );
			}
		}
		for ( i = 0; i < BODY_BONES; i++ )
		{
			cape->trunk[i] = trap->G2API_AddBolt( twin, 0, bodyBones[i] );
		}
	}
	return twin;
}

// axis: the three axes of the bone as columns. Ghoul2 hands out its x for y and y for -x.
static qboolean Bone_Get( void *ghoul2, const centity_t *cent, int bolt, vec3_t place, matrix3_t axis )
{
	const vec3_t	angles = { 0.0f, cent->lerpAngles[YAW], 0.0f };
	mdxaBone_t		matrix;
	int				i;

	if ( bolt < 0 || !trap->G2API_GetBoltMatrix( ghoul2, 0, bolt, &matrix, angles, cent->lerpOrigin, cg.time, cgs.gameModels, (float *)cent->modelScale ) )
	{
		return qfalse;
	}
	for ( i = 0; i < 3; i++ )
	{
		place[i] = matrix.matrix[i][3];
		if ( axis )
		{
			axis[i][0] = matrix.matrix[i][1];
			axis[i][1] = -matrix.matrix[i][0];
			axis[i][2] = matrix.matrix[i][2];
		}
	}
	return qtrue;
}

static float Way( const vec3_t from, const vec3_t to, vec3_t direction )
{
	VectorSubtract( to, from, direction );
	return VectorNormalize( direction );
}

// How long the cape is, how wide, and where it is fastened, from the bones as the animation has them.
static void Cape_Measure( cape_t *cape, vec3_t *bones )
{
	const float	first = Distance( bones[CAPE_TOP], bones[CAPE_BACK] );
	vec3_t		down, side;
	const float	second = Way( bones[CAPE_BACK], bones[CAPE_MIDDLE], down );
	int			strand, row;

	for ( strand = 0; strand < STRANDS; strand++ )
	{
		const int	*chain = strandBones[strand];
		float		until = first + second;			// to the third bone

		VectorClear( side );
		if ( strand != STRAND_MIDDLE )
		{
			float	along;

			VectorSubtract( bones[chain[2]], bones[CAPE_BACK], side );
			along = Com_Clamp( 0.0f, second, DotProduct( side, down ) );
			VectorMA( side, -along, down, side );
			until = first + along;
		}
		VectorMA( bones[CAPE_TOP], CAPE_SHOULDERS, side, cape->tops[strand] );
		cape->links[strand] = Q_max( ( until + Distance( bones[chain[2]], bones[chain[3]] ) ) / CAPE_ROWS, 0.01f );
		cape->at[strand][0] = 0.0f;
		cape->at[strand][1] = first / cape->links[strand];
		cape->at[strand][2] = until / cape->links[strand];
		cape->at[strand][3] = CAPE_ROWS;
		for ( row = 0; row <= CAPE_ROWS; row++ )
		{
			cape->wide[strand][row] = VectorLength( side ) * ( CAPE_SHOULDERS + ( CAPE_FLARES - CAPE_SHOULDERS ) * row / CAPE_ROWS );
		}
	}
}

typedef vec3_t	strand_t[CAPE_ROWS + 1];

// Where the cloth lies in the pose of the animation: every strand along its bones.
static void Cape_Posed( cape_t *cape, vec3_t *bones, strand_t *strands )
{
	int	strand, row, i;

	for ( strand = 0; strand < STRANDS; strand++ )
	{
		const int	*chain = strandBones[strand];
		const float	*at = cape->at[strand];
		vec3_t		places[4], way;

		for ( i = 0; i < 4; i++ )
		{	// a side has no bone at the second place
			VectorCopy( bones[chain[i]], places[i] );
		}
		VectorCopy( cape->tops[strand], places[0] );
		if ( strand != STRAND_MIDDLE && at[2] > 0.0f )
		{
			VectorSubtract( places[2], places[0], way );
			VectorMA( places[0], at[1] / at[2], way, places[1] );
		}
		for ( row = 0, i = 1; row <= CAPE_ROWS; row++ )
		{
			while ( i < 3 && row > at[i] )
			{
				i++;
			}
			VectorSubtract( places[i], places[i - 1], way );
			VectorMA( places[i - 1], ( row - at[i - 1] ) / Q_max( at[i] - at[i - 1], 0.001f ), way, strands[strand][row] );
		}
	}
}

// While an animation takes over, it draws the cloth to itself, more with each picture.
static void Cape_Draw( cape_t *cape, vec3_t *bones, float seconds )
{
	const float	part = 1.0f - powf( cape->weight, seconds * ROTS_TICKS );
	strand_t	posed[STRANDS];
	vec3_t		way;
	int			strand, row;

	Cape_Posed( cape, bones, posed );
	for ( strand = 0; strand < STRANDS; strand++ )
	{
		for ( row = 1; row <= CAPE_ROWS; row++ )
		{
			VectorSubtract( posed[strand][row], cape->strands[strand][row], way );
			VectorMA( cape->strands[strand][row], part, way, cape->strands[strand][row] );
		}
	}
}

static void Cloth_Get( cape_t *cape, int strand, int bone, vec3_t place )
{
	const float	at = Q_min( cape->at[strand][bone], CAPE_ROWS - 0.001f );
	vec3_t		*row = &cape->strands[strand][(int)at];

	VectorSubtract( row[1], row[0], place );
	VectorMA( row[0], at - (int)at, place, place );
}

// Out of the capsule between two joints. What is inside while the body goes backwards is taken along first.
static void Row_Keep( vec3_t place, const vec3_t from, const vec3_t to, float radius, const vec3_t moved )
{
	vec3_t	axis, away, nearest;
	float	length, along, distance;
	int		tries;

	VectorSubtract( to, from, axis );
	length = Q_max( DotProduct( axis, axis ), 0.0001f );
	for ( tries = 0; tries < 2; tries++ )
	{
		VectorSubtract( place, from, away );
		along = Com_Clamp( 0.0f, 1.0f, DotProduct( away, axis ) / length );
		VectorMA( from, along, axis, nearest );
		distance = Way( nearest, place, away );
		if ( distance >= radius )
		{
			return;
		}
		if ( !tries )
		{
			VectorAdd( place, moved, place );
		}
	}
	if ( distance > 0.001f )
	{
		VectorMA( nearest, radius, away, place );
	}
}

// One picture later: down, along, and away from the body, in the order of the original.
static void Cape_Move( cape_t *cape, const centity_t *cent, vec3_t *body, float seconds )
{
	const float	scale = ROTS_UNIT * ( cent->modelScale[0] > 0.0f ? cent->modelScale[0] : 1.0f );
	const float	sinks = CAPE_SINKS * scale * Q_min( seconds, CAPE_LONGEST_STEP );
	vec3_t		moved, forward, way;
	int			strand, row;

	VectorSubtract( cent->lerpOrigin, cape->origin, moved );
	AngleVectors( cent->lerpAngles, forward, NULL, NULL );
	if ( DotProduct( moved, forward ) >= 0.0f )
	{
		VectorClear( moved );
	}
	for ( strand = 0; strand < STRANDS; strand++ )
	{
		vec3_t	*places = cape->strands[strand];

		for ( row = 1; row <= CAPE_ROWS; row++ )
		{
			places[row][2] -= sinks;
			if ( Way( places[row - 1], places[row], way ) < 0.001f )
			{
				VectorSet( way, 0.0f, 0.0f, -1.0f );
			}
			VectorMA( places[row - 1], cape->links[strand], way, places[row] );
		}
	}
	for ( strand = STRAND_LEFT; strand < STRANDS; strand++ )
	{
		for ( row = 1; row <= CAPE_ROWS; row++ )
		{
			const float	*middle = cape->strands[STRAND_MIDDLE][row];

			if ( Way( middle, cape->strands[strand][row], way ) > 0.001f )
			{
				VectorMA( middle, cape->wide[strand][row], way, cape->strands[strand][row] );
			}
		}
	}
	for ( strand = 0; strand < STRANDS; strand++ )
	{
		for ( row = 1; row <= CAPE_ROWS; row++ )
		{
			float	*place = cape->strands[strand][row];

			Row_Keep( place, body[BODY_HIP_L], body[BODY_KNEE_L], CAPE_LEG * scale, moved );
			Row_Keep( place, body[BODY_HIP_R], body[BODY_KNEE_R], CAPE_LEG * scale, moved );
			Row_Keep( place, body[BODY_ANKLE_L], body[BODY_KNEE_L], CAPE_LEG * scale, moved );
			Row_Keep( place, body[BODY_ANKLE_R], body[BODY_KNEE_R], CAPE_LEG * scale, moved );
			Row_Keep( place, body[BODY_PELVIS], body[BODY_CHEST], CAPE_TRUNK * scale, moved );
		}
	}
}

// The turn that brings one direction to another.
static void Turn_Between( const vec3_t from, const vec3_t to, matrix3_t out )
{
	const float	c = Com_Clamp( -1.0f, 1.0f, DotProduct( from, to ) );
	vec3_t		axis;
	float		s;
	int			i, k;

	CrossProduct( from, to, axis );
	s = VectorNormalize( axis );
	if ( s < 0.0001f )
	{
		AxisClear( out );
		return;
	}
	for ( i = 0; i < 3; i++ )
	{
		for ( k = 0; k < 3; k++ )
		{
			out[i][k] = axis[i] * axis[k] * ( 1.0f - c ) + ( i == k ? c : 0.0f );
		}
	}
	out[0][1] -= axis[2] * s;	out[1][0] += axis[2] * s;
	out[0][2] += axis[1] * s;	out[2][0] -= axis[1] * s;
	out[1][2] -= axis[0] * s;	out[2][1] += axis[0] * s;
}

// What AnglesToAxis makes these columns of.
static void Columns_ToAngles( matrix3_t m, vec3_t angles )
{
	angles[PITCH] = RAD2DEG( -asinf( Com_Clamp( -1.0f, 1.0f, m[2][0] ) ) );
	angles[YAW] = RAD2DEG( atan2f( m[1][0], m[0][0] ) );
	angles[ROLL] = RAD2DEG( atan2f( m[2][1], m[2][2] ) );
}

static void Vector_Turn( matrix3_t turn, vec3_t vector )
{
	vec3_t	old;

	VectorCopy( vector, old );
	vector[0] = DotProduct( turn[0], old );
	vector[1] = DotProduct( turn[1], old );
	vector[2] = DotProduct( turn[2], old );
}

// Seen by the bone: the turn between two places of its axes.
static void Turn_Local( matrix3_t before, matrix3_t after, matrix3_t out )
{
	int	i, k;

	for ( i = 0; i < 3; i++ )
	{
		for ( k = 0; k < 3; k++ )
		{
			out[i][k] = before[0][i] * after[0][k] + before[1][i] * after[1][k] + before[2][i] * after[2][k];
		}
	}
}

// A turn around the bone's own length. It brings the bones of the sides near the sides of the cloth.
static void Turn_Sides( cape_t *cape, vec3_t *bones, matrix3_t turned, const vec3_t along, matrix3_t out )
{
	vec3_t	has, wanted, left;

	Cloth_Get( cape, STRAND_LEFT, 2, left );
	Cloth_Get( cape, STRAND_RIGHT, 2, wanted );
	VectorSubtract( wanted, left, wanted );
	VectorSubtract( bones[CAPE_RIGHT], bones[CAPE_LEFT], has );
	Vector_Turn( turned, has );
	VectorMA( wanted, -DotProduct( wanted, along ), along, wanted );
	VectorMA( has, -DotProduct( has, along ), along, has );
	if ( VectorNormalize( wanted ) < 0.001f || VectorNormalize( has ) < 0.001f )
	{
		AxisClear( out );
		return;
	}
	Turn_Between( has, wanted, out );
}

// Every bone looks to the place where the cloth has its end. bones, axes: as the animation alone has them.
static void Bones_Follow( cape_t *cape, const centity_t *cent, vec3_t *bones, matrix3_t *axes )
{
	matrix3_t	turns[CAPE_BONES], turn, local, before, after;
	vec3_t		places[CAPE_BONES], way, wanted, target, angles;
	int			i, child;

	turned[cent->currentState.number] = cent->ghoul2;
	for ( i = 0; i < CAPE_BONES; i++ )
	{
		const int	parent = capeBones[i].parent;

		if ( parent < 0 )
		{
			VectorCopy( bones[i], places[i] );
			AxisClear( turns[i] );
		}
		else
		{
			VectorSubtract( bones[i], bones[parent], way );
			Vector_Turn( turns[parent], way );
			VectorAdd( places[parent], way, places[i] );
			AxisCopy( turns[parent], turns[i] );
		}
		if ( capeBones[i].strand < 0 )
		{
			continue;
		}
		child = strandBones[capeBones[i].strand][capeBones[i].row];
		Cloth_Get( cape, capeBones[i].strand, capeBones[i].row, target );
		VectorSubtract( bones[child], bones[i], way );
		Vector_Turn( turns[i], way );
		if ( VectorNormalize( way ) < 0.001f || Way( places[i], target, wanted ) < 0.001f )
		{
			Bone_Turn( cent->ghoul2, capeBones[i].name, vec3_origin );
			continue;
		}
		Turn_Between( way, wanted, turn );
		if ( i == CAPE_BACK )
		{
			Vector_Turn( turn, way );
			MatrixMultiply( turn, turns[i], after );
			Turn_Sides( cape, bones, after, way, local );
			MatrixMultiply( local, turn, after );
			AxisCopy( after, turn );
		}
		MatrixMultiply( turns[i], axes[i], before );
		MatrixMultiply( turn, before, after );
		Turn_Local( before, after, local );
		Columns_ToAngles( local, angles );
		Bone_Turn( cent->ghoul2, capeBones[i].name, angles );
		MatrixMultiply( turn, turns[i], after );
		AxisCopy( after, turns[i] );
	}
}

/*
==================
CG_RotsCape

After the animations of this picture are set. played: an animation moves the cape. fresh: a move begins, and blend seconds
long its animation blends in. idle: in this one the cloth comes to rest slowly.
==================
*/
void CG_RotsCape( centity_t *cent, const rotsBody_t *body, qboolean played, qboolean fresh, float blend, qboolean idle )
{
	cape_t		*cape = Cape_Of( cent, body, (qboolean)( !played || ( idle && fresh ) ) );
	vec3_t		bones[CAPE_BONES], trunk[BODY_BONES];
	matrix3_t	axes[CAPE_BONES];
	int			i, msec;

	if ( !cape )
	{
		Bones_Free( cent );
		return;
	}
	if ( cg.time == cape->time )
	{
		return;
	}
	msec = cg.time - cape->time;
	cape->time = cg.time;
	if ( msec < 0 || msec > CAPE_LOST_MSEC || Distance( cent->lerpOrigin, cape->origin ) > CAPE_JUMP )
	{
		cape->hangs = qfalse;
		msec = 0;
	}
	if ( !played )
	{
		cape->weight = 1.0f;
		cape->fades = 0.0f;
	}
	else if ( fresh )
	{
		cape->weight = idle ? 1.0f : cape->weight;
		cape->fades = idle ? 4.0f : blend;
	}
	if ( played && cape->weight > 0.0f )
	{
		cape->weight -= cape->fades > 0.0f ? cape->weight * Q_min( msec * 0.001f / cape->fades, 1.0f ) : cape->weight;
		if ( cape->weight < 0.01f )
		{
			cape->weight = 0.0f;
			cape->hangs = qfalse;
			Bones_Free( cent );
		}
	}
	if ( cape->weight > 0.0f )
	{
		void	*twin = Twin_Get( cape, cent );

		for ( i = 0; twin && i < CAPE_BONES && Bone_Get( twin, cent, cape->cape[i], bones[i], axes[i] ); i++ )
		{
		}
		if ( i < CAPE_BONES )
		{
			Bones_Free( cent );
		}
		else
		{
			Cape_Measure( cape, bones );
			if ( !cape->hangs )
			{	// the cloth begins where the animation has it
				Cape_Posed( cape, bones, cape->strands );
				VectorCopy( cent->lerpOrigin, cape->origin );
				cape->hangs = qtrue;
			}
			for ( i = 0; i < BODY_BONES && Bone_Get( twin, cent, cape->trunk[i], trunk[i], NULL ); i++ )
			{
			}
			for ( ; i < BODY_BONES; i++ )
			{
				VectorCopy( bones[CAPE_TOP], trunk[i] );
			}
			for ( i = 0; i < STRANDS; i++ )
			{
				VectorCopy( cape->tops[i], cape->strands[i][0] );
			}
			Cape_Move( cape, cent, trunk, msec * 0.001f );
			if ( cape->weight < 1.0f )
			{
				Cape_Draw( cape, bones, msec * 0.001f );
			}
			Bones_Follow( cape, cent, bones, axes );
		}
	}
	VectorCopy( cent->lerpOrigin, cape->origin );
}

// A new map. The bodies of the players stay, and with them what is turned.
void CG_RotsForgetCapes( void )
{
	memset( capes, 0, sizeof( capes ) );
}
