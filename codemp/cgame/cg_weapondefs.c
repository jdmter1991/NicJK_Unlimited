/*
===========================================================================
NicJK: weapons as files (game/bg_weapondefs.c, ext_data/weapons/<name>.weapon) - the client's side

A weapon of its own on a player (its number in the server's list rides in playerState holocronBits / entityState time2,
bits 24-31; the base weapon is what everything else sees): its model in the player's hand - on the hand tags (*r_hand,
and *l_hand for the second of two), whatever the model: they decide where a weapon sits (a SWTOR export's hand tags are
its weapon bones, in the game's weapon models' way - so there its guns sit as SWTOR hangs them, the game's own too); its
muzzle flash and its sounds, its bolts in flight, their impacts, its beams.
===========================================================================
*/

#include "cg_local.h"

typedef struct
{
	qboolean	registered;
	void		*g2[2];				// on *r_hand, on *l_hand (the second of two)
	qhandle_t	icon[3];			// its HUD icon: the gun, its glow (white), SWTOR's own item icon (0: none)
	void		*g2Item;			// lying there as a pickup (itemModel: centred; two of them crossed)
	qhandle_t	scope;				// its scope zoomed in (zoomOverlay; 0: none - the game's)
	qhandle_t	charge;				// its glow while its alt charges (chargeFx; 0: the game's)
	int			boltFx[2], flashFx[2], impactFx[2], hitFx[2];
	qhandle_t	tracer[2];
	sfxHandle_t	fire[2][8];
	int			numFire[2];
} cgWeaponDef_t;

static cgWeaponDef_t	cgWeaponDefs[MAX_WEAPON_DEFS];
static int				cgWeaponDefShots[MAX_GENTITIES];

static void *CG_WeaponDefModel( const char *path, int bolt )
{
	void *g2 = NULL;

	if ( !path || !path[0] )
	{
		return NULL;
	}
	trap->G2API_InitGhoul2Model( &g2, path, 0, 0, 0, 0, 0 );
	if ( !g2 )
	{
		Com_Printf( S_COLOR_YELLOW "weapon model %s did not load\n", path );
		return NULL;
	}
	trap->G2API_SetBoltInfo( g2, 0, bolt );		// (the player's bolt 0 *r_hand, 1 *l_hand)
	trap->G2API_AddBolt( g2, 0, "*flash" );
	return g2;
}

/* a picture there (any of the image types)? */
static qboolean CG_WeaponDefFileExists( const char *path )
{
	static const char	*ext[4] = { ".png", ".tga", ".jpg", "" };
	int					k;

	for ( k = 0; k < 4; k++ )
	{
		fileHandle_t f;
		int len = trap->FS_Open( va( "%s%s", path, ext[k] ), &f, FS_READ );
		if ( f )
		{
			trap->FS_Close( f );
		}
		if ( len > 0 )
		{
			return qtrue;
		}
	}
	return qfalse;
}

static void CG_RegisterWeaponDef( int i )
{
	const weaponDef_t	*w = &bgWeaponDefs[i];
	cgWeaponDef_t		*c = &cgWeaponDefs[i];
	int					m, k;

	if ( c->registered )
	{
		return;
	}
	c->registered = qtrue;
	c->g2[0] = CG_WeaponDefModel( w->model, 0 );	// (modelOwn - a model on SWTOR's bones, before 2026-11-30 - unused)
	if ( w->dual )
	{
		c->g2[1] = CG_WeaponDefModel( w->model, 1 );
	}
	trap->G2API_InitGhoul2Model( &c->g2Item, w->itemModel[0] ? w->itemModel : w->model, 0, 0, 0, 0, 0 );
	if ( w->zoomOverlay[0] && CG_WeaponDefFileExists( w->zoomOverlay ) )
	{
		c->scope = trap->R_RegisterShaderNoMip( w->zoomOverlay );
	}
	if ( w->chargeFx[0] && CG_WeaponDefFileExists( w->chargeFx ) )
	{
		c->charge = trap->R_RegisterShader( w->chargeFx );
	}
	if ( w->icon[0] )
	{	// (only what is there: a missing picture would be the renderer's default one)
		static const char *suf[3] = { "", "_glow", "_swtor" };
		for ( k = 0; k < 3; k++ )
		{
			if ( CG_WeaponDefFileExists( va( "%s%s", w->icon, suf[k] ) ) )
			{
				c->icon[k] = trap->R_RegisterShaderNoMip( va( "%s%s", w->icon, suf[k] ) );
			}
		}
	}
	for ( m = 0; m < 2; m++ )
	{
		const weaponMode_t *wm = &w->mode[m];
		c->boltFx[m] = wm->boltFx[0] ? trap->FX_RegisterEffect( wm->boltFx ) : 0;
		c->flashFx[m] = wm->flashFx[0] ? trap->FX_RegisterEffect( wm->flashFx ) : 0;
		c->impactFx[m] = wm->impactFx[0] ? trap->FX_RegisterEffect( wm->impactFx ) : 0;
		c->hitFx[m] = wm->hitFx[0] ? trap->FX_RegisterEffect( wm->hitFx ) : c->impactFx[m];
		c->tracer[m] = wm->tracerFx[0] ? trap->R_RegisterShader( wm->tracerFx ) : 0;
		c->numFire[m] = 0;
		if ( wm->fireSound[0] )
		{
			int n = wm->fireSounds > 0 ? wm->fireSounds : 1;
			for ( k = 0; k < n && k < 8; k++ )
			{
				c->fire[m][c->numFire[m]] = trap->S_RegisterSound( wm->fireSounds > 0 ? va( wm->fireSound, k + 1 ) : wm->fireSound );
				if ( c->fire[m][c->numFire[m]] )
				{
					c->numFire[m]++;
				}
			}
		}
	}
}

/* the server's list (CS_NICJK_WEAPONS): its numbers to ours, and what they need loaded */
void CG_WeaponDefsConfigString( void )
{
	int i;

	BG_WeaponDefsFromConfigString( CG_ConfigString( CS_NICJK_WEAPONS ) );
	for ( i = 1; i <= MAX_WEAPON_DEFS; i++ )
	{
		const weaponDef_t *w = BG_WeaponDefNet( i );
		if ( w )
		{
			CG_RegisterWeaponDef( w - bgWeaponDefs );
		}
	}
}

/* (at start) every ext_data/weapons/*.weapon - then the server's list */
void CG_InitWeaponDefs( void )
{
	memset( cgWeaponDefs, 0, sizeof( cgWeaponDefs ) );
	BG_LoadWeaponDefs();
	CG_WeaponDefsConfigString();
}

/* the weapon of its own an entity holds (a player, an NPC), or NULL */
const weaponDef_t *CG_EntWeaponDef( centity_t *cent )
{
	const weaponDef_t *w;

	if ( !cent || ( cent->currentState.eType != ET_PLAYER && cent->currentState.eType != ET_NPC ) )
	{
		return NULL;
	}
	if ( cent->currentState.number == cg.predictedPlayerState.clientNum && cg.snap
		 && !( cg.snap->ps.pm_flags & PMF_FOLLOW ) )
	{	// (us: as predicted)
		return BG_PlayerWeaponDef( &cg.predictedPlayerState );
	}
	w = BG_WeaponDefNet( WEAPONDEF_OF( cent->currentState.time2 ) );
	return ( w && w->base == cent->currentState.weapon ) ? w : NULL;
}

/* its model for a weapon number (which 0: its right hand, 1: its left - two of them), or NULL: the game's own */
void *CG_WeaponDefInstance( centity_t *cent, int weapon, int which )
{
	const weaponDef_t	*w = CG_EntWeaponDef( cent );
	cgWeaponDef_t		*c;

	if ( !w || w->base != weapon )
	{
		return NULL;
	}
	c = &cgWeaponDefs[w - bgWeaponDefs];
	if ( !c->registered )
	{
		CG_RegisterWeaponDef( w - bgWeaponDefs );
	}
	if ( which == 1 )
	{
		return w->dual ? c->g2[1] : NULL;
	}
	return c->g2[0];
}

/* charging its alt holding one: its own glow for the gun(s) (chargeFx, in its colour) - and how many guns (a pair: 2).
   0: the game's */
qhandle_t CG_WeaponDefChargeShader( centity_t *cent, int *guns )
{
	const weaponDef_t	*w = CG_EntWeaponDef( cent );
	cgWeaponDef_t		*c;

	if ( !w )
	{
		return 0;
	}
	c = &cgWeaponDefs[w - bgWeaponDefs];
	if ( !c->registered )
	{
		CG_RegisterWeaponDef( w - bgWeaponDefs );
	}
	if ( guns )
	{
		*guns = w->dual ? 2 : 1;
	}
	return c->charge;
}

/* zoomed in holding one with a scope of its own (zoomOverlay): that scope alone - square in the middle, black beside
   it - in place of the disruptor's (its rings, charge, ticks). qfalse: the game's */
qboolean CG_DrawWeaponDefScope( void )
{
	const weaponDef_t	*w = BG_PlayerWeaponDef( &cg.predictedPlayerState );
	cgWeaponDef_t		*c;
	float				side, xo;

	if ( !w || !w->zoomOverlay[0] )
	{
		return qfalse;
	}
	c = &cgWeaponDefs[w - bgWeaponDefs];
	if ( !c->registered )
	{
		CG_RegisterWeaponDef( w - bgWeaponDefs );
	}
	if ( !c->scope )
	{
		return qfalse;
	}
	side = SCREEN_HEIGHT * cgs.widthRatioCoef;		// (a square on the screen)
	xo = ( SCREEN_WIDTH - side ) * 0.5f;
	trap->R_SetColor( colorTable[CT_BLACK] );
	trap->R_DrawStretchPic( 0, 0, xo, SCREEN_HEIGHT, 0, 0, 0, 0, cgs.media.whiteShader );
	trap->R_DrawStretchPic( SCREEN_WIDTH - xo, 0, xo, SCREEN_HEIGHT, 0, 0, 0, 0, cgs.media.whiteShader );
	trap->R_SetColor( NULL );
	CG_DrawPic( xo, 0, side, SCREEN_HEIGHT, c->scope );
	return qtrue;
}

/* a pickup lying there carrying one (s.time2 bits 24-31, its base gun's item): its model on the ground - turned round
   its middle (itemModel is centred; a pair: crossed), so no midpoint of the game's gun - or NULL: the game's own */
void *CG_WeaponDefItemModel( centity_t *cent, int itemWeapon )
{
	const weaponDef_t	*w = BG_WeaponDefNet( WEAPONDEF_OF( cent->currentState.time2 ) );
	cgWeaponDef_t		*c;

	if ( !w || w->base != itemWeapon || cent->currentState.eType != ET_ITEM )
	{
		return NULL;
	}
	c = &cgWeaponDefs[w - bgWeaponDefs];
	if ( !c->registered )
	{
		CG_RegisterWeaponDef( w - bgWeaponDefs );
	}
	return c->g2Item;
}

/* its HUD icon in a box: the HUD look's one picture under every icon of its own (cg_wiconBg), its glow in the look's
   colour (cg_wiconGlow) while it has ammo, the gun (dimmed without ammo, as the game's _na icons); the SWTOR look
   (cg_hudStyle swtor): SWTOR's own item icon. qfalse: it has none - the game's icon instead */
qboolean CG_DrawWeaponDefIcon( int net, float x, float y, float w, float h, qboolean ammo )
{
	const weaponDef_t	*wd = BG_WeaponDefNet( net );
	cgWeaponDef_t		*c;
	static char			bgName[MAX_QPATH];
	static qhandle_t	bg;
	vec4_t				col;

	if ( !wd )
	{
		return qfalse;
	}
	c = &cgWeaponDefs[wd - bgWeaponDefs];
	if ( !c->registered )
	{
		CG_RegisterWeaponDef( wd - bgWeaponDefs );
	}
	if ( !c->icon[0] && !c->icon[2] )
	{
		return qfalse;
	}
	if ( Q_stricmp( bgName, cg_wiconBg.string ) )
	{
		Q_strncpyz( bgName, cg_wiconBg.string, sizeof( bgName ) );
		bg = bgName[0] && CG_WeaponDefFileExists( bgName ) ? trap->R_RegisterShaderNoMip( bgName ) : 0;
	}
	if ( bg )
	{
		trap->R_SetColor( NULL );
		CG_DrawPic( x, y, w, h, bg );
	}
	if ( !Q_stricmp( cg_hudStyle.string, "swtor" ) && c->icon[2] )
	{
		VectorSet4( col, ammo ? 1.0f : 0.45f, ammo ? 1.0f : 0.45f, ammo ? 1.0f : 0.45f, 1.0f );
		trap->R_SetColor( col );
		CG_DrawPic( x, y, w, h, c->icon[2] );
		trap->R_SetColor( NULL );
		return qtrue;
	}
	if ( !c->icon[0] )
	{
		return qfalse;
	}
	if ( ammo && c->icon[1] )
	{
		VectorSet4( col, 1, 0.55f, 0.15f, 0.9f );
		sscanf( cg_wiconGlow.string, "%f %f %f %f", &col[0], &col[1], &col[2], &col[3] );
		if ( col[3] > 0 )
		{
			trap->R_SetColor( col );
			CG_DrawPic( x, y, w, h, c->icon[1] );
		}
	}
	VectorSet4( col, ammo ? 1.0f : 0.6f, ammo ? 1.0f : 0.6f, ammo ? 1.0f : 0.6f, 1.0f );
	trap->R_SetColor( col );
	CG_DrawPic( x, y, w, h, c->icon[0] );
	trap->R_SetColor( NULL );
	return qtrue;
}

/* fired (EV_FIRE_WEAPON / EV_ALT_FIRE): its flash at its muzzle - two of them, in turn - and its sound. qfalse: the
   game's own */
qboolean CG_WeaponDefFire( centity_t *cent, qboolean altFire )
{
	const weaponDef_t	*w = CG_EntWeaponDef( cent );
	cgWeaponDef_t		*c;
	int					m = altFire ? 1 : 0, model = 1, num = cent->currentState.number;

	if ( !w )
	{
		return qfalse;
	}
	c = &cgWeaponDefs[w - bgWeaponDefs];
	if ( !c->registered )
	{
		CG_RegisterWeaponDef( w - bgWeaponDefs );
	}
	if ( w->dual && num >= 0 && num < MAX_GENTITIES && ( cgWeaponDefShots[num]++ & 1 ) )
	{
		model = 2;
	}
	if ( c->numFire[m] )
	{
		trap->S_StartSound( NULL, num, CHAN_WEAPON, c->fire[m][rand() % c->numFire[m]] );
	}
	{	// (its flash at its muzzle - two of them firing their alt together: at both)
		int k, first = model, last = model;
		if ( w->dual && altFire )
		{
			first = 1;
			last = 2;
		}
		for ( k = first; k <= last; k++ )
		{
			if ( c->flashFx[m] && cent->ghoul2 && trap->G2API_HasGhoul2ModelOnIndex( &cent->ghoul2, k )
				 && ( num != cg.predictedPlayerState.clientNum || cg.renderingThirdPerson ) )
			{
				int			bolt = trap->G2API_AddBolt( cent->ghoul2, k, "*flash" );
				mdxaBone_t	mat;
				vec3_t		org, fwd;

				AngleVectors( cent->lerpAngles, fwd, NULL, NULL );
				if ( bolt >= 0 && trap->G2API_GetBoltMatrix( cent->ghoul2, k, bolt, &mat, cent->turAngles, cent->lerpOrigin,
						cg.time, cgs.gameModels, cent->modelScale ) )
				{
					VectorSet( org, mat.matrix[0][3], mat.matrix[1][3], mat.matrix[2][3] );
					trap->FX_PlayEffectID( c->flashFx[m], org, fwd, -1, -1, qfalse );
				}
			}
		}
	}
	return qtrue;
}

/* a shot from `shooter` that left the game's muzzle at `from`: the muzzle of the gun it holds, as drawn, nearest to
   that (two of them: the hand it came from) - qfalse: none drawn there. The game works its muzzle out on the server
   from the eyes, which cannot know the pose its gun is drawn in (a SWTOR skeleton's, its aim): ~10 off */
static qboolean CG_WeaponDefDrawnMuzzle( int shooter, const vec3_t from, vec3_t out )
{
	centity_t	*sc;
	float		best = 40.0f;
	int			k;

	if ( shooter < 0 || shooter >= MAX_CLIENTS )
	{
		return qfalse;
	}
	sc = &cg_entities[shooter];
	if ( !sc->ghoul2 || !CG_EntWeaponDef( sc ) || ( shooter == cg.predictedPlayerState.clientNum && !cg.renderingThirdPerson ) )
	{
		return qfalse;
	}
	for ( k = 1; k <= 2; k++ )
	{
		mdxaBone_t	mat;
		int			bolt;
		vec3_t		p;

		if ( !trap->G2API_HasGhoul2ModelOnIndex( &sc->ghoul2, k ) || ( bolt = trap->G2API_AddBolt( sc->ghoul2, k, "*flash" ) ) < 0
			 || !trap->G2API_GetBoltMatrix( sc->ghoul2, k, bolt, &mat, sc->turAngles, sc->lerpOrigin, cg.time, cgs.gameModels,
					sc->modelScale ) )
		{
			continue;
		}
		VectorSet( p, mat.matrix[0][3], mat.matrix[1][3], mat.matrix[2][3] );
		if ( Distance( p, from ) < best )
		{
			best = Distance( p, from );
			VectorCopy( p, out );
		}
	}
	return (qboolean)( best < 40.0f );
}

/* one of its bolts in flight: its effect along its way, each frame. qfalse: the game's own */
qboolean CG_WeaponDefMissile( centity_t *cent )
{
	static int		launched[MAX_GENTITIES];		// (each bolt seen: drawn from its gun's muzzle as drawn when first
	static int		seenAt[MAX_GENTITIES];			// seen, onto its own way within 120 ms - it is first seen up to a
	static vec3_t	fromMuzzle[MAX_GENTITIES];		// quarter second into its flight: the game sends it on ahead, the
	static qboolean	haveMuzzle[MAX_GENTITIES];		// net lags it; counted from its launch it appeared far off)
	vec3_t			org;
	const weaponDef_t	*w = BG_WeaponDefNet( WEAPONDEF_OF( cent->currentState.time2 ) );
	cgWeaponDef_t		*c;
	int					m = ( cent->currentState.eFlags & EF_ALT_FIRING ) ? 1 : 0;
	vec3_t				fwd;

	if ( !w || w->base != cent->currentState.weapon )
	{
		return qfalse;
	}
	c = &cgWeaponDefs[w - bgWeaponDefs];
	if ( !c->registered )
	{
		CG_RegisterWeaponDef( w - bgWeaponDefs );
	}
	BG_EvaluateTrajectoryDelta( &cent->currentState.pos, cg.time, fwd );
	if ( VectorNormalize( fwd ) < 0.001f )
	{
		fwd[2] = 1;
	}
	VectorCopy( cent->lerpOrigin, org );
	{
		int n = cent->currentState.number;
		if ( launched[n] != cent->currentState.pos.trTime )
		{
			vec3_t mz;
			launched[n] = cent->currentState.pos.trTime;
			seenAt[n] = cg.time;
			haveMuzzle[n] = (qboolean)( cg.time - cent->currentState.pos.trTime < 600
				&& CG_WeaponDefDrawnMuzzle( cent->currentState.owner, cent->currentState.pos.trBase, mz ) );
			if ( haveMuzzle[n] )
			{
				VectorCopy( mz, fromMuzzle[n] );
			}
		}
		if ( haveMuzzle[n] && cg.time - seenAt[n] < 120 )
		{	// (from the muzzle to where it really is, easing in)
			float t = ( cg.time - seenAt[n] ) / 120.0f, f = t * ( 2.0f - t );
			vec3_t d;
			VectorSubtract( cent->lerpOrigin, fromMuzzle[n], d );
			VectorMA( fromMuzzle[n], f, d, org );
		}
		if ( haveMuzzle[n] )
		{	// (its streak trails 40 behind it: while it is that near the muzzle, drawn with its tail at the muzzle - it
			// grows out of the barrel; hidden there it left a gap after the flash, 2026-11-30)
			vec3_t	d;
			float	along;
			VectorSubtract( org, fromMuzzle[n], d );
			along = DotProduct( d, fwd );
			if ( along < 40.0f )
			{
				VectorMA( fromMuzzle[n], 40.0f, fwd, org );
			}
		}
	}
	if ( c->boltFx[m] )
	{
		trap->FX_PlayEffectID( c->boltFx[m], org, fwd, -1, -1, qfalse );
	}
	if ( cg_poseDebug.integer == 11 )
	{//(tests: a bolt just fired - where it started against our gun's muzzle as drawn: forward, right, up of our view)
		static int		seenTime[MAX_GENTITIES];
		int				n = cent->currentState.number;
		centity_t		*me = &cg_entities[cg.predictedPlayerState.clientNum];

		if ( seenTime[n] != cent->currentState.pos.trTime && me->ghoul2 )
		{
			int k;
			seenTime[n] = cent->currentState.pos.trTime;
			for ( k = 1; k <= 2; k++ )
			{
				mdxaBone_t	mat;
				int			bolt;
				vec3_t		f, r, u, d;

				if ( !trap->G2API_HasGhoul2ModelOnIndex( &me->ghoul2, k ) || ( bolt = trap->G2API_AddBolt( me->ghoul2, k, "*flash" ) ) < 0
					 || !trap->G2API_GetBoltMatrix( me->ghoul2, k, bolt, &mat, me->turAngles, me->lerpOrigin, cg.time,
							cgs.gameModels, me->modelScale ) )
				{
					continue;
				}
				AngleVectors( cg.predictedPlayerState.viewangles, f, r, u );
				VectorSet( d, cent->currentState.pos.trBase[0] - mat.matrix[0][3], cent->currentState.pos.trBase[1] - mat.matrix[1][3],
					cent->currentState.pos.trBase[2] - mat.matrix[2][3] );
				Com_Printf( "bolt %i from muzzle %i: %.1f away (forward %.1f right %.1f up %.1f), view pitch %.0f\n", n, k,
					VectorLength( d ), DotProduct( d, f ), DotProduct( d, r ), DotProduct( d, u ), cg.predictedPlayerState.viewangles[PITCH] );
			}
		}
	}
	return qtrue;
}

/* one of its bolts hit something (flesh: a body) - its impact. qfalse: the game's own */
qboolean CG_WeaponDefImpact( entityState_t *es, vec3_t pos, vec3_t dir, qboolean flesh )
{
	const weaponDef_t	*w = BG_WeaponDefNet( WEAPONDEF_OF( es->time2 ) );
	cgWeaponDef_t		*c;
	int					m = ( es->eFlags & EF_ALT_FIRING ) ? 1 : 0, fx;

	if ( !w || w->base != es->weapon )
	{
		return qfalse;
	}
	c = &cgWeaponDefs[w - bgWeaponDefs];
	fx = flesh ? c->hitFx[m] : c->impactFx[m];
	if ( fx )
	{
		trap->FX_PlayEffectID( fx, pos, dir, -1, -1, qfalse );
	}
	return qtrue;
}

/* one of its beams (hitscan): its line from the muzzle to where it hit, its impact there. qfalse: the game's own */
qboolean CG_WeaponDefBeam( entityState_t *es, vec3_t start, vec3_t end )
{
	const weaponDef_t	*w = BG_WeaponDefNet( WEAPONDEF_OF( es->time2 ) );
	cgWeaponDef_t		*c;
	vec3_t				dir, white = { 1, 1, 1 };

	if ( !w )
	{
		return qfalse;
	}
	c = &cgWeaponDefs[w - bgWeaponDefs];
	if ( c->tracer[0] )
	{
		vec3_t from;
		if ( !CG_WeaponDefDrawnMuzzle( es->eventParm, start, from ) )	// (from its gun's muzzle as drawn)
		{
			VectorCopy( start, from );
		}
		trap->FX_AddLine( from, end, 3.0f, 1.5f, 0.0f, 1.0f, 0.0f, 0.0f, white, white, 0.0f, 300, c->tracer[0], 0 );
	}
	VectorSubtract( start, end, dir );
	VectorNormalize( dir );
	if ( c->impactFx[0] )
	{
		trap->FX_PlayEffectID( c->impactFx[0], end, dir, -1, -1, qfalse );
	}
	return qtrue;
}

/*
---------------------------------------------------------------------------
Picking them: each its own weapon, added to the game's (the game's guns stay). Its base is what the game's own code
selects (cg.weaponSelect), cg.weaponDefSelect which of its own (0: the game's own); the command sends
WP_NUM_WEAPONS + its number - 1. Its slot's key, pressed again, goes on to the next of them; next / prev weapon too.
---------------------------------------------------------------------------
*/
qboolean CG_OwnsWeaponDef( int net )
{
	return (qboolean)( net >= 1 && net <= MAX_WEAPON_DEFS && BG_WeaponDefNet( net )
		&& ( cg.weaponDefsOwned[( net - 1 ) >> 5] & ( 1u << ( ( net - 1 ) & 31 ) ) ) );
}

/* the next one it has on that base after `after` (0: the first), 0: none */
int CG_NextOwnedDef( int base, int after )
{
	int net;

	for ( net = after + 1; net <= MAX_WEAPON_DEFS; net++ )
	{
		if ( CG_OwnsWeaponDef( net ) && BG_WeaponDefNet( net )->base == base )
		{
			return net;
		}
	}
	return 0;
}

/* the one before `before` on that base (0: the last), 0: none */
int CG_PrevOwnedDef( int base, int before )
{
	int net;

	for ( net = before ? before - 1 : MAX_WEAPON_DEFS; net >= 1; net-- )
	{
		if ( CG_OwnsWeaponDef( net ) && BG_WeaponDefNet( net )->base == base )
		{
			return net;
		}
	}
	return 0;
}

/* the server's wdefs <hex words>: which it has */
void CG_WeaponDefsOwnedCmd( void )
{
	int i;

	for ( i = 0; i < ( MAX_WEAPON_DEFS + 31 ) / 32; i++ )
	{
		cg.weaponDefsOwned[i] = (unsigned)strtoul( CG_Argv( i + 1 ), NULL, 16 );
	}
	if ( cg.weaponDefSelect && !CG_OwnsWeaponDef( cg.weaponDefSelect ) )
	{
		cg.weaponDefSelect = 0;
	}
	{	// (" p<n>": it just picked that one up - switched to, as the game does to a gun it picks up: cg_autoSwitch)
		const char *p = CG_Argv( ( MAX_WEAPON_DEFS + 31 ) / 32 + 1 );
		const weaponDef_t *w = p[0] == 'p' ? BG_WeaponDefNet( atoi( p + 1 ) ) : NULL;
		if ( w && cg_autoSwitch.integer && CG_OwnsWeaponDef( atoi( p + 1 ) ) && !( cg.snap && ( cg.snap->ps.pm_flags & PMF_FOLLOW ) ) )
		{
			cg.weaponSelectTime = cg.time;
			cg.weaponSelect = w->base;
			cg.weaponDefSelect = atoi( p + 1 );
		}
	}
}

/* what the command sends: its base, or WP_NUM_WEAPONS + its number - 1 (a pick that went elsewhere is dropped) */
int CG_WeaponCmdValue( void )
{
	const weaponDef_t *w = cg.weaponDefSelect ? BG_WeaponDefNet( cg.weaponDefSelect ) : NULL;

	if ( !w || w->base != cg.weaponSelect || !CG_OwnsWeaponDef( cg.weaponDefSelect ) )
	{
		cg.weaponDefSelect = 0;
		return cg.weaponSelect;
	}
	return WP_NUM_WEAPONS + cg.weaponDefSelect - 1;
}

/* wpn <name>: one of its own, by name (wpn alone: the list of those it has) */
void CG_Wpn_f( void )
{
	const char	*name = CG_Argv( 1 );
	int			net;

	if ( !name[0] )
	{
		for ( net = 1; net <= MAX_WEAPON_DEFS; net++ )
		{
			if ( CG_OwnsWeaponDef( net ) )
			{
				Com_Printf( "%s - %s\n", BG_WeaponDefNet( net )->name, BG_WeaponDefNet( net )->display );
			}
		}
		return;
	}
	for ( net = 1; net <= MAX_WEAPON_DEFS; net++ )
	{
		const weaponDef_t *w = BG_WeaponDefNet( net );
		if ( w && !Q_stricmp( w->name, name ) )
		{
			if ( !CG_OwnsWeaponDef( net ) )
			{
				Com_Printf( "You don't have %s\n", w->display );
				return;
			}
			cg.weaponSelect = w->base;
			cg.weaponDefSelect = net;
			cg.weaponSelectTime = cg.time;
			return;
		}
	}
	Com_Printf( "No weapon %s\n", name );
}

/* its name for the weapon bar, or NULL: the game's own */
const char *CG_WeaponDefSelectName( void )
{
	const weaponDef_t *w = cg.weaponDefSelect ? BG_WeaponDefNet( cg.weaponDefSelect ) : NULL;
	return ( w && w->base == cg.weaponSelect ) ? w->display : NULL;
}
