/*
===========================================================================
Copyright (C) 2026 NicJK contributors

This file is part of the OpenJK source code.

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

// tr_wowweather.cpp: WoW's weather on cooked WoW maps, as the WoW client draws it, from the map's .twweather
// (version 2, written by wow.export's JATWorldBuilder.write_weather):
//
// - The server (game G_WoWWeatherFrame, g_wowWeather) sends a weather state: a Weather.db2 row (1 fog, 2 drizzle,
//   3-5 light / medium / heavy rain, 6-8 snow, 22 / 41 / 42 sandstorm, 86 thunders), its intensity and whether it
//   thunders: "wow <state> <intensity> <thunder>" (cgame CG_ParseWeatherEffect -> RE_WorldEffectCommand).
// - Each state draws WoW's particulate volumes (WeatherXParticulate: environments/particulatevolumes/pvdata, WoW's
//   own JSON, as weather/<name>.pv "key value" lines): particles around the camera in a box of the volume's group
//   size, moving at its velocity with its variance and wandering, drawn as streaks along their velocity or as
//   camera-facing quads of its size, texture sheet frame and colour, faded near and far from the camera, at the box's
//   edges and with height; falling particles splash on the ground (the volume's ground particulate) and do not fall
//   under roofs (a map of the highest surface above every 64 units, from traces).
// - The light goes towards the storm LightParams by the state's TransitionSkyBox (tr_tworld.cpp TW_WoWTimeUpdate,
//   with the storm fog, and the storm sky slices in tr_sky.cpp); thunder flashes the light with Lightning.db2's
//   strike, end and fade times, colour and brightness.
// - A new state fades in while the old one fades out (r_tworldWoWWeatherFade seconds: the client's fade time is not
//   known).
//
// Where WoW's meaning of a value is not known (the near / far fade distances, the wander speed, the lighting of
// ambient-lit particles), this follows the most natural reading; see docs/wow_weather.md.

#include "tr_local.h"

#define WW_UNITS		36.0f		// game units per yard
#define WW_MAX_STATES	32
#define WW_MAX_VOLS		64
#define WW_MAX_LAYERS	4
#define WW_MAX_RUNS		6
#define WW_MAX_SPLASH	4096
#define WW_ROOF_SIZE	256			// the roof map's cache: 256 x 256 cells of WW_ROOF_CELL units
#define WW_ROOF_CELL	64.0f
#define WW_ROOF_NONE	-1.0e9f

typedef struct {
	char		name[MAX_QPATH];
	int			count;
	float		strength;
	qboolean	velocityBillboard;
	vec3_t		vel;				// units / s (game axes)
	vec3_t		velVar;
	qboolean	wander;
	float		wanderSpeed, wanderAmount[2];	// units / s, units
	float		group;				// half size of the box around the camera (units)
	float		size[2], sizeVar[2];	// units
	qboolean	randomRotation, particleRotation, randomizeRotationDir;
	float		rotSpeed, rotSpeedVar;	// radians / s
	float		nearFade, farFade, edgeFade;	// units
	qboolean	occlusion;
	qboolean	heightFade;
	float		heightStart, heightVar, heightTrans;	// units
	int			blend;				// 0 alpha, 1 additive
	qboolean	ambient;
	float		ambientScale;
	vec4_t		color;				// 0..1
	image_t		*image;
	int			sheetW, sheetH, animCount;
	float		animSpeed;
	qboolean	ground;
	image_t		*groundImage;
	int			groundW, groundH, groundCount;
	float		groundSpeed, groundDecay, groundSize[2], groundSizeVar[2];
} wwVol_t;

typedef struct {
	int			id, type;
	float		sky, countScale, opacity;
	vec3_t		color;
	int			lightning;
	int			vols[WW_MAX_RUNS], numVols;
} wwState_t;

typedef struct {
	float		strike[2], end[2], fade[2], interval[2];
	float		brightness, groundScale, strength[2];
	vec3_t		flash;
	qboolean	valid;
} wwLightning_t;

typedef struct {
	vec3_t		pos, vel;
	float		size[2];
	float		phase[2];
	float		rot, rotSpeed;
	float		height;				// the height fade's start for this particle (units above the camera)
	short		frame;
	qboolean	landed;				// has reached the ground once (placed at random heights before)
} wwParticle_t;

typedef struct {
	const wwVol_t	*vol;
	wwParticle_t	*parts;
	int				count;
	qboolean		placed;
} wwRun_t;

typedef struct {
	int			state;				// index into s_ww.states
	float		intensity;
	qboolean	thunder;
	float		weight;				// 0..1, towards target
	float		target;
	wwRun_t		runs[WW_MAX_RUNS];
	int			numRuns;
} wwLayer_t;

typedef struct {
	vec3_t		pos;
	float		age, size;
	short		frame;
	const wwVol_t	*vol;
	float		alpha;
} wwSplash_t;

typedef struct {
	int			cx, cy;
	float		top;				// the highest surface's height, WW_ROOF_NONE = none (or not known yet)
	qboolean	known, queued;
} wwRoof_t;

static struct {
	char			map[MAX_QPATH];		// the map the data is for ("" = none loaded)
	qboolean		loaded, have;
	wwState_t		states[WW_MAX_STATES];
	int				numStates;
	wwVol_t			vols[WW_MAX_VOLS];
	int				numVols;
	wwLightning_t	thunderLight;		// the lightning of thunderstorms (the file's lightning line)
	wwLayer_t		layers[WW_MAX_LAYERS];
	int				numLayers;
	wwSplash_t		splash[WW_MAX_SPLASH];
	int				numSplash;
	wwRoof_t		*roof;
	int				roofQueue[1024][2];
	int				roofQueued;
	// lightning
	float			thunderWeight;
	float			nextStrike, strikeAt, strikeRise, strikeHold, strikeFade, strikePower;
	float			lastDebug;			// r_tworldWoWWeather 2: when the counts were last printed
	float			lastTime;
	vec3_t			flash;
	vec3_t			lastCam;
} s_ww;

static cvar_t *r_tworldWoWWeather, *r_tworldWoWWeatherDensity, *r_tworldWoWWeatherFade, *r_tworldWoWWeatherMinPixels;

static void WW_Register( void ) {
	if ( r_tworldWoWWeather )
		return;
	r_tworldWoWWeather = ri.Cvar_Get( "r_tworldWoWWeather", "1", CVAR_ARCHIVE_ND, "Cooked WoW maps: 1 = WoW's weather as the WoW client draws it (its particulate volumes, storm light, fog and sky, lightning), 0 = none" );
	r_tworldWoWWeatherDensity = ri.Cvar_Get( "r_tworldWoWWeatherDensity", "1", CVAR_ARCHIVE_ND, "Cooked WoW maps: WoW's weather particle count, times this (1 = WoW's own; WoW's weatherDensity setting)" );
	r_tworldWoWWeatherFade = ri.Cvar_Get( "r_tworldWoWWeatherFade", "10", CVAR_ARCHIVE_ND, "Cooked WoW maps: seconds a new weather takes to fade in (and the old one to fade out)" );
	r_tworldWoWWeatherMinPixels = ri.Cvar_Get( "r_tworldWoWWeatherMinPixels", "1.5", CVAR_ARCHIVE_ND, "Cooked WoW maps: the smallest size in pixels a weather particle is drawn at (smaller ones are drawn this big and fainter, so that far snow shows as fine dots rather than vanishing; 0 = off)" );
}

static float WW_Rand( void ) {
	return ( rand() & 0x7fff ) / 32767.0f;
}
static float WW_Range( float a, float b ) {
	return a + ( b - a ) * WW_Rand();
}

// WoW's (x north, y west, z up) as the builder's game axes (world y, -world x, z)
static void WW_Axes( const float *w, vec3_t g ) {
	g[0] = w[1]; g[1] = -w[0]; g[2] = w[2];
}

static image_t *WW_Image( const char *path ) {
	if ( !path[0] || !strcmp( path, "-" ) )
		return NULL;
	return R_FindImageFile( path, (imgFlags_t)( IMGFLAG_MIPMAP | IMGFLAG_CLAMPTOEDGE ) );
}

/*
=================
WW_LoadVolume

weather/<name>.pv: WoW's particulate volume JSON as "key value" lines (nested keys joined with dots, vectors as
key.x key.y key.z, colours key.r .. key.a), and "texture" / "groundTexture" paths.
=================
*/
static int WW_LoadVolume( const char *path ) {
	int i;
	for ( i = 0; i < s_ww.numVols; i++ )
		if ( !Q_stricmp( s_ww.vols[i].name, path ) )
			return i;
	if ( s_ww.numVols >= WW_MAX_VOLS )
		return -1;
	char *buf = NULL;
	long len = ri.FS_ReadFile( path, (void **)&buf );
	if ( len <= 0 || !buf )
		return -1;
	wwVol_t *v = &s_ww.vols[s_ww.numVols];
	Com_Memset( v, 0, sizeof( *v ) );
	Q_strncpyz( v->name, path, sizeof( v->name ) );
	float wvel[3] = { 0, 0, 0 }, wvar[3] = { 0, 0, 0 };
	char tex[MAX_QPATH] = "", gtex[MAX_QPATH] = "", mode[32] = "", blend[32] = "", hmode[32] = "";
	int enableHeight = 0;
	v->strength = 1.0f;
	v->sheetW = v->sheetH = v->animCount = 1;
	v->groundW = v->groundH = v->groundCount = 1;
	Vector4Set( v->color, 1, 1, 1, 1 );
	const char *p = buf;
	while ( p && *p ) {
		char key[64], val[MAX_QPATH];
		const char *e = strchr( p, '\n' );
		char line[256];
		int n = e ? (int)( e - p ) : (int)strlen( p );
		if ( n > (int)sizeof( line ) - 1 )
			n = (int)sizeof( line ) - 1;
		Com_Memcpy( line, p, n );
		line[n] = 0;
		p = e ? e + 1 : NULL;
		if ( sscanf( line, "%63s %63s", key, val ) != 2 )
			continue;
		const float f = (float)atof( val );
#define K( s ) !Q_stricmp( key, s )
		if ( K( "particleCount" ) )					v->count = atoi( val );
		else if ( K( "strength" ) )					v->strength = f;
		else if ( K( "renderMode" ) )				Q_strncpyz( mode, val, sizeof( mode ) );
		else if ( K( "velocityMean.x" ) )			wvel[0] = f;
		else if ( K( "velocityMean.y" ) )			wvel[1] = f;
		else if ( K( "velocityMean.z" ) )			wvel[2] = f;
		else if ( K( "velocityVariance.x" ) )		wvar[0] = f;
		else if ( K( "velocityVariance.y" ) )		wvar[1] = f;
		else if ( K( "velocityVariance.z" ) )		wvar[2] = f;
		else if ( K( "useWandering" ) )				v->wander = f != 0.0f ? qtrue : qfalse;
		else if ( K( "wanderSpeed" ) )				v->wanderSpeed = f * WW_UNITS;
		else if ( K( "wanderAmount.x" ) )			v->wanderAmount[0] = f * WW_UNITS;
		else if ( K( "wanderAmount.y" ) )			v->wanderAmount[1] = f * WW_UNITS;
		else if ( K( "groupSize" ) )				v->group = f * WW_UNITS * 0.5f;	// (the box's edge: half of it either side of the camera)
		else if ( K( "particulateSize.x" ) )		v->size[0] = f * WW_UNITS;
		else if ( K( "particulateSize.y" ) )		v->size[1] = f * WW_UNITS;
		else if ( K( "particulateSizeVariance.x" ) )	v->sizeVar[0] = f * WW_UNITS;
		else if ( K( "particulateSizeVariance.y" ) )	v->sizeVar[1] = f * WW_UNITS;
		else if ( K( "randomRotation" ) )			v->randomRotation = f != 0.0f ? qtrue : qfalse;
		else if ( K( "useParticleRotation" ) )		v->particleRotation = f != 0.0f ? qtrue : qfalse;
		else if ( K( "randomizeRotationDirection" ) )	v->randomizeRotationDir = f != 0.0f ? qtrue : qfalse;
		else if ( K( "rotationSpeedMean" ) )		v->rotSpeed = f;
		else if ( K( "rotationSpeedVariance" ) )	v->rotSpeedVar = f;
		else if ( K( "cameraNearFade" ) )			v->nearFade = f * WW_UNITS;
		else if ( K( "cameraFarFade" ) )			v->farFade = f * WW_UNITS;
		else if ( K( "groupEdgeFadeDistance" ) )	v->edgeFade = f * WW_UNITS;
		else if ( K( "occlusion" ) )				v->occlusion = f != 0.0f ? qtrue : qfalse;
		else if ( K( "enableHeightFading" ) )		enableHeight = f != 0.0f ? 1 : 0;
		else if ( K( "heightFadeMode" ) )			Q_strncpyz( hmode, val, sizeof( hmode ) );
		else if ( K( "heightFadeStartDistance" ) )	v->heightStart = f * WW_UNITS;
		else if ( K( "heightFadeVariance" ) )		v->heightVar = f * WW_UNITS;
		else if ( K( "heightFadeTransitionDistance" ) )	v->heightTrans = f * WW_UNITS;
		else if ( K( "blendMode" ) )				Q_strncpyz( blend, val, sizeof( blend ) );
		else if ( K( "useAmbientLighting" ) )		v->ambient = f != 0.0f ? qtrue : qfalse;
		else if ( K( "ambientLightingScalar" ) )	v->ambientScale = f;
		else if ( K( "color.r" ) )					v->color[0] = f / 255.0f;
		else if ( K( "color.g" ) )					v->color[1] = f / 255.0f;
		else if ( K( "color.b" ) )					v->color[2] = f / 255.0f;
		else if ( K( "color.a" ) )					v->color[3] = f / 255.0f;
		else if ( K( "sheetWidth" ) )				v->sheetW = Q_max( 1, atoi( val ) );
		else if ( K( "sheetHeight" ) )				v->sheetH = Q_max( 1, atoi( val ) );
		else if ( K( "animationCount" ) )			v->animCount = Q_max( 1, atoi( val ) );
		else if ( K( "animationSpeed" ) )			v->animSpeed = f;
		else if ( K( "enableGroundParticulate" ) )	v->ground = f != 0.0f ? qtrue : qfalse;
		else if ( K( "groundSheetWidth" ) )			v->groundW = Q_max( 1, atoi( val ) );
		else if ( K( "groundSheetHeight" ) )		v->groundH = Q_max( 1, atoi( val ) );
		else if ( K( "groundAnimationCount" ) )		v->groundCount = Q_max( 1, atoi( val ) );
		else if ( K( "groundAnimationSpeed" ) )		v->groundSpeed = f;
		else if ( K( "groundDecayTime" ) )			v->groundDecay = f;
		else if ( K( "groundParticulateSize.x" ) )	v->groundSize[0] = f * WW_UNITS;
		else if ( K( "groundParticulateSize.y" ) )	v->groundSize[1] = f * WW_UNITS;
		else if ( K( "groundParticulateSizeVariance.x" ) )	v->groundSizeVar[0] = f * WW_UNITS;
		else if ( K( "groundParticulateSizeVariance.y" ) )	v->groundSizeVar[1] = f * WW_UNITS;
		else if ( K( "texture" ) )					Q_strncpyz( tex, val, sizeof( tex ) );
		else if ( K( "groundTexture" ) )			Q_strncpyz( gtex, val, sizeof( gtex ) );
#undef K
	}
	ri.FS_FreeFile( buf );
	WW_Axes( wvel, v->vel );
	VectorScale( v->vel, WW_UNITS, v->vel );
	v->velVar[0] = wvar[1] * WW_UNITS; v->velVar[1] = wvar[0] * WW_UNITS; v->velVar[2] = wvar[2] * WW_UNITS;
	v->velocityBillboard = !Q_stricmp( mode, "VelocityBillboard" ) ? qtrue : qfalse;
	v->blend = !Q_stricmp( blend, "Additive" ) ? 1 : 0;
	v->heightFade = ( enableHeight && Q_stricmp( hmode, "Flat" ) ) ? qtrue : qfalse;
	v->image = WW_Image( tex );
	v->groundImage = v->ground ? WW_Image( gtex ) : NULL;
	if ( !v->groundImage )
		v->ground = qfalse;
	if ( !v->image || v->count <= 0 || v->group <= 0.0f )
		return -1;
	return s_ww.numVols++;
}

static void WW_FreeLayer( wwLayer_t *l ) {
	int r;
	for ( r = 0; r < l->numRuns; r++ )
		if ( l->runs[r].parts )
			Z_Free( l->runs[r].parts );
	l->numRuns = 0;
}

/*
=================
R_WoWWeatherClear

A new map (or the renderer restarting): the weather and its data go.
=================
*/
void R_WoWWeatherClear( void ) {
	int i;
	for ( i = 0; i < s_ww.numLayers; i++ )
		WW_FreeLayer( &s_ww.layers[i] );
	if ( s_ww.roof )
		Z_Free( s_ww.roof );
	Com_Memset( &s_ww, 0, sizeof( s_ww ) );
}

/*
=================
WW_Load

maps/<map>.twweather version 2 (see the top of this file).
=================
*/
static void WW_Load( void ) {
	char name[MAX_QPATH];
	char *buf = NULL;
	long len;
	int version = 0;

	if ( !tr.world )
		return;
	if ( s_ww.loaded && !Q_stricmp( s_ww.map, tr.world->baseName ) )
		return;
	R_WoWWeatherClear();
	s_ww.loaded = qtrue;
	Q_strncpyz( s_ww.map, tr.world->baseName, sizeof( s_ww.map ) );
	Com_sprintf( name, sizeof( name ), "maps/%s.twweather", tr.world->baseName );
	len = ri.FS_ReadFile( name, (void **)&buf );
	if ( len <= 0 || !buf )
		return;
	const char *p = buf;
	while ( p && *p ) {
		char line[512], key[32];
		const char *e = strchr( p, '\n' );
		int n = e ? (int)( e - p ) : (int)strlen( p );
		if ( n > (int)sizeof( line ) - 1 )
			n = (int)sizeof( line ) - 1;
		Com_Memcpy( line, p, n );
		line[n] = 0;
		p = e ? e + 1 : NULL;
		if ( sscanf( line, "%31s", key ) != 1 )
			continue;
		if ( !Q_stricmp( key, "twweather" ) ) {
			version = atoi( line + 9 );
		} else if ( !Q_stricmp( key, "state" ) && s_ww.numStates < WW_MAX_STATES ) {
			wwState_t *st = &s_ww.states[s_ww.numStates];
			char snd[MAX_QPATH];
			Com_Memset( st, 0, sizeof( *st ) );
			if ( sscanf( line + 5, "%i %i %f %f %f %f %f %f %i %63s", &st->id, &st->type, &st->sky, &st->countScale, &st->opacity,
				&st->color[0], &st->color[1], &st->color[2], &st->lightning, snd ) >= 9 )
				s_ww.numStates++;
		} else if ( !Q_stricmp( key, "volume" ) ) {
			int id, s;
			char path[MAX_QPATH];
			if ( sscanf( line + 6, "%i %63s", &id, path ) != 2 )
				continue;
			for ( s = 0; s < s_ww.numStates; s++ ) {
				wwState_t *st = &s_ww.states[s];
				if ( st->id == id && st->numVols < WW_MAX_RUNS ) {
					const int v = WW_LoadVolume( path );
					if ( v >= 0 )
						st->vols[st->numVols++] = v;
				}
			}
		} else if ( !Q_stricmp( key, "lightning" ) && !s_ww.thunderLight.valid ) {
			wwLightning_t *l = &s_ww.thunderLight;
			int id;
			if ( sscanf( line + 9, "%i %f %f %f %f %f %f %f %f %f %f %f %f %*f %*f %*f %f %*f %*f %f %f", &id,
				&l->strike[0], &l->strike[1], &l->end[0], &l->end[1], &l->fade[0], &l->fade[1], &l->interval[0], &l->interval[1],
				&l->brightness, &l->flash[0], &l->flash[1], &l->flash[2], &l->groundScale, &l->strength[0], &l->strength[1] ) == 16 )
				l->valid = qtrue;
		}
	}
	ri.FS_FreeFile( buf );
	if ( version != 2 ) {
		s_ww.numStates = 0;
		return;
	}
	s_ww.have = s_ww.numStates > 0 ? qtrue : qfalse;
	s_ww.roof = (wwRoof_t *)Z_Malloc( sizeof( wwRoof_t ) * WW_ROOF_SIZE * WW_ROOF_SIZE, TAG_GENERAL, qtrue );
	ri.Printf( PRINT_ALL, "WoW weather: %s: %i weather states, %i particulate volumes%s\n", name, s_ww.numStates, s_ww.numVols,
		s_ww.thunderLight.valid ? ", lightning" : "" );
}

/*
=================
R_WoWWeatherCommand

"<state> <intensity> <thunder>": the weather the server sends. A different state fades in over the old one.
=================
*/
void R_WoWWeatherCommand( const char *args ) {
	int id = 0, thunder = 0, s, i;
	float intensity = 0.0f;
	WW_Register();
	WW_Load();
	sscanf( args, "%i %f %i", &id, &intensity, &thunder );
	for ( s = 0; s < s_ww.numStates; s++ )
		if ( s_ww.states[s].id == id )
			break;
	if ( s >= s_ww.numStates )
		s = -1;		// fine (or a state this map has no data for)
	// the same weather: only its intensity changes
	for ( i = 0; i < s_ww.numLayers; i++ ) {
		wwLayer_t *l = &s_ww.layers[i];
		if ( l->target > 0.0f && l->state == s && l->thunder == ( thunder ? qtrue : qfalse ) ) {
			l->intensity = intensity;
			return;
		}
	}
	for ( i = 0; i < s_ww.numLayers; i++ )
		s_ww.layers[i].target = 0.0f;
	if ( s < 0 && !thunder )
		return;
	if ( s_ww.numLayers >= WW_MAX_LAYERS ) {
		// the oldest goes at once
		WW_FreeLayer( &s_ww.layers[0] );
		memmove( &s_ww.layers[0], &s_ww.layers[1], sizeof( wwLayer_t ) * ( WW_MAX_LAYERS - 1 ) );
		s_ww.numLayers--;
	}
	wwLayer_t *l = &s_ww.layers[s_ww.numLayers++];
	Com_Memset( l, 0, sizeof( *l ) );
	l->state = s;
	l->intensity = intensity;
	l->thunder = thunder ? qtrue : qfalse;
	l->target = 1.0f;
	l->weight = 0.0f;
	if ( s >= 0 ) {
		const wwState_t *st = &s_ww.states[s];
		for ( i = 0; i < st->numVols; i++ ) {
			wwRun_t *r = &l->runs[l->numRuns];
			r->vol = &s_ww.vols[st->vols[i]];
			l->numRuns++;
		}
	}
}

/*
=================
R_WoWWeatherSky

How far the light goes towards the storm light (0..1: the states' TransitionSkyBox by their fade), and the light of
a lightning flash now (added to the ambient and sky colours; may be NULL).
=================
*/
float R_WoWWeatherSky( vec3_t flash ) {
	float w = 0.0f;
	int i;
	if ( flash )
		VectorCopy( s_ww.flash, flash );
	if ( !r_tworldWoWWeather || !r_tworldWoWWeather->integer )
		return 0.0f;
	for ( i = 0; i < s_ww.numLayers; i++ ) {
		const wwLayer_t *l = &s_ww.layers[i];
		if ( l->state >= 0 )
			w += s_ww.states[l->state].sky * l->weight;
		else if ( l->thunder )
			w += l->weight;
	}
	return Com_Clamp( 0.0f, 1.0f, w );
}

// the roof map: the highest surface over a cell (traced down from far above), or WW_ROOF_NONE
static float WW_Roof( const vec3_t p ) {
	const int cx = (int)floorf( p[0] / WW_ROOF_CELL ), cy = (int)floorf( p[1] / WW_ROOF_CELL );
	wwRoof_t *r = &s_ww.roof[( ( cy & ( WW_ROOF_SIZE - 1 ) ) * WW_ROOF_SIZE ) + ( cx & ( WW_ROOF_SIZE - 1 ) )];
	if ( r->cx == cx && r->cy == cy && r->known )
		return r->top;
	if ( r->cx != cx || r->cy != cy || !r->queued ) {
		// not known yet: traced at the next frame (up to the queue's size a frame)
		if ( s_ww.roofQueued >= (int)ARRAY_LEN( s_ww.roofQueue ) )
			return WW_ROOF_NONE;
		r->cx = cx; r->cy = cy; r->known = qfalse; r->queued = qtrue; r->top = WW_ROOF_NONE;
		s_ww.roofQueue[s_ww.roofQueued][0] = cx;
		s_ww.roofQueue[s_ww.roofQueued][1] = cy;
		s_ww.roofQueued++;
	}
	return WW_ROOF_NONE;
}

static void WW_RoofTrace( const vec3_t cam ) {
	int i;
	for ( i = 0; i < s_ww.roofQueued; i++ ) {
		const int cx = s_ww.roofQueue[i][0], cy = s_ww.roofQueue[i][1];
		wwRoof_t *r = &s_ww.roof[( ( cy & ( WW_ROOF_SIZE - 1 ) ) * WW_ROOF_SIZE ) + ( cx & ( WW_ROOF_SIZE - 1 ) )];
		trace_t tr;
		vec3_t a, b;
		if ( r->cx != cx || r->cy != cy || r->known )
			continue;
		a[0] = b[0] = ( cx + 0.5f ) * WW_ROOF_CELL;
		a[1] = b[1] = ( cy + 0.5f ) * WW_ROOF_CELL;
		// (from above the weather's boxes, lower while that start is inside something solid, a mountain over the
		// camera: a trace from inside would take its start for the roof)
		b[2] = cam[2] - 16384.0f;
		r->top = WW_ROOF_NONE;
		for ( a[2] = cam[2] + 4096.0f; a[2] > cam[2] - 4096.0f; a[2] -= 512.0f ) {
			ri.CM_BoxTrace( &tr, a, b, vec3_origin, vec3_origin, 0, 0x1 | 0x4 | 0x1000, qfalse );	// solid, water, terrain
			if ( tr.startsolid || tr.allsolid )
				continue;
			if ( tr.fraction < 1.0f )
				r->top = tr.endpos[2];
			break;
		}
		r->known = qtrue;
		r->queued = qfalse;
	}
	s_ww.roofQueued = 0;
}

static void WW_Place( wwRun_t *run, wwParticle_t *pt, const vec3_t cam, qboolean top ) {
	const wwVol_t *v = run->vol;
	int k;
	for ( k = 0; k < 3; k++ )
		pt->pos[k] = cam[k] + WW_Range( -v->group, v->group );
	if ( top )
		pt->pos[2] = cam[2] + v->group * WW_Range( 0.9f, 1.0f );
	for ( k = 0; k < 3; k++ )
		pt->vel[k] = v->vel[k] + WW_Range( -v->velVar[k], v->velVar[k] );
	pt->size[0] = Q_max( 0.5f, v->size[0] + WW_Range( -v->sizeVar[0], v->sizeVar[0] ) );
	pt->size[1] = Q_max( 0.5f, v->size[1] + WW_Range( -v->sizeVar[1], v->sizeVar[1] ) );
	pt->phase[0] = WW_Range( 0.0f, 6.2832f );
	pt->phase[1] = WW_Range( 0.0f, 6.2832f );
	pt->rot = v->randomRotation ? WW_Range( 0.0f, 6.2832f ) : 0.0f;
	pt->rotSpeed = v->particleRotation ? v->rotSpeed + WW_Range( -v->rotSpeedVar, v->rotSpeedVar ) : 0.0f;
	if ( v->randomizeRotationDir && WW_Rand() < 0.5f )
		pt->rotSpeed = -pt->rotSpeed;
	pt->height = v->heightStart + WW_Range( -v->heightVar, v->heightVar );
	pt->frame = (short)( WW_Rand() * v->animCount ) % v->animCount;
	pt->landed = top;
}

static void WW_AddSplash( const wwVol_t *v, const vec3_t at, float alpha ) {
	wwSplash_t *s;
	if ( s_ww.numSplash >= WW_MAX_SPLASH )
		return;
	s = &s_ww.splash[s_ww.numSplash++];
	VectorCopy( at, s->pos );
	s->pos[2] += 2.0f;
	s->age = 0.0f;
	s->size = Q_max( 0.5f, v->groundSize[0] + WW_Range( -v->groundSizeVar[0], v->groundSizeVar[0] ) );
	s->frame = ( v->groundSpeed > 0.0f ) ? 0 : (short)( WW_Rand() * v->groundCount ) % v->groundCount;
	s->vol = v;
	s->alpha = alpha;
}

// one quad into tess (flushing it when full)
static const wwVol_t *s_drawVol;
static image_t *s_drawImage;
static int s_drawBlend;

static void WW_Flush( void ) {
	if ( !tess.numIndexes ) {
		tess.numVertexes = 0;
		return;
	}
	vk_select_texture( 0 );
	vk_bind( s_drawImage );
	tess.svars.texcoordPtr[0] = tess.texCoords[0];
	vk_bind_pipeline( vk.std_pipeline.worldeffect_pipeline[s_drawBlend] );
	vk_bind_index();
	vk_bind_geometry( TESS_XYZ | TESS_RGBA0 | TESS_ST0 );
	vk_draw_geometry( DEPTH_RANGE_NORMAL, qtrue );
	tess.numVertexes = 0;
	tess.numIndexes = 0;
}

static void WW_Begin( image_t *image, int blend ) {
	if ( image != s_drawImage || blend != s_drawBlend )
		WW_Flush();
	s_drawImage = image;
	s_drawBlend = blend;
}

static void WW_Quad( const vec3_t c, const vec3_t right, const vec3_t up, const float st[4], const byte rgba[4] ) {
	int i, k;
	if ( tess.numVertexes + 4 > SHADER_MAX_VERTEXES || tess.numIndexes + 6 > SHADER_MAX_INDEXES )
		WW_Flush();
	const int base = tess.numVertexes;
	for ( k = 0; k < 3; k++ ) {
		tess.xyz[base + 0][k] = c[k] - right[k] + up[k];
		tess.xyz[base + 1][k] = c[k] - right[k] - up[k];
		tess.xyz[base + 2][k] = c[k] + right[k] - up[k];
		tess.xyz[base + 3][k] = c[k] + right[k] + up[k];
	}
	tess.texCoords[0][base + 0][0] = st[0]; tess.texCoords[0][base + 0][1] = st[1];
	tess.texCoords[0][base + 1][0] = st[0]; tess.texCoords[0][base + 1][1] = st[3];
	tess.texCoords[0][base + 2][0] = st[2]; tess.texCoords[0][base + 2][1] = st[3];
	tess.texCoords[0][base + 3][0] = st[2]; tess.texCoords[0][base + 3][1] = st[1];
	for ( i = 0; i < 4; i++ )
		for ( k = 0; k < 4; k++ )
			tess.svars.colors[0][base + i][k] = rgba[k];
	tess.indexes[tess.numIndexes++] = base + 0;
	tess.indexes[tess.numIndexes++] = base + 1;
	tess.indexes[tess.numIndexes++] = base + 2;
	tess.indexes[tess.numIndexes++] = base + 0;
	tess.indexes[tess.numIndexes++] = base + 2;
	tess.indexes[tess.numIndexes++] = base + 3;
	tess.numVertexes += 4;
}

static void WW_Frame( int frame, int w, int h, float st[4] ) {
	const int col = frame % w, row = ( frame / w ) % h;
	st[0] = (float)col / w; st[2] = (float)( col + 1 ) / w;
	st[1] = (float)row / h; st[3] = (float)( row + 1 ) / h;
}

// lightning: strikes at Lightning.db2's intervals while it thunders, each rising, holding and fading
static void WW_Lightning( float now, float dt ) {
	const wwLightning_t *l = &s_ww.thunderLight;
	float w = 0.0f, power = 0.0f;
	int i;
	VectorClear( s_ww.flash );
	for ( i = 0; i < s_ww.numLayers; i++ )
		if ( s_ww.layers[i].thunder )
			w += s_ww.layers[i].weight;
	w = Com_Clamp( 0.0f, 1.0f, w );
	if ( !l->valid || w <= 0.0f ) {
		s_ww.nextStrike = 0.0f;
		return;
	}
	if ( s_ww.nextStrike <= 0.0f || now < s_ww.strikeAt - 60.0f )
		s_ww.nextStrike = now + WW_Range( 2.0f, 8.0f );
	if ( now >= s_ww.nextStrike ) {
		// (Lightning.db2's interval of WoW's storm lightning is 0 0: the strikes come every 4 to 20 seconds)
		const float lo = l->interval[1] > 0.0f ? l->interval[0] : 4.0f, hi = l->interval[1] > 0.0f ? l->interval[1] : 20.0f;
		s_ww.strikeAt = now;
		s_ww.strikeRise = WW_Range( l->strike[0], l->strike[1] );
		s_ww.strikeHold = WW_Range( l->end[0], l->end[1] );
		s_ww.strikeFade = WW_Range( l->fade[0], l->fade[1] );
		s_ww.strikePower = WW_Range( l->strength[0], l->strength[1] );
		s_ww.nextStrike = now + s_ww.strikeRise + s_ww.strikeHold + s_ww.strikeFade + WW_Range( lo, hi );
	}
	{
		const float t = now - s_ww.strikeAt;
		if ( s_ww.strikeAt > 0.0f && t >= 0.0f ) {
			if ( t < s_ww.strikeRise )
				power = t / Q_max( 0.01f, s_ww.strikeRise );
			else if ( t < s_ww.strikeRise + s_ww.strikeHold )
				power = 1.0f;
			else if ( t < s_ww.strikeRise + s_ww.strikeHold + s_ww.strikeFade )
				power = 1.0f - ( t - s_ww.strikeRise - s_ww.strikeHold ) / Q_max( 0.01f, s_ww.strikeFade );
		}
	}
	(void)dt;
	VectorScale( l->flash, power * s_ww.strikePower * l->brightness * l->groundScale * w, s_ww.flash );
}

/*
=================
RB_WoWWeatherRender

Moves and draws the weather's particles (from RB_RenderWorldEffects, with the world's modelview).
=================
*/
void RB_WoWWeatherRender( void ) {
	vec3_t cam, left, up, fwd, ambient, direct, sun, light;
	float dt, now, fadeRate;
	int i, r, n;

	WW_Register();
	if ( !tr.world )
		return;
	WW_Load();
	if ( !s_ww.have || !s_ww.numLayers )
		return;
	if ( !r_tworldWoWWeather->integer )
		return;
	dt = Com_Clamp( 0.001f, 0.1f, backEnd.refdef.frametime / 1000.0f );
	now = backEnd.refdef.floatTime;
	VectorCopy( backEnd.viewParms.ori.origin, cam );
	VectorCopy( backEnd.viewParms.ori.axis[0], fwd );
	VectorCopy( backEnd.viewParms.ori.axis[1], left );
	VectorCopy( backEnd.viewParms.ori.axis[2], up );
	if ( !R_TWorldWoWLightNow( ambient, direct, sun ) ) {
		VectorSet( ambient, 0.6f, 0.6f, 0.6f ); VectorSet( direct, 0.6f, 0.6f, 0.6f ); VectorSet( sun, 0, 0, 1 );
	}
	for ( i = 0; i < 3; i++ )
		light[i] = Com_Clamp( 0.0f, 1.25f, ambient[i] + direct[i] + s_ww.flash[i] );	// (a particle faces no way: all of the direct light)

	// ambient-lit particles: the light's colour at full brightness (white snow stays white under a grey storm light)
	vec3_t lightHue;
	{
		const float m = Q_max( 0.05f, Q_max( light[0], Q_max( light[1], light[2] ) ) );
		VectorScale( light, 1.0f / m, lightHue );
	}

	// the layers fade in and out; a faded-out layer goes
	fadeRate = dt / Q_max( 0.1f, r_tworldWoWWeatherFade->value );
	for ( i = 0; i < s_ww.numLayers; i++ ) {
		wwLayer_t *l = &s_ww.layers[i];
		if ( l->weight < l->target ) l->weight = Q_min( l->target, l->weight + fadeRate );
		else if ( l->weight > l->target ) l->weight = Q_max( l->target, l->weight - fadeRate );
		if ( l->weight <= 0.0f && l->target <= 0.0f ) {
			WW_FreeLayer( l );
			memmove( l, l + 1, sizeof( wwLayer_t ) * ( s_ww.numLayers - i - 1 ) );
			s_ww.numLayers--;
			i--;
		}
	}
	WW_Lightning( now, dt );
	WW_RoofTrace( cam );

	// a jump (teleport, a new view): the particles are placed around the camera again
	const qboolean jump = Distance( cam, s_ww.lastCam ) > 2048.0f ? qtrue : qfalse;
	VectorCopy( cam, s_ww.lastCam );

	tess.numVertexes = 0;
	tess.numIndexes = 0;
	s_drawImage = NULL;
	s_drawBlend = 0;
	qboolean debugPrinted = qfalse;
	const float focal = backEnd.viewParms.viewportWidth * 0.5f / tanf( DEG2RAD( backEnd.viewParms.fovX * 0.5f ) );
	const float minPx = r_tworldWoWWeatherMinPixels ? Q_max( 0.0f, r_tworldWoWWeatherMinPixels->value ) : 0.0f;
	for ( i = 0; i < s_ww.numLayers; i++ ) {
		wwLayer_t *l = &s_ww.layers[i];
		const wwState_t *st = ( l->state >= 0 ) ? &s_ww.states[l->state] : NULL;
		if ( !st )
			continue;
		for ( r = 0; r < l->numRuns; r++ ) {
			wwRun_t *run = &l->runs[r];
			const wwVol_t *v = run->vol;
			const int want = (int)( v->count * v->strength * ( st->countScale > 0.0f ? st->countScale : 1.0f )
				* Com_Clamp( 0.0f, 4.0f, r_tworldWoWWeatherDensity->value ) );
			if ( want != run->count ) {
				if ( run->parts )
					Z_Free( run->parts );
				run->parts = want > 0 ? (wwParticle_t *)Z_Malloc( sizeof( wwParticle_t ) * want, TAG_GENERAL, qfalse ) : NULL;
				run->count = run->parts ? want : 0;
				run->placed = qfalse;
			}
			if ( !run->count )
				continue;
			if ( !run->placed || jump ) {
				for ( n = 0; n < run->count; n++ )
					WW_Place( run, &run->parts[n], cam, qfalse );
				run->placed = qtrue;
			}
			// colour: the volume's, the state's, lit by WoW's light where the volume says, its opacity by the fade
			vec3_t rgb;
			for ( n = 0; n < 3; n++ )
				rgb[n] = v->color[n] * st->color[n] * ( v->ambient ? lightHue[n] * ( v->ambientScale > 0.0f ? v->ambientScale : 1.0f ) : 1.0f );
			const float baseAlpha = v->color[3] * ( st->opacity > 0.0f ? st->opacity : 1.0f ) * l->weight;
			const float falling = v->vel[2] < -0.5f * VectorLength( v->vel ) ? 1.0f : 0.0f;
			const float farEnd = Q_max( v->farFade + 1.0f, v->group );
			int cRoof = 0, cBehind = 0, cFade = 0, cDrawn = 0;
			WW_Begin( v->image, v->blend );
			for ( n = 0; n < run->count; n++ ) {
				wwParticle_t *pt = &run->parts[n];
				vec3_t d, c, right, along;
				float a, dist, top;
				int k;
				VectorMA( pt->pos, dt, pt->vel, pt->pos );
				pt->rot += pt->rotSpeed * dt;
				// the box around the camera: what leaves it comes back in on the other side
				for ( k = 0; k < 3; k++ ) {
					d[k] = pt->pos[k] - cam[k];
					if ( d[k] > v->group ) { pt->pos[k] -= 2.0f * v->group; d[k] -= 2.0f * v->group; }
					else if ( d[k] < -v->group ) { pt->pos[k] += 2.0f * v->group; d[k] += 2.0f * v->group; }
				}
				// roofs and the ground: a falling particle splashes there and starts again at the top
				top = v->occlusion || falling > 0.0f ? WW_Roof( pt->pos ) : WW_ROOF_NONE;
				if ( top > WW_ROOF_NONE && pt->pos[2] < top ) {
					if ( falling > 0.0f && top < cam[2] + v->group ) {
						if ( v->ground && pt->pos[2] > top - 400.0f && Distance( pt->pos, cam ) < farEnd )
						{
							vec3_t at;
							VectorSet( at, pt->pos[0], pt->pos[1], top );
							WW_AddSplash( v, at, baseAlpha );
						}
						// (the first time: anywhere between the ground and the box's top, so that the particles placed under the
						// ground at the start fill the air at once instead of all falling from the top; then from the top)
						pt->pos[2] = pt->landed ? cam[2] + v->group * WW_Range( 0.9f, 1.0f ) : WW_Range( Q_max( top, cam[2] - v->group ), cam[2] + v->group );
						pt->landed = qtrue;
					} else if ( falling <= 0.0f && top < cam[2] + v->group ) {
						// (blown, not falling: lifted back into the air over the ground, or it would stay under it)
						pt->pos[2] = WW_Range( top + 8.0f, cam[2] + v->group );
					}
					cRoof++;
					continue;
				}
				// the position drawn: with its wandering
				VectorCopy( pt->pos, c );
				if ( v->wander && v->wanderSpeed > 0.0f ) {
					const float w0 = v->wanderSpeed / Q_max( 1.0f, v->wanderAmount[0] ), w1 = v->wanderSpeed / Q_max( 1.0f, v->wanderAmount[1] );
					c[0] += v->wanderAmount[0] * sinf( pt->phase[0] + now * w0 );
					c[1] += v->wanderAmount[1] * sinf( pt->phase[1] + now * w1 * 0.8f );
				}
				VectorSubtract( c, cam, d );
				dist = VectorLength( d );
				if ( DotProduct( d, fwd ) < -pt->size[1] )
					{ cBehind++; continue; }		// behind the camera
				// fades: near the camera (in from nearFade), far (out from farFade to the box's edge), the box's edge,
				// the height above the camera
				a = baseAlpha;
				if ( v->nearFade > 0.0f ) a *= Com_Clamp( 0.0f, 1.0f, dist / v->nearFade );
				if ( dist > v->farFade ) a *= Com_Clamp( 0.0f, 1.0f, 1.0f - ( dist - v->farFade ) / ( farEnd - v->farFade ) );
				if ( v->edgeFade > 0.0f ) {
					const float m = Q_max( fabsf( d[0] ), Q_max( fabsf( d[1] ), fabsf( d[2] ) ) );
					a *= Com_Clamp( 0.0f, 1.0f, ( v->group - m ) / v->edgeFade );
				}
				if ( v->heightFade && v->heightTrans > 0.0f )
					a *= Com_Clamp( 0.0f, 1.0f, 1.0f - ( d[2] - pt->height ) / v->heightTrans );
				// sprites smaller than r_tworldWoWWeatherMinPixels are drawn that big, fainter by as much
				float grow = 1.0f;
				if ( minPx > 0.0f ) {
					const float px = Q_min( pt->size[0], pt->size[1] ) * focal / Q_max( 1.0f, DotProduct( d, fwd ) );
					if ( px < minPx ) {
						grow = minPx / Q_max( 0.01f, px );
						a /= sqrtf( grow );	// (fainter by the square root: by the whole factor the far ones vanish again)
					}
				}
				if ( a < 0.004f )
					{ cFade++; continue; }
				const byte rgba[4] = { (byte)( Com_Clamp( 0.0f, 1.0f, rgb[0] ) * 255 ), (byte)( Com_Clamp( 0.0f, 1.0f, rgb[1] ) * 255 ),
					(byte)( Com_Clamp( 0.0f, 1.0f, rgb[2] ) * 255 ), (byte)( Com_Clamp( 0.0f, 1.0f, a ) * 255 ) };
				float stc[4];
				int frame = pt->frame;
				if ( v->animSpeed > 0.0f )
					frame = ( frame + (int)( now * v->animSpeed ) ) % v->animCount;
				WW_Frame( frame, v->sheetW, v->sheetH, stc );
				if ( v->velocityBillboard ) {
					// a streak along the velocity, as wide as the size's x, as long as its y
					VectorCopy( pt->vel, along );
					if ( VectorNormalize( along ) < 0.001f )
						VectorCopy( up, along );
					CrossProduct( along, d, right );
					if ( VectorNormalize( right ) < 0.001f )
						VectorCopy( left, right );
					VectorScale( right, pt->size[0] * 0.5f * grow, right );
					VectorScale( along, pt->size[1] * 0.5f * grow, along );
				} else {
					// facing the camera, turned by its rotation
					const float cs = cosf( pt->rot ), sn = sinf( pt->rot );
					for ( k = 0; k < 3; k++ ) {
						right[k] = ( left[k] * cs + up[k] * sn ) * pt->size[0] * 0.5f * grow;
						along[k] = ( up[k] * cs - left[k] * sn ) * pt->size[1] * 0.5f * grow;
					}
				}
				WW_Quad( c, right, along, stc, rgba );
					cDrawn++;
			}
			if ( r_tworldWoWWeather->integer == 2 && now - s_ww.lastDebug > 3.0f ) {
				ri.Printf( PRINT_ALL, "WoW weather %s: %i particles, %i under roofs, %i behind, %i faded, %i drawn (alpha %.2f, light %.2f %.2f %.2f, size %.1f, group %.0f)\n", v->name, run->count, cRoof, cBehind, cFade, cDrawn, baseAlpha, rgb[0], rgb[1], rgb[2], v->size[0], v->group );
				debugPrinted = qtrue;
			}
		}
	}
	if ( debugPrinted )
		s_ww.lastDebug = now;
	// the splashes: the ground particulate's sheet animation, fading over its decay time
	for ( i = 0; i < s_ww.numSplash; i++ ) {
		wwSplash_t *s = &s_ww.splash[i];
		const wwVol_t *v = s->vol;
		vec3_t right, along;
		float stc[4], a;
		int frame, k;
		s->age += dt;
		if ( s->age >= Q_max( 0.05f, v->groundDecay ) ) {
			s_ww.splash[i--] = s_ww.splash[--s_ww.numSplash];
			continue;
		}
		frame = ( v->groundSpeed > 0.0f ) ? Q_min( v->groundCount - 1, (int)( s->age * v->groundSpeed ) ) : s->frame;
		WW_Frame( frame, v->groundW, v->groundH, stc );
		a = s->alpha * ( 1.0f - s->age / Q_max( 0.05f, v->groundDecay ) );
		for ( k = 0; k < 3; k++ ) {
			right[k] = left[k] * s->size * 0.5f;
			along[k] = up[k] * s->size * 0.5f;
		}
		vec3_t rgb;
		for ( k = 0; k < 3; k++ )
			rgb[k] = v->color[k] * ( v->ambient ? light[k] : 1.0f );
		const byte rgba[4] = { (byte)( Com_Clamp( 0.0f, 1.0f, rgb[0] ) * 255 ), (byte)( Com_Clamp( 0.0f, 1.0f, rgb[1] ) * 255 ),
			(byte)( Com_Clamp( 0.0f, 1.0f, rgb[2] ) * 255 ), (byte)( Com_Clamp( 0.0f, 1.0f, a ) * 255 ) };
		WW_Begin( v->groundImage, v->blend );
		WW_Quad( s->pos, right, along, stc, rgba );
	}
	WW_Flush();
}
