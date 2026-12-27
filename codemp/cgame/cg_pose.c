/*
===========================================================================
NicJK animation system - pose layers (client only)

On top of what a model's animation plays, each frame:
  - look-at: the head (and the body, a little) turns to what the model looks at - with the model's own look layers
    when it has them (SWTOR's ad_head_yaw / ad_head_pitch / ad_body_yaw / ad_body_pitch: a few frames from one side
    to the other, sampled by the angle), else by turning its head / neck bones by hand;
  - additive layers: flinches when it is hurt (ad_dg_north / south / east / west, ad_dg_crit_*), one at a
    time; moving, its upper body turned back to what it looks at while its legs go the way it moves
    (ad_mv_*_forward_yaw / ad_mv_*_back_yaw - SWTOR's locomotion network, humanoid_loco, does that);
  - physics bones: tails, tongues, ears, and cloth (robes, capes) swing on damped springs - they trail behind when
    the body moves and swing back.

Every one of them is a rotation of a bone in its own frame (G2API_SetBoneAngles, BONE_ANGLES_POSTMULT: the bone's
frame W becomes W R, its children go with it), worked out from where the bones are now (G2API_GetBoltMatrix on the
bone). Last frame's rotations are still on the bones when they are read: they are taken off again (W = W' R^-1,
through the nearest bone above that has one) to get what the animation alone plays.

Data: pose.cfg beside the model's animation.cfg (the exporters write it):
  look <bone> <share>                          bones the head turns with by hand (shares add up to 1 or less)
  looklimit <yaw> <pitch>                      how far, in degrees
  add <name> <frames> <fps> <bones>            an additive animation, then for each of its bones a line:
    <bone> x y z w x y z w ...                 its change each frame (a rotation in the bone's own frame)
  layer <what> <add name> <first> <last>       what an additive does: head_yaw head_pitch body_yaw body_pitch
                                               cb_body_yaw cb_body_pitch walk_yaw run_yaw walk_back_yaw run_back_yaw
                                               (moving: the upper body turned back to what it looks at, as SWTOR's
                                               locomotion network does; sampled by an angle:
                                               <first> / <last> the angle at its first / last frame, degrees -
                                               yaw + to the left, pitch + down), flinch_north/south/east/west,
                                               crit_north/south/east/west (played once)
  phys <bone> <x> <y> <z> <w> <damping> <gravity> <max>
                                               a swinging bone: x y z the point that swings (in the bone's frame:
                                               its child, the cloth's hem), w how fast it springs back (rad/s),
                                               damping (0..1, of critical), gravity (units/s^2), max swing (degrees)
  SWTOR cloth (robes, capes, loincloths, hoods - from the .clo beside their model; P_Cloth):
  cloth <gravity> <damping> <iterations>       its world: units/s^2, speed kept each 60th of a second, solver passes
  clothp <bone> <parent bone|-> <follow> <mask> a particle (its cloth bone; "-": a top one, held where the animation
                                               has it); follow: how much it keeps to its animated place each 60th;
                                               mask: the colliders it meets (bit i = the i-th clothc). Parents first
  clothl <bone> <bone> <rest> <max>            a link: apart at rest, the most they may be (units)
  clothc <bone> sphere|capsule <radius> <length> <x y z> <ax ay az>
                                               the body: a sphere or capsule on a bone, its middle and axis in the
                                               bone's own frame at rest (units)
  Each cloth bone turns so that the particles hanging from it are where the cloth has them (bit 64 of cg_poseLayers,
  with the physics bones); cg_poseDebug 5 reads it out.
No pose.cfg: the head and neck bones (by name) turn by hand.
===========================================================================
*/
#include "cg_local.h"
#include "cg_swtorcast.h"
#include "ghoul2/G2.h"

extern int bgNumAllAnims;

#define POSE_MAX_SKELS		48
#define POSE_MAX_BONES		256				// (as the renderer's skinning block: no bone limit below it - the owner)
#define POSE_MAX_ADDS		40
#define POSE_ADD_BONES		64
#define POSE_MAX_LAYERS		40
#define POSE_MAX_LOOK		8
#define POSE_MAX_PHYS		48
#define POSE_MAX_MANAGED	160
#define POSE_MAX_CLOTH		128				// SWTOR cloth: its particles (cloth bones), links, the body's colliders
#define POSE_MAX_CLINKS		384
#define POSE_MAX_CCOLS		32
#define POSE_MAX_AIM		16				// an aim layer's frames (their angles)
#define POSE_Q_POOL			( 1 << 20 )			// floats, every additive's frames
#define POSE_FILE_MAX		( 1 << 21 )

typedef enum
{
	PL_HEAD_YAW, PL_HEAD_PITCH, PL_BODY_YAW, PL_BODY_PITCH, PL_CB_BODY_YAW, PL_CB_BODY_PITCH, PL_WALK_YAW, PL_RUN_YAW,
	PL_WALK_BACK_YAW, PL_RUN_BACK_YAW,
	PL_FLINCH_N, PL_FLINCH_S, PL_FLINCH_E, PL_FLINCH_W, PL_CRIT_N, PL_CRIT_S, PL_CRIT_E, PL_CRIT_W,
	PL_NUM
} poseLayerKind_t;

static const char *poseLayerNames[PL_NUM] = {
	"head_yaw", "head_pitch", "body_yaw", "body_pitch", "cb_body_yaw", "cb_body_pitch", "walk_yaw", "run_yaw",
	"walk_back_yaw", "run_back_yaw",
	"flinch_north", "flinch_south", "flinch_east", "flinch_west", "crit_north", "crit_south", "crit_east", "crit_west"
};

typedef struct
{
	char	name[MAX_QPATH];
	int		numFrames;
	float	fps;
	int		numBones;
	int		bone[POSE_ADD_BONES];		// skeleton index
	float	*q;							// [frame][bone][4]
} poseAdd_t;

typedef struct
{
	int		add;						// -1: none
	float	first, last;				// angle at its first / last frame
	float	angles[POSE_MAX_AIM];		// (or at each frame)
	int		numAngles;
} poseLayer_t;

typedef struct
{
	int		bone;
	int		child;						// the bone its tip is (skeleton index), -1: none - a cloth hem, the last of a tail
	qboolean modelTip;					// tip: an offset in the model's own space at rest (else in the bone's own frame)
	qboolean cloth;						// a cloth hem (hangs as the body is turned)
	vec3_t	tip;
	float	w, damping, gravity, maxAngle;
} posePhys_t;

/* SWTOR cloth (the .clo next to a robe's or cape's model, written into pose.cfg by the Studio): particles - each a
   cloth bone - hang from the one above (the top ones held where the animation has them), links keep them their lengths
   apart (up to the most they stretch), and the body's spheres and capsules keep them out of it */
typedef struct
{
	int			bone;					// its cloth bone (skeleton index)
	int			parent;					// the particle it hangs from, -1: a top one - held where the animation has it
	float		follow;					// how much it keeps to where the animation has it, each 60th of a second
	unsigned	mask;					// the colliders it meets: bit i, collider i
} poseClothP_t;

typedef struct
{
	int			a, b;					// particles
	float		rest, max;				// apart at rest, and the most they may be
} poseClothL_t;

typedef struct
{
	int			bone;
	qboolean	capsule;
	float		radius, length;
	vec3_t		off, axis;				// its middle and (a capsule) its axis, in the bone's own frame
} poseClothC_t;

typedef struct
{
	char		key[MAX_QPATH];			// its GLA
	qboolean	ok;
	qboolean	addModel;				// its additives' turns are in the model's own space (pose.cfg addspace model)
	int			numBones;
	char		boneName[POSE_MAX_BONES][MAX_QPATH];
	int			parent[POSE_MAX_BONES];
	int			depth[POSE_MAX_BONES];
	int			numAdds;
	poseAdd_t	adds[POSE_MAX_ADDS];
	poseLayer_t	layers[PL_NUM];
	int			numLook;
	int			lookBone[POSE_MAX_LOOK];
	float		lookShare[POSE_MAX_LOOK];
	float		lookYaw, lookPitch;
	int			numPhys;
	posePhys_t	phys[POSE_MAX_PHYS];
	int			numManaged;				// every bone it may turn, parents first
	int			managed[POSE_MAX_MANAGED];
	int			above[POSE_MAX_MANAGED];	// the nearest managed bone above it (index into managed), or -1
	int			physOf[POSE_MAX_MANAGED];	// its phys entry, or -1
	int			physChildM[POSE_MAX_PHYS];	// a phys entry's child among the managed bones, or -1
	int			numCloth, numClothL, numClothC, clothIters;
	poseClothP_t cloth[POSE_MAX_CLOTH];
	poseClothL_t clothL[POSE_MAX_CLINKS];
	poseClothC_t clothC[POSE_MAX_CCOLS];
	float		clothGravity, clothDamping;		// (units a second squared; what is left of its speed each 60th)
	int			clothM[POSE_MAX_CLOTH];		// a particle's bone among the managed ones, or -1
	int			clothColM[POSE_MAX_CCOLS];	// a collider's bone among the managed ones, or -1
	int			clothOfM[POSE_MAX_MANAGED];	// a managed bone's particle, or -1
	float		basePose[POSE_MAX_BONES][3][4];	// each bone at rest (the GLA's BasePoseMat, the model's own space)
	int			clothAnchorM[POSE_MAX_CLOTH];	// the body bone above a particle (managed index), or -1
	vec3_t		clothOff[POSE_MAX_CLOTH];		// where a particle hangs from that body bone, in its GLA frame at rest
	float		clothRel[POSE_MAX_CLOTH][3][3];	// how it is turned from it, at rest
	int			castArm[2], castBlend[2], castHand[2];	// a force power's arms (left, right): the upper arm, its shoulder's
	int			castChest;							// blend bone (-1: none), its hand; the chest they hang from
	float		castLen[2];							// (each arm's length at rest, shoulder to hand)
	int			castArmM[2], castHandM[2], castChestM;	// (the same among the managed bones)
	int			torsoBone, torsoM;					// the bone its upper body's animation starts on (skeleton, managed)
	int			spineBone[4], spineM[4];			// its spine above that: what takes the upper body's turn, each its share
	float		spineShare[4];
	int			hipsFirst, hipsNum;					// hips.dat: which way its hips face in each GLA frame (tenths of a
													// degree, + to its left) - poseHips[hipsFirst ..], or none
	int			shoulderM[2];						// its shoulders among the managed bones (left, right), or -1
	int			gunBone, gunM;						// SWTOR's RightWeapon (a gun hangs on it): skeleton, managed, or -1
	int			ikBone[3], ikM[3];					// its left upper arm, forearm, hand (its other hand on a gun): skeleton, managed
} poseSkel_t;

typedef struct
{
	void		*ghoul2;				// the instance it was set up for
	int			skel;					// +1
	int			bolt[POSE_MAX_MANAGED];
	float		R[POSE_MAX_MANAGED][3][3];	// what is on each bone now
	qboolean	applied;
	float		yaw, pitch;				// where it looks now (relative to its body)
	float		lastRootYaw, yawRate;
	float		moveW;					// 0 standing .. 1 moving, eased (its body's share of a turn goes over smoothly)
	qboolean	moving;					// (with a margin: a stop-and-go doesn't flip it every frame)
	int			lastTime;
	int			flinch;					// layer playing once, or -1
	int			flinchStart;
	vec3_t		x[POSE_MAX_PHYS], v[POSE_MAX_PHYS];
	qboolean	physSet[POSE_MAX_PHYS];
	vec3_t		cx[POSE_MAX_CLOTH], cv[POSE_MAX_CLOTH];	// SWTOR cloth: where its particles are, how fast they go
	vec3_t		ct[POSE_MAX_CLOTH];		// (tests: where the animation had them last frame)
	float		clothAcc;				// time not yet stepped (the cloth moves in fixed steps)
	float		ctSpeed;				// (tests: how fast those moved, on average)
	qboolean	clothSet;
	float		castW;					// a force power being cast: its reaching arm turned to the crosshair (eased in, out)
	float		castYaw[2], castPitch[2], castSide[2];	// (what went on each upper arm last - its shoulder's blend bone half)
	int			castArms;				// which: 1 its left (the off hand, as the game casts), 2 its right, 3 both
	float		torsoFix;				// its upper body turned back to its own animation's hips (degrees, eased)
	float		actionTwist;			// its upper body turned to its aim for an action of its own (an attack, a cast:
										// they go where it aims - its legs may run another way), eased
	float		chestYaw;				// which way its chest faces, from its front (+ to its left): its body bends
										// up and down about its chest's side
	float		gunW, gunYaw, gunPitch;	// a gun held: its upper body turned so its barrel points where it aims
	float		gunAccYaw, gunAccPitch;	// (that turn, found by feedback: its barrel as drawn, a step of the rest each frame)
	float		ikW;					// its other hand on the gun: how far (eased)
	vec3_t		ikPalm, ikLast;			// (where its hand closes, in its hand bone's frame; the last grip point)
	int			lhandBolt;				// (its *l_hand tag)
} poseEnt_t;

static poseSkel_t	poseSkels[POSE_MAX_SKELS];
static int			poseNumSkels;
static float		poseQPool[POSE_Q_POOL];
static int			poseQUsed;
static poseEnt_t	poseEnts[MAX_GENTITIES];
#define POSE_HIPS_POOL	( 1 << 20 )
static short		poseHips[POSE_HIPS_POOL];	// hips.dat tables, every skeleton's
static int			poseHipsUsed;
static char			poseText[POSE_FILE_MAX];

/* ---- small rotation helpers (3x3, column vectors: R[row][col]) ---- */

static void P_Ident( float R[3][3] )
{
	memset( R, 0, sizeof( float ) * 9 );
	R[0][0] = R[1][1] = R[2][2] = 1.0f;
}

static void P_Mul( float out[3][3], float A[3][3], float B[3][3] )
{
	float	T[3][3];
	int		i, j;

	for ( i = 0; i < 3; i++ )
	{
		for ( j = 0; j < 3; j++ )
		{
			T[i][j] = A[i][0] * B[0][j] + A[i][1] * B[1][j] + A[i][2] * B[2][j];
		}
	}
	memcpy( out, T, sizeof( T ) );
}

static void P_Transpose( float out[3][3], float A[3][3] )
{
	float	T[3][3];
	int		i, j;

	for ( i = 0; i < 3; i++ )
	{
		for ( j = 0; j < 3; j++ )
		{
			T[i][j] = A[j][i];
		}
	}
	memcpy( out, T, sizeof( T ) );
}

static void P_Apply( vec3_t out, float R[3][3], const vec3_t v )
{
	vec3_t	t;

	t[0] = R[0][0] * v[0] + R[0][1] * v[1] + R[0][2] * v[2];
	t[1] = R[1][0] * v[0] + R[1][1] * v[1] + R[1][2] * v[2];
	t[2] = R[2][0] * v[0] + R[2][1] * v[1] + R[2][2] * v[2];
	VectorCopy( t, out );
}

static void P_FromQuat( float R[3][3], const float *q )
{
	float	x = q[0], y = q[1], z = q[2], w = q[3];

	R[0][0] = 1 - 2 * ( y * y + z * z );	R[0][1] = 2 * ( x * y - z * w );		R[0][2] = 2 * ( x * z + y * w );
	R[1][0] = 2 * ( x * y + z * w );		R[1][1] = 1 - 2 * ( x * x + z * z );	R[1][2] = 2 * ( y * z - x * w );
	R[2][0] = 2 * ( x * z - y * w );		R[2][1] = 2 * ( y * z + x * w );		R[2][2] = 1 - 2 * ( x * x + y * y );
}

/* which way its hips face in a GLA frame (degrees, + to its left; hips.dat), between two frames as it plays */
static float P_HipYaw( poseSkel_t *s, float frame )
{
	int		f0 = (int)frame, f1;
	float	t, a, b;

	if ( f0 < 0 ) f0 = 0;
	if ( f0 > s->hipsNum - 1 ) f0 = s->hipsNum - 1;
	f1 = f0 + 1 < s->hipsNum ? f0 + 1 : f0;
	t = frame - (int)frame;
	a = poseHips[s->hipsFirst + f0] * 0.1f;
	b = poseHips[s->hipsFirst + f1] * 0.1f;
	return a + AngleNormalize180( b - a ) * ( t < 0 ? 0 : t > 1 ? 1 : t );
}

/* 0 .. 1, eased at both ends */
static float P_Step( float x )
{
	x = x < 0 ? 0 : x > 1 ? 1 : x;
	return x * x * ( 3 - 2 * x );
}

/* an upper body animation that casts a force power out at something (an arm reaching out with it) */
static qboolean P_CastAnim( int anim )
{
	switch ( anim )
	{
	case BOTH_FORCEPUSH:
	case BOTH_FORCEPULL:
	case BOTH_MINDTRICK1:
	case BOTH_MINDTRICK2:
	case BOTH_FORCELIGHTNING:
	case BOTH_FORCELIGHTNING_START:
	case BOTH_FORCELIGHTNING_HOLD:
	case BOTH_FORCELIGHTNING_RELEASE:
	case BOTH_FORCEGRIP1:
	case BOTH_FORCEGRIP3:
	case BOTH_FORCEGRIP3THROW:
	case BOTH_FORCEGRIP_HOLD:
	case BOTH_FORCEGRIP_RELEASE:
	case BOTH_FORCE_2HANDEDLIGHTNING:
	case BOTH_FORCE_2HANDEDLIGHTNING_START:
	case BOTH_FORCE_2HANDEDLIGHTNING_HOLD:
	case BOTH_FORCE_2HANDEDLIGHTNING_RELEASE:
	case BOTH_FORCE_DRAIN:
	case BOTH_FORCE_DRAIN_START:
	case BOTH_FORCE_DRAIN_HOLD:
	case BOTH_FORCE_DRAIN_RELEASE:
	case BOTH_FORCE_DRAIN_GRAB_START:
	case BOTH_FORCE_DRAIN_GRAB_HOLD:
	case BOTH_FORCE_DRAIN_GRAB_END:
		return qtrue;
	default:
		return qfalse;
	}
}

static void P_AxisAngle( float R[3][3], const vec3_t axis, float deg )
{
	float	q[4], s, len = VectorLength( axis );

	if ( len < 1e-6f || fabs( deg ) < 1e-4f )
	{
		P_Ident( R );
		return;
	}
	s = sin( DEG2RAD( deg ) * 0.5f ) / len;
	q[0] = axis[0] * s;
	q[1] = axis[1] * s;
	q[2] = axis[2] * s;
	q[3] = cos( DEG2RAD( deg ) * 0.5f );
	P_FromQuat( R, q );
}

/* a rotation scaled: s times as far round its axis (s > 1: further) */
static void P_QuatScale( float *out, const float *q, float s )
{
	float	w = q[3], half, sh, len;
	float	qq[4];

	Vector4Copy( q, qq );
	if ( w < 0 )
	{
		qq[0] = -qq[0]; qq[1] = -qq[1]; qq[2] = -qq[2]; w = -w;
	}
	if ( w > 1.0f )
	{
		w = 1.0f;
	}
	half = acos( w );
	len = sqrt( qq[0] * qq[0] + qq[1] * qq[1] + qq[2] * qq[2] );
	if ( len < 1e-6f )
	{
		out[0] = out[1] = out[2] = 0;
		out[3] = 1;
		return;
	}
	sh = sin( half * s ) / len;
	out[0] = qq[0] * sh;
	out[1] = qq[1] * sh;
	out[2] = qq[2] * sh;
	out[3] = cos( half * s );
}

/* Quake angles whose AnglesToAxis is R's columns (forward, left, up) - what G2 builds the override from */
static void P_ToAngles( float R[3][3], vec3_t angles )
{
	float	sp = -R[2][0];

	if ( sp > 1.0f ) sp = 1.0f;
	if ( sp < -1.0f ) sp = -1.0f;
	angles[PITCH] = RAD2DEG( asin( sp ) );
	if ( fabs( sp ) < 0.9999f )
	{
		angles[YAW] = RAD2DEG( atan2( R[1][0], R[0][0] ) );
		angles[ROLL] = RAD2DEG( atan2( R[2][1], R[2][2] ) );
	}
	else
	{	// (straight up / down: the roll goes into the yaw)
		angles[YAW] = RAD2DEG( atan2( -R[0][1], R[1][1] ) );
		angles[ROLL] = 0;
	}
}

/* a clean rotation again (Gram-Schmidt on its columns): every turn here is undone by its transpose the next frame -
   a matrix a hair off a rotation would grow worse every frame */
static void P_Ortho( float R[3][3] )
{
	vec3_t	x, y, z;
	int		r;

	for ( r = 0; r < 3; r++ )
	{
		x[r] = R[r][0];
		y[r] = R[r][1];
	}
	if ( VectorNormalize( x ) < 1e-6f )
	{
		P_Ident( R );
		return;
	}
	CrossProduct( x, y, z );
	if ( VectorNormalize( z ) < 1e-6f )
	{
		P_Ident( R );
		return;
	}
	CrossProduct( z, x, y );
	for ( r = 0; r < 3; r++ )
	{
		R[r][0] = x[r];
		R[r][1] = y[r];
		R[r][2] = z[r];
	}
}

/* the least turn (world, 3x3) taking direction a onto b */
static void P_TurnBetween( float D[3][3], const vec3_t a, const vec3_t b )
{
	vec3_t	u, v, ax;
	float	c, ang;

	VectorCopy( a, u );
	VectorCopy( b, v );
	if ( VectorNormalize( u ) < 1e-6f || VectorNormalize( v ) < 1e-6f )
	{
		P_Ident( D );
		return;
	}
	CrossProduct( u, v, ax );
	c = DotProduct( u, v );
	ang = RAD2DEG( atan2( VectorLength( ax ), c ) );
	if ( VectorLength( ax ) < 1e-6f )
	{
		P_Ident( D );
		return;
	}
	P_AxisAngle( D, ax, ang );
}

/*
an arm reaching: shoulder S, elbow E0, the point on its hand that should get there P0 (all as it is now), the target T -
DU the turn for its upper arm (round S), DF for its forearm after that (round the elbow), both world turns. The elbow
stays on the side it bends to now; out of reach: as far as it goes towards T
*/
static qboolean P_TwoBoneIK( const vec3_t S, const vec3_t E0, const vec3_t P0, const vec3_t T, float DU[3][3], float DF[3][3] )
{
	vec3_t	sh, se, sp, t, u, n, w, E1, P1, Tc, a1, b1;
	float	a, b, d, cA, sA;

	VectorSubtract( E0, S, se );
	VectorSubtract( P0, E0, sh );
	VectorSubtract( P0, S, sp );
	VectorSubtract( T, S, t );
	a = VectorLength( se );
	b = VectorLength( sh );
	d = VectorLength( t );
	if ( a < 0.5f || b < 0.5f || d < 0.5f )
	{
		return qfalse;
	}
	VectorScale( t, 1.0f / d, u );
	if ( d > ( a + b ) * 0.999f )
	{
		d = ( a + b ) * 0.999f;
	}
	if ( d < fabs( a - b ) * 1.01f + 0.01f )
	{
		d = fabs( a - b ) * 1.01f + 0.01f;
	}
	CrossProduct( sp, se, n );					// (the plane it bends in now)
	if ( VectorNormalize( n ) < 1e-4f )
	{
		vec3_t up = { 0, 0, 1 };
		CrossProduct( u, up, n );
		if ( VectorNormalize( n ) < 1e-4f )
		{
			return qfalse;
		}
	}
	CrossProduct( n, u, w );					// (towards its elbow)
	VectorNormalize( w );
	cA = ( a * a + d * d - b * b ) / ( 2 * a * d );
	cA = cA > 1 ? 1 : cA < -1 ? -1 : cA;
	sA = sqrt( 1 - cA * cA );
	VectorScale( u, a * cA, E1 );
	VectorMA( E1, a * sA, w, E1 );
	VectorAdd( S, E1, E1 );
	VectorSubtract( E1, S, a1 );
	P_TurnBetween( DU, se, a1 );
	P_Apply( P1, DU, sp );
	VectorAdd( S, P1, P1 );
	VectorMA( S, d, u, Tc );
	VectorSubtract( P1, E1, b1 );
	VectorSubtract( Tc, E1, t );
	P_TurnBetween( DF, b1, t );
	return qtrue;
}

/*
the game's own long guns, where the other hand holds them: Kyle's left hand (its *l_hand) in the frame of his right
hand's tag (*r_hand - the gun's own frame) half way through his ready pose with that gun (WeaponReadyAnim) - read once
from his model, nothing of the game's changed. qfalse: a one-handed gun (his other hand nowhere near it)
*/
static qboolean P_StockGrip( int w, vec3_t v )
{
	static int		state[WP_NUM_WEAPONS];
	static vec3_t	grip[WP_NUM_WEAPONS];

	if ( w <= WP_SABER || w >= WP_NUM_WEAPONS || w == WP_BRYAR_PISTOL || w == WP_BRYAR_OLD || w == WP_THERMAL
		 || w == WP_TRIP_MINE || w == WP_DET_PACK || w == WP_EMPLACED_GUN || w == WP_TURRET )
	{
		return qfalse;
	}
	if ( !state[w] )
	{
		void	*g2 = NULL;
		int		anim = WeaponReadyAnim[w];

		state[w] = -1;
		if ( anim >= 0 && anim < MAX_ANIMATIONS && bgNumAllAnims > 0 && bgAllAnims[0].anims )
		{
			trap->G2API_InitGhoul2Model( &g2, "models/players/kyle/model.glm", 0, 0, 0, 0, 0 );
			if ( g2 )
			{
				const animation_t	*a = &bgAllAnims[0].anims[anim];
				int					f = a->firstFrame + a->numFrames / 2, rb, lb;
				vec3_t				zero = { 0, 0, 0 };
				mdxaBone_t			mr, ml;

				trap->G2API_SetBoneAnim( g2, 0, "model_root", f, f + 1, BONE_ANIM_OVERRIDE_FREEZE, 1.0f, cg.time, f, 0 );
				trap->G2API_SetBoneAnim( g2, 0, "lower_lumbar", f, f + 1, BONE_ANIM_OVERRIDE_FREEZE, 1.0f, cg.time, f, 0 );
				rb = trap->G2API_AddBolt( g2, 0, "*r_hand" );
				lb = trap->G2API_AddBolt( g2, 0, "*l_hand" );
				if ( rb >= 0 && lb >= 0 && trap->G2API_GetBoltMatrix( g2, 0, rb, &mr, zero, zero, cg.time, cgs.gameModels, zero )
					 && trap->G2API_GetBoltMatrix( g2, 0, lb, &ml, zero, zero, cg.time, cgs.gameModels, zero ) )
				{
					vec3_t d;
					VectorSet( d, ml.matrix[0][3] - mr.matrix[0][3], ml.matrix[1][3] - mr.matrix[1][3], ml.matrix[2][3] - mr.matrix[2][3] );
					if ( VectorLength( d ) < 30.0f )
					{
						grip[w][0] = d[0] * mr.matrix[0][0] + d[1] * mr.matrix[1][0] + d[2] * mr.matrix[2][0];
						grip[w][1] = d[0] * mr.matrix[0][1] + d[1] * mr.matrix[1][1] + d[2] * mr.matrix[2][1];
						grip[w][2] = d[0] * mr.matrix[0][2] + d[1] * mr.matrix[1][2] + d[2] * mr.matrix[2][2];
						state[w] = 1;
					}
					if ( cg_poseDebug.integer == 14 )
					{
						Com_Printf( "stock grip %i: Kyle's hands %.1f apart -> %s %.1f %.1f %.1f\n", w, VectorLength( d ),
							state[w] > 0 ? "two-handed" : "one-handed", grip[w][0], grip[w][1], grip[w][2] );
					}
				}
				trap->G2API_CleanGhoul2Models( &g2 );
			}
		}
	}
	if ( state[w] > 0 )
	{
		VectorCopy( grip[w], v );
		return qtrue;
	}
	return qfalse;
}

/* where its other hand goes on the gun it holds (world): the gun's own point (its model's *l_grip - SWTOR's guns), else
   the game's long guns' (P_StockGrip, in its *r_hand's frame). stockToo: also for the game's own guns (a SWTOR skeleton;
   the game's skeleton's own animations hold those already). qfalse: none - a one-handed gun */
static qboolean P_GunSupport( centity_t *cent, const vec3_t rootAngles, qboolean stockToo, vec3_t out )
{
	mdxaBone_t	m;
	int			b, w;
	vec3_t		v;

	if ( !cent->ghoul2 || !trap->G2API_HasGhoul2ModelOnIndex( &cent->ghoul2, 1 ) )
	{
		return qfalse;
	}
	b = trap->G2API_AddBolt( cent->ghoul2, 1, "*l_grip" );
	if ( b >= 0 )
	{
		if ( !trap->G2API_GetBoltMatrix( cent->ghoul2, 1, b, &m, rootAngles, cent->lerpOrigin, cg.time, cgs.gameModels, cent->modelScale ) )
		{
			return qfalse;
		}
		VectorSet( out, m.matrix[0][3], m.matrix[1][3], m.matrix[2][3] );
		return qtrue;
	}
	if ( !stockToo || CG_EntWeaponDef( cent ) )
	{
		return qfalse;
	}
	w = cent->currentState.number == cg.predictedPlayerState.clientNum ? cg.predictedPlayerState.weapon : cent->currentState.weapon;
	if ( !P_StockGrip( w, v ) || ( b = trap->G2API_AddBolt( cent->ghoul2, 0, "*r_hand" ) ) < 0
		 || !trap->G2API_GetBoltMatrix( cent->ghoul2, 0, b, &m, rootAngles, cent->lerpOrigin, cg.time, cgs.gameModels, cent->modelScale ) )
	{
		return qfalse;
	}
	out[0] = m.matrix[0][3] + m.matrix[0][0] * v[0] + m.matrix[0][1] * v[1] + m.matrix[0][2] * v[2];
	out[1] = m.matrix[1][3] + m.matrix[1][0] * v[0] + m.matrix[1][1] * v[1] + m.matrix[1][2] * v[2];
	out[2] = m.matrix[2][3] + m.matrix[2][0] * v[0] + m.matrix[2][1] * v[1] + m.matrix[2][2] * v[2];
	return qtrue;
}

static void P_FromBolt( const mdxaBone_t *m, float R[3][3], vec3_t pos )
{
	int		c, r;
	float	len;

	for ( c = 0; c < 3; c++ )
	{
		len = sqrt( m->matrix[0][c] * m->matrix[0][c] + m->matrix[1][c] * m->matrix[1][c] + m->matrix[2][c] * m->matrix[2][c] );
		if ( len < 1e-6f )
		{
			len = 1.0f;
		}
		for ( r = 0; r < 3; r++ )
		{
			R[r][c] = m->matrix[r][c] / len;
		}
	}
	pos[0] = m->matrix[0][3];
	pos[1] = m->matrix[1][3];
	pos[2] = m->matrix[2][3];
}

/* ---- the skeleton (from the GLA file) and pose.cfg ---- */

static int P_FindBone( poseSkel_t *s, const char *name )
{
	int i;

	for ( i = 0; i < s->numBones; i++ )
	{
		if ( !Q_stricmp( s->boneName[i], name ) )
		{
			return i;
		}
	}
	return -1;
}

static qboolean P_ReadSkeleton( poseSkel_t *s, const char *gla )
{
	fileHandle_t	f;
	int				len, want, numBones, ofsSkel, i, off, base;
	byte			*b = (byte *)poseText;

	len = trap->FS_Open( va( "%s.gla", gla ), &f, FS_READ );
	if ( len <= (int)( 4 + 4 + MAX_QPATH + 4 + 4 * 6 ) || !f )
	{
		if ( f )
		{
			trap->FS_Close( f );
		}
		return qfalse;
	}
	want = len < POSE_FILE_MAX ? len : POSE_FILE_MAX;
	// (only the start: the header, then the bones' offsets and the bones - the frames come after)
	trap->FS_Read( b, 4 + 4 + MAX_QPATH + 4 + 4 * 6, f );
	numBones = *(int *)( b + 4 + 4 + MAX_QPATH + 4 + 4 * 2 );
	ofsSkel = *(int *)( b + 4 + 4 + MAX_QPATH + 4 + 4 * 4 );
	{
		int ofsFrames = *(int *)( b + 4 + 4 + MAX_QPATH + 4 + 4 * 1 );
		int end = ofsFrames > ofsSkel ? ofsFrames : want;
		if ( end > want )
		{
			end = want;
		}
		trap->FS_Read( b + 100, end - 100, f );
		want = end;
	}
	trap->FS_Close( f );
	if ( memcmp( b, "2LGA", 4 ) || numBones <= 0 || numBones > POSE_MAX_BONES )
	{
		return qfalse;
	}
	base = 100;							// sizeof( mdxaHeader_t ): the offsets count from there
	s->numBones = numBones;
	for ( i = 0; i < numBones; i++ )
	{
		if ( base + 4 * i + 4 > want )
		{
			return qfalse;
		}
		off = base + *(int *)( b + base + 4 * i );
		if ( off < 0 || off + MAX_QPATH + 8 > want )
		{
			return qfalse;
		}
		Q_strncpyz( s->boneName[i], (char *)( b + off ), MAX_QPATH );
		s->parent[i] = *(int *)( b + off + MAX_QPATH + 4 );
		if ( off + MAX_QPATH + 8 + 48 <= want )
		{//(its rest pose: mdxaSkel_t BasePoseMat, 3 rows of rotation + translation, in the model's own space)
			memcpy( s->basePose[i], b + off + MAX_QPATH + 8, 48 );
		}
		else
		{
			memset( s->basePose[i], 0, sizeof( s->basePose[i] ) );
			s->basePose[i][0][0] = s->basePose[i][1][1] = s->basePose[i][2][2] = 1;
		}
		if ( s->parent[i] < -1 || s->parent[i] >= numBones )
		{
			s->parent[i] = -1;
		}
	}
	for ( i = 0; i < numBones; i++ )
	{
		int p = s->parent[i], d = 0;
		while ( p >= 0 && d < numBones )
		{
			p = s->parent[p];
			d++;
		}
		s->depth[i] = d;
	}
	return qtrue;
}

static void P_ParseCfg( poseSkel_t *s, const char *path )
{
	fileHandle_t	f;
	int				len, i;
	const char		*p;
	char			*tok;

	len = trap->FS_Open( path, &f, FS_READ );
	if ( len <= 0 || !f )
	{
		if ( f )
		{
			trap->FS_Close( f );
		}
		return;
	}
	if ( len >= POSE_FILE_MAX )
	{
		trap->FS_Close( f );
		Com_Printf( "^3%s is too big (%i bytes)\n", path, len );
		return;
	}
	trap->FS_Read( poseText, len, f );
	poseText[len] = 0;
	trap->FS_Close( f );

	p = poseText;
	COM_BeginParseSession( path );
	while ( 1 )
	{
		tok = COM_ParseExt( &p, qtrue );
		if ( !tok[0] )
		{
			break;
		}
		if ( !Q_stricmp( tok, "look" ) )
		{
			int bone = P_FindBone( s, COM_ParseExt( &p, qfalse ) );
			float share = atof( COM_ParseExt( &p, qfalse ) );
			if ( bone >= 0 && s->numLook < POSE_MAX_LOOK )
			{
				s->lookBone[s->numLook] = bone;
				s->lookShare[s->numLook] = share;
				s->numLook++;
			}
		}
		else if ( !Q_stricmp( tok, "addspace" ) )
		{
			s->addModel = (qboolean)!Q_stricmp( COM_ParseExt( &p, qfalse ), "model" );
			SkipRestOfLine( &p );
		}
		else if ( !Q_stricmp( tok, "castarm" ) )
		{	// castarm <left|right> <upper arm> <its shoulder's blend bone or -> <hand>
			int k = !Q_stricmp( COM_ParseExt( &p, qfalse ), "right" ) ? 1 : 0;
			s->castArm[k] = P_FindBone( s, COM_ParseExt( &p, qfalse ) );
			s->castBlend[k] = P_FindBone( s, COM_ParseExt( &p, qfalse ) );
			s->castHand[k] = P_FindBone( s, COM_ParseExt( &p, qfalse ) );
		}
		else if ( !Q_stricmp( tok, "looklimit" ) )
		{
			s->lookYaw = atof( COM_ParseExt( &p, qfalse ) );
			s->lookPitch = atof( COM_ParseExt( &p, qfalse ) );
		}
		else if ( !Q_stricmp( tok, "add" ) )
		{
			poseAdd_t	*a = s->numAdds < POSE_MAX_ADDS ? &s->adds[s->numAdds] : NULL;
			char		name[MAX_QPATH];
			int			frames, nb, k, fr;

			Q_strncpyz( name, COM_ParseExt( &p, qfalse ), sizeof( name ) );
			frames = atoi( COM_ParseExt( &p, qfalse ) );
			{
				float fps = atof( COM_ParseExt( &p, qfalse ) );
				nb = atoi( COM_ParseExt( &p, qfalse ) );
				if ( a && frames > 0 && nb > 0 && poseQUsed + frames * POSE_ADD_BONES * 4 <= POSE_Q_POOL )
				{
					Q_strncpyz( a->name, name, sizeof( a->name ) );
					a->numFrames = frames;
					a->fps = fps > 0 ? fps : 30;
					a->numBones = 0;
					a->q = &poseQPool[poseQUsed];
				}
				else
				{
					a = NULL;
				}
			}
			for ( k = 0; k < nb; k++ )
			{
				int bone = P_FindBone( s, COM_ParseExt( &p, qtrue ) );
				int slot = ( a && bone >= 0 && a->numBones < POSE_ADD_BONES ) ? a->numBones++ : -1;
				if ( slot >= 0 )
				{
					a->bone[slot] = bone;
				}
				for ( fr = 0; fr < frames; fr++ )
				{
					for ( i = 0; i < 4; i++ )
					{
						float v = atof( COM_ParseExt( &p, qfalse ) );
						if ( slot >= 0 )
						{
							a->q[( fr * POSE_ADD_BONES + slot ) * 4 + i] = v;
						}
					}
				}
			}
			if ( a && a->numBones )
			{
				poseQUsed += frames * POSE_ADD_BONES * 4;
				s->numAdds++;
			}
		}
		else if ( !Q_stricmp( tok, "layer" ) )
		{
			char	what[64], name[MAX_QPATH];
			float	angles[POSE_MAX_AIM], first, last;
			int		k, a, na = 0;

			Q_strncpyz( what, COM_ParseExt( &p, qfalse ), sizeof( what ) );
			Q_strncpyz( name, COM_ParseExt( &p, qfalse ), sizeof( name ) );
			while ( 1 )
			{	// (its angles: at each frame - or the old form, its first and last)
				const char *v = COM_ParseExt( &p, qfalse );
				if ( !v[0] )
				{
					break;
				}
				if ( na < POSE_MAX_AIM )
				{
					angles[na++] = atof( v );
				}
			}
			first = na ? angles[0] : 0;
			last = na ? angles[na - 1] : 0;
			for ( a = 0; a < s->numAdds; a++ )
			{
				if ( !Q_stricmp( s->adds[a].name, name ) )
				{
					break;
				}
			}
			for ( k = 0; k < PL_NUM; k++ )
			{
				if ( !Q_stricmp( poseLayerNames[k], what ) && a < s->numAdds )
				{
					s->layers[k].add = a;
					s->layers[k].first = first;
					s->layers[k].last = last;
					s->layers[k].numAngles = na;
					memcpy( s->layers[k].angles, angles, sizeof( float ) * na );
				}
			}
		}
		else if ( !Q_stricmp( tok, "phys" ) )
		{
			posePhys_t	ph;
			const char	*t2;
			ph.bone = P_FindBone( s, COM_ParseExt( &p, qfalse ) );
			t2 = COM_ParseExt( &p, qfalse );
			ph.child = -1;
			ph.modelTip = qfalse;
			i = 0;
			ph.cloth = qfalse;
			if ( ( t2[0] == '-' || t2[0] == '~' ) && !t2[1] )
			{//(new form: "-" no child - the last of a chain; "~" a cloth hem; the tip in the model's own space)
				ph.modelTip = qtrue;
				ph.cloth = (qboolean)( t2[0] == '~' );
			}
			else if ( ( t2[0] >= 'a' && t2[0] <= 'z' ) || ( t2[0] >= 'A' && t2[0] <= 'Z' ) || t2[0] == '*' )
			{//(new form: its child - where the game has it)
				ph.child = P_FindBone( s, t2 );
				ph.modelTip = qtrue;
			}
			else
			{//(the old form: the tip in the bone's own frame, its first number already read)
				ph.tip[0] = atof( t2 );
				i = 1;
			}
			for ( ; i < 3; i++ )
			{
				ph.tip[i] = atof( COM_ParseExt( &p, qfalse ) );
			}
			ph.w = atof( COM_ParseExt( &p, qfalse ) );
			ph.damping = atof( COM_ParseExt( &p, qfalse ) );
			ph.gravity = atof( COM_ParseExt( &p, qfalse ) );
			ph.maxAngle = atof( COM_ParseExt( &p, qfalse ) );
			if ( ph.bone >= 0 && s->numPhys < POSE_MAX_PHYS && VectorLength( ph.tip ) > 0.01f )
			{
				if ( ph.w <= 0 ) ph.w = 8;
				if ( ph.damping <= 0 ) ph.damping = 0.4f;
				if ( ph.maxAngle <= 0 ) ph.maxAngle = 30;
				s->phys[s->numPhys++] = ph;
			}
		}
		else if ( !Q_stricmp( tok, "cloth" ) )
		{//cloth <gravity> <damping> <iterations>: the world its cloth hangs in
			s->clothGravity = atof( COM_ParseExt( &p, qfalse ) );
			s->clothDamping = atof( COM_ParseExt( &p, qfalse ) );
			s->clothIters = atoi( COM_ParseExt( &p, qfalse ) );
		}
		else if ( !Q_stricmp( tok, "clothp" ) )
		{//clothp <bone> <the bone of the particle it hangs from, or -> <follow> <mask> (a parent before its children)
			int			b = P_FindBone( s, COM_ParseExt( &p, qfalse ) ), pb, q;
			const char	*pt = COM_ParseExt( &p, qfalse );
			float		fo;
			unsigned	m;
			pb = ( pt[0] == '-' && !pt[1] ) ? -1 : P_FindBone( s, pt );
			fo = atof( COM_ParseExt( &p, qfalse ) );
			m = (unsigned)strtoul( COM_ParseExt( &p, qfalse ), NULL, 10 );
			if ( b >= 0 && s->numCloth < POSE_MAX_CLOTH )
			{
				poseClothP_t *c = &s->cloth[s->numCloth++];
				c->bone = b;
				c->parent = -1;
				for ( q = 0; q < s->numCloth - 1 && pb >= 0; q++ )
				{
					if ( s->cloth[q].bone == pb )
					{
						c->parent = q;
					}
				}
				c->follow = fo < 0 ? 0 : fo > 1 ? 1 : fo;
				c->mask = m;
			}
		}
		else if ( !Q_stricmp( tok, "clothl" ) )
		{//clothl <bone> <bone> <rest> <max>: a link between two particles
			int		a = P_FindBone( s, COM_ParseExt( &p, qfalse ) ), b = P_FindBone( s, COM_ParseExt( &p, qfalse ) );
			int		pa = -1, pb = -1, q;
			float	rest = atof( COM_ParseExt( &p, qfalse ) ), mx = atof( COM_ParseExt( &p, qfalse ) );
			for ( q = 0; q < s->numCloth; q++ )
			{
				if ( s->cloth[q].bone == a ) pa = q;
				if ( s->cloth[q].bone == b ) pb = q;
			}
			if ( pa >= 0 && pb >= 0 && pa != pb && rest > 0 && s->numClothL < POSE_MAX_CLINKS )
			{
				poseClothL_t *l = &s->clothL[s->numClothL++];
				l->a = pa;
				l->b = pb;
				l->rest = rest;
				l->max = mx > rest ? mx : rest;
			}
		}
		else if ( !Q_stricmp( tok, "clothc" ) )
		{//clothc <bone> <sphere|capsule> <radius> <length> <middle x y z> <axis x y z> (in the bone's frame)
			int			b = P_FindBone( s, COM_ParseExt( &p, qfalse ) ), q;
			const char	*sh = COM_ParseExt( &p, qfalse );
			poseClothC_t c;
			c.bone = b;
			c.capsule = (qboolean)!Q_stricmp( sh, "capsule" );
			c.radius = atof( COM_ParseExt( &p, qfalse ) );
			c.length = atof( COM_ParseExt( &p, qfalse ) );
			for ( q = 0; q < 3; q++ )
			{
				c.off[q] = atof( COM_ParseExt( &p, qfalse ) );
			}
			for ( q = 0; q < 3; q++ )
			{
				c.axis[q] = atof( COM_ParseExt( &p, qfalse ) );
			}
			{//(the GLA's bone frames -> the frames G2API_GetBoltMatrix gives: those are turned a quarter round their
			 //own z - x -> y, y -> -x; measured on 7 bones of a SWTOR export, 0 degrees off. Unturned, the colliders
			 //stuck out sideways from the legs and threw the cloth about)
				float t0 = c.off[0], t1 = c.axis[0];
				c.off[0] = -c.off[1];
				c.off[1] = t0;
				c.axis[0] = -c.axis[1];
				c.axis[1] = t1;
			}
			if ( VectorNormalize( c.axis ) < 1e-6f )
			{
				c.capsule = qfalse;
			}
			if ( b >= 0 && c.radius > 0 && s->numClothC < POSE_MAX_CCOLS )
			{
				s->clothC[s->numClothC++] = c;
			}
		}
		else
		{
			SkipRestOfLine( &p );
		}
	}
}

/* no pose.cfg: the head and neck by their names */
static void P_GuessLook( poseSkel_t *s )
{
	int		i, n = 0, cand[POSE_MAX_LOOK];
	char	low[MAX_QPATH];

	for ( i = 0; i < s->numBones && n < POSE_MAX_LOOK; i++ )
	{
		Q_strncpyz( low, s->boneName[i], sizeof( low ) );
		Q_strlwr( low );
		if ( ( strstr( low, "head" ) || strstr( low, "neck" ) || strstr( low, "cranium" ) || strstr( low, "cervical" ) )
			&& !strstr( low, "fc_" ) && !strstr( low, "vfx" ) && !strstr( low, "socket" ) && !strstr( low, "nub" )
			&& !strstr( low, "end" ) && !strstr( low, "top" ) && !strstr( low, "attach" ) && low[0] != '*' )
		{
			cand[n++] = i;
		}
	}
	for ( i = 0; i < n; i++ )
	{
		s->lookBone[i] = cand[i];
		s->lookShare[i] = 1.0f / n;
	}
	s->numLook = n;
}

static void P_Manage( poseSkel_t *s, int bone )
{
	int i;

	if ( bone < 0 )
	{
		return;
	}
	for ( i = 0; i < s->numManaged; i++ )
	{
		if ( s->managed[i] == bone )
		{
			return;
		}
	}
	if ( s->numManaged < POSE_MAX_MANAGED )
	{
		s->managed[s->numManaged++] = bone;
	}
}

static int P_SkelFor( void *ghoul2, qboolean named, const char *torsoName )
{
	char		gla[MAX_QPATH], *slash;
	poseSkel_t	*s;
	int			i, j, k;

	gla[0] = 0;
	trap->G2API_GetGLAName( ghoul2, 0, gla );
	if ( !gla[0] || strstr( gla, "players/_humanoid/" ) )
	{
		return 0;
	}
	for ( i = 0; i < poseNumSkels; i++ )
	{
		if ( !Q_stricmp( poseSkels[i].key, gla ) )
		{
			return poseSkels[i].ok ? i + 1 : 0;
		}
	}
	if ( poseNumSkels >= POSE_MAX_SKELS )
	{
		return 0;
	}
	s = &poseSkels[poseNumSkels++];
	memset( s, 0, sizeof( *s ) );
	Q_strncpyz( s->key, gla, sizeof( s->key ) );
	for ( k = 0; k < PL_NUM; k++ )
	{
		s->layers[k].add = -1;
	}
	s->lookYaw = 70;
	s->lookPitch = 35;
	for ( k = 0; k < 2; k++ )
	{
		s->castArm[k] = s->castBlend[k] = s->castHand[k] = s->castArmM[k] = s->castHandM[k] = -1;
	}
	s->castChest = s->castChestM = -1;
	s->torsoBone = s->torsoM = -1;
	for ( k = 0; k < 4; k++ )
	{
		s->spineBone[k] = s->spineM[k] = -1;
		s->spineShare[k] = 0;
	}
	s->gunBone = s->gunM = -1;
	s->ikBone[0] = s->ikBone[1] = s->ikBone[2] = s->ikM[0] = s->ikM[1] = s->ikM[2] = -1;
	s->hipsFirst = s->hipsNum = 0;
	s->shoulderM[0] = s->shoulderM[1] = -1;
	if ( !P_ReadSkeleton( s, gla ) )
	{
		return 0;
	}
	slash = Q_strrchr( gla, '/' );
	if ( slash )
	{
		strcpy( slash, "/pose.cfg" );
		P_ParseCfg( s, gla );
	}
	if ( !named && !s->numAdds && !s->numLook && !s->numPhys && !s->numCloth )
	{	// (a stock model - no SWTOR animations, no pose.cfg: as the game always showed it)
		return 0;
	}
	if ( !s->numLook && s->layers[PL_HEAD_YAW].add < 0 )
	{
		P_GuessLook( s );
	}

	// the arms it casts a force power with (pose.cfg castarm, else SWTOR's bones by name): each one's length at rest, up
	// its bones from the hand to the shoulder - how far it reaches out is how far it is aimed
	if ( s->castArm[0] < 0 && s->castArm[1] < 0 )
	{
		static const char *castNames[2][3] = { { "LeftShoulder", "LeftBlendShoulder", "LeftWrist" },
											   { "RightShoulder", "RightBlendShoulder", "RightWrist" } };
		for ( k = 0; k < 2; k++ )
		{
			s->castArm[k] = P_FindBone( s, castNames[k][0] );
			s->castBlend[k] = P_FindBone( s, castNames[k][1] );
			s->castHand[k] = P_FindBone( s, castNames[k][2] );
		}
	}
	for ( k = 0; k < 2; k++ )
	{
		int b = s->castHand[k], guard = 0;
		s->castLen[k] = 0;
		while ( b >= 0 && b != s->castArm[k] && s->parent[b] >= 0 && guard++ < POSE_MAX_BONES )
		{
			int		pb = s->parent[b];
			float	dx = s->basePose[b][0][3] - s->basePose[pb][0][3], dy = s->basePose[b][1][3] - s->basePose[pb][1][3],
					dz = s->basePose[b][2][3] - s->basePose[pb][2][3];
			s->castLen[k] += sqrt( dx * dx + dy * dy + dz * dz );
			b = pb;
		}
		if ( s->castArm[k] < 0 || b != s->castArm[k] || s->castLen[k] < 1.0f || s->parent[s->castArm[k]] < 0 )
		{	// (no such arm, or its hand not on it)
			s->castArm[k] = -1;
			continue;
		}
		if ( s->castChest < 0 )
		{	// (the chest: what its collar hangs from)
			int c = s->parent[s->castArm[k]];
			s->castChest = s->parent[c] >= 0 ? s->parent[c] : c;
		}
	}

	// the bones it may turn, parents first
	for ( i = 0; i < s->numLook; i++ )
	{
		P_Manage( s, s->lookBone[i] );
	}
	for ( k = 0; k < PL_NUM; k++ )
	{
		if ( s->layers[k].add >= 0 )
		{
			poseAdd_t *a = &s->adds[s->layers[k].add];
			for ( j = 0; j < a->numBones; j++ )
			{
				P_Manage( s, a->bone[j] );
			}
		}
	}
	for ( i = 0; i < s->numPhys; i++ )
	{
		P_Manage( s, s->phys[i].bone );
		P_Manage( s, s->phys[i].child );		// (read where it is: its parent's tip)
	}
	for ( i = 0; i < s->numCloth; i++ )			// (cloth: each particle's bone, the body bone its chain hangs from, and
	{											//  the bones its colliders are on)
		int a = s->parent[s->cloth[i].bone], guard = 0;
		P_Manage( s, s->cloth[i].bone );
		while ( a >= 0 && guard++ < POSE_MAX_BONES )
		{
			for ( j = 0; j < s->numCloth && s->cloth[j].bone != a; j++ )
			{
			}
			if ( j == s->numCloth )
			{
				break;							// (not a cloth bone: its body bone)
			}
			a = s->parent[a];
		}
		s->clothAnchorM[i] = a;					// (a skeleton index for now: the managed one below)
		P_Manage( s, a );
	}
	// which way its hips face in each frame (hips.dat, written by the Studio): an upper body playing its own animation
	// is turned back to how that animation's hips had it
	if ( slash )
	{
		fileHandle_t	f;
		int				len, hdr[3];
		strcpy( slash, "/hips.dat" );
		len = trap->FS_Open( gla, &f, FS_READ );
		if ( len > 12 && f )
		{
			trap->FS_Read( hdr, 12, f );
			if ( hdr[0] == ( 'N' | ( 'J' << 8 ) | ( 'K' << 16 ) | ( 'H' << 24 ) ) && hdr[1] == 1 && hdr[2] > 0
				 && len == 12 + hdr[2] * 2 && poseHipsUsed + hdr[2] <= POSE_HIPS_POOL )
			{
				trap->FS_Read( &poseHips[poseHipsUsed], hdr[2] * 2, f );
				s->hipsFirst = poseHipsUsed;
				s->hipsNum = hdr[2];
				poseHipsUsed += hdr[2];
			}
		}
		if ( f )
		{
			trap->FS_Close( f );
		}
	}
	s->torsoBone = torsoName && torsoName[0] && s->hipsNum ? P_FindBone( s, torsoName ) : -1;
	if ( s->torsoBone >= 0 )
	{
		static const char	*spineNames[4] = { "LowerBack", "Chest", "Chest1", "Chest2" };
		static const float	spineShares[4] = { 0.30f, 0.30f, 0.25f, 0.15f };
		float				all = 0;

		P_Manage( s, s->torsoBone );
		for ( k = 0; k < 4; k++ )
		{
			s->spineBone[k] = P_FindBone( s, spineNames[k] );
			if ( s->spineBone[k] >= 0 )
			{
				P_Manage( s, s->spineBone[k] );
				all += spineShares[k];
			}
		}
		for ( k = 0; k < 4 && all > 0; k++ )
		{
			s->spineShare[k] = s->spineBone[k] >= 0 ? spineShares[k] / all : 0;
		}
		s->gunBone = P_FindBone( s, "RightWeapon" );	// (read where its gun points)
		if ( s->gunBone >= 0 )
		{
			P_Manage( s, s->gunBone );
		}
		s->ikBone[0] = P_FindBone( s, "LeftShoulder" );	// (its other hand onto a two-handed gun: SWTOR's left arm)
		s->ikBone[1] = P_FindBone( s, "LeftElbow" );
		s->ikBone[2] = P_FindBone( s, "LeftWrist" );
		if ( s->ikBone[0] >= 0 && s->ikBone[1] >= 0 && s->ikBone[2] >= 0 )
		{
			P_Manage( s, s->ikBone[0] );
			P_Manage( s, s->ikBone[1] );
			P_Manage( s, s->ikBone[2] );
		}
	}
	for ( k = 0; k < 2; k++ )
	{
		if ( s->castArm[k] >= 0 )
		{
			P_Manage( s, s->castArm[k] );
			P_Manage( s, s->castHand[k] );			// (read where it is)
			if ( s->castBlend[k] >= 0 )
			{
				P_Manage( s, s->castBlend[k] );
			}
		}
	}
	for ( i = 0; i < s->numClothC; i++ )
	{
		P_Manage( s, s->clothC[i].bone );
		for ( j = 0; j < s->numBones && cg_poseDebug.integer == 6; j++ )
		{//(tests: its children too - does a capsule lie along its bone?)
			if ( s->parent[j] == s->clothC[i].bone )
			{
				P_Manage( s, j );
			}
		}
	}
	for ( i = 0; i < s->numManaged; i++ )			// (by depth: a parent before its children)
	{
		for ( j = i + 1; j < s->numManaged; j++ )
		{
			if ( s->depth[s->managed[j]] < s->depth[s->managed[i]] )
			{
				int t = s->managed[i];
				s->managed[i] = s->managed[j];
				s->managed[j] = t;
			}
		}
	}
	for ( i = 0; i < s->numManaged; i++ )
	{
		int p = s->parent[s->managed[i]];
		s->above[i] = -1;
		while ( p >= 0 && s->above[i] < 0 )
		{
			for ( j = 0; j < i; j++ )
			{
				if ( s->managed[j] == p )
				{
					s->above[i] = j;
					break;
				}
			}
			p = s->parent[p];
		}
		s->physOf[i] = -1;
		for ( j = 0; j < s->numPhys; j++ )
		{
			if ( s->phys[j].bone == s->managed[i] )
			{
				s->physOf[i] = j;
			}
		}
	}
	for ( j = 0; j < s->numPhys; j++ )
	{//(each one's child among the bones it reads)
		s->physChildM[j] = -1;
		for ( i = 0; i < s->numManaged && s->phys[j].child >= 0; i++ )
		{
			if ( s->managed[i] == s->phys[j].child )
			{
				s->physChildM[j] = i;
			}
		}
	}
	for ( i = 0; i < s->numManaged; i++ )
	{
		s->clothOfM[i] = -1;
	}
	for ( j = 0; j < s->numCloth; j++ )
	{//(cloth: each particle's bone and each collider's among the bones it reads; where each particle hangs from its
	 //body bone at rest - the cloth bones are never read back: their turns show a frame late, and reading them fed
	 //the cloth's own turns back into where the animation has it - it stuttered)
		int ab = s->clothAnchorM[j];
		s->clothM[j] = -1;
		s->clothAnchorM[j] = -1;
		for ( i = 0; i < s->numManaged; i++ )
		{
			if ( s->managed[i] == s->cloth[j].bone )
			{
				s->clothM[j] = i;
				s->clothOfM[i] = j;
			}
			if ( ab >= 0 && s->managed[i] == ab )
			{
				s->clothAnchorM[j] = i;
			}
		}
		VectorClear( s->clothOff[j] );
		P_Ident( s->clothRel[j] );
		if ( ab >= 0 )
		{
			int		b = s->cloth[j].bone, r, c;
			float	(*A)[4] = s->basePose[ab], (*B)[4] = s->basePose[b];
			for ( r = 0; r < 3; r++ )
			{
				s->clothOff[j][r] = A[0][r] * ( B[0][3] - A[0][3] ) + A[1][r] * ( B[1][3] - A[1][3] ) + A[2][r] * ( B[2][3] - A[2][3] );
				for ( c = 0; c < 3; c++ )
				{
					s->clothRel[j][r][c] = A[0][r] * B[0][c] + A[1][r] * B[1][c] + A[2][r] * B[2][c];
				}
			}
		}
	}
	for ( j = 0; j < s->numClothC; j++ )
	{
		s->clothColM[j] = -1;
		for ( i = 0; i < s->numManaged; i++ )
		{
			if ( s->managed[i] == s->clothC[j].bone )
			{
				s->clothColM[j] = i;
			}
		}
	}
	for ( i = 0; i < s->numManaged; i++ )
	{
		for ( k = 0; k < 2; k++ )
		{
			if ( s->castArm[k] >= 0 && s->managed[i] == s->castArm[k] )
			{
				s->castArmM[k] = i;
			}
			if ( s->castArm[k] >= 0 && s->managed[i] == s->castHand[k] )
			{
				s->castHandM[k] = i;
			}
		}
		if ( s->castChest >= 0 && s->managed[i] == s->castChest )
		{
			s->castChestM = i;
		}
		if ( s->torsoBone >= 0 && s->managed[i] == s->torsoBone )
		{
			s->torsoM = i;
		}
		for ( k = 0; k < 4; k++ )
		{
			if ( s->spineBone[k] >= 0 && s->managed[i] == s->spineBone[k] )
			{
				s->spineM[k] = i;
			}
		}
		if ( s->gunBone >= 0 && s->managed[i] == s->gunBone )
		{
			s->gunM = i;
		}
		for ( k = 0; k < 3; k++ )
		{
			if ( s->ikBone[k] >= 0 && s->managed[i] == s->ikBone[k] )
			{
				s->ikM[k] = i;
			}
		}
		for ( k = 0; k < 2; k++ )
		{
			if ( s->castArm[k] >= 0 && s->managed[i] == s->castArm[k] )
			{
				s->shoulderM[k] = i;
			}
		}
	}
	s->ok = s->numManaged > 0;
	if ( cg_poseDebug.integer )
	{
		Com_Printf( "pose %s: %i bones, %i managed, %i additive, %i look, %i physics, cloth %i particles %i links %i colliders\n",
			gla, s->numBones, s->numManaged, s->numAdds, s->numLook, s->numPhys, s->numCloth, s->numClothL, s->numClothC );
	}
	return s->ok ? poseNumSkels : 0;
}

/* ---- the layers ---- */

/* an additive's change for each of its bones at a time (seconds), or by an angle: into R (bone-local, after) */
static void P_AddSample( poseSkel_t *s, int add, float frame, float scale, int managedBone, float R[3][3],
						 float W[3][3], float G[3][3] )
{
	poseAdd_t	*a = &s->adds[add];
	int			k, f0, f1;
	float		t, q[4], qs[4], *q0, *q1, M[3][3];

	for ( k = 0; k < a->numBones; k++ )
	{
		if ( a->bone[k] == managedBone )
		{
			break;
		}
	}
	if ( k == a->numBones || scale == 0 )
	{
		return;
	}
	if ( frame < 0 ) frame = 0;
	if ( frame > a->numFrames - 1 ) frame = a->numFrames - 1;
	f0 = (int)frame;
	f1 = f0 + 1 < a->numFrames ? f0 + 1 : f0;
	t = frame - f0;
	q0 = &a->q[( f0 * POSE_ADD_BONES + k ) * 4];
	q1 = &a->q[( f1 * POSE_ADD_BONES + k ) * 4];
	{	// (nlerp, the shorter way)
		float d = q0[0] * q1[0] + q0[1] * q1[1] + q0[2] * q1[2] + q0[3] * q1[3], sg = d < 0 ? -1.0f : 1.0f, len;
		int i;
		for ( i = 0; i < 4; i++ )
		{
			q[i] = q0[i] * ( 1 - t ) + q1[i] * sg * t;
		}
		len = sqrt( q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3] );
		if ( len < 1e-6f )
		{
			return;
		}
		for ( i = 0; i < 4; i++ )
		{
			q[i] /= len;
		}
	}
	if ( scale != 1.0f )
	{
		P_QuatScale( qs, q, scale );
	}
	else
	{
		Vector4Copy( q, qs );
	}
	P_FromQuat( M, qs );
	if ( s->addModel && W && G )
	{	// (a turn in the model's own space: into the world as it faces, G D G^-1, then about the part as it is now -
		// its frame W R: (W R)^-1 Dw (W R). Its bone's own axes in the game do not matter)
		float Dw[3][3], Gt[3][3], C_[3][3], Ct[3][3];

		P_Transpose( Gt, G );
		P_Mul( Dw, G, M );
		P_Mul( Dw, Dw, Gt );
		P_Mul( C_, W, R );
		P_Transpose( Ct, C_ );
		P_Mul( M, Ct, Dw );
		P_Mul( M, M, C_ );
	}
	else if ( cg_poseFrame.integer != 1 )
	{	// (an additive's own turn, in its bone's GLA frame: in the bolt's, X M X^T - the frame R is worked out in)
		float X[3][3] = { { 0, -1, 0 }, { 1, 0, 0 }, { 0, 0, 1 } }, Xt[3][3];
		P_Transpose( Xt, X );
		P_Mul( M, X, M );
		P_Mul( M, M, Xt );
	}
	P_Mul( R, R, M );
}

/* an aim layer at an angle: the frame for it (between its ends), and how much further (beyond its ends) */
static qboolean P_AimFrame( poseSkel_t *s, int layer, float angle, float *frame, float *scale )
{
	poseLayer_t	*L = &s->layers[layer];
	poseAdd_t	*a;
	float		mid, t;

	if ( L->add < 0 )
	{
		return qfalse;
	}
	a = &s->adds[L->add];
	*scale = 1.0f;
	mid = ( a->numFrames - 1 ) * 0.5f;
	if ( L->numAngles == a->numFrames && L->numAngles >= 2 )
	{	// (each frame's own angle: SWTOR's 5-frame layers hold each end twice - 30 30 0 -30 -30 - so not evenly
		// spread: the segment it falls in, a held end skipped)
		int		i, lo = 0, hi = 0;

		for ( i = 1; i < L->numAngles; i++ )
		{
			if ( L->angles[i] < L->angles[lo] ) lo = i;
			if ( L->angles[i] > L->angles[hi] ) hi = i;
		}
		if ( angle >= L->angles[hi] || angle <= L->angles[lo] )
		{	// beyond an end: that end, turned further (up to twice)
			int e = angle >= L->angles[hi] ? hi : lo;
			*scale = L->angles[e] != 0 ? angle / L->angles[e] : 1.0f;
			if ( *scale > 2.0f ) *scale = 2.0f;
			if ( *scale < 0 ) *scale = 0;
			*frame = e;
			return qtrue;
		}
		for ( i = 0; i < L->numAngles - 1; i++ )
		{
			float a0 = L->angles[i], a1 = L->angles[i + 1];
			if ( fabs( a1 - a0 ) > 0.01f && ( ( angle >= a0 && angle <= a1 ) || ( angle <= a0 && angle >= a1 ) ) )
			{
				*frame = i + ( angle - a0 ) / ( a1 - a0 );
				return qtrue;
			}
		}
		return qfalse;
	}
	if ( L->last == L->first )
	{
		return qfalse;
	}
	t = ( angle - L->first ) / ( L->last - L->first );			// 0 .. 1 between its ends
	if ( t < 0 || t > 1 )
	{	// beyond an end: that end, turned further (up to twice)
		float end = t < 0 ? L->first : L->last;
		*scale = end != 0 ? angle / end : 1.0f;
		if ( *scale > 2.0f ) *scale = 2.0f;
		if ( *scale < 0 ) *scale = 0;
		*frame = t < 0 ? 0 : a->numFrames - 1;
		return qtrue;
	}
	*frame = t * ( a->numFrames - 1 );
	(void)mid;
	return qtrue;
}

/* hurt: a flinch from where it was hit (what it looks at), crit when it is nearly dead */
void CG_PoseFlinch( centity_t *cent, int health )
{
	poseEnt_t	*pe;
	poseSkel_t	*s;
	int			layer, base;
	float		a;

	if ( !cent || cent->currentState.number < 0 || cent->currentState.number >= MAX_GENTITIES )
	{
		return;
	}
	pe = &poseEnts[cent->currentState.number];
	if ( !pe->skel || pe->ghoul2 != cent->ghoul2 )
	{
		return;
	}
	s = &poseSkels[pe->skel - 1];
	if ( pe->flinch >= 0 || cg.time - pe->flinchStart < 1500 )
	{	// (one at a time, not again at once: a blade resting on it hurts it many times a second)
		return;
	}
	base = ( health > 0 && health < 30 ) ? PL_CRIT_N : PL_FLINCH_N;
	a = 0;
	if ( cent->currentState.hasLookTarget && cent->currentState.lookTarget >= 0 && cent->currentState.lookTarget < MAX_GENTITIES )
	{
		vec3_t d;
		VectorSubtract( cg_entities[cent->currentState.lookTarget].lerpOrigin, cent->lerpOrigin, d );
		a = AngleNormalize180( RAD2DEG( atan2( d[1], d[0] ) ) - pe->lastRootYaw );
	}
	layer = fabs( a ) <= 45 ? base : fabs( a ) >= 135 ? base + 1 : a > 0 ? base + 3 : base + 2;	// (+: from its left: west)
	if ( s->layers[layer].add < 0 )
	{
		layer = base;
	}
	if ( s->layers[layer].add < 0 && base == PL_CRIT_N )
	{
		layer = PL_FLINCH_N;
	}
	if ( s->layers[layer].add < 0 )
	{
		return;
	}
	pe->flinch = layer;
	pe->flinchStart = cg.time;
}

static void P_Reset( centity_t *cent, poseEnt_t *pe, poseSkel_t *s )
{
	int		i;
	vec3_t	zero = { 0, 0, 0 };

	if ( pe->applied && s )
	{
		for ( i = 0; i < s->numManaged; i++ )
		{
			trap->G2API_SetBoneAngles( cent->ghoul2, 0, s->boneName[s->managed[i]], zero, BONE_ANGLES_POSTMULT,
				POSITIVE_Z, NEGATIVE_Y, POSITIVE_X, cgs.gameModels, 0, cg.time );
		}
	}
	pe->applied = qfalse;
	pe->clothSet = qfalse;
}

/*
P_Cloth

SWTOR's cloth, a step on: its particles move on (gravity, what is left of their speed), keep a little to where the
animation has them, keep their links' lengths and the length each hangs from the one above it, and stay out of the
body's spheres and capsules - so a cape trails as its wearer runs and turns, and lies over the legs, not through them.
Pa / Wa: each managed bone where the animation alone has it (in the world). In steps of a 60th of a second at most.
*/
static int clothPushes;		// (tests: how often the body pushed the cloth out, this frame)

/* a cloth particle pushed out of the body's spheres and capsules it meets (cc, ca: their middles and axes now) */
static void P_ClothPush( poseSkel_t *s, int i, vec3_t x, vec3_t *cc, vec3_t *ca, float ms, vec3_t *Pa )
{
	int k;

	for ( k = 0; k < s->numClothC; k++ )
	{
		poseClothC_t	*c = &s->clothC[k];
		vec3_t			q, d;
		float			r = c->radius * ms + 1.0f + ( cg_clothThickness.value > 0 ? cg_clothThickness.value : 0 ), dl;
		if ( k >= 32 || !( s->cloth[i].mask & ( 1u << k ) ) || s->clothColM[k] < 0 )
		{
			continue;
		}
		VectorCopy( cc[k], q );
		if ( c->capsule )
		{//(the nearest point on its middle line)
			float t, half = c->length * ms * 0.5f;
			VectorSubtract( x, cc[k], d );
			t = DotProduct( d, ca[k] );
			t = t > half ? half : t < -half ? -half : t;
			VectorMA( cc[k], t, ca[k], q );
		}
		VectorSubtract( x, q, d );
		dl = VectorLength( d );
		if ( dl >= r )
		{
			continue;
		}
		if ( dl < 1e-3f )
		{//(right on its middle: out the way it is from the bone)
			VectorSubtract( x, Pa[s->clothColM[k]], d );
			if ( VectorNormalize( d ) < 1e-3f )
			{
				VectorSet( d, 0, 0, 1 );
			}
		}
		else
		{
			VectorScale( d, 1.0f / dl, d );
		}
		VectorMA( q, r, d, x );
		clothPushes++;
	}
}

static void P_Cloth( centity_t *cent, poseEnt_t *pe, poseSkel_t *s, vec3_t *Pa, float ( *Wa )[3][3], float dt )
{
	vec3_t	target[POSE_MAX_CLOTH], cc[POSE_MAX_CCOLS], ca[POSE_MAX_CCOLS], xn[POSE_MAX_CLOTH];
	float	reach[POSE_MAX_CLOTH], hang[POSE_MAX_CLOTH];
	float	ms = cent->modelScale[0] > 0 ? cent->modelScale[0] : 1.0f;
	float	g = s->clothGravity > 0 ? s->clothGravity : 800.0f;
	// (its speed kept each 60th: air holds cloth back - at 0.985 a robe swung on and on, "flapping all over the place";
	// the owner wanted it heavier: 0.85, and it keeps more to its animation - CLOTH_FOLLOW)
	float	damp = cg_clothDamping.value > 0 && cg_clothDamping.value < 1 ? cg_clothDamping.value
					: s->clothDamping > 0 && s->clothDamping < 0.9f ? s->clothDamping : 0.85f;
	int		iters = s->clothIters > 0 && s->clothIters <= 16 ? s->clothIters : 4;
	float	h, left;
	int		i, k, it;
	qboolean held[POSE_MAX_CLOTH];

	// where the animation has each particle; how far each may get from there (as far as it hangs below the top of its
	// chain); how far it hangs from the one above it
	for ( i = 0; i < s->numCloth; i++ )
	{
		int m = s->clothM[i];
		VectorCopy( m >= 0 ? Pa[m] : cent->lerpOrigin, target[i] );
		held[i] = (qboolean)( s->cloth[i].parent < 0 || m < 0 || ( cg_clothTest.integer & 32 ) );	// (32: all held - tests)
	}
	for ( i = 0; i < s->numCloth; i++ )
	{
		int r = i, guard = 0;
		while ( s->cloth[r].parent >= 0 && guard++ < POSE_MAX_CLOTH )
		{
			r = s->cloth[r].parent;
		}
		reach[i] = Distance( target[i], target[r] ) * 0.6f + 4.0f * ms;
		hang[i] = s->cloth[i].parent >= 0 ? Distance( target[i], target[s->cloth[i].parent] ) : 0;
	}
	{	// (tests: how fast the places the animation gives them move - still, while it stands)
		float sum = 0;
		int nf = 0;
		for ( i = 0; i < s->numCloth; i++ )
		{
			if ( !held[i] && pe->clothSet && dt > 0 )
			{
				sum += Distance( target[i], pe->ct[i] ) / dt;
				nf++;
			}
			VectorCopy( target[i], pe->ct[i] );
		}
		pe->ctSpeed = nf ? sum / nf : 0;
	}
	// the body: its spheres and capsules where they are now
	for ( k = 0; k < s->numClothC; k++ )
	{
		int		m = s->clothColM[k];
		vec3_t	o;
		if ( m < 0 )
		{
			VectorCopy( cent->lerpOrigin, cc[k] );
			VectorSet( ca[k], 0, 0, 1 );
			continue;
		}
		P_Apply( o, Wa[m], s->clothC[k].off );
		VectorMA( Pa[m], ms, o, cc[k] );
		P_Apply( ca[k], Wa[m], s->clothC[k].axis );
	}
	if ( cg_poseDebug.integer == 6 && !( cg.clientFrame % 60 ) )
	{//(tests: is each collider where it belongs - a capsule along its bone, towards the bone's furthest child?)
		for ( k = 0; k < s->numClothC; k++ )
		{
			int		mb = s->clothColM[k], mc = -1, q;
			float	best = 0, t;
			vec3_t	dir, v;
			if ( mb < 0 )
			{
				continue;
			}
			for ( q = 0; q < s->numManaged; q++ )
			{
				if ( s->parent[s->managed[q]] == s->managed[mb] && Distance( Pa[q], Pa[mb] ) > best )
				{
					best = Distance( Pa[q], Pa[mb] );
					mc = q;
				}
			}
			VectorSubtract( cc[k], Pa[mb], v );
			for ( q = 0; q < s->numManaged; q++ )
			{//(every child's way in the bone's own frame, as the game has it - against the GLA's own, the turn between)
				if ( s->parent[s->managed[q]] == s->managed[mb] && Distance( Pa[q], Pa[mb] ) > 0.5f )
				{
					float	Wt[3][3];
					vec3_t	d0, db;
					VectorSubtract( Pa[q], Pa[mb], d0 );
					VectorNormalize( d0 );
					P_Transpose( Wt, Wa[mb] );
					P_Apply( db, Wt, d0 );
					Com_Printf( "boneframe %s -> %s %.3f %.3f %.3f\n", s->boneName[s->managed[mb]], s->boneName[s->managed[q]],
						db[0], db[1], db[2] );
				}
			}
			if ( mc < 0 || best < 1 )
			{
				Com_Printf( "clothc %s %s r %.1f: its middle %.1f from the bone (no child to check against)\n",
					s->boneName[s->managed[mb]], s->clothC[k].capsule ? "capsule" : "sphere", s->clothC[k].radius * ms,
					VectorLength( v ) );
				continue;
			}
			VectorSubtract( Pa[mc], Pa[mb], dir );
			VectorNormalize( dir );
			t = DotProduct( v, dir );
			VectorMA( v, -t, dir, v );
			{
				float	Wt[3][3];
				vec3_t	db;
				P_Transpose( Wt, Wa[mb] );
				P_Apply( db, Wt, dir );				// (the child's way in the bone's own frame, as the game has it)
				Com_Printf( "clothc %s %s r %.1f len %.1f: towards %s (%.1f away) its middle %.1f along, %.1f off the line; "
					"axis %.0f deg off it; the child in the bone's frame %.2f %.2f %.2f, offset %.2f %.2f %.2f\n",
					s->boneName[s->managed[mb]], s->clothC[k].capsule ? "capsule" : "sphere",
					s->clothC[k].radius * ms, s->clothC[k].length * ms, s->boneName[s->managed[mc]], best, t, VectorLength( v ),
					RAD2DEG( acos( fabs( DotProduct( ca[k], dir ) ) > 1 ? 1 : fabs( DotProduct( ca[k], dir ) ) ) ),
					db[0], db[1], db[2], s->clothC[k].off[0], s->clothC[k].off[1], s->clothC[k].off[2] );
			}
		}
	}
	// (the first time, or a jump - a teleport, a respawn, a new animation far off: it starts where the animation has it)
	for ( i = 0; i < s->numCloth && pe->clothSet; i++ )
	{
		if ( Distance( pe->cx[i], target[i] ) > reach[i] * 3 + 64 )
		{
			pe->clothSet = qfalse;
		}
	}
	if ( !pe->clothSet || dt <= 0 )
	{
		for ( i = 0; i < s->numCloth; i++ )
		{
			if ( !pe->clothSet || held[i] )
			{
				VectorCopy( target[i], pe->cx[i] );
				VectorClear( pe->cv[i] );
			}
		}
		pe->clothSet = qtrue;
		return;
	}

	// (in fixed steps of a 120th of a second, what is left over kept for the next frame: a frame of 17 ms was a 60th and
	// then a step of a third of a millisecond - any small push in that step, over its length, became thousands of
	// units a second: the cloth jumped every such frame - "stuttering")
	pe->clothAcc += dt;
	if ( pe->clothAcc > 8.0f / 120 )
	{
		pe->clothAcc = 8.0f / 120;
	}
	(void)left;
	while ( pe->clothAcc >= 1.0f / 120 )
	{
		float keep, pull;
		h = 1.0f / 120;
		pe->clothAcc -= h;
		keep = pow( damp, h * 60 );
		// on: gravity, its speed, a little back to where the animation has it
		for ( i = 0; i < s->numCloth; i++ )
		{
			if ( held[i] )
			{
				VectorCopy( target[i], xn[i] );
				continue;
			}
			VectorScale( pe->cv[i], keep, pe->cv[i] );
			pe->cv[i][2] -= g * h;
			VectorMA( pe->cx[i], h, pe->cv[i], xn[i] );
			pull = ( cg_clothFollow.value > 0 ? cg_clothFollow.value
					 : s->cloth[i].follow > 0.08f ? s->cloth[i].follow : 0.08f ) * h * 60;		// (heavier: at least 0.08)
			if ( pull > 1 ) pull = 1;
			if ( pull > 0 )
			{
				vec3_t d;
				VectorSubtract( target[i], xn[i], d );
				VectorMA( xn[i], pull, d, xn[i] );
			}
		}
		for ( it = 0; it < iters; it++ )
		{
			// the links: never further apart than the most they stretch, and back towards their length at rest - that
			// length as the animation has them (SWTOR's own, in its units, did not quite match the bones: links and
			// chains pulled against each other every pass and the cloth shook), the most by SWTOR's own share
			for ( k = 0; k < s->numClothL; k++ )
			{
				poseClothL_t	*l = &s->clothL[k];
				vec3_t			d;
				float			len, corr, wa = held[l->a] ? 0 : 1, wb = held[l->b] ? 0 : 1;
				float			rest = Distance( target[l->a], target[l->b] ), most = rest * ( l->max / l->rest );
				if ( wa + wb <= 0 || rest < 1e-3f || ( cg_clothTest.integer & 4 ) )
				{
					continue;
				}
				VectorSubtract( xn[l->b], xn[l->a], d );
				len = VectorNormalize( d );
				if ( len < 1e-4f )
				{
					continue;
				}
				corr = len > most ? len - most : ( len - rest ) * 0.25f;
				VectorMA( xn[l->a], corr * wa / ( wa + wb ), d, xn[l->a] );
				VectorMA( xn[l->b], -corr * wb / ( wa + wb ), d, xn[l->b] );
			}
			// each as far from the one it hangs from as the animation has it (a chain does not stretch)
			for ( i = 0; i < s->numCloth; i++ )
			{
				int		pp = s->cloth[i].parent;
				vec3_t	d;
				float	len, wa, wb;
				if ( pp < 0 || held[i] || hang[i] < 1e-3f || ( cg_clothTest.integer & 16 ) )
				{
					continue;
				}
				wa = held[pp] ? 0 : 1;
				wb = 1;
				VectorSubtract( xn[i], xn[pp], d );
				len = VectorNormalize( d );
				if ( len < 1e-4f )
				{
					continue;
				}
				VectorMA( xn[pp], ( len - hang[i] ) * wa / ( wa + wb ), d, xn[pp] );
				VectorMA( xn[i], -( len - hang[i] ) * wb / ( wa + wb ), d, xn[i] );
			}
			// the body: out of its spheres and capsules (only those it meets)
			for ( i = 0; i < s->numCloth; i++ )
			{
				if ( !held[i] && !( cg_clothTest.integer & 2 ) )
				{
					P_ClothPush( s, i, xn[i], cc, ca, ms, Pa );
				}
			}
		}
		// no further from where the animation has it than it hangs; its speed from where it went
		for ( i = 0; i < s->numCloth; i++ )
		{
			vec3_t	e;
			float	el;
			if ( held[i] )
			{
				VectorSubtract( target[i], pe->cx[i], pe->cv[i] );
				VectorScale( pe->cv[i], 1.0f / h, pe->cv[i] );
				VectorCopy( target[i], pe->cx[i] );
				continue;
			}
			VectorSubtract( xn[i], target[i], e );
			el = VectorLength( e );
			if ( el > reach[i] && !( cg_clothTest.integer & 8 ) )
			{
				VectorMA( target[i], reach[i] / el, e, xn[i] );
				if ( !( cg_clothTest.integer & 2 ) )
				{	// (brought back towards the animation: out of the body again - the clamp put it inside a leg)
					P_ClothPush( s, i, xn[i], cc, ca, ms, Pa );
				}
			}
			VectorSubtract( xn[i], pe->cx[i], pe->cv[i] );
			VectorScale( pe->cv[i], 1.0f / h, pe->cv[i] );
			if ( VectorLength( pe->cv[i] ) > 3000 )
			{
				VectorNormalize( pe->cv[i] );
				VectorScale( pe->cv[i], 3000, pe->cv[i] );
			}
			VectorCopy( xn[i], pe->cx[i] );
		}
	}
	for ( i = 0; i < s->numCloth; i++ )
	{//(the top ones go with the body every frame, stepped or not)
		if ( held[i] )
		{
			VectorCopy( target[i], pe->cx[i] );
		}
	}
}

/*
==================
CG_PoseThink

After the animation is set for this frame, before the model is drawn. rootAngles: what the model is drawn turned by.
==================
*/
/*
CG_PoseArmIK

A player on the game's own skeleton (_humanoid - the pose system above is not for it) holding a two-handed gun that has a
point for its other hand (its model's *l_grip: SWTOR's rifles and cannons): its left arm bent so that hand closes on the
gun - the game's animations hold the game's guns, a SWTOR gun's front is elsewhere (its hand hung below it, 2026-11-30).
The same arm reach as on SWTOR skeletons (P_TwoBoneIK), its turns given as the pose system gives them (X^T R X), last
frame's taken off what it reads back
*/
typedef struct
{
	void		*ghoul2;
	int			bolt[4];			// lhumerus, lradius, lhand, *l_hand
	float		R[2][3][3];			// (the turns put on its upper arm and forearm)
	qboolean	applied;
	float		w;
	vec3_t		last;
	int			lastTime;
} poseArm_t;

static poseArm_t poseArms[MAX_GENTITIES];

void CG_PoseArmIK( centity_t *cent, const vec3_t rootAngles )
{
	static const char	*bn[4] = { "lhumerus", "lradius", "lhand", "*l_hand" };
	static const float	X[3][3] = { { 0, -1, 0 }, { 1, 0, 0 }, { 0, 0, 1 } };
	poseArm_t			*pa;
	int					num = cent->currentState.number, k, ta;
	mdxaBone_t			m;
	float				Wq[3][3][3], Wa[3][3][3], T[3][3], Tt[3][3], DU[3][3], DF[3][3], M[3][3], Mt[3][3], dt;
	vec3_t				Pq[3], Pa[3], palm, tgt, d, P0, pl;
	qboolean			have;

	if ( !cg_pose.integer || !cent->ghoul2 || num < 0 || num >= MAX_GENTITIES || cent->localAnimIndex > 1 )
	{
		return;
	}
	pa = &poseArms[num];
	if ( pa->ghoul2 != cent->ghoul2 )
	{
		memset( pa, 0, sizeof( *pa ) );
		pa->ghoul2 = cent->ghoul2;
		for ( k = 0; k < 4; k++ )
		{
			pa->bolt[k] = trap->G2API_AddBolt( cent->ghoul2, 0, bn[k] );
		}
		pa->lastTime = cg.time;
	}
	if ( pa->bolt[0] < 0 || pa->bolt[1] < 0 || pa->bolt[2] < 0 || pa->bolt[3] < 0 )
	{
		return;
	}
	dt = ( cg.time - pa->lastTime ) * 0.001f;
	dt = dt < 0 ? 0 : dt > 0.1f ? 0.1f : dt;
	pa->lastTime = cg.time;
	ta = num == cg.predictedPlayerState.clientNum ? cg.predictedPlayerState.torsoAnim : cent->currentState.torsoAnim;
	have = (qboolean)( !( cent->currentState.eFlags & EF_DEAD ) && !( ta >= TORSO_DROPWEAP1 && ta <= TORSO_RAISEWEAP4 )
					   && ( cg_poseLayers.integer & 4096 ) && P_GunSupport( cent, rootAngles, qfalse, tgt ) );
	pa->w += ( ( have ? 1.0f : 0.0f ) - pa->w ) * ( dt * 6 > 1 ? 1 : dt * 6 );
	if ( pa->w < 0.01f )
	{
		pa->w = 0;
	}
	if ( have )
	{
		VectorCopy( tgt, pa->last );
	}
	else
	{
		VectorCopy( pa->last, tgt );
	}
	if ( pa->w <= 0 )
	{
		if ( pa->applied )
		{	// (its arm its animation's again)
			vec3_t zero = { 0, 0, 0 };
			for ( k = 0; k < 2; k++ )
			{
				trap->G2API_SetBoneAngles( cent->ghoul2, 0, bn[k], zero, BONE_ANGLES_POSTMULT, POSITIVE_Z, NEGATIVE_Y,
					POSITIVE_X, cgs.gameModels, 0, cg.time );
			}
			pa->applied = qfalse;
		}
		return;
	}
	// where its arm is (last frame's turns on it), then where its animation alone has it
	for ( k = 0; k < 3; k++ )
	{
		if ( !trap->G2API_GetBoltMatrix( cent->ghoul2, 0, pa->bolt[k], &m, rootAngles, cent->lerpOrigin, cg.time,
				cgs.gameModels, cent->modelScale ) )
		{
			return;
		}
		P_FromBolt( &m, Wq[k], Pq[k] );
		P_Ortho( Wq[k] );
	}
	if ( !trap->G2API_GetBoltMatrix( cent->ghoul2, 0, pa->bolt[3], &m, rootAngles, cent->lerpOrigin, cg.time,
			cgs.gameModels, cent->modelScale ) )
	{
		return;
	}
	VectorSet( palm, m.matrix[0][3], m.matrix[1][3], m.matrix[2][3] );
	if ( pa->applied )
	{
		P_Transpose( Tt, pa->R[0] );
		P_Mul( Wa[0], Wq[0], Tt );
	}
	else
	{
		memcpy( Wa[0], Wq[0], sizeof( Wa[0] ) );
	}
	VectorCopy( Pq[0], Pa[0] );
	P_Transpose( Tt, Wq[0] );
	P_Mul( T, Wa[0], Tt );								// (its upper arm's turn undone)
	P_Mul( Wa[1], T, Wq[1] );
	if ( pa->applied )
	{
		P_Transpose( Tt, pa->R[1] );
		P_Mul( Wa[1], Wa[1], Tt );
	}
	VectorSubtract( Pq[1], Pq[0], d );
	P_Apply( d, T, d );
	VectorAdd( Pa[0], d, Pa[1] );
	P_Transpose( Tt, Wq[1] );
	P_Mul( T, Wa[1], Tt );								// (its forearm's too)
	P_Mul( Wa[2], T, Wq[2] );
	VectorSubtract( Pq[2], Pq[1], d );
	P_Apply( d, T, d );
	VectorAdd( Pa[1], d, Pa[2] );
	VectorSubtract( palm, Pq[2], d );					// (where its hand closes, in its hand's frame)
	P_Transpose( Tt, Wq[2] );
	P_Apply( pl, Tt, d );
	P_Apply( d, Wa[2], pl );
	VectorAdd( Pa[2], d, P0 );
	VectorSubtract( tgt, P0, d );
	VectorMA( P0, pa->w, d, tgt );
	if ( !P_TwoBoneIK( Pa[0], Pa[1], P0, tgt, DU, DF ) )
	{
		return;
	}
	if ( cg_poseDebug.integer == 14 && !( cg.clientFrame % 20 ) )
	{
		Com_Printf( "arm ik %i (the game's skeleton): hand %.1f from the gun's grip by its animation, %.1f as drawn (weight %.2f)\n",
			num, Distance( P0, pa->last ), Distance( palm, pa->last ), pa->w );
	}
	// those world turns in its bones' own frames, given to the engine in their GLA frames (X^T R X)
	P_Transpose( Mt, Wa[0] );
	P_Mul( pa->R[0], Mt, DU );
	P_Mul( pa->R[0], pa->R[0], Wa[0] );
	P_Mul( M, DU, Wa[1] );
	P_Transpose( Mt, M );
	P_Mul( pa->R[1], Mt, DF );
	P_Mul( pa->R[1], pa->R[1], M );
	for ( k = 0; k < 2; k++ )
	{
		float	Xt[3][3], Rs[3][3];
		vec3_t	angles;
		P_Ortho( pa->R[k] );
		P_Transpose( Xt, (float ( * )[3])X );
		P_Mul( Rs, Xt, pa->R[k] );
		P_Mul( Rs, Rs, (float ( * )[3])X );
		P_ToAngles( Rs, angles );
		trap->G2API_SetBoneAngles( cent->ghoul2, 0, bn[k], angles, BONE_ANGLES_POSTMULT, POSITIVE_Z, NEGATIVE_Y,
			POSITIVE_X, cgs.gameModels, 0, cg.time );
	}
	pa->applied = qtrue;
}

// Release the custom skeleton's previous additive angles before SP sets
// the neck and spine. Rebuild the pose state on return to regular play.
void CG_PoseBeginScene( centity_t *cent )
{
	const int n = cent->currentState.number;
	if ( (unsigned)n >= MAX_GENTITIES || !cent->ghoul2 )
		return;
	poseEnt_t *pe = &poseEnts[n];
	if ( pe->ghoul2 != cent->ghoul2 )
		return;
	if ( pe->skel )
		P_Reset( cent, pe, &poseSkels[pe->skel - 1] );
	memset( pe, 0, sizeof( *pe ) );
}

void CG_PoseThink( centity_t *cent, const vec3_t rootAngles )
{
	poseEnt_t	*pe;
	poseSkel_t	*s;
	int			i, n, num = cent->currentState.number;
	float		Wq[POSE_MAX_MANAGED][3][3], Wa[POSE_MAX_MANAGED][3][3], Wn[POSE_MAX_MANAGED][3][3], G[3][3], Gp[3][3];
	vec3_t		Pq[POSE_MAX_MANAGED], Pa[POSE_MAX_MANAGED], Pn[POSE_MAX_MANAGED];
	float		dt, wantYaw = 0, wantPitch = 0, speed, lookYaw;
	qboolean	alert, moving;
	mdxaBone_t	m;
	vec3_t		ikTarget = { 0, 0, 0 };	// (its other hand's point on the gun, world)
	float		ikDF[3][3];				// (its forearm's turn, found at its upper arm)
	qboolean	ikHave = qfalse;

	if ( !cg_pose.integer || !cent->ghoul2 || num < 0 || num >= MAX_GENTITIES || cent->localAnimIndex <= 1
		|| CG_IsRots( cent ) )	// (a Revenge of the Sith fighter has another skeleton)
	{
		return;
	}
	pe = &poseEnts[num];
	if ( pe->ghoul2 != cent->ghoul2 )
	{	// (a new model: set up again)
		memset( pe, 0, sizeof( *pe ) );
		pe->ghoul2 = cent->ghoul2;
		pe->flinch = -1;
		pe->skel = P_SkelFor( cent->ghoul2, ( cent->localAnimIndex > 1 && cent->localAnimIndex < bgNumAllAnims
			&& bgAllAnims[cent->localAnimIndex].numNamed > 0 ) ? qtrue : qfalse, BG_TorsoBone( cent->localAnimIndex ) );
		if ( pe->skel )
		{
			s = &poseSkels[pe->skel - 1];
			for ( i = 0; i < s->numManaged; i++ )
			{
				pe->bolt[i] = trap->G2API_AddBolt( cent->ghoul2, 0, s->boneName[s->managed[i]] );
			}
			pe->lhandBolt = trap->G2API_AddBolt( cent->ghoul2, 0, "*l_hand" );
		}
		pe->lastTime = cg.time;
		pe->lastRootYaw = rootAngles[YAW];
	}
	if ( !pe->skel )
	{
		return;
	}
	s = &poseSkels[pe->skel - 1];
	n = s->numManaged;
	if ( ( cent->currentState.eFlags & EF_DEAD ) || cent->isRagging )
	{	// (dead: the animation alone - a ragdoll takes the bones)
		P_Reset( cent, pe, s );
		return;
	}
	dt = ( cg.time - pe->lastTime ) * 0.001f;
	if ( dt < 0 || dt > 0.25f )
	{
		dt = 0;
	}
	pe->lastTime = cg.time;
	if ( dt > 0 )
	{
		float r = AngleNormalize180( rootAngles[YAW] - pe->lastRootYaw ) / dt;
		pe->yawRate += ( r - pe->yawRate ) * ( dt * 6 > 1 ? 1 : dt * 6 );
	}
	pe->lastRootYaw = rootAngles[YAW];

	// where the bones are now (last frame's turns still on them), then what the animation alone plays
	for ( i = 0; i < n; i++ )
	{
		if ( pe->bolt[i] < 0 || !trap->G2API_GetBoltMatrix( cent->ghoul2, 0, pe->bolt[i], &m, rootAngles, cent->lerpOrigin,
				cg.time, cgs.gameModels, cent->modelScale ) )
		{
			P_Ident( Wq[i] );
			VectorCopy( cent->lerpOrigin, Pq[i] );
		}
		else
		{
			P_FromBolt( &m, Wq[i], Pq[i] );
			P_Ortho( Wq[i] );
		}
	}
	for ( i = 0; i < n; i++ )
	{
		float	T[3][3], Ri[3][3];
		int		a = s->above[i];

		if ( pe->applied )
		{
			P_Transpose( Ri, pe->R[i] );
		}
		else
		{
			P_Ident( Ri );
		}
		if ( a >= 0 )
		{	// W = Wa(A) Wq(A)^-1 Wq R^-1, the position carried the same way
			vec3_t d;
			P_Transpose( T, Wq[a] );
			P_Mul( T, Wa[a], T );
			P_Mul( Wa[i], T, Wq[i] );
			P_Mul( Wa[i], Wa[i], Ri );
			VectorSubtract( Pq[i], Pq[a], d );
			P_Apply( d, T, d );
			VectorAdd( Pa[a], d, Pa[i] );
		}
		else
		{
			P_Mul( Wa[i], Wq[i], Ri );
			VectorCopy( Pq[i], Pa[i] );
		}
	}

	// cloth bones: where the animation alone has them, from their body bone and where they hang from it at rest - not
	// read back (a turn put on a bone shows in its bolt a frame late: reading the cloth bones back fed the cloth's own
	// turns into where it should hang, and it stuttered). G2API_GetBoltMatrix's frames are the GLA's turned a quarter
	// round z: W(GLA) = W(bolt) X
	{
		float	X[3][3] = { { 0, -1, 0 }, { 1, 0, 0 }, { 0, 0, 1 } }, Xt[3][3], Wg[3][3], T[3][3];
		float	ms_ = cent->modelScale[0] > 0 ? cent->modelScale[0] : 1.0f;
		vec3_t	o;
		int		j;
		P_Transpose( Xt, X );
		for ( j = 0; j < s->numCloth; j++ )
		{
			int m = s->clothM[j], ma = s->clothAnchorM[j];
			if ( m < 0 || ma < 0 )
			{
				continue;
			}
			P_Mul( Wg, Wa[ma], X );
			P_Apply( o, Wg, s->clothOff[j] );
			VectorMA( Pa[ma], ms_, o, Pa[m] );
			P_Mul( T, Wg, s->clothRel[j] );
			P_Mul( Wa[m], T, Xt );
		}
	}

	// SWTOR cloth: its particles a step on (each cloth bone turns to the ones hanging from it, below) - when simulated
	// (cg_clothSim: off, it hangs as its animation has it - the owner's choice for now)
	if ( s->numCloth && ( cg_poseLayers.integer & 64 ) && cg_clothSim.integer )
	{
		clothPushes = 0;
		P_Cloth( cent, pe, s, Pa, Wa, dt );
	}

	// where it wants to look (relative to its body), eased there
	alert =( cent->currentState.eFlags2 & EF2_ALERTED ) ? qtrue : qfalse;
	speed = sqrt( cent->currentState.pos.trDelta[0] * cent->currentState.pos.trDelta[0]
				  + cent->currentState.pos.trDelta[1] * cent->currentState.pos.trDelta[1] );
	// (moving or standing decides which layer turns its body - the walk's twist or ad_body_*: a stop-and-go flipped
	// that every few frames, its body's share of the look jumping 0 - 40% and back: it nodded. Now with a margin, and
	// the shares eased over)
	if ( pe->moving ? speed < 10 : speed > 30 )
	{
		pe->moving = !pe->moving;
	}
	moving = pe->moving;
	{
		float want = moving ? 1.0f : 0.0f, k = dt * 4 > 1 ? 1 : dt * 4;
		pe->moveW += ( want - pe->moveW ) * k;
		if ( fabs( want - pe->moveW ) < 0.01f ) pe->moveW = want;
	}
	// (nothing to look at: the way it faces - its legs may still be stepping round to it: its upper body is there first)
	wantYaw = AngleNormalize180( cent->lerpAngles[YAW] - rootAngles[YAW] );
	if ( cent->currentState.eType == ET_PLAYER && num < MAX_CLIENTS )
	{	// (a player: where it aims - up and down as well, as the game's own players bend their spine to their view)
		wantPitch = AngleNormalize180( cent->lerpAngles[PITCH] );
	}
	if ( cent->currentState.hasLookTarget && cent->currentState.lookTarget >= 0 && cent->currentState.lookTarget < ENTITYNUM_WORLD
		&& cent->currentState.lookTarget != num && n > 0 )
	{
		centity_t	*t = &cg_entities[cent->currentState.lookTarget];
		vec3_t		from, to, d;
		float		y;

		VectorCopy( Pa[0], from );
		for ( i = 0; i < s->numLook; i++ )		// (from its head)
		{
			int k;
			for ( k = 0; k < n; k++ )
			{
				if ( s->managed[k] == s->lookBone[i] )
				{
					VectorCopy( Pa[k], from );
				}
			}
		}
		if ( s->layers[PL_HEAD_YAW].add >= 0 )
		{
			poseAdd_t *ad = &s->adds[s->layers[PL_HEAD_YAW].add];
			int k;
			for ( k = 0; k < n; k++ )
			{
				if ( s->managed[k] == ad->bone[ad->numBones - 1] )
				{
					VectorCopy( Pa[k], from );
				}
			}
		}
		VectorCopy( t->lerpOrigin, to );
		to[2] += t->currentState.eType == ET_PLAYER || t->currentState.eType == ET_NPC ? 24 : 0;
		VectorSubtract( to, from, d );
		y = AngleNormalize180( RAD2DEG( atan2( d[1], d[0] ) ) - rootAngles[YAW] );
		if ( fabs( y ) < 130 )
		{
			wantYaw = y;
			wantPitch = -RAD2DEG( atan2( d[2], sqrt( d[0] * d[0] + d[1] * d[1] ) ) );
		}
	}
	if ( wantYaw > s->lookYaw * 1.6f ) wantYaw = s->lookYaw * 1.6f;
	if ( wantYaw < -s->lookYaw * 1.6f ) wantYaw = -s->lookYaw * 1.6f;
	{
		float pmax = s->lookPitch;
		if ( cent->currentState.eType == ET_PLAYER && num < MAX_CLIENTS )
		{	// (a player aims with it: as far as its pitch layers reach, body and head together)
			float reach = 0;
			int l, ls[2] = { PL_BODY_PITCH, PL_HEAD_PITCH };
			for ( l = 0; l < 2; l++ )
			{
				if ( s->layers[ls[l]].add >= 0 )
				{
					reach += fabs( s->layers[ls[l]].first ) > fabs( s->layers[ls[l]].last ) ? fabs( s->layers[ls[l]].first )
						: fabs( s->layers[ls[l]].last );
				}
			}
			if ( reach > pmax ) pmax = reach;
		}
		if ( wantPitch > pmax ) wantPitch = pmax;
		if ( wantPitch < -pmax ) wantPitch = -pmax;
	}
	{
		float step = 220 * dt, d1 = wantYaw - pe->yaw, d2 = wantPitch - pe->pitch;
		pe->yaw += d1 > step ? step : d1 < -step ? -step : d1;
		pe->pitch += d2 > step ? step : d2 < -step ? -step : d2;
	}
	if ( cg_poseTest.integer )
	{	// (tests: a set angle)
		pe->yaw = cg_poseTestYaw.value;
		pe->pitch = cg_poseTestPitch.value;
	}

	// a force power being cast (its upper body's animation one): the arm it reaches out with is aimed, eased in and out
	{
		int		shown = CG_TorsoAnimShown( cent ), clip = CG_SwtorCast_Arms( cent );	// clip: SWTOR's own cast is drawn (cg_swtorcast.c)
		qboolean	dual = (qboolean)( CG_DualLightningAnim( cent, cent->currentState.torsoAnim ) >= 0 );
		float	want = ( ( cg_poseLayers.integer & 256 ) && ( clip >= 0 ? clip : ( dual || P_CastAnim( shown ) ) )
						 && ( s->castArm[0] >= 0 || s->castArm[1] >= 0 ) ) ? 1.0f : 0.0f;
		float	k_ = dt * ( want > pe->castW ? 12.0f : 6.0f );
		if ( want > 0 )
		{	// (the game casts with its off hand - its left; a grip that throws with its right; both hands with both)
			pe->castArms = clip > 0 ? clip : ( shown == BOTH_FORCEGRIP3 || shown == BOTH_FORCEGRIP3THROW ) ? 2
				: ( dual || ( shown >= BOTH_FORCE_2HANDEDLIGHTNING && shown <= BOTH_FORCE_2HANDEDLIGHTNING_RELEASE ) ) ? 3 : 1;
		}
		pe->castW += ( want - pe->castW ) * ( k_ > 1 ? 1 : k_ );
		if ( fabs( want - pe->castW ) < 0.01f )
		{
			pe->castW = want;
		}
		if ( pe->castW <= 0 )
		{
			pe->castYaw[0] = pe->castYaw[1] = pe->castPitch[0] = pe->castPitch[1] = 0;
		}
	}

	// a gun held (not while casting) - the game's own or one of its own, on its hand tag: its upper body turned so its
	// barrel points where it aims - SWTOR's gun animations hold it at their own angle (6 - 12 degrees up), looking up or
	// down it stayed there. Found by feedback: the barrel as drawn (its *flash tag's axis that runs from its grip towards
	// its muzzle; it shows last frame's turn) against the aim, half of what is left added each frame
	{
		const weaponDef_t	*wd_ = CG_EntWeaponDef( cent );
		qboolean			us_ = (qboolean)( cent->currentState.number == cg.predictedPlayerState.clientNum );
		int					ta_ = us_ ? cg.predictedPlayerState.torsoAnim : cent->currentState.torsoAnim;
		int					wp_ = us_ ? cg.predictedPlayerState.weapon : cent->currentState.weapon;
		qboolean			gun_ = (qboolean)( wp_ > WP_SABER && wp_ < WP_NUM_WEAPONS && wp_ != WP_THERMAL && wp_ != WP_TRIP_MINE
											   && wp_ != WP_DET_PACK && wp_ != WP_EMPLACED_GUN && wp_ != WP_TURRET );
		qboolean			drawing = (qboolean)( ta_ >= TORSO_DROPWEAP1 && ta_ <= TORSO_RAISEWEAP4 );	// (not while it draws or puts it away)
		const char			*shownNm = BG_AnimNameOf( cent->localAnimIndex, CG_TorsoAnimShown( cent ) );
		qboolean			holding = (qboolean)( strstr( shownNm, "pistol_" ) || strstr( shownNm, "rifle_" ) || strstr( shownNm, "bfg_" ) );
		// (only while its upper body holds the gun - SWTOR's gun sets: an idle that lowers it, a fidget, an emote has
		// its own pose; aimed then, the turn leant it far back, 2026-11-30)
		float				want = ( gun_ && !drawing && holding && s->torsoM >= 0 && ( cg_poseLayers.integer & 2048 )
									 && pe->castW <= 0 && cent->ghoul2 && trap->G2API_HasGhoul2ModelOnIndex( &cent->ghoul2, 1 ) ) ? 1.0f : 0.0f;
		float				k_ = dt * 8;

		if ( cg_poseDebug.integer == 11 && want <= 0 && !( cg.clientFrame % 30 ) && num == cg.predictedPlayerState.clientNum )
		{
			Com_Printf( "gun %i: not aimed - def %s, drawing %i, torso bone %i, cast %.2f, gun model %i (weapon %i, bits %i)\n", num,
				wd_ ? wd_->name : "-", drawing, s->torsoM, pe->castW, cent->ghoul2 ? trap->G2API_HasGhoul2ModelOnIndex( &cent->ghoul2, 1 ) : -1,
				cg.predictedPlayerState.weapon, WEAPONDEF_OF( cg.predictedPlayerState.holocronBits ) );
		}

		pe->gunW += ( want - pe->gunW ) * ( k_ > 1 ? 1 : k_ );
		if ( fabs( want - pe->gunW ) < 0.01f )
		{
			pe->gunW = want;
		}
		if ( want > 0 && dt > 0 )
		{
			int			fb = trap->G2API_AddBolt( cent->ghoul2, 1, "*flash" );
			mdxaBone_t	fm;
			if ( fb >= 0 && trap->G2API_GetBoltMatrix( cent->ghoul2, 1, fb, &fm, rootAngles, cent->lerpOrigin, cg.time,
					cgs.gameModels, cent->modelScale ) )
			{
				vec3_t	barrel, aim, d_;
				int		hb = trap->G2API_AddBolt( cent->ghoul2, 0, "*r_hand" ), c, best = 1;
				float	bd = 0;
				mdxaBone_t hm;
				// (its barrel: of the tag's three axes (as G2API_GetBoltMatrix reads them - which one depends on how the
				// gun's model made it: a SWTOR export's own models had the second, 2026-11-30), the one nearest its grip
				// -> muzzle, the hand tag's origin to the tag's; the muzzle sits a little above the barrel's line)
				VectorSet( d_, 0, 0, 0 );
				if ( hb >= 0 && trap->G2API_GetBoltMatrix( cent->ghoul2, 0, hb, &hm, rootAngles, cent->lerpOrigin, cg.time,
						cgs.gameModels, cent->modelScale ) )
				{
					VectorSet( d_, fm.matrix[0][3] - hm.matrix[0][3], fm.matrix[1][3] - hm.matrix[1][3], fm.matrix[2][3] - hm.matrix[2][3] );
				}
				for ( c = 0; c < 3; c++ )
				{
					float dd = fm.matrix[0][c] * d_[0] + fm.matrix[1][c] * d_[1] + fm.matrix[2][c] * d_[2];
					if ( fabs( dd ) > fabs( bd ) )
					{
						bd = dd;
						best = c;
					}
				}
				VectorSet( barrel, fm.matrix[0][best], fm.matrix[1][best], fm.matrix[2][best] );
				if ( bd < 0 )
				{
					VectorScale( barrel, -1, barrel );
				}
				if ( VectorNormalize( barrel ) > 0.1f )
				{
					float ey, ep, g = dt * 12 > 0.5f ? 0.5f : dt * 12;
					AngleVectors( cent->lerpAngles, aim, NULL, NULL );
					ey = AngleNormalize180( RAD2DEG( atan2( aim[1], aim[0] ) ) - RAD2DEG( atan2( barrel[1], barrel[0] ) ) );
					ep = RAD2DEG( asin( aim[2] > 1 ? 1 : aim[2] < -1 ? -1 : aim[2] ) )
						- RAD2DEG( asin( barrel[2] > 1 ? 1 : barrel[2] < -1 ? -1 : barrel[2] ) );
					if ( cg_poseDebug.integer == 12 )
					{//(tests: the turn held at cg_poseTestYaw / cg_poseTestPitch - where does the barrel go?)
						float	ry = DEG2RAD( rootAngles[YAW] ), c_ = cos( ry ), s_ = sin( ry );
						pe->gunAccYaw = cg_poseTestYaw.value;
						pe->gunAccPitch = cg_poseTestPitch.value;
						if ( !( cg.clientFrame % 20 ) )
						{
							Com_Printf( "guntest %i: turned %.0f %.0f: barrel off its aim %.1f %.1f; in its body's frame (front left up): c0 %.2f %.2f %.2f c1 %.2f %.2f %.2f c2 %.2f %.2f %.2f; root %.0f aim %.0f %.0f\n",
								num, pe->gunAccYaw, pe->gunAccPitch, ey, ep,
								fm.matrix[0][0] * c_ + fm.matrix[1][0] * s_, -fm.matrix[0][0] * s_ + fm.matrix[1][0] * c_, fm.matrix[2][0],
								fm.matrix[0][1] * c_ + fm.matrix[1][1] * s_, -fm.matrix[0][1] * s_ + fm.matrix[1][1] * c_, fm.matrix[2][1],
								fm.matrix[0][2] * c_ + fm.matrix[1][2] * s_, -fm.matrix[0][2] * s_ + fm.matrix[1][2] * c_, fm.matrix[2][2],
								rootAngles[YAW], cent->lerpAngles[YAW], cent->lerpAngles[PITCH] );
							{
								float ( *W_ )[3] = Wq[s->torsoM];
								Com_Printf( "guntest torso (front left up): c0 %.2f %.2f %.2f c1 %.2f %.2f %.2f c2 %.2f %.2f %.2f\n",
									W_[0][0] * c_ + W_[1][0] * s_, -W_[0][0] * s_ + W_[1][0] * c_, W_[2][0],
									W_[0][1] * c_ + W_[1][1] * s_, -W_[0][1] * s_ + W_[1][1] * c_, W_[2][1],
									W_[0][2] * c_ + W_[1][2] * s_, -W_[0][2] * s_ + W_[1][2] * c_, W_[2][2] );
							}
						}
					}
					else
					{
						pe->gunAccYaw += ey * g;
						pe->gunAccPitch += ep * g;
					}
					pe->gunAccYaw = pe->gunAccYaw > 60 ? 60 : pe->gunAccYaw < -60 ? -60 : pe->gunAccYaw;
					pe->gunAccPitch = pe->gunAccPitch > 50 ? 50 : pe->gunAccPitch < -50 ? -50 : pe->gunAccPitch;	// (50: never leant far over)
					if ( cg_poseDebug.integer == 11 && !( cg.clientFrame % 10 ) )
					{
						Com_Printf( "gun %i (weapon %i): barrel (tag axis %c%i) off its aim %.1f %.1f, upper body turned %.1f %.1f\n",
							num, wp_, bd < 0 ? '-' : '+', best, ey, ep, pe->gunAccYaw, pe->gunAccPitch );
					}
				}
			}
		}
		else if ( pe->gunW <= 0 )
		{
			pe->gunAccYaw = pe->gunAccPitch = 0;
		}
		pe->gunYaw = pe->gunAccYaw * pe->gunW;
		pe->gunPitch = pe->gunAccPitch * pe->gunW;
	}

	// its other hand on a two-handed gun (any gun - SWTOR's, the game's - on any of its animations): the gun's point for
	// it (P_GunSupport), its arm bent to it in the bone pass below; where its hand closes, in its hand bone's frame
	if ( s->ikM[0] >= 0 && s->ikM[1] >= 0 && s->ikM[2] >= 0 )
	{
		qboolean	have = (qboolean)( pe->gunW > 0.5f && pe->castW <= 0 && ( cg_poseLayers.integer & 4096 )
									   && P_GunSupport( cent, rootAngles, qtrue, ikTarget ) );
		float		k_ = dt * 6;

		pe->ikW += ( ( have ? 1.0f : 0.0f ) - pe->ikW ) * ( k_ > 1 ? 1 : k_ );
		if ( pe->ikW < 0.01f )
		{
			pe->ikW = 0;
		}
		if ( have )
		{
			VectorCopy( ikTarget, pe->ikLast );
		}
		else
		{
			VectorCopy( pe->ikLast, ikTarget );
		}
		if ( pe->ikW > 0 && pe->lhandBolt >= 0 && trap->G2API_GetBoltMatrix( cent->ghoul2, 0, pe->lhandBolt, &m, rootAngles,
				cent->lerpOrigin, cg.time, cgs.gameModels, cent->modelScale ) )
		{
			float	Wt[3][3];
			vec3_t	d;
			int		h_ = s->ikM[2];
			VectorSet( d, m.matrix[0][3] - Pq[h_][0], m.matrix[1][3] - Pq[h_][1], m.matrix[2][3] - Pq[h_][2] );
			P_Transpose( Wt, Wq[h_] );
			P_Apply( pe->ikPalm, Wt, d );
		}
	}

	// its upper body on an animation of its own: how far its hips there are turned from its legs' (eased - the game
	// crossfades the animations), its upper body turned back by that
	{
		float	want = 0, tf, lf, k_ = dt * 10;
		if ( s->torsoM >= 0 && s->hipsNum > 0 && ( cg_poseLayers.integer & 512 )
			 && trap->G2API_GetBoneFrame( cent->ghoul2, s->boneName[s->torsoBone], cg.time, &tf, NULL, 0 )
			 && trap->G2API_GetBoneFrame( cent->ghoul2, "model_root", cg.time, &lf, NULL, 0 ) )
		{
			want = AngleNormalize180( P_HipYaw( s, tf ) - P_HipYaw( s, lf ) );
			if ( fabs( want ) > 90 )
			{	// (round past its side, in a spin: less and less, none at its back - it turned from one side's end of it to
				// the other's at once there)
				want = ( want > 0 ? 90 : -90 ) * P_Step( ( 180 - fabs( want ) ) / 90.0f );
			}
		}
		pe->torsoFix += AngleNormalize180( want - pe->torsoFix ) * ( k_ > 1 ? 1 : k_ );
		if ( fabs( want - pe->torsoFix ) < 0.05f )
		{
			pe->torsoFix = want;
		}
	}

	// which way its chest faces (from its shoulders, as the animation has them, and that turn back): its body's pitch
	// layer bends it about its chest's side - in a stance turned half round, about the model's side it twisted and
	// leant over instead
	pe->chestYaw = 0;
	if ( s->shoulderM[0] >= 0 && s->shoulderM[1] >= 0 )
	{
		vec3_t d;
		VectorSubtract( Pa[s->shoulderM[0]], Pa[s->shoulderM[1]], d );	// right shoulder to left: its front is d x up
		if ( d[0] * d[0] + d[1] * d[1] > 1e-2f )
		{
			pe->chestYaw = AngleNormalize180( RAD2DEG( atan2( -d[0], d[1] ) ) - rootAngles[YAW] + pe->torsoFix + pe->actionTwist );
		}
	}

	// (the model's own space into the world as it is drawn: Ghoul2 turns a model a quarter round - its GLA faces -Y,
	// G2API_GetBoltMatrix's identity is that turn - then by its yaw)
	{
		float c = cos( DEG2RAD( rootAngles[YAW] + 90.0f ) ), sn = sin( DEG2RAD( rootAngles[YAW] + 90.0f ) );
		G[0][0] = c;	G[0][1] = -sn;	G[0][2] = 0;
		G[1][0] = sn;	G[1][1] = c;	G[1][2] = 0;
		G[2][0] = 0;	G[2][1] = 0;	G[2][2] = 1;
	}
	// an action of its upper body's own (an attack, a cast - its shown animation not its legs'): its upper body turned
	// all the way to where it aims, the look layers left the rest (none) - an attack or a cast goes where the game has
	// it go, whichever way its legs run
	{
		float	want = 0, k_ = dt * 10;
		if ( ( cg_poseLayers.integer & 512 ) && s->torsoM >= 0 && CG_TorsoAnimShown( cent ) != cent->currentState.legsAnim )
		{
			want = AngleNormalize180( cent->lerpAngles[YAW] - rootAngles[YAW] );
			want = want > 100 ? 100 : want < -100 ? -100 : want;
		}
		pe->actionTwist += ( want - pe->actionTwist ) * ( k_ > 1 ? 1 : k_ );
		if ( fabs( want - pe->actionTwist ) < 0.05f )
		{
			pe->actionTwist = want;
		}
		lookYaw = pe->yaw - pe->actionTwist;
	}
	{	// (its body's pitch layer: about its chest's side - the model's space turned as its chest faces)
		float	Rz_[3][3];
		vec3_t	z_ = { 0, 0, 1 };
		P_AxisAngle( Rz_, z_, pe->chestYaw );
		P_Mul( Gp, G, Rz_ );
	}

	// each bone, parents first: what goes on it, and where that puts it
	for ( i = 0; i < n; i++ )
	{
		float	R[3][3], Wpre[3][3], T[3][3];
		vec3_t	Ppre;
		int		a = s->above[i], bone = s->managed[i], k;
		float	frame, scale, bodyYaw, bodyPitch, headYaw, headPitch, spineTurn;

		if ( a >= 0 )
		{	// carried by what is above: Wn(A) Wa(A)^-1 Wa
			vec3_t d;
			P_Transpose( T, Wa[a] );
			P_Mul( T, Wn[a], T );
			P_Mul( Wpre, T, Wa[i] );
			VectorSubtract( Pa[i], Pa[a], d );
			P_Apply( d, T, d );
			VectorAdd( Pn[a], d, Ppre );
		}
		else
		{
			memcpy( Wpre, Wa[i], sizeof( Wpre ) );
			VectorCopy( Pa[i], Ppre );
		}
		P_Ident( R );

		// the body takes a share of a big turn, the head the rest. Moving: as SWTOR's locomotion network - its legs go
		// the way it moves, its upper body turns back to what it looks at (ad_mv_*_forward_yaw / ad_mv_*_back_yaw by
		// that angle); standing: ad_body_yaw
		bodyYaw = 0;
		bodyPitch = 0;
		if ( pe->moveW > 0 )
		{
			vec3_t	f, vel;
			int		mv;

			AngleVectors( rootAngles, f, NULL, NULL );
			VectorCopy( cent->currentState.pos.trDelta, vel );
			mv = DotProduct( f, vel ) < 0 ? ( speed > 160 ? PL_RUN_BACK_YAW : PL_WALK_BACK_YAW )
										: ( speed > 160 ? PL_RUN_YAW : PL_WALK_YAW );
			if ( s->layers[mv].add < 0 )
			{
				mv = mv == PL_RUN_BACK_YAW ? PL_WALK_BACK_YAW : mv == PL_RUN_YAW ? PL_WALK_YAW : mv;
			}
			if ( s->layers[mv].add >= 0 && ( cg_poseLayers.integer & 16 ) )
			{
				poseLayer_t *L = &s->layers[mv];
				float lo = L->first < L->last ? L->first : L->last, hi = L->first < L->last ? L->last : L->first;
				float mvYaw = lookYaw < lo ? lo : lookYaw > hi ? hi : lookYaw;	// (as far as it twists; the head the rest)

				if ( P_AimFrame( s, mv, mvYaw, &frame, &scale ) )
				{
					P_AddSample( s, L->add, frame, pe->moveW, bone, R, Wpre, G );
				}
				bodyYaw += mvYaw * pe->moveW;
			}
		}
		if ( pe->moveW < 1 )
		{
			float	w = 1 - pe->moveW;
			int		by = alert && s->layers[PL_CB_BODY_YAW].add >= 0 ? PL_CB_BODY_YAW : PL_BODY_YAW;
			int		bp = alert && s->layers[PL_CB_BODY_PITCH].add >= 0 ? PL_CB_BODY_PITCH : PL_BODY_PITCH;
			if ( s->layers[by].add >= 0 && ( cg_poseLayers.integer & 4 ) )
			{
				float a = lookYaw * 0.35f;
				if ( P_AimFrame( s, by, a, &frame, &scale ) )
				{
					P_AddSample( s, s->layers[by].add, frame, scale * w, bone, R, Wpre, G );
				}
				bodyYaw += a * w;
			}
			if ( s->layers[bp].add >= 0 && ( cg_poseLayers.integer & 8 ) )
			{
				// (a player's spine bends with its aim - the body its layer's share of the whole reach, ~4/7; an NPC
				// glancing at something mostly with its head)
				float a = pe->pitch * ( cent->currentState.eType == ET_PLAYER && num < MAX_CLIENTS ? 0.57f : 0.4f );
				if ( P_AimFrame( s, bp, a, &frame, &scale ) )
				{
					P_AddSample( s, s->layers[bp].add, frame, scale * w * ( 1 - pe->gunW ), bone, R, Wpre, Gp );
				}
				bodyPitch += a * w * ( 1 - pe->gunW );	// (a gun held: its aim turns it instead)
			}
		}
		headYaw = lookYaw - bodyYaw - pe->gunYaw;			// (its gun's aim turned its head with its upper body)
		headPitch = pe->pitch - bodyPitch + pe->gunPitch;
		if ( ( cg_poseLayers.integer & 1 ) && s->layers[PL_HEAD_YAW].add >= 0 && P_AimFrame( s, PL_HEAD_YAW, headYaw, &frame, &scale ) )
		{
			P_AddSample( s, s->layers[PL_HEAD_YAW].add, frame, scale, bone, R, Wpre, G );
		}
		if ( ( cg_poseLayers.integer & 2 ) && s->layers[PL_HEAD_PITCH].add >= 0 && P_AimFrame( s, PL_HEAD_PITCH, headPitch, &frame, &scale ) )
		{
			P_AddSample( s, s->layers[PL_HEAD_PITCH].add, frame, scale, bone, R, Wpre, G );
		}
		for ( k = 0; k < s->numLook; k++ )
		{	// (by hand: turned about the world's up and its body's side, its share of it)
			if ( s->lookBone[k] == bone && s->layers[PL_HEAD_YAW].add < 0 && ( cg_poseLayers.integer & 128 ) )
			{
				float	D[3][3], P[3][3], L[3][3], M[3][3];
				vec3_t	up = { 0, 0, 1 }, side;
				float	ry = DEG2RAD( rootAngles[YAW] + headYaw * s->lookShare[k] );

				side[0] = sin( ry );
				side[1] = -cos( ry );
				side[2] = 0;
				P_AxisAngle( D, up, headYaw * s->lookShare[k] );
				P_AxisAngle( P, side, -headPitch * s->lookShare[k] );
				P_Mul( D, P, D );
				P_Mul( M, Wpre, R );				// in the bone's frame: M^-1 D M
				P_Transpose( L, M );
				P_Mul( L, L, D );
				P_Mul( L, L, M );
				P_Mul( R, R, L );
			}
		}

		// its upper body playing an animation of its own over its legs' (a cast, an attack, a stance while it runs):
		// turned back to how that animation's own hips had it (hips.dat) - its legs' hips carry it. SWTOR turns its hips
		// round in a stance or a cast: an upper body made over hips turned 55 degrees right, carried by a run's square
		// ones, faced - and cast - 55 degrees off to its left
		// (along its spine, a share at each bone of it: all of it at the waist, then turned back by the animation's own
		// spine, its body kinked there - a running attack looked angular)
		if ( pe->torsoFix != 0 || pe->actionTwist != 0 )
		{
			float	share = ( i == s->torsoM && s->spineBone[0] < 0 && s->spineBone[1] < 0 && s->spineBone[2] < 0
							  && s->spineBone[3] < 0 ) ? 1.0f : 0.0f;

			for ( k = 0; k < 4; k++ )
			{
				if ( i == s->spineM[k] )
				{
					share = s->spineShare[k];
				}
			}
			spineTurn = share * ( pe->torsoFix + pe->actionTwist );
		}
		else
		{
			spineTurn = 0;
		}
		if ( spineTurn != 0 )
		{
			float	M[3][3], L[3][3], D[3][3];
			vec3_t	up = { 0, 0, 1 };

			P_AxisAngle( D, up, spineTurn );
			P_Mul( M, Wpre, R );
			P_Transpose( L, M );
			P_Mul( L, L, D );
			P_Mul( L, L, M );
			P_Mul( R, R, L );
		}

		// a gun held: its upper body turned (at the torso bone: both hands stay on it) by the turn found above - round
		// the world's up, then up or down round its side (the aim's)
		if ( i == s->torsoM && pe->gunW > 0 && ( pe->gunYaw != 0 || pe->gunPitch != 0 ) )
		{
			float	M[3][3], L[3][3], D[3][3], P[3][3];
			vec3_t	up = { 0, 0, 1 }, side;
			float	ay = cent->lerpAngles[YAW];

			P_AxisAngle( D, up, pe->gunYaw );
			side[0] = sin( DEG2RAD( ay ) );
			side[1] = -cos( DEG2RAD( ay ) );
			side[2] = 0;
			P_AxisAngle( P, side, pe->gunPitch );
			P_Mul( D, P, D );
			P_Mul( M, Wpre, R );
			P_Transpose( L, M );
			P_Mul( L, L, D );
			P_Mul( L, L, M );
			P_Mul( R, R, L );
			if ( cg_poseDebug.integer == 12 && ( cg.clientFrame % 20 ) < 3 )
			{//(tests: the torso as worked out, before and after the gun's turn, in its body's frame)
				float	ry = DEG2RAD( rootAngles[YAW] ), c_ = cos( ry ), s_ = sin( ry ), A[3][3];
				int		q;
				vec3_t	an;
				P_ToAngles( R, an );
				Com_Printf( "guntest frame %i: R angles %.1f %.1f %.1f, Wa %.2f %.2f %.2f / %.2f %.2f %.2f; ", cg.clientFrame,
					an[0], an[1], an[2], Wa[i][0][0] * c_ + Wa[i][1][0] * s_, -Wa[i][0][0] * s_ + Wa[i][1][0] * c_, Wa[i][2][0],
					Wa[i][0][2] * c_ + Wa[i][1][2] * s_, -Wa[i][0][2] * s_ + Wa[i][1][2] * c_, Wa[i][2][2] );
				P_Mul( A, Wpre, R );
				for ( q = 0; q < 3; q++ )
				{
					float ( *W_ )[3] = q == 2 ? A : q ? M : Wpre;
					Com_Printf( "%s: c0 %.2f %.2f %.2f c1 %.2f %.2f %.2f c2 %.2f %.2f %.2f%s",
						q == 2 ? "after" : q ? "before" : "Wpre",
						W_[0][0] * c_ + W_[1][0] * s_, -W_[0][0] * s_ + W_[1][0] * c_, W_[2][0],
						W_[0][1] * c_ + W_[1][1] * s_, -W_[0][1] * s_ + W_[1][1] * c_, W_[2][1],
						W_[0][2] * c_ + W_[1][2] * s_, -W_[0][2] * s_ + W_[1][2] * c_, W_[2][2], q == 2 ? "" : "; " );
				}
				Com_Printf( " (side %.2f %.2f, yaw %.0f)\n", side[0], side[1], ay );
			}
		}

		// its other hand onto the gun: its upper arm turned at its shoulder, then its forearm at its elbow, so the point
		// where its hand closes (its *l_hand) comes to the gun's (P_TwoBoneIK, its elbow bending the way it bends) - its
		// arm as the bones above have carried it (its upper body turned to aim ...)
		if ( pe->ikW > 0 && i == s->ikM[0] )
		{
			float	T[3][3], Wt[3][3], Hf[3][3], DU[3][3], M[3][3], L[3][3];
			vec3_t	S, E0, H0, P0, d, tgt;
			int		f_ = s->ikM[1], h_ = s->ikM[2];

			P_Transpose( Wt, Wa[i] );
			P_Mul( T, Wpre, Wt );				// (what the bones above did to it)
			VectorCopy( Ppre, S );
			VectorSubtract( Pa[f_], Pa[i], d );
			P_Apply( d, T, d );
			VectorAdd( S, d, E0 );
			VectorSubtract( Pa[h_], Pa[i], d );
			P_Apply( d, T, d );
			VectorAdd( S, d, H0 );
			P_Mul( Hf, T, Wa[h_] );
			P_Apply( d, Hf, pe->ikPalm );
			VectorAdd( H0, d, P0 );
			VectorSubtract( ikTarget, P0, d );
			VectorMA( P0, pe->ikW, d, tgt );
			if ( P_TwoBoneIK( S, E0, P0, tgt, DU, ikDF ) )
			{
				P_Mul( M, Wpre, R );
				P_Transpose( L, M );
				P_Mul( L, L, DU );
				P_Mul( L, L, M );
				P_Mul( R, R, L );
				ikHave = qtrue;
				if ( cg_poseDebug.integer == 14 && !( cg.clientFrame % 20 ) )
				{
					vec3_t	pd;
					float	Wh[3][3];
					P_Apply( pd, Wq[h_], pe->ikPalm );		// (where its hand closes as drawn: last frame's turn on it)
					VectorAdd( Pq[h_], pd, pd );
					memset( Wh, 0, sizeof( Wh ) );
					Com_Printf( "arm ik %i: hand %.1f from the gun's grip by its animation, %.1f as drawn, reach %.1f (weight %.2f)\n",
						num, Distance( P0, ikTarget ), Distance( pd, ikTarget ), Distance( S, ikTarget ), pe->ikW );
				}
			}
		}
		if ( ikHave && i == s->ikM[1] )
		{
			float	M[3][3], L[3][3];
			P_Mul( M, Wpre, R );
			P_Transpose( L, M );
			P_Mul( L, L, ikDF );
			P_Mul( L, L, M );
			P_Mul( R, R, L );
		}

		// a force power cast: the arm it casts with turns at its shoulder from where the animation casts - its front, as
		// its upper body is turned (to its own hips, to its aim), level, its spine bent its share of the aim - to where it
		// aims, the crosshair: up and down, and round as far as its upper body did not turn. The animation's own hand
		// kept (SWTOR casts some from the hip, some reaching out); its shoulder's blend bone half as far
		for ( k = 0; k < 2 && pe->castW > 0; k++ )
		{
			if ( i == s->castArmM[k] && ( pe->castArms & ( 1 << k ) ) )
			{
				float	M[3][3], L[3][3], D[3][3], P[3][3], yr, dy, de, w = pe->castW;
				vec3_t	up = { 0, 0, 1 }, side;

				yr = rootAngles[YAW] + pe->actionTwist;
				dy = AngleNormalize180( cent->lerpAngles[YAW] - yr );
				de = bodyPitch - AngleNormalize180( cent->lerpAngles[PITCH] );		// (up +; pitch is + down)
				dy = ( dy > 110 ? 110 : dy < -110 ? -110 : dy ) * w;
				de = ( de > 80 ? 80 : de < -80 ? -80 : de ) * w;
				P_AxisAngle( D, up, dy );			// round the world's up, then up or down round its side
				side[0] = sin( DEG2RAD( yr + dy ) );
				side[1] = -cos( DEG2RAD( yr + dy ) );
				side[2] = 0;
				P_AxisAngle( P, side, de );
				P_Mul( D, P, D );
				P_Mul( M, Wpre, R );
				P_Transpose( L, M );
				P_Mul( L, L, D );
				P_Mul( L, L, M );
				P_Mul( R, R, L );
				pe->castYaw[k] = dy;
				pe->castPitch[k] = de;
				pe->castSide[k] = yr + dy;
				if ( cg_poseDebug.integer == 10 && !( cg.clientFrame % 10 ) )
				{
					Com_Printf( "cast %i arm %i: anim %i shown %i w %.2f -> turned yaw %.1f pitch %.1f (root %.0f view %.0f %.0f; upper body to its hips %.1f, to its aim %.1f, spine %.1f)\n",
						num, k, cent->currentState.torsoAnim, CG_TorsoAnimShown( cent ), w, pe->castYaw[k], pe->castPitch[k],
						rootAngles[YAW], cent->lerpAngles[YAW], cent->lerpAngles[PITCH], pe->torsoFix, pe->actionTwist, bodyPitch );
				}
			}
			else if ( bone == s->castBlend[k] && ( pe->castYaw[k] != 0 || pe->castPitch[k] != 0 ) )
			{
				float	M[3][3], L[3][3], D[3][3], P[3][3];
				vec3_t	up = { 0, 0, 1 }, side;
				float	sy = pe->castSide[k] - pe->castYaw[k] * 0.5f;

				P_AxisAngle( D, up, pe->castYaw[k] * 0.5f );
				side[0] = sin( DEG2RAD( sy ) );
				side[1] = -cos( DEG2RAD( sy ) );
				side[2] = 0;
				P_AxisAngle( P, side, pe->castPitch[k] * 0.5f );
				P_Mul( D, P, D );
				P_Mul( M, Wpre, R );
				P_Transpose( L, M );
				P_Mul( L, L, D );
				P_Mul( L, L, M );
				P_Mul( R, R, L );
			}
		}

		// a flinch playing
		if ( pe->flinch >= 0 && ( cg_poseLayers.integer & 32 ) )
		{
			poseAdd_t *fa = &s->adds[s->layers[pe->flinch].add];
			float f = ( cg.time - pe->flinchStart ) * 0.001f * fa->fps;
			if ( f >= fa->numFrames - 1 )
			{
				if ( i == n - 1 )
				{
					pe->flinch = -1;
				}
			}
			else
			{
				P_AddSample( s, s->layers[pe->flinch].add, f, 1.0f, bone, R, Wpre, G );
			}
		}

		// SWTOR cloth: a cloth bone turns so that the particles hanging from it are where the cloth has them (its
		// children's places as this bone now carries them -> where the cloth has them, the turn between)
		if ( s->clothOfM[i] == 0 && ( cg_clothTest.integer & 64 ) )
		{//(tests: the first cloth bone turned 30 degrees round its axis cg_poseTestYaw (0 x, 1 y, 2 z) - what does the
		 //engine make of it? the check, cg_poseDebug 3, reads it back)
			vec3_t	ax = { 0, 0, 0 };
			float	Rt[3][3];
			int		k_ = cg_poseTestYaw.integer;
			ax[k_ < 0 || k_ > 2 ? 0 : k_] = 1;
			P_AxisAngle( Rt, ax, cg_poseTestPitch.value != 0 ? 30 * sin( cg.time * 0.004f ) : 30 );	// (changing each frame?)
			P_Mul( R, R, Rt );
		}
		else if ( s->clothOfM[i] >= 0 && pe->clothSet && ( cg_poseLayers.integer & 64 ) && cg_clothSim.integer
				  && !( cg_clothTest.integer & 1 ) )
		{
			int		ci = s->clothOfM[i], c, nk = 0;
			vec3_t	want, rest, d, axis;
			float	M[3][3], T2[3][3], L[3][3], Rw[3][3], dot, ang;

			VectorClear( want );
			VectorClear( rest );
			P_Mul( M, Wpre, R );
			P_Transpose( T2, Wa[i] );
			P_Mul( T2, M, T2 );						// (M Wa^-1: how this bone is turned from where the animation had it)
			for ( c = 0; c < s->numCloth; c++ )
			{
				int mc = s->clothM[c];
				if ( s->cloth[c].parent != ci || mc < 0 )
				{
					continue;
				}
				VectorSubtract( Pa[mc], Pa[i], d );
				P_Apply( d, T2, d );
				VectorAdd( rest, d, rest );
				VectorSubtract( pe->cx[c], Ppre, d );
				VectorAdd( want, d, want );
				nk++;
			}
			if ( nk > 0 && VectorNormalize( rest ) > 1e-3f && VectorNormalize( want ) > 1e-3f )
			{
				dot = DotProduct( rest, want );
				dot = dot > 1 ? 1 : dot < -1 ? -1 : dot;
				ang = RAD2DEG( acos( dot ) );
				CrossProduct( rest, want, axis );
				if ( ang > 0.05f && VectorLength( axis ) > 1e-6f )
				{
					if ( ang > 150 )
					{
						ang = 150;
					}
					P_AxisAngle( Rw, axis, ang );
					P_Transpose( L, M );				// in the bone's frame
					P_Mul( L, L, Rw );
					P_Mul( L, L, M );
					P_Mul( R, R, L );
				}
			}
		}

		// a physics bone: where its tip would be, the tip trailing there on a spring
		if ( s->physOf[i] >= 0 && ( cg_poseLayers.integer & 64 ) )
		{
			posePhys_t	*ph = &s->phys[s->physOf[i]];
			int			pi = s->physOf[i];
			float		M[3][3], L[3][3], Rw[3][3];
			vec3_t		target, tipNow, toT, toX, axis, g;
			float		len, ang, k_ = ph->w * ph->w, c_ = 2 * ph->damping * ph->w, h, left;

			P_Mul( M, Wpre, R );
			if ( !ph->modelTip )
			{//(old exports: in the bone's own frame)
				P_Apply( target, M, ph->tip );
				if ( cent->modelScale[0] > 0 )
				{
					VectorScale( target, cent->modelScale[0], target );
				}
				VectorAdd( target, Ppre, target );
			}
			else if ( s->physChildM[pi] >= 0 )
			{//its child, where the animation has it, carried as this bone now is: (M Wa^-1) (Pa(child) - Pa)
				float	T2[3][3];
				vec3_t	d;
				int		c = s->physChildM[pi];
				P_Transpose( T2, Wa[i] );
				P_Mul( T2, M, T2 );
				VectorSubtract( Pa[c], Pa[i], d );
				P_Apply( d, T2, d );
				VectorAdd( Ppre, d, target );
			}
			else if ( a >= 0 && s->physOf[a] >= 0 )
			{//the last of a chain: on as far again the way the one above it points it
				vec3_t d;
				VectorSubtract( Ppre, Pn[a], d );
				if ( VectorNormalize( d ) < 1e-3f )
				{
					VectorSet( d, 0, 0, -1 );
				}
				VectorMA( Ppre, VectorLength( ph->tip ) * ( cent->modelScale[0] > 0 ? cent->modelScale[0] : 1.0f ), d, target );
			}
			else if ( !ph->cloth )
			{//(a single swinging part on a bone that does not swing - an ear: no way to know where it points in the
			 //game's own bone axes; it goes with its bone)
				goto noPhys;
			}
			else
			{//a cloth hem: where it hangs at rest, turned as the body is (the model's own space into the world)
				P_Apply( target, G, ph->tip );
				if ( cent->modelScale[0] > 0 )
				{
					VectorScale( target, cent->modelScale[0], target );
				}
				VectorAdd( target, Ppre, target );
			}
			len = Distance( target, Ppre );
			if ( !pe->physSet[pi] || Distance( pe->x[pi], target ) > len * 3 + 32 || dt <= 0 )
			{
				if ( !pe->physSet[pi] || Distance( pe->x[pi], target ) > len * 3 + 32 )
				{
					VectorCopy( target, pe->x[pi] );
					VectorClear( pe->v[pi] );
				}
				pe->physSet[pi] = qtrue;
			}
			else
			{
				VectorSet( g, 0, 0, -ph->gravity );
				for ( left = dt; left > 0; left -= h )
				{
					vec3_t acc;
					h = left > 0.008f ? 0.008f : left;
					VectorSubtract( target, pe->x[pi], acc );
					VectorScale( acc, k_, acc );
					VectorMA( acc, -c_, pe->v[pi], acc );
					VectorAdd( acc, g, acc );
					VectorMA( pe->v[pi], h, acc, pe->v[pi] );
					VectorMA( pe->x[pi], h, pe->v[pi], pe->x[pi] );
				}
			}
			// (it hangs: as far from its bone as the tip is, and no further round than it may swing)
			VectorSubtract( target, Ppre, toT );
			VectorSubtract( pe->x[pi], Ppre, toX );
			if ( VectorNormalize( toX ) > 1e-3f && VectorNormalize( toT ) > 1e-3f )
			{
				ang = RAD2DEG( acos( DotProduct( toT, toX ) > 1 ? 1 : DotProduct( toT, toX ) < -1 ? -1 : DotProduct( toT, toX ) ) );
				CrossProduct( toT, toX, axis );
				if ( ang > ph->maxAngle )
				{
					float	Rc[3][3];
					vec3_t	clamped;
					P_AxisAngle( Rc, axis, ph->maxAngle );
					P_Apply( clamped, Rc, toT );
					VectorMA( Ppre, len, clamped, pe->x[pi] );
					VectorScale( pe->v[pi], 0.6f, pe->v[pi] );
					ang = ph->maxAngle;
				}
				else
				{
					VectorMA( Ppre, len, toX, pe->x[pi] );
				}
				P_AxisAngle( Rw, axis, ang );
				P_Transpose( L, M );				// in the bone's frame
				P_Mul( L, L, Rw );
				P_Mul( L, L, M );
				P_Mul( R, R, L );
			}
			(void)tipNow;
		}
noPhys:

		if ( R[0][0] != R[0][0] || R[1][1] != R[1][1] || R[2][2] != R[2][2] || R[0][1] != R[0][1] )
		{	// (never put a broken turn on a bone - say where it came from, once)
			static int told;
			if ( told++ < 3 )
			{
				Com_Printf( S_COLOR_YELLOW "pose %i: bad turn on %s (W %.2f %.2f %.2f, G %.2f, yaw %.1f pitch %.1f)\n", num,
					s->boneName[bone], Wpre[0][0], Wpre[1][1], Wpre[2][2], G[0][0], pe->yaw, pe->pitch );
			}
			P_Ident( R );
		}
		P_Ortho( R );
		memcpy( pe->R[i], R, sizeof( R ) );
		P_Mul( Wn[i], Wpre, R );
		VectorCopy( Ppre, Pn[i] );
	}

	// on the bones
	for ( i = 0; i < n; i++ )
	{
		vec3_t	angles;
		float	Rs[3][3];
		memcpy( Rs, pe->R[i], sizeof( Rs ) );
		if ( cg_poseFrame.integer != 1 )
		{	// the engine turns a bone in its GLA frame, a quarter round z from G2API_GetBoltMatrix's - the frame every
			// turn here is worked out in: what it is given, C, turns the bone X C X^T as its bolt reads it (measured
			// 2026-11-30: a torso pitched 30 degrees came out rolled). So it gets X^T R X. A turn round the bone's own z
			// is the same either way - why turns round the world's up always looked right. (tests: 1 = R as it is,
			// the old way; 2 = X R X^T)
			float X[3][3] = { { 0, -1, 0 }, { 1, 0, 0 }, { 0, 0, 1 } }, Xt[3][3], T[3][3];
			P_Transpose( Xt, X );
			if ( cg_poseFrame.integer != 2 )
			{
				P_Mul( T, Xt, pe->R[i] );
				P_Mul( Rs, T, X );
			}
			else
			{
				P_Mul( T, X, pe->R[i] );
				P_Mul( Rs, T, Xt );
			}
		}
		P_ToAngles( Rs, angles );
		trap->G2API_SetBoneAngles( cent->ghoul2, 0, s->boneName[s->managed[i]], angles, BONE_ANGLES_POSTMULT,
			POSITIVE_Z, NEGATIVE_Y, POSITIVE_X, cgs.gameModels, 0, cg.time );
	}
	pe->applied = qtrue;
	if ( cg_poseDebug.integer == 3 && !( cg.clientFrame % 30 ) )
	{	// (tests: read the bones back - does the engine put them where this worked out? and how far did the head turn
		// from where the animation has it: yaw + to its left, pitch + down, against its body's facing)
		float	worst = 0, M[3][3], D[3][3], T[3][3], ang;
		vec3_t	f0, f1, fwd, side;
		int		worstBone = -1, head = -1;

		for ( i = 0; i < n; i++ )
		{
			if ( pe->bolt[i] >= 0 && trap->G2API_GetBoltMatrix( cent->ghoul2, 0, pe->bolt[i], &m, rootAngles, cent->lerpOrigin,
					cg.time, cgs.gameModels, cent->modelScale ) )
			{
				vec3_t p;
				P_FromBolt( &m, M, p );
				P_Transpose( T, Wn[i] );
				P_Mul( D, M, T );				// (identity when they agree)
				ang = RAD2DEG( acos( Com_Clamp( -1, 1, ( D[0][0] + D[1][1] + D[2][2] - 1 ) * 0.5f ) ) );
				if ( s->clothOfM[i] == 0 && ( cg_clothTest.integer & 64 ) )
				{//(tests: what turn the engine put on it, in its own frame (as read back): A = R Wn^T M - R if it agrees)
					float	A[3][3], T2[3][3], q4[4];
					P_Transpose( T2, Wn[i] );
					P_Mul( A, pe->R[i], T2 );
					P_Mul( A, A, M );
					q4[3] = 0.5f * sqrt( Com_Clamp( 0, 4, 1 + A[0][0] + A[1][1] + A[2][2] ) );
					q4[0] = ( A[2][1] - A[1][2] ) / ( 4 * ( q4[3] > 1e-3f ? q4[3] : 1e-3f ) );
					q4[1] = ( A[0][2] - A[2][0] ) / ( 4 * ( q4[3] > 1e-3f ? q4[3] : 1e-3f ) );
					q4[2] = ( A[1][0] - A[0][1] ) / ( 4 * ( q4[3] > 1e-3f ? q4[3] : 1e-3f ) );
					Com_Printf( "clothturn %s: asked %.1f deg round axis %i; the engine turned it %.1f deg round %.2f %.2f %.2f\n",
						s->boneName[s->managed[i]], cg_poseTestPitch.value != 0 ? 30 * sin( cg.time * 0.004f ) : 30.0f,
						cg_poseTestYaw.integer,
						2 * RAD2DEG( acos( Com_Clamp( -1, 1, q4[3] ) ) ), q4[0], q4[1], q4[2] );
				}
				if ( s->clothOfM[i] >= 0 )
				{//(cloth bones apart: how far off, against how far it was turned)
					static float worstC;
					static int worstCB = -1, frameC;
					float rt = RAD2DEG( acos( Com_Clamp( -1, 1, ( pe->R[i][0][0] + pe->R[i][1][1] + pe->R[i][2][2] - 1 ) * 0.5f ) ) );
					if ( frameC != cg.clientFrame )
					{
						if ( worstCB >= 0 )
						{
							Com_Printf( "pose %i cloth bones: engine vs worked out worst %.1f deg\n", num, worstC );
						}
						frameC = cg.clientFrame;
						worstC = 0;
						worstCB = -1;
					}
					if ( ang > worstC )
					{
						worstC = ang;
						worstCB = s->managed[i];
						Com_Printf( "   cloth %s: off %.1f deg, its turn %.1f deg\n", s->boneName[s->managed[i]], ang, rt );
					}
					continue;
				}
				if ( ang > worst )
				{
					worst = ang;
					worstBone = s->managed[i];
				}
			}
			if ( !Q_stricmp( s->boneName[s->managed[i]], "Head" ) || ( head < 0 && Q_stristr( s->boneName[s->managed[i]], "head" ) ) )
			{
				head = i;
			}
		}
		if ( head >= 0 )
		{
			vec3_t an;
			P_ToAngles( pe->R[head], an );
			Com_Printf( "   head raw: Wq.x %.2f %.2f %.2f  Wa.x %.2f %.2f %.2f  Wn.x %.2f %.2f %.2f  R row0 %.3f %.3f %.3f  angles %.1f %.1f %.1f\n",
				Wq[head][0][0], Wq[head][1][0], Wq[head][2][0], Wa[head][0][0], Wa[head][1][0], Wa[head][2][0],
				Wn[head][0][0], Wn[head][1][0], Wn[head][2][0], pe->R[head][0][0], pe->R[head][0][1], pe->R[head][0][2],
				an[0], an[1], an[2] );
		}
		if ( head >= 0 )
		{	// the head's turn: Wn Wa^-1 on the body's forward
			AngleVectors( rootAngles, fwd, side, NULL );
			P_Transpose( T, Wa[head] );
			P_Mul( D, Wn[head], T );
			VectorCopy( fwd, f0 );
			P_Apply( f1, D, f0 );
			Com_Printf( "pose %i test: look %.0f %.0f -> head turned %.1f, pitched %.1f; engine vs worked out: worst %.2f deg (%s)\n",
				num, pe->yaw, pe->pitch, AngleNormalize180( RAD2DEG( atan2( f1[1], f1[0] ) - atan2( f0[1], f0[0] ) ) ),
				-RAD2DEG( asin( Com_Clamp( -1, 1, f1[2] ) ) ), worst, worstBone >= 0 ? s->boneName[worstBone] : "-" );
			{	// (the head's axes as the animation has them, in the model's own space - to hold against the export's)
				float	Mm[3][3];
				vec3_t	un;
				VectorSet( un, 0, -cent->lerpAngles[YAW], 0 );
				{
					float Ry[3][3];
					vec3_t ax[3];
					AnglesToAxis( un, ax );
					Ry[0][0] = ax[0][0]; Ry[1][0] = ax[0][1]; Ry[2][0] = ax[0][2];
					Ry[0][1] = ax[1][0]; Ry[1][1] = ax[1][1]; Ry[2][1] = ax[1][2];
					Ry[0][2] = ax[2][0]; Ry[1][2] = ax[2][1]; Ry[2][2] = ax[2][2];
					P_Mul( Mm, Ry, Wa[head] );
				}
				Com_Printf( "   head axes (model space, yaw taken off): X %.2f %.2f %.2f  Y %.2f %.2f %.2f  Z %.2f %.2f %.2f\n",
					Mm[0][0], Mm[1][0], Mm[2][0], Mm[0][1], Mm[1][1], Mm[2][1], Mm[0][2], Mm[1][2], Mm[2][2] );
			}
		}
	}
	if ( cg_poseDebug.integer == 4 && !( cg.clientFrame % 6 ) )
	{	// (tests: does its look settle, or swing - a nod?)
		Com_Printf( "posenod %i: t %i look %.1f %.1f want %.1f %.1f moving %i (%.2f) speed %.0f\n", num, cg.time,
			pe->yaw, pe->pitch, wantYaw, wantPitch, moving, pe->moveW, speed );
	}
	if ( cg_poseDebug.integer == 7 && s->numCloth )
	{	// (tests: each frame - its time step, the cloth's speed, the fastest particle)
		float	vs = 0, vmax = 0, v_;
		int		nc = 0, imax = -1;
		for ( i = 0; i < s->numCloth; i++ )
		{
			if ( s->clothM[i] < 0 || s->cloth[i].parent < 0 )
			{
				continue;
			}
			v_ = VectorLength( pe->cv[i] );
			vs += v_;
			if ( v_ > vmax )
			{
				vmax = v_;
				imax = i;
			}
			nc++;
		}
		Com_Printf( "clothf %i: t %i dt %.4f speed %.0f most %.0f (%s) pushes %i\n", num, cg.time, dt, nc ? vs / nc : 0, vmax,
			imax >= 0 ? s->boneName[s->cloth[imax].bone] : "-", clothPushes );
	}
	if ( cg_poseDebug.integer == 5 && s->numCloth && !( cg.clientFrame % 30 ) )
	{	// (tests: does the cloth move - how far from where the animation has it - and does the body hold it off?)
		float	sum = 0, most = 0, dd, vs = 0;
		int		nc = 0;
		for ( i = 0; i < s->numCloth; i++ )
		{
			if ( s->clothM[i] < 0 || s->cloth[i].parent < 0 )
			{
				continue;
			}
			dd = Distance( pe->cx[i], Pa[s->clothM[i]] );
			sum += dd;
			most = dd > most ? dd : most;
			vs += VectorLength( pe->cv[i] );
			nc++;
		}
		Com_Printf( "cloth %i: t %i %i particles (%i free) off the animation %.1f on average, %.1f the most; moving %.0f "
			"u/s on average (their animated places %.0f); %i pushes by the body; its speed %.0f\n", num, cg.time,
			s->numCloth, nc, nc ? sum / nc : 0, most, nc ? vs / nc : 0, pe->ctSpeed, clothPushes, speed );
	}
	if ( cg_poseDebug.integer > 1 && cg_poseDebug.integer != 4 && cg_poseDebug.integer != 5 && !( cg.clientFrame % 60 ) )
	{
		Com_Printf( "pose %i: look %.0f %.0f (yaw rate %.0f), flinch %i, %i bones\n", num, pe->yaw, pe->pitch, pe->yawRate,
			pe->flinch, n );
	}
}

/*
==================
CG_PoseLegsYaw

NicJK: the heading its legs (its whole model) are drawn at - a person does not spin on its feet: a small turn is its
upper body twisting round (its body / head layers - the pose code turns it to where it faces), a big one its feet
stepping round after it (its legs catch up, turning at a stepping pace); walking, its legs go the way it walks. Only
for models on their own animations (SWTOR's) - the game's own keep theirs.
==================
*/
#define POSE_TWIST_MAX	75.0f			// (how far it twists before it steps round)
static struct { float yaw; int time; qboolean set, stepping; } poseLegs[MAX_GENTITIES];

float CG_PoseLegsYaw( centity_t *cent )
{
	int		num = cent->currentState.number;
	float	target = cent->lerpAngles[YAW], diff, dt, rate, speed;

	if ( CG_IsRots( cent ) )
	{	// a Revenge of the Sith fighter: the rules turn the whole body
		return target;
	}
	if ( cg_pose.integer && num >= 0 && num < MAX_CLIENTS && cent->currentState.eType == ET_PLAYER && cent->localAnimIndex > 1
		 && cent->localAnimIndex < bgNumAllAnims && bgAllAnims[cent->localAnimIndex].numNamed
		 && !( cent->currentState.eFlags & EF_DEAD ) && ( cg_poseLayers.integer & 1024 ) )
	{	// a player on its own skeleton: running, its legs go the way it runs - the game plays its forward run (or its
		// run back) whichever way it goes, and turned the game's own models' legs by its direction - up to square to
		// its aim; its upper body turns back toward its aim as far as it twists, its head the rest, at the crosshair
		// (CG_PoseThink). Standing, in the air: the way it aims
		int		la = cent->currentState.legsAnim;
		float	want = target, d;
		qboolean back = (qboolean)( la == BOTH_RUNBACK1 || la == BOTH_RUNBACK2 || la == BOTH_RUNBACK_STAFF
									|| la == BOTH_RUNBACK_DUAL || la == BOTH_WALKBACK1 || la == BOTH_WALKBACK2
									|| la == BOTH_WALKBACK_STAFF || la == BOTH_WALKBACK_DUAL );

		speed = sqrt( cent->currentState.pos.trDelta[0] * cent->currentState.pos.trDelta[0]
					  + cent->currentState.pos.trDelta[1] * cent->currentState.pos.trDelta[1] );
		if ( speed > 40 && cent->currentState.groundEntityNum != ENTITYNUM_NONE )
		{
			d = AngleNormalize180( RAD2DEG( atan2( cent->currentState.pos.trDelta[1], cent->currentState.pos.trDelta[0] ) )
								   + ( back ? 180.0f : 0.0f ) - target );
			want = target + ( d > 90 ? 90 : d < -90 ? -90 : d );
		}
		if ( !poseLegs[num].set || poseLegs[num].time > cg.time || cg.time - poseLegs[num].time > 250 )
		{
			poseLegs[num].yaw = want;
			poseLegs[num].set = qtrue;
		}
		else if ( poseLegs[num].time != cg.time )
		{
			float step = 540.0f * ( cg.time - poseLegs[num].time ) * 0.001f;
			diff = AngleNormalize180( want - poseLegs[num].yaw );
			poseLegs[num].yaw = AngleNormalize360( poseLegs[num].yaw + ( diff > step ? step : diff < -step ? -step : diff ) );
		}
		poseLegs[num].time = cg.time;
		return poseLegs[num].yaw;
	}
	if ( !cg_pose.integer || num < 0 || num >= MAX_GENTITIES || cent->localAnimIndex <= 1 || cent->localAnimIndex >= bgNumAllAnims
		|| !bgAllAnims[cent->localAnimIndex].numNamed || cent->currentState.eType != ET_NPC
		|| ( cent->currentState.eFlags & EF_DEAD ) )
	{
		if ( num >= 0 && num < MAX_GENTITIES )
		{
			poseLegs[num].set = qfalse;
		}
		return target;
	}
	if ( !poseLegs[num].set )
	{
		poseLegs[num].yaw = target;
		poseLegs[num].time = cg.time;
		poseLegs[num].set = qtrue;
		poseLegs[num].stepping = qfalse;
		return target;
	}
	if ( poseLegs[num].time == cg.time )
	{//(once a frame)
		return poseLegs[num].yaw;
	}
	dt = ( cg.time - poseLegs[num].time ) * 0.001f;
	poseLegs[num].time = cg.time;
	if ( dt < 0 || dt > 0.25f )
	{
		poseLegs[num].yaw = target;
		return target;
	}
	speed = sqrt( cent->currentState.pos.trDelta[0] * cent->currentState.pos.trDelta[0]
				  + cent->currentState.pos.trDelta[1] * cent->currentState.pos.trDelta[1] );
	diff = AngleNormalize180( target - poseLegs[num].yaw );
	if ( speed > 20 )
	{//(walking: its legs go the way it goes)
		rate = 540;
		poseLegs[num].stepping = qfalse;
	}
	else if ( poseLegs[num].stepping || fabs( diff ) > POSE_TWIST_MAX )
	{//(too far round to twist: its feet step round after it)
		poseLegs[num].stepping = fabs( diff ) > 4.0f ? qtrue : qfalse;
		rate = 220;
	}
	else
	{
		rate = 0;
	}
	if ( rate > 0 )
	{
		float step = rate * dt;
		poseLegs[num].yaw = AngleNormalize360( poseLegs[num].yaw + ( diff > step ? step : diff < -step ? -step : diff ) );
	}
	return poseLegs[num].yaw;
}

/* (a new level: the files may have changed) */
void CG_PoseClear( void )
{
	poseNumSkels = 0;
	poseQUsed = 0;
	memset( poseEnts, 0, sizeof( poseEnts ) );
	memset( poseLegs, 0, sizeof( poseLegs ) );
}
