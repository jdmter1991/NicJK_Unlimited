/*
===========================================================================
cg_mapfx.c -- a map's ambient effects played by the client (.swmap or .tfx)

A MapForge .swmap takes priority when the native SWTOR runtime can register all
its graphs. Keep at most one instance per placement and reserve room for combat.
cg_mapFx 2 logs playback, including legacy fx_runner entities.

A map may ship maps/<name>.tfx beside its .bsp (written by the JKA Mod Studio for SWTOR maps): every ambient effect
it has - steam, fire, sparks, insects - as a position, angles, effect file and interval. They are not game entities
(fx_runner): no entity slot (2,048 in all), nothing in the map's first message to a client (MAX_MSGLEN), no effect
name in the server's table (MAX_FX 64) and no network traffic. Each client plays the ones near its view and in its
PVS, every delay + random ms - what CG_FX does for an fx_runner. The same file gives every player the same effects.

Format (little endian): "TFX1", u32 numFiles, u32 numEffects; numFiles x char[64] effect file names;
numEffects x { float origin[3], float angles[3], u16 file, u16 flags, float delay (ms), float random (ms) } (36 bytes).

cg_mapFx 0 turns them off; cg_mapFxDistance (units) is how near the view an effect has to be to play.
===========================================================================
*/

#include "cg_local.h"
#include "cg_swtorfx.h"
#include "../swtorfx/swfx_key.h"

#define MAPFX_MAX_FILES		512
#define MAPFX_MAX			32768
#define MAPFX_RECORD		36

typedef struct {
	vec3_t	origin;
	vec3_t	dir;
	int		fx;			// FX_RegisterEffect's id, 0 = not loaded
	int		next;		// cg.time it plays next
	float	delay, random;
} mapFx_t;

static mapFx_t	s_fx[MAPFX_MAX];
static int		s_numFx;
static vmCvar_t	cg_mapFx, cg_mapFxDistance;

static unsigned int MapFX_U32( const byte *p ) {
	return (unsigned int)p[0] | ( (unsigned int)p[1] << 8 ) | ( (unsigned int)p[2] << 16 ) | ( (unsigned int)p[3] << 24 );
}

static float MapFX_F32( const byte *p ) {
	unsigned int u = MapFX_U32( p );
	float f;
	memcpy( &f, &u, 4 );
	return f;
}

qboolean CG_MapFX_Debug( void ) {
	return cg_mapFx.integer > 1 ? qtrue : qfalse;
}

static qboolean reportedLegacy;
// MapForge v1. Parse the whole sidecar before registering any effects. A bad
// placement or a missing graph selects the map's ordinary .tfx as a unit.
#define SWMAP_ACTIVE 48
#define SWMAP_BYTES (16 * 1024 * 1024)
typedef struct {
	vec3_t origin;
	matrix3_t axes;
	float minSq, maxSq;
	int file, delay, jitter, last, wait, handle, seed;
} swPlacement_t;

static swPlacement_t swRows[MAPFX_MAX];
static int swFiles[MAPFX_MAX_FILES], swCount, swLastTime;
static qboolean swPresent, swEnabled, swPlaying;

static void SWMap_Stop( void ) {
	int i;
	for ( i = 0; i < swCount; ++i ) {
		if ( swRows[i].handle ) CG_SwtorFx_Kill( swRows[i].handle );
		swRows[i].handle = swRows[i].wait = 0;
	}
	swPlaying = qfalse;
}

static void SWMap_Clear( void ) {
	SWMap_Stop();
	swCount = swLastTime = 0;
	swPresent = swEnabled = qfalse;
}

// Split a single line in place. Quotes may surround a path containing spaces.
static int SWMap_Tokens( char *p, char **words ) {
	int n = 0;
	char *end = strstr( p, "//" );
	if ( end ) *end = 0;
	for (;;) {
		p += strspn( p, " \t\r" );
		if ( !*p ) return n;
		if ( n == 23 ) return -1;
		if ( *p == '"' ) {
			words[n++] = ++p;
			p = strchr( p, '"' );
			if ( !p || ( p[1] && !strchr( " \t\r", p[1] ) ) ) return -1;
		} else {
			words[n++] = p;
			p += strcspn( p, " \t\r" );
		}
		if ( *p ) *p++ = 0;
	}
}

static qboolean SWMap_Hex( const char *s ) {
	return strlen( s ) == 16 && strspn( s, "0123456789abcdef" ) == 16 ? qtrue : qfalse;
}

static qboolean SWMap_Row( char **t, swPlacement_t *e ) {
	char path[512], key[17];
	uint64_t hash;
	float v[19];
	vec3_t normal;
	int i, j;
	size_t len = strlen( t[1] );
	if ( len > 500 || len < 23 || strncmp( t[1], "/art/fx/fxspec/", 15 ) ||
		strcmp( t[1] + len - 7, ".fxspec" ) || strstr( t[1], "/../" ) ||
		strstr( t[1], "/./" ) || strpbrk( t[1], "\\:ABCDEFGHIJKLMNOPQRSTUVWXYZ\"" ) ||
		!SWMap_Hex( t[2] ) || !SWMap_Hex( t[22] ) ) return qfalse;
	Com_sprintf( path, sizeof( path ), "/resources%s", t[1] );
	hash = SWFX_Lookup3( path, strlen( path ) );
	Com_sprintf( key, sizeof( key ), "%08x%08x", (unsigned)( hash >> 32 ), (unsigned)hash );
	if ( strcmp( key, t[2] ) ) return qfalse;
	memset( e, 0, sizeof( *e ) );
	for ( i = 0; i < 19; ++i ) {
		char *end;
		float bound = i < 3 ? 1048576.0f : i < 12 ? 1.001f : i < 15 ? 256.0f : 86400.0f;
		v[i] = (float)strtod( t[i+3], &end );
		if ( end == t[i+3] || *end || !( v[i] >= -bound && v[i] <= bound ) ) return qfalse;
	}
	VectorCopy( v, e->origin );
	memcpy( e->axes, v + 3, sizeof( e->axes ) );
	for ( i = 0; i < 3; ++i ) {
		if ( fabsf( DotProduct( e->axes[i], e->axes[i] ) - 1 ) > 0.002f || !v[12+i] ) return qfalse;
		for ( j = 0; j < i; ++j )
			if ( fabsf( DotProduct( e->axes[i], e->axes[j] ) ) > 0.002f ) return qfalse;
	}
	CrossProduct( e->axes[0], e->axes[1], normal );
	if ( DotProduct( normal, e->axes[2] ) < 0.998f ) return qfalse;
	for ( i = 0; i < 3; ++i ) VectorScale( e->axes[i], v[12+i], e->axes[i] );
	// The v1 placement fields are source seconds and SWTOR distance units.
	// Zero range means no additional limit beyond cg_mapFxDistance.
	if ( v[15] < 0 || v[16] < 0 || v[17] < 0 || v[18] < 0 || ( v[18] && v[18] < v[17] ) ) return qfalse;
	e->delay = (int)( v[15] * 1000 );
	e->jitter = (int)( v[16] * 1000 );
	e->minSq = v[17] * v[17] * 310.0f * 310.0f;
	e->maxSq = v[18] * v[18] * 310.0f * 310.0f;
	e->seed = (int)( strtoul( t[22] + 8, NULL, 16 ) & 0x7fffffff );
	return qtrue;
}

static qboolean SWMap_Parse( char *p, const char *stem ) {
	const char *paths[MAPFX_MAX_FILES];
	char *t[23];
	const char *slash = strrchr( stem, '/' );
	int stage = 0, expected = 0, count = 0, files = 0, i;
	while ( p && *p ) {
		char *line = p;
		int n;
		p = strchr( line, '\n' );
		if ( p ) *p++ = 0;
		n = SWMap_Tokens( line, t );
		if ( !n ) continue;
		if ( stage < 6 && n != 2 ) return qfalse;
		switch ( stage ) {
		case 0:
			if ( strcmp( t[0], "swmap" ) || strcmp( t[1], "1" ) ) return qfalse;
			break;
		case 1:
			if ( strcmp( t[0], "map" ) || Q_stricmp( t[1], slash ? slash + 1 : stem ) ) return qfalse;
			break;
		case 2:
			if ( strcmp( t[0], "units" ) || strcmp( t[1], "310" ) ) return qfalse;
			break;
		case 3:
			if ( strcmp( t[0], "source" ) || !SWMap_Hex( t[1] ) ) return qfalse;
			break;
		case 4:
			if ( !strcmp( t[0], "fallback" ) ) {
				if ( Q_stricmpn( t[1], stem, strlen( stem ) ) || Q_stricmp( t[1]+strlen( stem ), ".tfx" ) ) return qfalse;
				break;
			}
			stage++;
			// fall through
		case 5:
			if ( strcmp( t[0], "effects" ) || !*t[1] || strlen( t[1] ) > 5 ||
				t[1][strspn( t[1], "0123456789" )] ) return qfalse;
			expected = atoi( t[1] );
			if ( expected > MAPFX_MAX ) return qfalse;
			break;
		default:
			if ( n != 23 || count >= expected || strcmp( t[0], "fx" ) || !SWMap_Row( t, &swRows[count] ) ) return qfalse;
			for ( i = 0; i < files; ++i ) if ( !strcmp( paths[i], t[1] ) ) break;
			if ( i == MAPFX_MAX_FILES ) return qfalse;
			if ( i == files ) paths[files++] = t[1];
			swRows[count++].file = i;
			continue;
		}
		stage++;
	}
	if ( stage != 6 || !count || count != expected ) return qfalse;
	for ( i = 0; i < files; ++i ) {
		swFiles[i] = CG_SwtorFx_Register( paths[i] );
		if ( !swFiles[i] ) {
			Com_Printf( "CG_MapFX: unavailable graph %s\n", paths[i] );
			return qfalse;
		}
	}
	swCount = count;
	return qtrue;
}

static qboolean SWMap_Load( const char *stem ) {
	char name[MAX_QPATH], *buf;
	fileHandle_t f = 0;
	int len;
	qboolean ok = qfalse;
	Com_sprintf( name, sizeof( name ), "%s.swmap", stem );
	len = trap->FS_Open( name, &f, FS_READ );
	if ( !f ) return qfalse;
	swPresent = qtrue;
	swEnabled = CG_SwtorFx_On();
	if ( swEnabled && len > 0 && len <= SWMAP_BYTES ) {
		buf = calloc( len + 1, 1 );
		if ( buf ) {
			trap->FS_Read( buf, len, f );
			if ( !memchr( buf, 0, len ) ) ok = SWMap_Parse( buf, stem );
			free( buf );
		}
	}
	trap->FS_Close( f );
	if ( ok ) Com_Printf( "CG_MapFX_Load: %s: %d native placements\n", name, swCount );
	else Com_Printf( "CG_MapFX_Load: %s %s, trying .tfx\n", name, swEnabled ? "unusable" : "disabled" );
	return ok;
}

static void SWMap_Frame( float reachSq ) {
	int i, active = 0;
	if ( cg.time < swLastTime ) SWMap_Stop();
	swLastTime = cg.time;
	swPlaying = qtrue;
	for ( i = 0; i < swCount; ++i ) {
		swPlacement_t *e = &swRows[i];
		float dist;
		if ( e->handle && !CG_SwtorFx_Alive( e->handle ) ) e->handle = 0;
		if ( !e->handle && (unsigned)cg.time - (unsigned)e->last < (unsigned)e->wait ) continue;
		dist = DistanceSquared( e->origin, cg.refdef.vieworg );
		if ( dist > reachSq || dist < e->minSq || ( e->maxSq && dist > e->maxSq ) ||
			!trap->R_InPVS( cg.refdef.vieworg, e->origin, cg.snap->areamask ) ) {
			if ( e->handle ) CG_SwtorFx_Kill( e->handle );
			e->handle = 0;
			e->last = cg.time;
			e->wait = 250 + ( i & 255 );
		} else if ( e->handle ) active++;
		else e->wait = 0;
	}
	for ( i = 0; i < swCount && active < SWMAP_ACTIVE; ++i ) {
		swPlacement_t *e = &swRows[i];
		if ( e->handle || e->wait ) continue;
		if ( CG_SwtorFx_Free() <= 64 ) break;
		e->handle = CG_SwtorFx_PlayMap( swFiles[e->file], e->origin, e->axes, e->seed );
		e->last = cg.time;
		e->wait = 500;
		if ( !e->handle ) continue;
		active++;
		e->wait = e->delay + (int)( Q_flrand( 0, 1 ) * e->jitter );
		if ( e->wait < 50 ) e->wait = 50;
		if ( CG_MapFX_Debug() )
			Com_Printf( "CG_MapFX: playing native placement %d (handle %d)\n", i, e->handle );
	}
}


/*
=================
CG_MapFX_Load

Load the native placements first, then try the matching legacy file if needed.
=================
*/
void CG_MapFX_Load( void ) {
	char			name[MAX_QPATH];
	fileHandle_t	f;
	int				len, files[MAPFX_MAX_FILES];
	byte			*buf;
	unsigned int	numFiles, numFx, i;

	SWMap_Clear();
	reportedLegacy = qfalse;
	s_numFx = 0;
	trap->Cvar_Register( &cg_mapFx, "cg_mapFx", "1", CVAR_ARCHIVE );
	trap->Cvar_Register( &cg_mapFxDistance, "cg_mapFxDistance", "4096", CVAR_ARCHIVE );

	COM_StripExtension( cgs.mapname, name, sizeof( name ) );
	if ( strlen( name ) + sizeof( ".swmap" ) <= sizeof( name ) && SWMap_Load( name ) ) return;
	Q_strcat( name, sizeof( name ), ".tfx" );
	len = trap->FS_Open( name, &f, FS_READ );
	if ( len <= 0 || !f ) {
		return;
	}
	if ( len < 12 ) {
		trap->FS_Close( f );
		return;
	}
	buf = (byte *)malloc( len );
	if ( !buf ) {
		trap->FS_Close( f );
		return;
	}
	trap->FS_Read( buf, len, f );
	trap->FS_Close( f );

	numFiles = MapFX_U32( buf + 4 );
	numFx = MapFX_U32( buf + 8 );
	// (the size in 64 bits: a huge count must not wrap round to the file's length)
	if ( memcmp( buf, "TFX1", 4 ) || numFiles > MAPFX_MAX_FILES
		|| (unsigned long long)len != 12ull + (unsigned long long)numFiles * 64ull + (unsigned long long)numFx * MAPFX_RECORD ) {
		Com_Printf( S_COLOR_YELLOW "CG_MapFX_Load: %s is not an effects file this build reads - not used\n", name );
		free( buf );
		return;
	}
	for ( i = 0; i < numFiles; i++ ) {
		char fx[65];
		memcpy( fx, buf + 12 + i * 64, 64 );
		fx[64] = 0;
		files[i] = fx[0] ? trap->FX_RegisterEffect( fx ) : 0;
	}
	if ( numFx > MAPFX_MAX ) {
		numFx = MAPFX_MAX;
	}
	for ( i = 0; i < numFx; i++ ) {
		const byte	*r = buf + 12 + numFiles * 64 + i * MAPFX_RECORD;
		mapFx_t		*e = &s_fx[s_numFx];
		vec3_t		angles;
		unsigned int file = r[24] | ( r[25] << 8 );
		int			k;

		for ( k = 0; k < 3; k++ ) {
			e->origin[k] = MapFX_F32( r + 4 * k );
			angles[k] = MapFX_F32( r + 12 + 4 * k );
		}
		e->fx = file < numFiles ? files[file] : 0;
		if ( !e->fx ) {
			continue;
		}
		AngleVectors( angles, e->dir, NULL, NULL );
		if ( !e->dir[0] && !e->dir[1] && !e->dir[2] ) {
			e->dir[1] = 1;
		}
		e->delay = MapFX_F32( r + 28 );
		e->random = MapFX_F32( r + 32 );
		// (a damaged value - not a number, or beyond an hour - is taken as the shortest: cg.time + it stays an int)
		if ( !( e->delay >= 50.0f && e->delay <= 3600000.0f ) ) {
			e->delay = 50.0f;
		}
		if ( !( e->random >= 0.0f && e->random <= 3600000.0f ) ) {
			e->random = 0.0f;
		}
		e->next = 0;
		s_numFx++;
	}
	free( buf );
	Com_Printf( "CG_MapFX_Load: %s: %i effects, %u effect files\n", name, s_numFx, numFiles );
}

/*
=================
CG_MapFX_Add

Every frame: the map's effects near the view and in its PVS that are due, played.
=================
*/
void CG_MapFX_Add( void ) {
	int		i;
	float	reach;

	if ( !cg.snap ) return;
	if ( swPresent && swEnabled != CG_SwtorFx_On() ) CG_MapFX_Load();
	if ( !s_numFx && !swCount ) {
		return;
	}
	trap->Cvar_Update( &cg_mapFx );
	trap->Cvar_Update( &cg_mapFxDistance );
	if ( !cg_mapFx.integer || cg_noFX.integer == 5 ) {
		if ( swPlaying ) SWMap_Stop();
		return;
	}
	reach = cg_mapFxDistance.value > 0.0f ? cg_mapFxDistance.value : 4096.0f;
	reach *= reach;
	if ( swCount ) {
		SWMap_Frame( reach );
		return;
	}
	for ( i = 0; i < s_numFx; i++ ) {
		mapFx_t *e = &s_fx[i];
		if ( e->next > cg.time ) {
			continue;
		}
		if ( DistanceSquared( e->origin, cg.refdef.vieworg ) > reach
			|| !trap->R_InPVS( cg.refdef.vieworg, e->origin, cg.snap->areamask ) ) {
			// (not now: looked at again in a while - spread out, so effects coming into view do not all start at once)
			e->next = cg.time + 250 + ( i & 255 );
			continue;
		}
		if ( !reportedLegacy && CG_MapFX_Debug() ) {
			reportedLegacy = qtrue;
			Com_Printf( "CG_MapFX: playing legacy placement %d (effect %d)\n", i, e->fx );
		}
		trap->FX_PlayEffectID( e->fx, e->origin, e->dir, -1, -1, qfalse );
		e->next = cg.time + (int)( e->delay + Q_flrand( 0.0f, 1.0f ) * e->random );
	}
}
