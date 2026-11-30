/*
===========================================================================
NicJK: weapons as files - ext_data/weapons/<name>.weapon

Every weapon its own data (owner, 2026-11-29: "nothing hard-coded ... import weapons and add them to the list instead of
overwriting the existing ones"). A weapon rides on one of the game's own (its base: the slot it is selected with, its
ammo, and what clients without NicJK see and fire); NicJK clients and servers give it its own models, its fire modes
(bolts, spreads, hitscan beams: damage, speed, rate, ammo, splash, gravity, bounces), its effects and sounds, its
character's actions (its class: SWTOR's pistol / 2pistol / rifle / bfg sets), and a second one in the left hand (dual).

	weapon swtor_dh17
	{
		name		"DH-17 blaster pistol"
		base		WP_BRYAR_PISTOL
		class		pistol
		dual		0
		model		models/weapons2/swtor_dh17/dh17_w.glm		// in the game's own hand (its base's frame)
		modelOwn	models/weapons2/swtor_dh17/dh17_own.glm		// on a SWTOR skeleton's RightWeapon / LeftWeapon bone
		viewModel	models/weapons2/swtor_dh17/dh17.md3			// first person (its base's frame)
		icon		gfx/hud/w_icon_swtor_dh17
		primary
		{
			type		bolt		// bolt, hitscan
			damage		20
			speed		2300		// a bolt's units a second
			fireTime	400			// ms between shots
			ammo		1
			count		1			// bolts / beams a shot
			spread		0			// degrees
			splashDamage 0
			splashRadius 0
			gravity		0			// 1: it falls
			bounce		0			// how many times it bounces
			life		10000		// ms
			size		1			// its box's half size
			boltFx		swtor/dh17_bolt
			flashFx		swtor/dh17_flash
			impactFx	swtor/dh17_impact
			hitFx		swtor/dh17_hit
			tracerFx	swtor/dh17_tracer	// hitscan: the beam, along it
			fireSound	sound/weapons/swtor_dh17/fire%d.wav
			fireSounds	3
		}
		alt { ... }
	}

On the network (clients without NicJK see the base): a player's weapon of its own rides in playerState holocronBits
bits 24-31 (entityState time2 for others, its bolts and beams) - its number + 1 in the server's list
(CS_NICJK_WEAPONS); holocrons use the low bits only.
===========================================================================
*/

#include "qcommon/q_shared.h"
#include "bg_public.h"
#include "bg_local.h"

#ifdef _GAME
	#include "g_local.h"
#elif _CGAME
	#include "cgame/cg_local.h"
#elif UI_BUILD
	#include "ui/ui_local.h"
#endif

weaponDef_t	bgWeaponDefs[MAX_WEAPON_DEFS];
int			bgNumWeaponDefs;
static int	bgWeaponNet[MAX_WEAPON_DEFS + 1];		// the server's number (1-based) -> ours, -1: we lack it
static char	bgWeaponText[65536];

static const struct { const char *name; int wp; } bgWeaponBases[] = {
	{ "WP_STUN_BATON", WP_STUN_BATON },			{ "WP_MELEE", WP_MELEE },
	{ "WP_SABER", WP_SABER },					{ "WP_BRYAR_PISTOL", WP_BRYAR_PISTOL },
	{ "WP_BLASTER", WP_BLASTER },				{ "WP_DISRUPTOR", WP_DISRUPTOR },
	{ "WP_BOWCASTER", WP_BOWCASTER },			{ "WP_REPEATER", WP_REPEATER },
	{ "WP_DEMP2", WP_DEMP2 },					{ "WP_FLECHETTE", WP_FLECHETTE },
	{ "WP_ROCKET_LAUNCHER", WP_ROCKET_LAUNCHER },	{ "WP_THERMAL", WP_THERMAL },
	{ "WP_TRIP_MINE", WP_TRIP_MINE },			{ "WP_DET_PACK", WP_DET_PACK },
	{ "WP_CONCUSSION", WP_CONCUSSION },			{ "WP_BRYAR_OLD", WP_BRYAR_OLD },
	{ NULL, 0 }
};

static void BG_WeaponModeDefaults( weaponMode_t *m )
{
	memset( m, 0, sizeof( *m ) );
	m->type = WDT_BOLT;
	m->damage = 20;
	m->speed = 2300;
	m->fireTime = 400;
	m->ammo = 1;
	m->count = 1;
	m->life = 10000;
	m->size = 1;
}

static void BG_ParseWeaponMode( const char **p, weaponMode_t *m, const char *file )
{
	char *tok = COM_ParseExt( p, qtrue );

	if ( Q_stricmp( tok, "{" ) )
	{
		Com_Printf( S_COLOR_YELLOW "%s: '{' expected, found '%s'\n", file, tok );
		return;
	}
	while ( 1 )
	{
		char key[MAX_QPATH];

		tok = COM_ParseExt( p, qtrue );
		if ( !tok[0] || !Q_stricmp( tok, "}" ) )
		{
			break;
		}
		Q_strncpyz( key, tok, sizeof( key ) );
		tok = COM_ParseExt( p, qfalse );
		if ( !Q_stricmp( key, "type" ) )			m->type = !Q_stricmp( tok, "hitscan" ) ? WDT_HITSCAN : WDT_BOLT;
		else if ( !Q_stricmp( key, "damage" ) )		m->damage = atoi( tok );
		else if ( !Q_stricmp( key, "speed" ) )		m->speed = atof( tok );
		else if ( !Q_stricmp( key, "fireTime" ) )	m->fireTime = atoi( tok );
		else if ( !Q_stricmp( key, "ammo" ) )		m->ammo = atoi( tok );
		else if ( !Q_stricmp( key, "count" ) )		m->count = atoi( tok );
		else if ( !Q_stricmp( key, "spread" ) )		m->spread = atof( tok );
		else if ( !Q_stricmp( key, "splashDamage" ) )	m->splashDamage = atoi( tok );
		else if ( !Q_stricmp( key, "splashRadius" ) )	m->splashRadius = atof( tok );
		else if ( !Q_stricmp( key, "gravity" ) )	m->gravity = atoi( tok );
		else if ( !Q_stricmp( key, "bounce" ) )		m->bounce = atoi( tok );
		else if ( !Q_stricmp( key, "life" ) )		m->life = atoi( tok );
		else if ( !Q_stricmp( key, "size" ) )		m->size = atof( tok );
		else if ( !Q_stricmp( key, "boltFx" ) )		Q_strncpyz( m->boltFx, tok, sizeof( m->boltFx ) );
		else if ( !Q_stricmp( key, "flashFx" ) )	Q_strncpyz( m->flashFx, tok, sizeof( m->flashFx ) );
		else if ( !Q_stricmp( key, "impactFx" ) )	Q_strncpyz( m->impactFx, tok, sizeof( m->impactFx ) );
		else if ( !Q_stricmp( key, "hitFx" ) )		Q_strncpyz( m->hitFx, tok, sizeof( m->hitFx ) );
		else if ( !Q_stricmp( key, "tracerFx" ) )	Q_strncpyz( m->tracerFx, tok, sizeof( m->tracerFx ) );
		else if ( !Q_stricmp( key, "fireSound" ) )	Q_strncpyz( m->fireSound, tok, sizeof( m->fireSound ) );
		else if ( !Q_stricmp( key, "fireSounds" ) )	m->fireSounds = atoi( tok );
		else
		{
			Com_Printf( S_COLOR_YELLOW "%s: unknown key '%s'\n", file, key );
		}
		SkipRestOfLine( p );
	}
	if ( m->count < 1 ) m->count = 1;
	if ( m->count > 16 ) m->count = 16;
	if ( m->fireTime < 50 ) m->fireTime = 50;
	if ( m->life < 100 ) m->life = 100;
}

static void BG_ParseWeaponText( const char *text, const char *file )
{
	const char	*p = text;
	char		*tok;

	COM_BeginParseSession( file );
	while ( 1 )
	{
		weaponDef_t	*w;

		tok = COM_ParseExt( &p, qtrue );
		if ( !tok[0] )
		{
			break;
		}
		if ( Q_stricmp( tok, "weapon" ) )
		{
			Com_Printf( S_COLOR_YELLOW "%s: 'weapon' expected, found '%s'\n", file, tok );
			break;
		}
		tok = COM_ParseExt( &p, qtrue );
		if ( bgNumWeaponDefs >= MAX_WEAPON_DEFS )
		{
			Com_Printf( S_COLOR_YELLOW "%s: more than %d weapons - %s left out\n", file, MAX_WEAPON_DEFS, tok );
			break;
		}
		w = &bgWeaponDefs[bgNumWeaponDefs];
		memset( w, 0, sizeof( *w ) );
		Q_strncpyz( w->name, tok, sizeof( w->name ) );
		Q_strncpyz( w->display, tok, sizeof( w->display ) );
		w->base = WP_BRYAR_PISTOL;
		BG_WeaponModeDefaults( &w->mode[0] );
		BG_WeaponModeDefaults( &w->mode[1] );
		tok = COM_ParseExt( &p, qtrue );
		if ( Q_stricmp( tok, "{" ) )
		{
			Com_Printf( S_COLOR_YELLOW "%s: '{' expected after weapon %s\n", file, w->name );
			break;
		}
		while ( 1 )
		{
			char key[MAX_QPATH];

			tok = COM_ParseExt( &p, qtrue );
			if ( !tok[0] || !Q_stricmp( tok, "}" ) )
			{
				break;
			}
			Q_strncpyz( key, tok, sizeof( key ) );
			if ( !Q_stricmp( key, "primary" ) || !Q_stricmp( key, "alt" ) )
			{
				BG_ParseWeaponMode( &p, &w->mode[Q_stricmp( key, "alt" ) ? 0 : 1], file );
				continue;
			}
			tok = COM_ParseExt( &p, qfalse );
			if ( !Q_stricmp( key, "name" ) )			Q_strncpyz( w->display, tok, sizeof( w->display ) );
			else if ( !Q_stricmp( key, "base" ) )
			{
				int k;
				for ( k = 0; bgWeaponBases[k].name; k++ )
				{
					if ( !Q_stricmp( bgWeaponBases[k].name, tok ) )
					{
						w->base = bgWeaponBases[k].wp;
					}
				}
			}
			else if ( !Q_stricmp( key, "class" ) )		Q_strncpyz( w->cls, tok, sizeof( w->cls ) );
			else if ( !Q_stricmp( key, "dual" ) )		w->dual = atoi( tok );
			else if ( !Q_stricmp( key, "model" ) )		Q_strncpyz( w->model, tok, sizeof( w->model ) );
			else if ( !Q_stricmp( key, "modelOwn" ) )	Q_strncpyz( w->modelOwn, tok, sizeof( w->modelOwn ) );
			else if ( !Q_stricmp( key, "viewModel" ) )	Q_strncpyz( w->viewModel, tok, sizeof( w->viewModel ) );
			else if ( !Q_stricmp( key, "icon" ) )		Q_strncpyz( w->icon, tok, sizeof( w->icon ) );
			else if ( !Q_stricmp( key, "itemModel" ) )	Q_strncpyz( w->itemModel, tok, sizeof( w->itemModel ) );
			else if ( !Q_stricmp( key, "zoomOverlay" ) )	Q_strncpyz( w->zoomOverlay, tok, sizeof( w->zoomOverlay ) );
			else if ( !Q_stricmp( key, "chargeFx" ) )	Q_strncpyz( w->chargeFx, tok, sizeof( w->chargeFx ) );
			else if ( !Q_stricmp( key, "muzzleOwn" ) || !Q_stricmp( key, "muzzleOwnLeft" ) )
			{	// (on a SWTOR skeleton the gun is where SWTOR's animation holds it: its shots start at its muzzle)
				float *m = w->muzzleOwn[Q_stricmp( key, "muzzleOwn" ) ? 1 : 0];
				m[0] = atof( tok );
				m[1] = atof( COM_ParseExt( &p, qfalse ) );
				m[2] = atof( COM_ParseExt( &p, qfalse ) );
				w->hasMuzzleOwn = 1;
			}
			else
			{
				Com_Printf( S_COLOR_YELLOW "%s: unknown key '%s'\n", file, key );
			}
			SkipRestOfLine( &p );
		}
		bgNumWeaponDefs++;
	}
}

/* every ext_data/weapons/*.weapon, in the file list's order (the server's list is what counts on the network) */
void BG_LoadWeaponDefs( void )
{
	char	list[16384], *name;
	int		n, i;

	bgNumWeaponDefs = 0;
	n = trap->FS_GetFileList( "ext_data/weapons", ".weapon", list, sizeof( list ) );
	name = list;
	for ( i = 0; i < n; i++, name += strlen( name ) + 1 )
	{
		fileHandle_t	f;
		int				len = trap->FS_Open( va( "ext_data/weapons/%s", name ), &f, FS_READ );

		if ( !f || len <= 0 )
		{
			if ( f )
			{
				trap->FS_Close( f );
			}
			continue;
		}
		if ( len >= (int)sizeof( bgWeaponText ) )
		{
			Com_Printf( S_COLOR_YELLOW "ext_data/weapons/%s is too big\n", name );
			trap->FS_Close( f );
			continue;
		}
		trap->FS_Read( bgWeaponText, len, f );
		bgWeaponText[len] = 0;
		trap->FS_Close( f );
		BG_ParseWeaponText( bgWeaponText, name );
	}
	for ( i = 0; i <= MAX_WEAPON_DEFS; i++ )
	{	// (until the server says otherwise: ours, in our order)
		bgWeaponNet[i] = i >= 1 && i <= bgNumWeaponDefs ? i - 1 : -1;
	}
}

/* (the server) its list for CS_NICJK_WEAPONS: the names, in its order */
const char *BG_WeaponDefsConfigString( void )
{
	static char	cs[MAX_WEAPON_DEFS * ( MAX_QPATH + 1 ) + 1];
	int			i;

	cs[0] = 0;
	for ( i = 0; i < bgNumWeaponDefs; i++ )
	{
		Q_strcat( cs, sizeof( cs ), va( "%s%s", i ? " " : "", bgWeaponDefs[i].name ) );
	}
	return cs;
}

/* (a client) the server's list: its numbers to ours, by name */
void BG_WeaponDefsFromConfigString( const char *cs )
{
	const char	*p = cs;
	int			k = 1, i;

	for ( i = 0; i <= MAX_WEAPON_DEFS; i++ )
	{
		bgWeaponNet[i] = -1;
	}
	while ( p && *p && k <= MAX_WEAPON_DEFS )
	{
		char *tok = COM_ParseExt( &p, qfalse );
		if ( !tok[0] )
		{
			break;
		}
		for ( i = 0; i < bgNumWeaponDefs; i++ )
		{
			if ( !Q_stricmp( bgWeaponDefs[i].name, tok ) )
			{
				bgWeaponNet[k] = i;
				break;
			}
		}
		k++;
	}
}

/* a weapon by the server's number (1-based; 0: none) */
const weaponDef_t *BG_WeaponDefNet( int net )
{
	if ( net <= 0 || net > MAX_WEAPON_DEFS || bgWeaponNet[net] < 0 || bgWeaponNet[net] >= bgNumWeaponDefs )
	{
		return NULL;
	}
	return &bgWeaponDefs[bgWeaponNet[net]];
}

/* a weapon by name -> its server number (1-based), 0: none */
int BG_WeaponDefByName( const char *name )
{
	int i;

	for ( i = 0; i < bgNumWeaponDefs; i++ )
	{
		if ( !Q_stricmp( bgWeaponDefs[i].name, name ) )
		{
			return i + 1;
		}
	}
	return 0;
}

/* the weapon of its own a player holds (playerState), or NULL: its base's own */
const weaponDef_t *BG_PlayerWeaponDef( const playerState_t *ps )
{
	const weaponDef_t *w = BG_WeaponDefNet( WEAPONDEF_OF( ps->holocronBits ) );
	return ( w && w->base == ps->weapon ) ? w : NULL;
}
