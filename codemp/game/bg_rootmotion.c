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


// Filename:-	bg_rootmotion.c
//
// Ways of animations, see bg_rootmotion.h.

#include "qcommon/q_shared.h"
#include "bg_public.h"
#include "bg_local.h"
#include "anims.h"
#include "bg_animremap.h"
#include "bg_rootmotion.h"

#ifdef _GAME
	#include "g_local.h"
#elif defined( _CGAME )
	#include "cgame/cg_local.h"
#endif

extern stringID_table_t animTable[MAX_ANIMATIONS + 1];
extern int bgNumAllAnims;

#define MAX_ROOTSETS	MAX_ANIM_FILES
#define MAX_ROOTFILE	( 4 * 1024 * 1024 )
#define ROOT_FRAMES		30			// frames a second in the original

struct bgRootSet_s {
	char			folder[MAX_QPATH];		// of the skeleton, lower case, with the slash
	bgRootMove_t	*moves;					// sorted by anim; NULL: this skeleton has no table
	int				numMoves;
	bgRootKey_t		*keys;
	int				sum;					// of the text of the file
	qboolean		joined;					// the moves of a stroke follow each other without a break
	qboolean		leaps;					// all strokes are leaps
	byte			whole[MAX_ANIMATIONS];	// strokes that are always made with the legs
	short			*hips;					// for every frame of the skeleton: where the hips look, degrees to the left
	int				numHips;
};

static bgRootSet_t	rootSets[MAX_ROOTSETS];
static int			numRootSets;
static qboolean		toldFull;

static struct {
	char				model[2 * MAX_QPATH];
	const bgRootSet_t	*set;
} clientSets[MAX_CLIENTS];

static struct {
	qboolean			known;
	const bgRootSet_t	*set;
} animSets[MAX_ANIM_FILES];

void BG_RootMotion_Reset( void ) {
	int i;

	for ( i = 0; i < numRootSets; i++ ) {
		free( rootSets[i].moves );
		free( rootSets[i].keys );
		free( rootSets[i].hips );
	}
	memset( rootSets, 0, sizeof( rootSets ) );
	numRootSets = 0;
	toldFull = qfalse;
	memset( clientSets, 0, sizeof( clientSets ) );
	memset( animSets, 0, sizeof( animSets ) );
}

static int CompareMoves( const void *a, const void *b ) {
	return ( (const bgRootMove_t *)a )->anim - ( (const bgRootMove_t *)b )->anim;
}

// The words after the numbers of an "anim" line
static int FlagsOfLine( const char *line, float *reach, float *height ) {
	int flags = 0;
	char words[256], *word;

	Q_strncpyz( words, line, sizeof( words ) );
	for ( word = strtok( words, " \t\r" ); word && strncmp( word, "//", 2 ); word = strtok( NULL, " \t\r" ) ) {
		if ( !strcmp( word, "ground" ) )
			flags |= ROOTMOTION_GROUND;
		else if ( !strcmp( word, "up" ) )
			flags |= ROOTMOTION_UP;
		else if ( !strcmp( word, "yaw" ) )
			flags |= ROOTMOTION_YAW;
		else if ( !strcmp( word, "physics" ) )
			flags |= ROOTMOTION_PHYSICS;
		else if ( !strcmp( word, "reach" ) ) {
			const char *number = strtok( NULL, " \t\r" );

			if ( !number )
				break;
			flags |= ROOTMOTION_REACH;
			*reach = atof( number );
			number = strtok( NULL, " \t\r" );
			if ( !number || number[0] < '0' || number[0] > '9' )
				break;		// the two numbers are the last words
			*height = atof( number );
		}
	}
	return flags;
}

static int CountLines( const char *text ) {
	int lines = 1;

	for ( ; *text; text++ )
		lines += *text == '\n';
	return lines;
}

// A move whose lines are complete and whose keys go from 0 to 1. Animations this game does not know are left out.
static qboolean CompleteMove( const bgRootMove_t *move, int wantedKeys ) {
	return ( move->anim >= 0 && move->anim < MAX_ANIMATIONS && move->numKeys == wantedKeys && wantedKeys >= 2
		&& move->keys[0].part == 0.0f && move->keys[wantedKeys - 1].part == 1.0f ) ? qtrue : qfalse;
}

// "reach" of the file as a factor for the way. A way that ends where it began has no direction to stretch.
static float StretchTo( const bgRootMove_t *move, float reach ) {
	const bgRootKey_t	*last = &move->keys[move->numKeys - 1];
	const float			distance = sqrtf( last->forward * last->forward + last->left * last->left );

	return ( reach >= 0.0f && distance > 8.0f ) ? reach / distance : 1.0f;
}

static float LiftTo( const bgRootMove_t *move, float height ) {
	float	top = 0.0f;
	int		i;

	for ( i = 0; i < move->numKeys; i++ )
		top = Q_max( top, move->keys[i].up );
	return ( height >= 0.0f && top > 1.0f ) ? height / top : 1.0f;
}

static float FlightEndOf( const bgRootMove_t *move ) {
	int i = move->numKeys - 1;

	while ( i >= 0 && move->keys[i].up <= 0.0f )
		i--;
	if ( i < 0 )
		return 0.0f;
	return move->keys[i < move->numKeys - 1 ? i + 1 : i].part;
}

// Ends the move that is being read
static void FinishMove( bgRootMove_t *move, int wantedKeys, float reach, float height ) {
	if ( !move )
		return;
	if ( CompleteMove( move, wantedKeys ) ) {
		move->stretch = StretchTo( move, reach );
		move->lift = LiftTo( move, height );
		move->flightEnd = FlightEndOf( move );
	}
	else
		move->numKeys = 0;
}

// Reads the text of a rootmotion.cfg, which is changed by it. A move with mistakes is left out.
static void ParseRootMotion( bgRootSet_t *set, char *text ) {
	int				lines = CountLines( text ), usedKeys = 0, wantedKeys = 0;
	float			reach = -1.0f, height = -1.0f;
	qboolean		known = qfalse;
	char			*line, *next;
	bgRootMove_t	*move = NULL;

	set->moves = (bgRootMove_t *)calloc( lines, sizeof( *set->moves ) );
	set->keys = (bgRootKey_t *)calloc( lines, sizeof( *set->keys ) );
	if ( !set->moves || !set->keys )
		return;
	for ( line = text; line; line = next ) {
		char		name[MAX_QPATH] = "";
		int			version, used = 0;
		bgRootKey_t	key;

		next = strchr( line, '\n' );
		if ( next )
			*next++ = 0;
		if ( sscanf( line, " rootmotion %d", &version ) == 1 ) {
			known = ( version == 1 ) ? qtrue : qfalse;
			continue;
		}
		if ( !known )
			continue;
		if ( !strncmp( line, "joined", 6 ) ) {
			set->joined = qtrue;
			continue;
		}
		if ( !strncmp( line, "whole", 5 ) ) {
			if ( sscanf( line, "whole %63s", name ) != 1 )
				set->leaps = qtrue;
			else if ( ( version = GetIDForString( animTable, name ) ) >= 0 && version < MAX_ANIMATIONS )
				set->whole[version] = 1;
			continue;
		}
		if ( sscanf( line, "%f %f %f %f %f", &key.part, &key.forward, &key.left, &key.up, &key.yaw ) == 5 ) {
			if ( move && move->numKeys < wantedKeys && ( !move->numKeys || key.part > set->keys[usedKeys - 1].part ) ) {
				set->keys[usedKeys++] = key;
				move->numKeys++;
			}
			continue;
		}
		if ( strncmp( line, "anim ", 5 ) )
			continue;
		FinishMove( move, wantedKeys, reach, height );
		move = &set->moves[set->numMoves++];
		move->keys = &set->keys[usedKeys];
		wantedKeys = 0;
		reach = height = -1.0f;
		if ( sscanf( line, "anim %63s %f %d %n", name, &move->seconds, &wantedKeys, &used ) < 3 )
			used = 0;
		move->anim = GetIDForString( animTable, name );
		move->flags = FlagsOfLine( line + used, &reach, &height );
	}
	FinishMove( move, wantedKeys, reach, height );
	if ( !known )
		set->numMoves = 0;
	qsort( set->moves, set->numMoves, sizeof( *set->moves ), CompareMoves );
}

static int SumOf( const char *text ) {
	unsigned int sum = 2166136261u;

	for ( ; *text; text++ ) {
		if ( *text != '\r' )
			sum = ( sum ^ (unsigned char)*text ) * 16777619u;
	}
	return (int)( sum & 0x7fffffff ) | 2;
}

static void ReadRootMotion( bgRootSet_t *set ) {
	char			path[MAX_QPATH + 32], *text;
	fileHandle_t	f = 0;
	int				length;

	Com_sprintf( path, sizeof( path ), "%srootmotion.cfg", set->folder );
	length = trap->FS_Open( path, &f, FS_READ );
	if ( length > 0 && length < MAX_ROOTFILE && ( text = (char *)malloc( length + 1 ) ) != NULL ) {
		trap->FS_Read( text, length, f );
		text[length] = 0;
		set->sum = SumOf( text );
		ParseRootMotion( set, text );
		free( text );
	}
	if ( f )
		trap->FS_Close( f );
}

// hips.cfg beside it: "hips 1", the number of frames, then a number for each
static void ReadHips( bgRootSet_t *set ) {
	char			path[MAX_QPATH + 32], *text, *at;
	fileHandle_t	f = 0;
	int				length, version = 0, count = 0, used = 0, i = 0;

	Com_sprintf( path, sizeof( path ), "%ships.cfg", set->folder );
	length = trap->FS_Open( path, &f, FS_READ );
	if ( length > 0 && length < MAX_ROOTFILE && ( text = (char *)malloc( length + 1 ) ) != NULL ) {
		trap->FS_Read( text, length, f );
		text[length] = 0;
		if ( sscanf( text, "hips %d %d %n", &version, &count, &used ) >= 2 && version == 1 && count > 0 && count <= 65536
			&& ( set->hips = (short *)calloc( count, sizeof( *set->hips ) ) ) != NULL ) {
			for ( at = text + used; i < count; i++ ) {
				char *end;

				set->hips[i] = (short)strtol( at, &end, 10 );
				if ( end == at )
					break;
				at = end;
			}
			set->numHips = i;
		}
		free( text );
	}
	if ( f )
		trap->FS_Close( f );
}

const bgRootSet_t *BG_RootMotion_Set( const char *gla ) {
	char		folder[MAX_QPATH], *slash;
	int			i;
	bgRootSet_t	*set;

	Q_strncpyz( folder, gla ? gla : "", sizeof( folder ) );
	slash = strrchr( folder, '/' );
	if ( !slash )
		return NULL;
	slash[1] = 0;
	Q_strlwr( folder );
	for ( i = 0; i < numRootSets && strcmp( rootSets[i].folder, folder ); i++ )
		;
	if ( i == MAX_ROOTSETS ) {
		if ( !toldFull )
			Com_Printf( S_COLOR_YELLOW "RootMotion: more than %d skeletons, the ways of %s are not read\n", MAX_ROOTSETS, folder );
		toldFull = qtrue;
		return NULL;
	}
	set = &rootSets[i];
	if ( i == numRootSets ) {
		numRootSets++;
		Q_strncpyz( set->folder, folder, sizeof( set->folder ) );
		ReadRootMotion( set );
		ReadHips( set );
	}
	// A layered saber set can supply a hip track without driving player travel.
	return ( set->numMoves || BG_AnimForgeSet( set ) ) ? set : NULL;
}

const bgRootSet_t *BG_RootMotion_ClientSet( int clientNum, const char *modelSkin ) {
	char gla[MAX_QPATH];

	if ( clientNum < 0 || clientNum >= MAX_CLIENTS || !modelSkin || !modelSkin[0] )
		return NULL;
	if ( strcmp( clientSets[clientNum].model, modelSkin ) ) {
		clientSets[clientNum].set = BG_AnimRemap_ModelSkeletonGLA( modelSkin, gla, sizeof( gla ) ) ? BG_RootMotion_Set( gla ) : NULL;
		Q_strncpyz( clientSets[clientNum].model, modelSkin, sizeof( clientSets[clientNum].model ) );
	}
	return clientSets[clientNum].set;
}

const bgRootSet_t *BG_RootMotion_AnimSet( int animIndex ) {
	if ( animIndex <= 0 || animIndex >= bgNumAllAnims || animIndex >= MAX_ANIM_FILES )
		return NULL;
	if ( !animSets[animIndex].known ) {
		animSets[animIndex].set = BG_RootMotion_Set( bgAllAnims[animIndex].filename );
		animSets[animIndex].known = qtrue;
	}
	return animSets[animIndex].set;
}

qboolean BG_RootMotion_Joined( const bgRootSet_t *set ) {
	return set ? set->joined : qfalse;
}

qboolean BG_RootMotion_Whole( const bgRootSet_t *set, int anim ) {
	if ( set && anim >= 0 && anim < MAX_ANIMATIONS && set->whole[anim] )
		return qtrue;
	return BG_RootMotion_Leaps( set, anim );
}

qboolean BG_RootMotion_Leaps( const bgRootSet_t *set, int anim ) {
	return ( set && set->leaps && anim >= BOTH_A1_T__B_ && anim < BOTH_A1_T__B_ + 7 * SABER_ANIM_GROUP_SIZE
		&& ( anim - BOTH_A1_T__B_ ) % SABER_ANIM_GROUP_SIZE < BOTH_R1_B__S1 - BOTH_A1_T__B_ ) ? qtrue : qfalse;
}

// so far the waist gives way; the legs take up to so much of what is beyond it. What is behind him nobody reaches by
// turning: towards a half turn it becomes less again, so that a spin does not throw the legs from one side to the other
#define WAIST_GIVES		45.0f
#define LEGS_TAKE		60.0f
#define LEGS_LEAST		130.0f

static float HipsAt( const bgRootSet_t *set, float frame ) {
	const int	one = (int)frame, other = one + 1 < set->numHips ? one + 1 : one;

	if ( one < 0 || one >= set->numHips )
		return 0.0f;
	return set->hips[one] + AngleNormalize180( set->hips[other] - set->hips[one] ) * ( frame - one );
}

float BG_RootMotion_LegsTurn( const bgRootSet_t *set, float legsFrame, float torsoFrame, float turned ) {
	float turn, size, share;

	if ( !set || !set->numHips )
		return 0.0f;
	turn = AngleNormalize180( HipsAt( set, torsoFrame ) - HipsAt( set, legsFrame ) - turned );
	size = fabsf( turn );
	share = Com_Clamp( 0.0f, LEGS_TAKE, size - WAIST_GIVES );
	if ( size > LEGS_LEAST )
		share *= ( 180.0f - size ) / ( 180.0f - LEGS_LEAST );
	return turn < 0.0f ? -share : share;
}

const bgRootMove_t *BG_RootMotion_Find( const bgRootSet_t *set, int anim ) {
	int low = 0, high = set ? set->numMoves : 0;

	while ( low < high ) {
		const int middle = ( low + high ) / 2;

		if ( set->moves[middle].anim < anim )
			low = middle + 1;
		else
			high = middle;
	}
	if ( !set || low == set->numMoves || set->moves[low].anim != anim || !set->moves[low].numKeys )
		return NULL;
	return &set->moves[low];
}

int BG_RootMotion_Sum( const bgRootSet_t *set ) {
	return set->sum;
}

static bgRootKey_t PlaceAt( const bgRootMove_t *move, float part ) {
	const bgRootKey_t	*a, *b;
	bgRootKey_t			out;
	int					i = 1;
	float				share;

	part = Com_Clamp( 0.0f, 1.0f, part );
	while ( i < move->numKeys - 1 && move->keys[i].part < part )
		i++;
	a = &move->keys[i - 1];
	b = &move->keys[i];
	share = ( part - a->part ) / ( b->part - a->part );
	out.part = part;
	out.forward = a->forward + share * ( b->forward - a->forward );
	out.left = a->left + share * ( b->left - a->left );
	out.up = a->up + share * ( b->up - a->up );
	out.yaw = a->yaw + share * ( b->yaw - a->yaw );
	return out;
}

static void Turn( float forward, float left, float yaw, vec3_t out ) {
	const float angle = DEG2RAD( yaw ), c = cosf( angle ), s = sinf( angle );

	out[0] = c * forward - s * left;
	out[1] = s * forward + c * left;
}

void BG_RootMotion_Step( const bgRootMove_t *move, float from, float to, vec3_t step, float *yaw ) {
	const bgRootKey_t	a = PlaceAt( move, from ), b = PlaceAt( move, to );
	vec3_t				first, second;
	float				toEnd, fromStart;

	if ( to >= from ) {
		Turn( b.forward - a.forward, b.left - a.left, -a.yaw, step );
		step[2] = b.up - a.up;
		if ( yaw )
			*yaw = b.yaw - a.yaw;
		return;
	}
	BG_RootMotion_Step( move, from, 1.0f, first, &toEnd );
	BG_RootMotion_Step( move, 0.0f, to, second, &fromStart );
	Turn( second[0], second[1], toEnd, step );
	step[0] += first[0];
	step[1] += first[1];
	step[2] = first[2] + second[2];
	if ( yaw )
		*yaw = toEnd + fromStart;
}

void BG_RootMotion_WorldStep( const bgRootMove_t *move, float from, float to, float bodyYaw, vec3_t step, float *yaw ) {
	vec3_t	body;

	BG_RootMotion_Step( move, from, to, body, yaw );
	Turn( body[0], body[1], bodyYaw, step );
	step[2] = body[2];
}

float BG_RootMotion_Part( const bgRootMove_t *move, int whole, float played ) {
	const int	last = Q_max( (int)( move->seconds * ROOT_FRAMES + 0.5f ), 1 );
	const int	lerp = Q_max( ( whole + ( last + 1 ) / 2 ) / ( last + 1 ), 1 );

	return Com_Clamp( 0.0f, 1.0f, played / ( last * lerp ) );
}

qboolean BG_RootMotion_TakesOff( const bgRootMove_t *move, float from, float to ) {
	int i;

	for ( i = 0; i < move->numKeys - 1 && move->keys[i].part < to; i++ ) {
		if ( move->keys[i].part >= from && move->keys[i + 1].up > move->keys[i].up && ( !i || move->keys[i].up <= move->keys[i - 1].up ) )
			return qtrue;
	}
	return qfalse;
}

qboolean BG_AnimForgeSet( const bgRootSet_t *set ) {
	return ( set && set->numHips && !Q_stricmpn( set->folder, "models/players/rots_humanoid_", 29 ) ) ? qtrue
	                                                                                                  : qfalse;
}

// JA can start a leg-only flip during an attack, or start a torso
// attack partway through a flip. Inverting the pelvis under an upright
// saber cut twists the lumbar chain. Both Ghoul2 users need the same
// airborne leg pose. Never rewrite the player state or weapon timers.
int BG_AnimForgeLegsForPose( const bgRootSet_t *set, int legs, int torso ) {
	int upright;
	if ( legs == torso )
		return legs;
	switch ( legs ) {
	case BOTH_FLIP_F:
		upright = BOTH_FORCEINAIR1;
		break;
	case BOTH_FLIP_BACK1:
	case BOTH_FLIP_BACK2:
	case BOTH_FLIP_BACK3:
	case BOTH_FLIP_B:
		upright = BOTH_FORCEINAIRBACK1;
		break;
	case BOTH_FLIP_L:
		upright = BOTH_FORCEINAIRLEFT1;
		break;
	case BOTH_FLIP_R:
		upright = BOTH_FORCEINAIRRIGHT1;
		break;
	default:
		return legs;
	}
	return BG_AnimForgeSet( set ) ? upright : legs;
}

float BG_AnimForgeJumpTurn( const bgRootSet_t *set, float legsFrame, float torsoFrame, float turned ) {
	float gap, size, share;
	if ( !BG_AnimForgeSet( set ) )
		return 0.0f;
	gap = AngleNormalize180( HipsAt( set, torsoFrame ) - HipsAt( set, legsFrame ) - turned );
	size = fabsf( gap );
	// With the legs tucked, the upper body has less room than on a stride.
	// Fade before the wrap so a rearward cut does not reverse both knees.
	share = Com_Clamp( 0.0f, 60.0f, size - 22.0f );
	if ( size > 130.0f )
		share *= ( 180.0f - size ) / 50.0f;
	return gap < 0.0f ? -share : share;
}
