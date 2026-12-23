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

// cg_rots_arms.c -- what General Grievous has and nobody else: a second pair of arms with a saber in each hand, and a gun.
//
// Until his scripts part his arms (SwitchArms), the second pair and what it holds are not drawn. The gun hangs at his hip;
// while he shoots, another one lies in his hand. The server says all this in one word (ROTS_SHOW_*).
//
// Jedi Academy has players with two sabers. The two others belong to a player who is not there: his information is kept
// here, and CG_AddSaberBlade draws blade, trail, glow, light, sparks and marks for him as for everybody else.

#include "cg_local.h"
#include "game/bg_rots.h"
#include "game/bg_rots_body.h"
#include "ghoul2/G2.h"

#define TURN_ON			0x00000000
#define TURN_OFF		0x00000100
#define MORE_HANDS		2
#define FIRST_MORE		2			// hand 0 is the right one, 1 the left one, 2 and 3 are those below
#define MOST_PIECES		9			// the porting tool cuts large parts of a model and numbers the pieces

typedef struct arms_s {
	void			*ghoul2;		// the body for which the rest is right, NULL = none
	int				looks;			// of its parts: ROTS_SHOW_ARMS and ROTS_SHOW_GUN, -1 = not set yet
	int				twin;			// serial of the body that tells where the hands are, and its bolts
	int				bolts[MORE_HANDS];
	char			hilts[MORE_HANDS][MAX_QPATH];		// names of the sabers that are loaded
	clientInfo_t	info;			// of the player who is not there
	centity_t		owner, hilt;	// he and his saber, made anew for every blade
} arms_t;

static arms_t	*arms[MAX_GENTITIES];

void WP_SetSaber( int entNum, saberInfo_t *sabers, int saberNum, const char *saberName );

void CG_RotsArmsShutdown( void )
{
	int	i, k;

	for ( i = 0; i < MAX_GENTITIES; i++ )
	{
		for ( k = 0; arms[i] && k < MORE_HANDS; k++ )
		{
			if ( arms[i]->info.ghoul2Weapons[k] )
			{
				trap->G2API_CleanGhoul2Models( &arms[i]->info.ghoul2Weapons[k] );
			}
		}
		free( arms[i] );
		arms[i] = NULL;
	}
}

// The hand of a blade, for the code that knows two of each player.
int CG_RotsHand( const centity_t *cent, int saberNum )
{
	const int	number = cent->currentState.number;

	return arms[number] && cent == &arms[number]->owner ? saberNum + FIRST_MORE : saberNum;
}

// A hand puts its weapon away or takes it out again. A hilt that is linked to the hand cannot be switched off alone, so
// it shrinks to nothing. (An engine without this import shows it further.)
static void Hilt_Away( centity_t *cent, int hand, qboolean away )
{
	static const char	*const roots[] = { "ModView internal default", "model_root" };
	static int			has = -1;
	mdxaBone_t			small;
	int					i;

	if ( has < 0 )
	{
		char	version[16];

		trap->Cvar_VariableStringBuffer( "nicjk_cgext", version, sizeof( version ) );
		has = atoi( version ) >= 1;
	}
	if ( !has || !trap->G2API_HasGhoul2ModelOnIndex( &cent->ghoul2, hand + 1 ) )
	{
		return;
	}
	memset( &small, 0, sizeof( small ) );
	small.matrix[0][0] = small.matrix[1][1] = small.matrix[2][2] = away ? 0.0001f : 1.0f;
	for ( i = 0; i < (int)ARRAY_LEN( roots ); i++ )
	{
		if ( trap->ext.G2API_SetBoneAnglesMatrix( cent->ghoul2, hand + 1, roots[i], &small, away ? BONE_ANGLES_PREMULT : 0, 0, cg.time ) )
		{
			return;
		}
	}
}

static void Part_Show( void *ghoul2, const char *mesh, qboolean on )
{
	int	i;

	for ( i = 1; i <= MOST_PIECES && trap->G2API_SetSurfaceOnOff( ghoul2, va( "%s_%02d", mesh, i ), on ? TURN_ON : TURN_OFF ); i++ )
	{
	}
}

static void Hilt_Load( arms_t *a, int k, const char *name )
{
	clientInfo_t	*info = &a->info;
	saberInfo_t		*saber = &info->saber[k];
	int				i;

	if ( !Q_stricmp( a->hilts[k], name ) )
	{
		return;
	}
	Q_strncpyz( a->hilts[k], name, sizeof( a->hilts[k] ) );
	if ( info->ghoul2Weapons[k] )
	{
		trap->G2API_CleanGhoul2Models( &info->ghoul2Weapons[k] );
		info->ghoul2Weapons[k] = NULL;
	}
	WP_SetSaber( ENTITYNUM_NONE, info->saber, k, name );
	if ( !saber->model[0] )
	{
		return;
	}
	trap->G2API_InitGhoul2Model( &info->ghoul2Weapons[k], saber->model, 0, saber->skin, 0, 0, 0 );
	if ( info->ghoul2Weapons[k] && saber->skin )
	{
		trap->G2API_SetSkin( info->ghoul2Weapons[k], 0, saber->skin, saber->skin );
	}
	for ( i = 0; info->ghoul2Weapons[k] && i < saber->numBlades; i++ )
	{
		trap->G2API_AddBolt( info->ghoul2Weapons[k], 0, va( "*blade%d", i + 1 ) );
	}
}

// The colour of the blade above it, on the same side: a player has chosen only two, and in the original they are alike. That
// blade gets it in CG_AddSaberBlade by the same rules.
static void Blade_Colour( const centity_t *cent, int k, saberInfo_t *saber )
{
	const qboolean		npc = (qboolean)( cent->currentState.eType == ET_NPC );
	const clientInfo_t	*info = npc ? cent->npcClient : &cgs.clientinfo[cent->currentState.number];
	int					colour, i;

	if ( !info )
	{
		return;
	}
	if ( npc )
	{
		colour = cent->currentState.boltToPlayer ? ( cent->currentState.boltToPlayer >> 3 * k & 7 ) - 1 : info->saber[k].blade[0].color;
	}
	else
	{
		colour = k ? info->icolor2 : info->icolor1;
		if ( cgs.gametype >= GT_TEAM && cgs.gametype != GT_SIEGE && !cgs.jediVmerc )
		{
			if ( info->team == TEAM_RED && ( cg_saberTeamColors.integer || colour == SABER_BLUE || colour > SABER_PURPLE ) )
			{
				colour = SABER_RED;
			}
			else if ( info->team == TEAM_BLUE && ( cg_saberTeamColors.integer || colour == SABER_RED || colour > SABER_PURPLE ) )
			{
				colour = SABER_BLUE;
			}
		}
	}
#if NEW_SABER_PARMS
	saber->useCustomRGBColor = info->saber[k].useCustomRGBColor;
	VectorCopy( info->saber[k].customRGB, saber->customRGB );
#endif
	for ( i = 0; i < saber->numBlades; i++ )
	{
		saber->blade[i].color = (saber_colors_t)colour;
	}
}

static void Hilt_Draw( arms_t *a, int k, centity_t *cent, const refEntity_t *body, vec3_t angles, qboolean lit )
{
	static const char	*const hands[MORE_HANDS] = { "*r_hand2", "*l_hand2" };
	saberInfo_t	*saber = &a->info.saber[k];
	mdxaBone_t	hand;
	refEntity_t	hilt;
	vec3_t		axis[3];
	int			serial, i;
	void		*twin = CG_RotsTwin( cent, &serial );

	if ( !twin )
	{
		return;
	}
	if ( a->twin != serial )
	{
		a->twin = serial;
		for ( i = 0; i < MORE_HANDS; i++ )
		{
			a->bolts[i] = trap->G2API_AddBolt( twin, 0, hands[i] );
		}
	}
	if ( a->bolts[k] < 0 || !trap->G2API_GetBoltMatrix( twin, 0, a->bolts[k], &hand, angles, body->origin, cg.time, cgs.gameModels, cent->modelScale ) )
	{
		return;
	}
	memset( &hilt, 0, sizeof( hilt ) );
	for ( i = 0; i < 3; i++ )
	{
		VectorSet( axis[i], hand.matrix[0][i], hand.matrix[1][i], hand.matrix[2][i] );
		VectorNormalize( axis[i] );
		hilt.origin[i] = hand.matrix[i][3];
	}
	CG_AxisToAnglesNJ( axis, hilt.angles );
	AnglesToAxis( hilt.angles, hilt.axis );
	VectorCopy( hilt.origin, hilt.oldorigin );
	VectorCopy( body->lightingOrigin, hilt.lightingOrigin );
	VectorCopy( cent->modelScale, hilt.modelScale );
	memcpy( hilt.shaderRGBA, body->shaderRGBA, sizeof( hilt.shaderRGBA ) );
	hilt.renderfx = body->renderfx;
	hilt.shadowPlane = body->shadowPlane;
	hilt.customShader = body->customShader;
	hilt.ghoul2 = a->info.ghoul2Weapons[k];
	hilt.radius = 32.0f;
	trap->R_AddRefEntityToScene( &hilt );

	BG_SI_SetDesiredLength( saber, lit ? -1.0f : 0.0f, -1 );
	BG_SI_SetLengthGradual( saber, cg.time );
	a->owner = *cent;
	a->owner.currentState.eType = ET_NPC;			// the number of a player would lead to his own two sabers
	a->owner.currentState.boltToPlayer = 0;			// the colour of the saber
	a->owner.currentState.saberInFlight = qfalse;
	a->owner.npcClient = &a->info;
	a->hilt.currentState = cent->currentState;
	a->hilt.ghoul2 = hilt.ghoul2;
	VectorCopy( cent->modelScale, a->hilt.modelScale );
	VectorCopy( hilt.origin, a->hilt.lerpOrigin );
	VectorCopy( hilt.angles, a->hilt.lerpAngles );
	Blade_Colour( cent, k, saber );
	for ( i = 0; i < saber->numBlades; i++ )
	{
		CG_AddSaberBlade( &a->owner, &a->hilt, NULL, 0, 0, k, i, hilt.origin, hilt.angles, qtrue, (qboolean)( saber->blade[i].length <= 0.0f ) );
	}
}

/*
==================
CG_RotsArms

When the body of such a fighter has been drawn. body: as it was given to the renderer, angles: with which its bolts are
asked. For a body with two hilts or fewer there is nothing to do but to look whether they are put away.
==================
*/
void CG_RotsArms( centity_t *cent, const refEntity_t *body, vec3_t angles )
{
	static byte			away[MAX_GENTITIES];		// bit = hand
	const rotsBody_t	*wears = CG_RotsBodyOf( cent );
	const int			word = CG_RotsLooks( cent );
	const int			looks = word & ( ROTS_SHOW_ARMS | ROTS_SHOW_GUN );
	const int			off = !( looks & ROTS_SHOW_ARMS );
	arms_t				*a = arms[cent->currentState.number];
	int					k;

	if ( !cent->ghoul2 )
	{
		return;
	}
	for ( k = 0; k < FIRST_MORE; k++ )
	{
		const int	bit = 1 << k, now = word >> ROTS_SHOW_AWAY & bit;

		if ( now || ( away[cent->currentState.number] & bit ) )
		{
			Hilt_Away( cent, k, (qboolean)( now != 0 ) );
			away[cent->currentState.number] = (byte)( ( away[cent->currentState.number] & ~bit ) | now );
		}
	}
	if ( !wears || wears->numHilts <= FIRST_MORE )
	{
		return;
	}
	if ( !a )
	{
		a = arms[cent->currentState.number] = (arms_t *)calloc( 1, sizeof( *a ) );
		if ( !a )
		{
			return;
		}
	}
	if ( a->ghoul2 != cent->ghoul2 )
	{
		a->ghoul2 = cent->ghoul2;
		a->looks = -1;
	}
	if ( a->looks != looks || off != ( trap->G2API_GetSurfaceRenderStatus( cent->ghoul2, 0, "grievous_barms_01" ) != 0 ) )
	{	// the second question: the body may have been made anew at the same place
		a->looks = looks;
		Part_Show( cent->ghoul2, "grievous_barms", (qboolean)( ( looks & ROTS_SHOW_ARMS ) != 0 ) );
		Part_Show( cent->ghoul2, "grievousgunh", (qboolean)( ( looks & ROTS_SHOW_GUN ) != 0 ) );
		Part_Show( cent->ghoul2, "grievousgun", (qboolean)!( looks & ROTS_SHOW_GUN ) );
	}
	for ( k = 0; k < MORE_HANDS && FIRST_MORE + k < wears->numHilts; k++ )
	{
		const int		hand = FIRST_MORE + k;
		const qboolean	lit = (qboolean)( ( word >> ( ROTS_SHOW_OUT + hand ) & 1 ) && !( cent->currentState.eFlags & EF_DEAD ) );

		if ( !( looks & ROTS_SHOW_ARMS ) || ( word >> ( ROTS_SHOW_AWAY + hand ) & 1 ) )
		{
			if ( a->info.saber[k].model[0] )
			{
				BG_SI_SetLength( &a->info.saber[k], 0.0f );
			}
			continue;
		}
		Hilt_Load( a, k, wears->hilts[hand] );
		if ( a->info.ghoul2Weapons[k] )
		{
			Hilt_Draw( a, k, cent, body, angles, lit );
		}
	}
}
