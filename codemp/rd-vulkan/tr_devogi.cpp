/*
===========================================================================
DevoJK - DevoGI and DevoLights, the renderer side
Baked global illumination and relighting for Jedi Academy maps

Hello! The bake itself lives in devogi_core.cpp, which knows nothing about
the game: the very same file is also built into the DevoQ3Map2 compiler, so
mappers and players can bake a map ahead of time ("-devogi") and get a
bake file that the game accepts as if it had baked it itself.

This file is the glue between that core and the renderer:

  - the r_devoGI_* and r_devoLights_* settings (cvars), turned into the
    core's dgSettings,
  - the "host": printing to the console, loading images with the
    renderer's own loader, finding shader text the way the renderer does,
    and drawing the progress screen while a map bakes,
  - the bake file maps/<name>_HI_GI.DAT / _LO_GI.DAT: read it if it matches, otherwise
    bake and write it,
  - copying the new vertex colours into the map data,
  - the "devolights" command.

See tr_local.h for where the renderer calls into this file.

This file is part of DevoJK by Devoted, licensed under GPLv2.

NicJK_Unlimited port (stage 1, "low spec" only), taken from DevoJK master 5c83df009
codemp/rd-vulkan/tr_devogi.cpp: the settings, the host, the rebake question, the
bake file handling, the light-probe model lighting and the vertex colour patch.
Left out here: real-time lighting (r_devoGI_live), the low spec character shadows
(r_devoGI_lowShadows), lamp masks, the light list and the r_devoLights preview -
NicJK's renderer has no per-pixel light path for them yet. Differences from DevoJK:
  - r_devoGI is off by default; with it off nothing here runs and the map loads
    exactly as without DevoGI.
  - DevoGI never runs on a map with a cooked world (maps/<name>.tworld): that world
    brings its own baked light.
  - maps lit for rend2 are skipped unless r_devoGI_force 1.
  - misc_bsp parts (world index > 0) are never touched.
  - console commands devogi_rebake and devogi_deletecache.
===========================================================================
*/

#include "tr_local.h"
#include "devogi_core.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <mutex>
#include <thread>
#include <cstdio>
#ifdef _WIN32
#include <direct.h>
#endif
#include <string>
#include <vector>

/*
===========================================================================
Settings (cvars)

All r_devoGI_* settings marked LATCH take effect on the next map load; any
change makes that map bake again, because the settings are part of the
cache key. DevoQ3Map2's -devogi options have the same names and defaults.
===========================================================================
*/

static cvar_t *r_devoGI;
static cvar_t *r_devoGI_force;
static cvar_t *r_devoGI_rays;
static cvar_t *r_devoGI_bounces;
static cvar_t *r_devoGI_intensity;
static cvar_t *r_devoGI_sky;
static cvar_t *r_devoGI_entityLights;
static cvar_t *r_devoGI_threads;
static cvar_t *r_devoGI_rebuild;
static cvar_t *r_devoGI_ao;
static cvar_t *r_devoGI_aoDirect;
static cvar_t *r_devoGI_aoDistance;
static cvar_t *r_devoGI_saturation;
static cvar_t *r_devoGI_scale;
static cvar_t *r_devoGI_relight;
static cvar_t *r_devoGI_exposure;
static cvar_t *r_devoGI_progress;
static cvar_t *r_devoGI_sheen;
static cvar_t *r_devoGI_aa;
static cvar_t *r_devoLights_glow;
static cvar_t *r_devoGI_gpu;
static cvar_t *r_devoGI_liveBounces;
static cvar_t *r_devoGI_liveSky;
static cvar_t *r_devoGI_lampBoost;
static cvar_t *r_devoGI_guessLights;
static cvar_t *r_devoGI_normalMaps;
static cvar_t *r_devoGI_prebake;
static cvar_t *r_devoGI_prebakeSet;

void R_DevoGI_Register( void )
{
	// NicJK: off by default (DevoJK: on)
	r_devoGI				= ri.Cvar_Get( "r_devoGI",				"0",	CVAR_ARCHIVE | CVAR_LATCH, "Baked global illumination (DevoGI by Devoted): maps get new lighting on their first load, saved in maps/<name>_LO_GI.DAT\n 0: off (the map's own lighting)\n 1: on (never on maps with a cooked world, nor on maps lit for rend2 unless r_devoGI_force 1)" );
	r_devoGI_force			= ri.Cvar_Get( "r_devoGI_force",		"0",	CVAR_ARCHIVE | CVAR_LATCH, "DevoGI: also relight maps that bring their own rend2 lighting (maps/<name>/lm_0000.hdr, lightgrid.raw or vertlight.raw). Maps with a cooked world (.tworld) are never relit" );
	r_devoGI_scale			= ri.Cvar_Get( "r_devoGI_scale",		"12",	CVAR_ARCHIVE | CVAR_LATCH, "DevoGI lightmap resolution multiplier (1 to 16, the same for every surface). Higher gives sharper shadows and corners but bakes slower and uses more memory" );
	r_devoGI_rays			= ri.Cvar_Get( "r_devoGI_rays",			"128",	CVAR_ARCHIVE | CVAR_LATCH, "DevoGI rays per bounce-light sample (8-1024). More is smoother but bakes slower" );
	r_devoGI_bounces		= ri.Cvar_Get( "r_devoGI_bounces",		"16",	CVAR_ARCHIVE | CVAR_LATCH, "DevoGI light bounces (1-16)" );
	r_devoGI_aa				= ri.Cvar_Get( "r_devoGI_aa",			"2.0",	CVAR_ARCHIVE | CVAR_LATCH, "DevoGI shadow anti-aliasing: width of the area each texel's shadow samples come from, in texels (0.5 = sharp, 2 = smooth, up to 4)" );
	r_devoGI_sheen			= ri.Cvar_Get( "r_devoGI_sheen",		"0.12",	CVAR_ARCHIVE | CVAR_LATCH, "DevoGI baked sheen: every surface faintly picks up the faces right in front of it, like a slightly glossy finish (0 = off, up to 0.5)" );
	r_devoGI_intensity		= ri.Cvar_Get( "r_devoGI_intensity",	"1.0",	CVAR_ARCHIVE | CVAR_LATCH, "DevoGI bounce light strength" );
	r_devoGI_exposure		= ri.Cvar_Get( "r_devoGI_exposure",		"1.0",	CVAR_ARCHIVE | CVAR_LATCH, "DevoGI overall brightness (1 = match the original map's brightness)" );
	r_devoGI_sky			= ri.Cvar_Get( "r_devoGI_sky",			"0.5",	CVAR_ARCHIVE | CVAR_LATCH, "DevoGI soft ambient light from visible sky (0 = none)" );
	r_devoGI_saturation		= ri.Cvar_Get( "r_devoGI_saturation",	"1.6",	CVAR_ARCHIVE | CVAR_LATCH, "DevoGI colour bleeding strength: saturation of light reflected off surfaces (1 = texture average colour)" );
	r_devoGI_ao				= ri.Cvar_Get( "r_devoGI_ao",			"1.6",	CVAR_ARCHIVE | CVAR_LATCH, "DevoGI ambient occlusion on bounce light: keeps corners and crevices dark (0 = off, 2 = full)" );
	r_devoGI_aoDistance		= ri.Cvar_Get( "r_devoGI_aoDistance",	"256",	CVAR_ARCHIVE | CVAR_LATCH, "DevoGI ambient occlusion range in game units (wider = softer)" );
	r_devoGI_aoDirect		= ri.Cvar_Get( "r_devoGI_aoDirect",		"0.15",	CVAR_ARCHIVE | CVAR_LATCH, "DevoGI contact darkening of the old lightmap, only used when a map cannot be relit (0 = off, 1 = full)" );
	r_devoGI_relight		= ri.Cvar_Get( "r_devoGI_relight",		"1",	CVAR_ARCHIVE | CVAR_LATCH, "DevoGI: trace the direct light again from the map's own lights, with soft shadows, replacing the old lightmap (only its brightness is used as a reference)\n 0: keep the old lightmap's direct light" );
	r_devoGI_entityLights	= ri.Cvar_Get( "r_devoGI_entityLights",	"1",	CVAR_ARCHIVE | CVAR_LATCH, "DevoGI uses light entities kept in the BSP as light sources" );
	r_devoGI_threads		= ri.Cvar_Get( "r_devoGI_threads",		"0",	CVAR_ARCHIVE, "DevoGI bake threads (0 = all CPU cores)" );
	r_devoGI_progress		= ri.Cvar_Get( "r_devoGI_progress",		"1",	CVAR_ARCHIVE, "DevoGI: show a progress screen with a percentage while a map bakes" );
	r_devoGI_prebake		= ri.Cvar_Get( "r_devoGI_prebake",		"1",	CVAR_ARCHIVE, "DevoGI: bake a map's lighting in the game when it has none yet (0 = never bake in the game, use DevoQ3Map2 -devogi; maps without a baked file keep their original lighting)" );
	r_devoGI_prebakeSet		= ri.Cvar_Get( "r_devoGI_prebakeSet",	"0",	CVAR_ARCHIVE, "DevoGI: which versions to bake when a map loads\n 0: only the one the current performance mode needs\n 1: high spec too\n 2: low spec too\n 3: both, so switching mode never waits\n(NicJK has only low spec yet: 1 and 3 also bake maps/<name>_HI_GI.DAT for later; 2 is the same as 0)" );
	r_devoGI_lampBoost		= ri.Cvar_Get( "r_devoGI_lampBoost",	"1.5",	CVAR_ARCHIVE | CVAR_LATCH, "DevoGI: how much brighter than the original map the light sources are (1 = the same, 1.5 = half again, up to 4); their reach grows with it. Needs a rebake" );
	r_devoGI_guessLights	= ri.Cvar_Get( "r_devoGI_guessLights",	"1",	CVAR_ARCHIVE, "DevoGI in-game bake: the light guesser - 1-2 big, dim filler lights per room where the map came out clearly darker than the original (light entities the old compile removed; never where the sun or sky is seen). 0 = off. Takes effect on the next bake (the external Precompile tool keeps it off unless ticked)" );
	r_devoGI_normalMaps		= ri.Cvar_Get( "r_devoGI_normalMaps",	"1",	CVAR_ARCHIVE | CVAR_LATCH, "DevoGI: how strongly the surfaces' normal maps (.mtr normalMap, or a texture's _n / _nh twin) shape the baked light (0 = not at all, 1 = like the live light). Needs a rebake" );
	// part of the bake's settings key (DevoQ3Map2 bakes with the same values), not used otherwise here
	r_devoGI_liveBounces	= ri.Cvar_Get( "r_devoGI_liveBounces",	"24",	CVAR_ARCHIVE | CVAR_LATCH, "DevoGI: light bounces of the bounce-only light that live lighting uses (1-32); the full bake keeps r_devoGI_bounces. Part of the bake file's settings key" );
	r_devoGI_liveSky		= ri.Cvar_Get( "r_devoGI_liveSky",		"6",	CVAR_ARCHIVE | CVAR_LATCH, "DevoGI: sky light in the live layer, times r_devoGI_sky. Part of the bake file's settings key" );
	r_devoGI_gpu			= ri.Cvar_Get( "r_devoGI_gpu",			"1",	CVAR_ARCHIVE, "DevoGI: trace the bake's rays on the graphics card (much faster, same result; falls back to the CPU when it can't)" );
	r_devoGI_rebuild		= ri.Cvar_Get( "r_devoGI_rebuild",		"0",	CVAR_TEMP, "Set to 1 to force DevoGI to bake the next map that loads again (see devogi_rebake)" );
	r_devoLights_glow		= ri.Cvar_Get( "r_devoLights_glow",		"4000",	CVAR_ARCHIVE | CVAR_LATCH, "DevoLights: starting strength of glowing light-source textures without q3map_surfacelight (the bake then matches each lamp type to the original map); 0 = they give no light" );
}

// the cvars as the core's settings (one place, so nothing can be forgotten)
static dgSettings R_DevoGI_Settings( void )
{
	dgSettings s;
	s.scale			= r_devoGI_scale->integer;
	s.rays			= r_devoGI_rays->integer;
	s.bounces		= r_devoGI_bounces->integer;
	s.aa			= r_devoGI_aa->value;
	s.sheen			= r_devoGI_sheen->value;
	s.intensity		= r_devoGI_intensity->value;
	s.exposure		= r_devoGI_exposure->value;
	s.sky			= r_devoGI_sky->value;
	s.saturation	= r_devoGI_saturation->value;
	s.ao			= r_devoGI_ao->value;
	s.aoDistance	= r_devoGI_aoDistance->value;
	s.aoDirect		= r_devoGI_aoDirect->value;
	s.glow			= r_devoLights_glow->value;
	s.relight		= r_devoGI_relight->integer;
	s.entityLights	= r_devoGI_entityLights->integer;
	s.threads		= r_devoGI_threads->integer;
	s.gpu			= r_devoGI_gpu->integer;
	s.liveBounces	= r_devoGI_liveBounces->integer;
	s.liveSky		= r_devoGI_liveSky->value;
	s.lampBoost		= r_devoGI_lampBoost->value;
	s.normalMaps	= r_devoGI_normalMaps->value;
	s.guessLights	= r_devoGI_guessLights->integer ? 1 : 0;
	s.liveOnly		= 0;	// NicJK stage 1: low spec (the full bake) only
	return s;
}

/*
===========================================================================
The host: what the core gets from the renderer
===========================================================================
*/

/*
NicJK: while a map bakes, a small helper thread redraws the progress screen when the
core has not reported for a while (the core reports only from some of its steps, and
some steps run minutes without a word), so the screen never freezes. Everything that
goes into the engine or the renderer - the core's host calls and the helper's drawing -
takes gi_engineLock, so only one thread at a time is ever inside them.
*/
static std::mutex			gi_engineLock;

static void Host_Print( const char *text ) {
	std::lock_guard<std::mutex> lock( gi_engineLock );
	ri.Printf( PRINT_ALL, "%s", text );
}

static int Host_Milliseconds( void ) {
	return ri.Milliseconds();
}

// the renderer's own image loader: same files, same search order as the game uses
static bool Host_LoadImage( const char *name, uint8_t **rgba, int *width, int *height ) {
	std::lock_guard<std::mutex> lock( gi_engineLock );
	byte *pic = NULL;
	int w = 0, h = 0;
	R_LoadImage( name, &pic, &w, &h );
	if ( !pic || w <= 0 || h <= 0 ) {
		if ( pic )
			Z_Free( pic );
		return false;
	}
	*rgba = pic;
	*width = w;
	*height = h;
	return true;
}

static void Host_FreeImage( uint8_t *rgba ) {
	std::lock_guard<std::mutex> lock( gi_engineLock );
	Z_Free( rgba );
}

static const char *Host_ShaderText( const char *shaderName ) {
	std::lock_guard<std::mutex> lock( gi_engineLock );
	return R_DevoGI_FindShaderText( shaderName );	// tr_shader.cpp
}

/*
The progress screen. The bake runs inside map loading, which would otherwise
freeze the screen, so the core calls this from the main thread about ten times
a second while its worker threads do the work: map name, current step, and a
bar with the overall percentage.
NicJK: plus the time since the bake started, redrawn at least twice a second by
the helper thread (R_DevoGI_ProgressHeartbeat), and the window's messages are
peeked so Windows never swaps the game window for a frozen "not responding" copy.
*/
static int					gi_progressFont;
static int					gi_lastProgressPrint;		// NicJK: the console gets a line every 10 %
static char					gi_progressMapName[MAX_QPATH];
static char					gi_progressStageName[128];
static float				gi_progressOverall;
static int					gi_progressStartMs;
static std::atomic<int>		gi_progressDrawnMs( 0 );
static std::atomic<bool>	gi_heartbeatRun( false );

// draws one progress frame from the gi_progress* state; call with gi_engineLock held
static void R_DevoGI_DrawProgress( void )
{
	if ( !r_devoGI_progress->integer || !tr.registered || !tr.whiteShader )
		return;
	if ( !gi_progressFont )
		gi_progressFont = RE_RegisterFont( "ocr_a" );

	// a plain 640x480 virtual screen, like the game's own menus
	RE_BeginFrame( STEREO_CENTER );
	const float black[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
	const float frame[4] = { 0.35f, 0.35f, 0.4f, 1.0f };
	const float fill[4] = { 0.95f, 0.75f, 0.35f, 1.0f };
	const float white[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
	const float grey[4] = { 0.7f, 0.7f, 0.7f, 1.0f };
	const qhandle_t white_h = tr.whiteShader->index;
	const float overall = Com_Clamp( 0.0f, 1.0f, gi_progressOverall );

	RE_SetColor( black );
	RE_StretchPic( 0, 0, 640, 480, 0, 0, 1, 1, white_h );
	RE_SetColor( frame );
	RE_StretchPic( 118, 238, 404, 20, 0, 0, 1, 1, white_h );
	RE_SetColor( black );
	RE_StretchPic( 120, 240, 400, 16, 0, 0, 1, 1, white_h );
	RE_SetColor( fill );
	RE_StretchPic( 120, 240, 400.0f * overall, 16, 0, 0, 1, 1, white_h );
	RE_SetColor( NULL );

	if ( gi_progressFont ) {
		// local buffers, not va(): the helper thread draws too
		char line[256];
		Com_sprintf( line, sizeof( line ), "Baking lighting: %s", gi_progressMapName );
		RE_Font_DrawString( 120, 196, line, white, gi_progressFont, -1, 1.0f );
		RE_Font_DrawString( 120, 216, gi_progressStageName, grey, gi_progressFont, -1, 0.8f );
		Com_sprintf( line, sizeof( line ), "%3d%%", (int)( overall * 100.0f ) );
		RE_Font_DrawString( 480, 216, line, white, gi_progressFont, -1, 0.8f );
		const int secs = Q_max( 0, ( ri.Milliseconds() - gi_progressStartMs ) / 1000 );
		Com_sprintf( line, sizeof( line ), "%d:%02d", secs / 60, secs % 60 );
		RE_Font_DrawString( 480, 262, line, grey, gi_progressFont, -1, 0.6f );
		RE_Font_DrawString( 120, 268, "First load only - the result is saved for next time.", grey, gi_progressFont, -1, 0.6f );
	}

	int frontEnd = 0, backEnd = 0;
	RE_EndFrame( &frontEnd, &backEnd );
	gi_progressDrawnMs = ri.Milliseconds();
}

#ifdef _WIN32
// the game window's thread looked at its messages: Windows does not call it hung
static void R_DevoGI_KeepWindowAlive( void ) {
	MSG msg;
	PeekMessageA( &msg, NULL, 0, 0, PM_NOREMOVE );
}
#else
static void R_DevoGI_KeepWindowAlive( void ) {}
#endif

static void Host_Progress( const char *mapName, const char *stage, float overall, bool force ) {
	std::lock_guard<std::mutex> lock( gi_engineLock );
	const int tenth = (int)( overall * 10.0f );
	if ( tenth != gi_lastProgressPrint ) {
		gi_lastProgressPrint = tenth;
		ri.Printf( PRINT_ALL, "DevoGI: baking %s: %3d%% (%s)\n", mapName, (int)( overall * 100.0f ), stage );
	}
	Q_strncpyz( gi_progressMapName, mapName ? mapName : "", sizeof( gi_progressMapName ) );
	Q_strncpyz( gi_progressStageName, stage ? stage : "", sizeof( gi_progressStageName ) );
	gi_progressOverall = overall;
	R_DevoGI_KeepWindowAlive();
	R_DevoGI_DrawProgress();
}

// the helper thread: redraws the last progress whenever nothing was drawn for half a second
static void R_DevoGI_ProgressHeartbeat( void ) {
	while ( gi_heartbeatRun ) {
		std::this_thread::sleep_for( std::chrono::milliseconds( 100 ) );
		if ( ri.Milliseconds() - gi_progressDrawnMs.load() < 500 )
			continue;
		std::lock_guard<std::mutex> lock( gi_engineLock );
		if ( gi_heartbeatRun )
			R_DevoGI_DrawProgress();
	}
}

// the progress screen for one bake (DG_Bake) on the main thread
struct giBakeProgress {
	std::thread		heartbeat;
	giBakeProgress( const char *mapName ) {
		Q_strncpyz( gi_progressMapName, mapName, sizeof( gi_progressMapName ) );
		Q_strncpyz( gi_progressStageName, "Starting", sizeof( gi_progressStageName ) );
		gi_progressOverall = 0.0f;
		gi_progressStartMs = ri.Milliseconds();
		gi_progressDrawnMs = 0;
		gi_lastProgressPrint = -1;
		if ( !r_devoGI_progress->integer || !tr.registered )
			return;
#ifdef _WIN32
		// the main thread is busy for minutes: without this, Windows shows a frozen
		// "not responding" copy of the window in place of the progress screen
		DisableProcessWindowsGhosting();
#endif
		gi_heartbeatRun = true;
		heartbeat = std::thread( R_DevoGI_ProgressHeartbeat );
	}
	~giBakeProgress() {
		gi_heartbeatRun = false;
		if ( heartbeat.joinable() )
			heartbeat.join();
	}
};

// the size of a game file, found the way the game finds it (-1: there is none)
static long long Host_FileSize( const char *path ) {
	std::lock_guard<std::mutex> lock( gi_engineLock );
	return (long long)ri.FS_ReadFile( path, NULL );
}

// a game file's contents (the lamp models the map places, see gi_model_lamps)
static int Host_ReadFile( const char *path, uint8_t **data ) {
	std::lock_guard<std::mutex> lock( gi_engineLock );
	void *buffer = NULL;
	const long len = ri.FS_ReadFile( path, &buffer );
	if ( len <= 0 || !buffer ) {
		if ( buffer )
			ri.FS_FreeFile( buffer );
		*data = NULL;
		return -1;
	}
	*data = (uint8_t *)buffer;
	return (int)len;
}

static void Host_FreeFile( uint8_t *data ) {
	std::lock_guard<std::mutex> lock( gi_engineLock );
	if ( data )
		ri.FS_FreeFile( data );
}

static const dgHost gi_host = {
	Host_Print, Host_Milliseconds, Host_LoadImage, Host_FreeImage, Host_ShaderText, Host_Progress, Host_FileSize,
	Host_ReadFile, Host_FreeFile
};

#ifdef _WIN32
#pragma comment( lib, "user32.lib" )	// GetAsyncKeyState and friends (windows.h comes with the renderer's headers)
#endif

/*
The map's bake still fits the map and its detail, but a texture pack changed some of
its textures or shaders since (or the lighting settings changed): ask whether to bake
it again rather than throwing a long bake away. The question is drawn on the same
loading screen as the bake's progress (no window of its own, which a full-screen game
would hide), and answered with the keyboard: Y bakes again, N keeps the old bake
(Escape would stop the map from loading, so it is not one of the answers). Without an answer it keeps the old bake after half a minute. The answer
No holds for the rest of the session (the map loads with its old bake).
*/
static std::vector<std::string> gi_keepOldBake;

#ifdef _WIN32
// is the game's own window the one in front (so key presses are meant for it)?
static bool R_DevoGI_GameHasFocus( void ) {
	DWORD pid = 0;
	GetWindowThreadProcessId( GetForegroundWindow(), &pid );
	return pid == GetCurrentProcessId();
}
#endif

static bool R_DevoGI_AskRebake( const char *mapName, const char *question ) {
	for ( const std::string &m : gi_keepOldBake )
		if ( !Q_stricmp( m.c_str(), mapName ) )
			return false;
	// the answer No also survives vid_restart (which reloads the renderer): the maps
	// are listed in a setting that lasts until the game is closed
	cvar_t *kept = ri.Cvar_Get( "r_devoGI_keptBakes", "", CVAR_TEMP, "DevoGI: maps whose old bake the player chose to keep this session" );
	const std::string keptList = std::string( ";" ) + kept->string + ";";
	if ( keptList.find( std::string( ";" ) + mapName + ";" ) != std::string::npos )
		return false;
	bool yes = false;
#ifdef _WIN32
	if ( tr.registered && tr.whiteShader ) {
		if ( !gi_progressFont )
			gi_progressFont = RE_RegisterFont( "ocr_a" );
		const int timeoutMs = 30000;
		const int start = ri.Milliseconds();
		bool armed = false;		// keys still held from before don't count
		int answer = -1;
		while ( answer < 0 ) {
			const int left = timeoutMs - ( ri.Milliseconds() - start );
			if ( left <= 0 ) {
				answer = 0;
				break;
			}

			// a plain 640x480 virtual screen, like the progress screen
			RE_BeginFrame( STEREO_CENTER );
			const float black[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
			const float frame[4] = { 0.35f, 0.35f, 0.4f, 1.0f };
			const float white[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
			const float grey[4] = { 0.7f, 0.7f, 0.7f, 1.0f };
			const float gold[4] = { 0.95f, 0.75f, 0.35f, 1.0f };
			const qhandle_t white_h = tr.whiteShader->index;
			RE_SetColor( black );
			RE_StretchPic( 0, 0, 640, 480, 0, 0, 1, 1, white_h );
			RE_SetColor( frame );
			RE_StretchPic( 100, 170, 440, 2, 0, 0, 1, 1, white_h );
			RE_StretchPic( 100, 310, 440, 2, 0, 0, 1, 1, white_h );
			RE_SetColor( NULL );
			if ( gi_progressFont ) {
				RE_Font_DrawString( 110, 182, va( "Lighting: %s", mapName ), grey, gi_progressFont, -1, 0.8f );
				RE_Font_DrawString( 110, 206, question, white, gi_progressFont, -1, 0.8f );
				RE_Font_DrawString( 110, 240, "Y:  bake the lighting again now (this takes a while)", gold, gi_progressFont, -1, 0.7f );
				RE_Font_DrawString( 110, 262, "N:  keep the existing lighting for now", gold, gi_progressFont, -1, 0.7f );
				RE_Font_DrawString( 110, 290, va( "Keeping the existing lighting in %d s", ( left + 999 ) / 1000 ), grey, gi_progressFont, -1, 0.6f );
			}
			int frontEnd = 0, backEnd = 0;
			RE_EndFrame( &frontEnd, &backEnd );

			// keep the window responsive while the game waits here
			MSG msg;
			PeekMessageA( &msg, NULL, 0, 0, PM_NOREMOVE );

			const bool focus = R_DevoGI_GameHasFocus();
			const bool keyYes = focus && ( GetAsyncKeyState( 'Y' ) & 0x8000 );
			const bool keyNo = focus && ( GetAsyncKeyState( 'N' ) & 0x8000 );
			if ( !armed ) {
				armed = !keyYes && !keyNo;
			} else if ( keyYes ) {
				answer = 1;
			} else if ( keyNo ) {
				answer = 0;
			}
			Sleep( 16 );
		}
		// the map goes on loading (or starts baking) after this, and the game's loading
		// screen only comes back once the renderer is done with the map. Until then the
		// screen looks like that loading screen: the map's own picture (its levelshot)
		// with "Loading" on it - no black screen in between
		const char *shotName = !Q_stricmpn( mapName, "maps/", 5 ) ? mapName + 5 : mapName;
		const qhandle_t levelshot = RE_RegisterShaderNoMip( va( "levelshots/%s", shotName ) );
		const bool haveShot = levelshot && levelshot != tr.defaultShader->index;
		for ( int frame = 0; frame < 2; frame++ ) {		// both swap-chain images
			RE_BeginFrame( STEREO_CENTER );
			const float black[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
			const float white[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
			if ( haveShot ) {
				RE_SetColor( NULL );
				RE_StretchPic( 0, 0, 640, 480, 0, 0, 1, 1, levelshot );
			} else {
				RE_SetColor( black );
				RE_StretchPic( 0, 0, 640, 480, 0, 0, 1, 1, tr.whiteShader->index );
				RE_SetColor( NULL );
			}
			if ( gi_progressFont )
				RE_Font_DrawString( 270, 440, "Loading", white, gi_progressFont, -1, 1.0f );
			int frontEnd = 0, backEnd = 0;
			RE_EndFrame( &frontEnd, &backEnd );
		}
		// the answer's key press must not reach the game afterwards
		while ( ( GetAsyncKeyState( 'Y' ) | GetAsyncKeyState( 'N' ) ) & 0x8000 )
			Sleep( 10 );
		MSG msg;
		while ( PeekMessageA( &msg, NULL, WM_KEYFIRST, WM_KEYLAST, PM_REMOVE ) )
			;
		yes = answer == 1;
	}
#endif
	if ( !yes ) {
		gi_keepOldBake.push_back( mapName );
		ri.Cvar_Set( "r_devoGI_keptBakes", va( "%s%s%s", kept->string, kept->string[0] ? ";" : "", mapName ) );
	}
	return yes;
}

/*
===========================================================================
R_DevoGI_Process - called from R_LoadLightmaps

Returns a Z_Malloc'd lightmap lump in the BSP's page layout but with pages
of *outPageSize (128 * scale) pixels, or NULL to keep the original
lightmaps. maxScale is the largest page growth the GPU can hold.

Bake files maps/<name>_HI_GI.DAT (high spec) and maps/<name>_LO_GI.DAT (low spec),
in the home path or shipped next to the map:
the BSP hash covers every lump, the settings hash covers the bake version,
every setting and the text of the map's shaders. If either differs, or the
file is missing, the map is baked again and the file rewritten.
NicJK stage 1 reads and writes the low spec file only.
===========================================================================
*/

/*
===========================================================================
NicJK: bake files of any size

The game's file system counts in 32-bit sizes: it can neither write nor read a
file of 2 GB or more, and DevoJK's bake of a big map at its default detail
(r_devoGI_scale 12) is bigger than that (ffa5: 2.18 GB). Such files go through
the operating system's 64-bit file functions instead: written only into the home
folder (fs_homepath/<game>/...), read from a loose file in the home or base
folder. Everything smaller still goes through the game's file system, so bake
files inside pk3s keep working.
===========================================================================
*/

static const long long	GI_FS_LIMIT = 0x7fffffffLL;	// the file system's largest file

#ifdef _WIN32
static FILE *R_DevoGI_OpenOS( const char *path, const char *mode )
{
	wchar_t wpath[MAX_OSPATH * 2], wmode[8];
	if ( MultiByteToWideChar( CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, wpath, ARRAY_LEN( wpath ) ) > 0
		&& MultiByteToWideChar( CP_UTF8, 0, mode, -1, wmode, ARRAY_LEN( wmode ) ) > 0 ) {
		FILE *f = _wfopen( wpath, wmode );
		if ( f )
			return f;
	}
	return fopen( path, mode );	// not UTF-8: the ANSI code page, as the game's own paths
}
static bool R_DevoGI_SeekOS( FILE *f, long long ofs, int whence ) { return _fseeki64( f, ofs, whence ) == 0; }
static long long R_DevoGI_TellOS( FILE *f ) { return _ftelli64( f ); }
static void R_DevoGI_MkdirOS( const char *path ) {
	wchar_t wpath[MAX_OSPATH * 2];
	if ( MultiByteToWideChar( CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, wpath, ARRAY_LEN( wpath ) ) > 0 )
		_wmkdir( wpath );
	else
		_mkdir( path );
}
#else
#include <sys/stat.h>
static FILE *R_DevoGI_OpenOS( const char *path, const char *mode ) { return fopen( path, mode ); }
static bool R_DevoGI_SeekOS( FILE *f, long long ofs, int whence ) { return fseeko( f, (off_t)ofs, whence ) == 0; }
static long long R_DevoGI_TellOS( FILE *f ) { return (long long)ftello( f ); }
static void R_DevoGI_MkdirOS( const char *path ) { mkdir( path, 0755 ); }
#endif

// the size of a loose file, -1 if there is none
static long long R_DevoGI_SizeOS( const char *path )
{
	FILE *f = R_DevoGI_OpenOS( path, "rb" );
	if ( !f )
		return -1;
	long long size = -1;
	if ( R_DevoGI_SeekOS( f, 0, SEEK_END ) )
		size = R_DevoGI_TellOS( f );
	fclose( f );
	return size;
}

// a game path that stays inside its folder
static bool R_DevoGI_SafeQPath( const char *qpath )
{
	return qpath && qpath[0] && qpath[0] != '/' && qpath[0] != '\\' && !strstr( qpath, ".." ) && !strchr( qpath, ':' );
}

// fs_homepath/<game>/<qpath>, or the same under fs_basepath (base folder) and under "base"
static void R_DevoGI_OSPath( const char *root, const char *game, const char *qpath, char *out, int size )
{
	Com_sprintf( out, size, "%s/%s/%s", root, game, qpath );
}

// the loose file of 2 GB or more that the game would find for qpath (first match in the
// game's own order: home before base folder, the mod before base), false if none
static bool R_DevoGI_FindBigLoose( const char *qpath, char *osPath, int size, long long *fileSize )
{
	if ( !R_DevoGI_SafeQPath( qpath ) )
		return false;
	char home[MAX_OSPATH], basePath[MAX_OSPATH], game[MAX_QPATH];
	ri.Cvar_VariableStringBuffer( "fs_homepath", home, sizeof( home ) );
	ri.Cvar_VariableStringBuffer( "fs_basepath", basePath, sizeof( basePath ) );
	ri.Cvar_VariableStringBuffer( "fs_game", game, sizeof( game ) );
	const char *roots[2] = { home, basePath };
	const char *games[2] = { game[0] ? game : "base", "base" };
	for ( int g = 0; g < ( game[0] && Q_stricmp( game, "base" ) ? 2 : 1 ); g++ ) {
		for ( int r = 0; r < 2; r++ ) {
			if ( !roots[r][0] )
				continue;
			char path[MAX_OSPATH];
			R_DevoGI_OSPath( roots[r], games[g], qpath, path, sizeof( path ) );
			const long long n = R_DevoGI_SizeOS( path );
			if ( n < 0 )
				continue;
			if ( n < GI_FS_LIMIT )
				return false;	// the game's file system finds this one itself
			Q_strncpyz( osPath, path, size );
			*fileSize = n;
			return true;
		}
	}
	return false;
}

// a bake file's size as the game would find it (-1: none), any size
static long long R_DevoGI_BakeFileSize( const char *qpath )
{
	char osPath[MAX_OSPATH];
	long long n = 0;
	if ( R_DevoGI_FindBigLoose( qpath, osPath, sizeof( osPath ), &n ) )
		return n;
	return (long long)ri.FS_ReadFile( qpath, NULL );
}

// a whole bake file (or its first maxBytes); false: none, or it could not be read
static bool R_DevoGI_ReadBakeFile( const char *qpath, std::vector<byte> &out, size_t maxBytes = (size_t)-1 )
{
	out.clear();
	char osPath[MAX_OSPATH];
	long long n = 0;
	if ( R_DevoGI_FindBigLoose( qpath, osPath, sizeof( osPath ), &n ) ) {
		FILE *f = R_DevoGI_OpenOS( osPath, "rb" );
		if ( !f )
			return false;
		const size_t want = (size_t)Q_min( (long long)Q_min( maxBytes, (size_t)n ), n );
		bool ok = true;
		try {
			out.resize( want );
		} catch ( ... ) {
			ok = false;
		}
		size_t got = 0;
		while ( ok && got < want ) {
			const size_t chunk = Q_min( want - got, (size_t)( 64 << 20 ) );
			const size_t r = fread( out.data() + got, 1, chunk, f );
			if ( r != chunk )
				ok = false;
			got += r;
		}
		fclose( f );
		if ( !ok ) {
			out.clear();
			out.shrink_to_fit();
			ri.Printf( PRINT_WARNING, "DevoGI: could not read %s\n", osPath );
			return false;
		}
		ri.Printf( PRINT_DEVELOPER, "DevoGI: read %s (%lld MB) through the system's 64-bit file functions\n", osPath, n >> 20 );
		return true;
	}
	if ( maxBytes != (size_t)-1 ) {
		fileHandle_t f = 0;
		const long len = ri.FS_FOpenFileRead( qpath, &f, qfalse );
		if ( len <= 0 || !f ) {
			if ( f )
				ri.FS_FCloseFile( f );
			return false;
		}
		out.resize( Q_min( maxBytes, (size_t)len ) );
		const int got = ri.FS_Read( out.data(), (int)out.size(), f );
		ri.FS_FCloseFile( f );
		if ( got != (int)out.size() ) {
			out.clear();
			return false;
		}
		return true;
	}
	void *buffer = NULL;
	const long len = ri.FS_ReadFile( qpath, &buffer );
	if ( !buffer || len <= 0 ) {
		if ( buffer )
			ri.FS_FreeFile( buffer );
		return false;
	}
	out.assign( (const byte *)buffer, (const byte *)buffer + len );
	ri.FS_FreeFile( buffer );
	return true;
}

// writes a bake file into the home folder (never anywhere else); false on failure
static bool R_DevoGI_WriteBakeFile( const char *qpath, const std::vector<byte> &data )
{
	if ( !R_DevoGI_SafeQPath( qpath ) )
		return false;
	char home[MAX_OSPATH], game[MAX_QPATH];
	ri.Cvar_VariableStringBuffer( "fs_homepath", home, sizeof( home ) );
	ri.Cvar_VariableStringBuffer( "fs_game", game, sizeof( game ) );
	if ( !home[0] )
		return false;
	char path[MAX_OSPATH];
	R_DevoGI_OSPath( home, game[0] ? game : "base", qpath, path, sizeof( path ) );
	if ( (long long)data.size() < GI_FS_LIMIT ) {
		// small enough for the game's file system (it writes into the same home folder)
		ri.FS_WriteFile( qpath, data.data(), (int)data.size() );
		return R_DevoGI_SizeOS( path ) == (long long)data.size();
	}
	// the folders on the way (maps/, maps/mp/ ...), as FS_WriteFile makes them
	for ( char *s = path + strlen( home ) + 1; *s; s++ ) {
		if ( *s == '/' || *s == '\\' ) {
			const char c = *s;
			*s = 0;
			R_DevoGI_MkdirOS( path );
			*s = c;
		}
	}
	FILE *f = R_DevoGI_OpenOS( path, "wb" );
	if ( !f ) {
		ri.Printf( PRINT_WARNING, "DevoGI: could not write %s\n", path );
		return false;
	}
	size_t put = 0;
	bool ok = true;
	while ( ok && put < data.size() ) {
		const size_t chunk = Q_min( data.size() - put, (size_t)( 64 << 20 ) );
		ok = fwrite( data.data() + put, 1, chunk, f ) == chunk;
		put += chunk;
	}
	ok = ( fclose( f ) == 0 ) && ok;
	if ( !ok || R_DevoGI_SizeOS( path ) != (long long)data.size() ) {
		ri.Printf( PRINT_WARNING, "DevoGI: could not write %s, removed\n", path );
		remove( path );
		return false;
	}
	ri.Printf( PRINT_ALL, "DevoGI: wrote %s (%lld MB) through the system's 64-bit file functions (too big for the game's file system)\n",
		path, (long long)data.size() >> 20 );
	return true;
}

/*
The bake file of a map: <map>_HI_GI.DAT for high spec (r_devoGI_live 1), <map>_LO_GI.DAT
for low spec. forReading also finds a bake saved under the old names (<map>.live.devogi,
<map>.devogi) when there is no file with the new name; new bakes are always saved under
the new names.
*/
static void R_DevoGI_BakeName( const char *base, bool live, char *out, int size, bool forReading ) {
	Com_sprintf( out, size, live ? "%s_HI_GI.DAT" : "%s_LO_GI.DAT", base );
	if ( forReading && R_DevoGI_BakeFileSize( out ) <= 0 ) {
		char old[MAX_QPATH];
		Com_sprintf( old, sizeof( old ), live ? "%s.live.devogi" : "%s.devogi", base );
		if ( R_DevoGI_BakeFileSize( old ) > 0 )
			Q_strncpyz( out, old, size );
	}
}

// new vertex colours, from the bake or the cache, until R_DevoGI_PatchVertexColors
static std::vector<byte> gi_vertexColors;
// surfaces that get their own lightmap spot, also applied in R_DevoGI_PatchVertexColors
static std::vector<dgLightmapMove> gi_lightmapMoves;
// DevoGI lit this map: its faceted round walls get smooth normals too (R_DevoGI_PatchVertexColors)
static bool gi_smoothMapNormals;
// the bake's light probes (and what else the core hands back; only the probes are kept)
static dgLiveLighting		gi_live;

// lightmap bytes -> the GPU's lightmap values (the map's overbright shift, as R_LoadLightmaps does)
static float R_DevoGI_Shift( void ) {
	return powf( 2.0f, (float)( r_mapOverBrightBits->integer - tr.overbrightBits ) );
}

/*
Maps made for rend2 (the modern OpenJK renderer) already bring their own,
better lighting: HDR lightmaps (maps/<name>/lm_0000.hdr), an HDR light grid
(lightgrid.raw) and HDR vertex light (vertlight.raw). DevoGI on top of those would
only fight them, so it stays off for such maps - it is meant for the older maps that
have none of this. Reflection probes alone (cubemaps/<name>/env.json) don't count:
PBR texture packs add them for the original maps, whose lighting is still the old one.
These are the same files rd-rend2 (shared/rd-rend2/tr_bsp.cpp) looks for.
NicJK: r_devoGI_force 1 relights them anyway.
*/
static qboolean R_DevoGI_IsRend2Map( const char *mapName )
{
	char base[MAX_QPATH];
	COM_StripExtension( COM_SkipPath( (char *)mapName ), base, sizeof( base ) );
	static const char *patterns[] = {
		"maps/%s/lm_0000.hdr", "maps/%s/lm_0000.tga", "maps/%s/lightgrid.raw",
		"maps/%s/vertlight.raw",
	};
	for ( const char *pattern : patterns ) {
		char f[MAX_QPATH];
		Com_sprintf( f, sizeof( f ), pattern, base );
		if ( ri.FS_ReadFile( f, NULL ) > 0 ) {
			if ( r_devoGI_force && r_devoGI_force->integer ) {
				ri.Printf( PRINT_ALL, "DevoGI: %s brings its own rend2 lighting (%s), relit anyway (r_devoGI_force 1)\n", base, f );
				return qfalse;
			}
			ri.Printf( PRINT_ALL, "DevoGI: %s brings its own rend2 lighting (%s), DevoGI stays off (r_devoGI_force 1 relights it)\n", base, f );
			return qtrue;
		}
	}
	return qfalse;
}

/*
NicJK: a map with a cooked world (maps/<name>.tworld, see tr_tworld.cpp) draws its
static world from that file, with its own baked light, and lights models from it.
DevoGI never touches such a map, whatever the settings.
*/
static qboolean R_DevoGI_HasTWorld( const char *mapName )
{
	char name[MAX_QPATH];
	COM_StripExtension( mapName, name, sizeof( name ) );
	Q_strcat( name, sizeof( name ), ".tworld" );
	if ( ri.FS_ReadFile( name, NULL ) > 0 ) {
		ri.Printf( PRINT_ALL, "DevoGI: %s has a cooked world (%s) with its own lighting, DevoGI stays off\n", mapName, name );
		return qtrue;
	}
	return qfalse;
}

// forget everything about the last map (NicJK: also when the new map gets no DevoGI at all,
// so its models are never lit from the last map's probes)
void R_DevoGI_Reset( void )
{
	gi_vertexColors.clear();
	gi_vertexColors.shrink_to_fit();
	gi_lightmapMoves.clear();
	gi_lightmapMoves.shrink_to_fit();
	gi_smoothMapNormals = false;
	gi_live = dgLiveLighting();
}

byte *R_DevoGI_Process( const char *mapName, const byte *fileBase, const dheader_t *header, int maxScale, int *outPageSize, int *outNumPages )
{
	*outPageSize = 128;
	*outNumPages = 0;
	R_DevoGI_Reset();
	if ( !r_devoGI || !r_devoGI->integer )
		return NULL;
	DG_SetHost( &gi_host );
	const dgSettings settings = R_DevoGI_Settings();
	DG_ExtractLights( mapName, NULL, settings );	// no lights until this map is relit (devolights)
	if ( R_DevoGI_HasTWorld( mapName ) )
		return NULL;
	if ( header->lumps[LUMP_LIGHTMAPS].filelen < 128 * 128 * 3 ) {
		ri.Printf( PRINT_ALL, "DevoGI: %s has no lightmaps in the BSP, nothing to relight\n", mapName );
		return NULL;	// maps with external lightmap images are not supported yet
	}
	if ( R_DevoGI_IsRend2Map( mapName ) )
		return NULL;

	// the map's light sources first: the bake needs them, and the settings key covers their shaders
	// (DevoJK does this from RE_LoadWorldMap_Actual, see R_DevoLights_Extract there)
	DG_ExtractLights( mapName, fileBase, settings );
	DG_SetMaxScale( maxScale );		// an EQ bake brings its own resolution
	const int scale = DG_ChooseScale( settings, maxScale );

	char base[MAX_QPATH], cacheName[MAX_QPATH];
	COM_StripExtension( mapName, base, sizeof( base ) );
	R_DevoGI_BakeName( base, false, cacheName, sizeof( cacheName ), true );
	const uint64_t bspHash = DG_BspHash( fileBase );
	const uint64_t settingsHash = DG_SettingsHash( settings, scale );

	/*
	---- 0. prebake: also prepare the other performance mode's file, if asked to ----
	(first, so the two bakes never sit in memory at the same time; DevoJK's r_devoGI_prebakeSet)
	NicJK runs low spec only, so the other mode is always high spec: 1 and 3 bake
	maps/<name>_HI_GI.DAT for a later renderer that can draw it; 2 asks for nothing more.
	*/
	const int prebakeSet = r_devoGI_prebakeSet->integer;
	const bool live = false;
	const bool wantOther = r_devoGI_prebake->integer
		&& ( prebakeSet == 3 || ( prebakeSet == 1 && !live ) || ( prebakeSet == 2 && live ) );
	if ( wantOther ) {
		dgSettings other = settings;
		other.liveOnly = live ? 0 : 1;
		const int otherScale = DG_ChooseScale( other, maxScale );
		const uint64_t otherHash = DG_SettingsHash( other, otherScale );
		char otherName[MAX_QPATH];
		R_DevoGI_BakeName( base, !live, otherName, sizeof( otherName ), true );
		// read only the file's header to see whether it is still good
		std::vector<byte> head;
		const bool upToDate = R_DevoGI_ReadBakeFile( otherName, head, DG_CacheHeaderSize() )
			&& DG_CacheHeaderMatches( head.data(), head.size(), bspHash, otherHash );
		if ( !upToDate ) {
			ri.Printf( PRINT_ALL, "DevoGI: prebaking %s for the other performance mode\n", otherName );
			dgResult otherResult;
			bool ok;
			{
				giBakeProgress progress( mapName );
				ok = DG_Bake( mapName, fileBase, other, otherScale, otherResult );
			}
			if ( ok ) {
				R_DevoGI_BakeName( base, !live, otherName, sizeof( otherName ), false );
				const std::vector<byte> file = DG_WriteCache( bspHash, otherHash, otherResult );
				if ( R_DevoGI_WriteBakeFile( otherName, file ) )
					ri.Printf( PRINT_ALL, "DevoGI: saved %s\n", otherName );
			}
		}
	}

	dgResult result;
	bool haveResult = false;
	bool askedRebake = false;

	// ---- 1. is there a baked file for exactly this map and these settings? ----
	if ( !r_devoGI_rebuild->integer ) {
		// NicJK: any size (see R_DevoGI_ReadBakeFile)
		const int readStart = ri.Milliseconds();
		std::vector<byte> cacheFile;
		const bool haveFile = R_DevoGI_ReadBakeFile( cacheName, cacheFile );
		if ( haveFile ) {
			const byte *cache = cacheFile.data();
			const size_t cacheLen = cacheFile.size();
			haveResult = DG_ReadCache( cache, cacheLen, fileBase, bspHash, settingsHash, scale, result );
			const char *question = NULL;
			if ( haveResult && DG_MaterialsChanged( result.materials.data(), result.materials.size() ) )
				question = "Texture and shader change detected. Rebake?";
			if ( !haveResult ) {
				// it fits the map and the detail, only not the settings key: the lighting
				// settings changed, or (bakes from before textures were tracked) the shaders
				DG_SetAcceptAnySettings( true );
				result = dgResult();
				haveResult = DG_ReadCache( cache, cacheLen, fileBase, bspHash, settingsHash, scale, result );
				DG_SetAcceptAnySettings( false );
				if ( haveResult )
					question = result.materials.empty() ? "Texture and shader change detected. Rebake?"
						: "Lighting settings changed. Rebake?";
				else
					result = dgResult();	// NicJK: nothing half-read survives a rejected file
			}
			cacheFile.clear();
			cacheFile.shrink_to_fit();
			if ( question ) {
				ri.Printf( PRINT_ALL, "DevoGI: %s: %s\n", base, question );
				if ( R_DevoGI_AskRebake( base, question ) ) {
					haveResult = false;
					askedRebake = true;
					result = dgResult();
				} else {
					ri.Printf( PRINT_ALL, "DevoGI: keeping the existing bake of %s\n", base );
				}
			}
			if ( haveResult )
				ri.Printf( PRINT_ALL, "DevoGI: using baked lighting from %s (%dx%d lightmaps, read in %d ms)\n", cacheName, result.pageSize, result.pageSize, ri.Milliseconds() - readStart );
			else if ( askedRebake )
				ri.Printf( PRINT_ALL, "DevoGI: baking %s again\n", cacheName );
			else
				ri.Printf( PRINT_ALL, "DevoGI: %s is out of date or not a valid bake for this map (map, bake version or detail changed, or the file is damaged): not used\n", cacheName );
		}
	}
	ri.Cvar_Set( "r_devoGI_rebuild", "0" );

	// ---- 2. no: bake it, and save the result for next time ----
	if ( !haveResult ) {
		if ( !r_devoGI_prebake->integer && !askedRebake ) {
			ri.Printf( PRINT_ALL, "DevoGI: no baked lighting for %s and in-game baking is off (r_devoGI_prebake 0): original lighting\n", base );
			R_DevoGI_Reset();
			return NULL;
		}
		const int bakeStart = ri.Milliseconds();
		bool baked;
		{
			giBakeProgress progress( mapName );	// NicJK: keeps the progress screen alive
			baked = DG_Bake( mapName, fileBase, settings, scale, result );
		}
		if ( !baked ) {
			ri.Printf( PRINT_ALL, "DevoGI: %s could not be baked: original lighting\n", base );
			R_DevoGI_Reset();
			return NULL;
		}
		const int bakeMs = ri.Milliseconds() - bakeStart;
		// the whole bake as DevoJK writes it (the live layer too: lamp masks and the sun's
		// visibility, which low spec's character shadows will read); any size
		const std::vector<byte> file = DG_WriteCache( bspHash, settingsHash, result );
		R_DevoGI_BakeName( base, false, cacheName, sizeof( cacheName ), false );
		if ( R_DevoGI_WriteBakeFile( cacheName, file ) )
			ri.Printf( PRINT_ALL, "DevoGI: baked %s in %.1f s (%dx%d lightmaps, scale %d), saved %s (%lld KB)\n",
				base, bakeMs / 1000.0f, result.pageSize, result.pageSize, scale, cacheName, (long long)( file.size() / 1024 ) );
		else
			ri.Printf( PRINT_WARNING, "DevoGI: baked %s in %.1f s, but %s (%lld MB) could not be saved\n",
				base, bakeMs / 1000.0f, cacheName, (long long)( file.size() >> 20 ) );
	}

	gi_vertexColors.swap( result.vertexColors );
	// the bake may have given some surfaces their own lightmap spot on new pages
	// (see dgLightmapMove): the renderer loads that many pages, and the surfaces
	// are moved before it builds them (R_DevoGI_PatchVertexColors)
	gi_lightmapMoves.swap( result.lightmapMoves );
	*outNumPages = DG_NumPages( result );
	gi_smoothMapNormals = true;

	// ---- 3. the full bake: hand the lightmaps to R_LoadLightmaps ----
	// (the light probes stay: models are lit from them, see R_DevoGI_EntityLighting;
	// NicJK has no live layer, so everything else of it is dropped right away)
	gi_live.probeSpacing = result.live.probeSpacing;
	for ( int k = 0; k < 3; k++ ) {
		gi_live.probeOrigin[k] = result.live.probeOrigin[k];
		gi_live.probeDims[k] = result.live.probeDims[k];
	}
	gi_live.probes.swap( result.live.probes );
	gi_live.probeValid.swap( result.live.probeValid );
	gi_live.probeSun.swap( result.live.probeSun );
	gi_live.probesDirect.swap( result.live.probesDirect );
	result.live = dgLiveLighting();

	byte *out = (byte *)Z_Malloc( (int)result.lightmaps.size(), TAG_BSP, qfalse );
	memcpy( out, result.lightmaps.data(), result.lightmaps.size() );
	*outPageSize = result.pageSize;
	ri.Printf( PRINT_ALL, "DevoGI: %s relit: %d lightmap pages of %dx%d, %d vertex colours, %d moved surfaces, %dx%dx%d light probes\n",
		base, *outNumPages, result.pageSize, result.pageSize, (int)( gi_vertexColors.size() / 4 ), (int)gi_lightmapMoves.size(),
		gi_live.probeDims[0], gi_live.probeDims[1], gi_live.probeDims[2] );
	return out;
}

// a half float (from the probes) -> float
static float R_DevoGI_Half( uint16_t h )
{
	const uint32_t sign = ( h & 0x8000u ) << 16;
	int exp = ( h >> 10 ) & 0x1f;
	uint32_t mant = h & 0x3ffu;
	uint32_t bits;
	if ( exp == 0 ) {
		if ( !mant )
			bits = sign;
		else {	// a denormal: normalise it
			exp = 1;
			while ( !( mant & 0x400u ) ) { mant <<= 1; exp--; }
			mant &= 0x3ffu;
			bits = sign | ( (uint32_t)( exp + 112 ) << 23 ) | ( mant << 13 );
		}
	} else {
		bits = sign | ( (uint32_t)( exp + 112 ) << 23 ) | ( mant << 13 );
	}
	float f;
	memcpy( &f, &bits, 4 );
	return f;
}

/*
Light for a model (player, weapon, item) from the 8 light probes around it, so
models get exactly the light the walls around them got, instead of the map's
old light grid from q3map2. Each probe holds the light arriving from 6
directions; blended between the 8 probes, that "ambient cube" becomes the
game's model lighting: an ambient part (what the model's darkest side gets), a
directed part, and the direction it comes from.
  - full bake (the only mode in NicJK): bounce + direct light (lamps, sun)
Values are in the 0..255 range the renderer uses for model lighting. Returns
false when the map has no DevoGI light probes.
*/
// the 8 probes around 'point' blended into one ambient cube (light arriving from +X -X
// +Y -Y +Z -Z, in lightmap units) and how much of the sun they see; false without probes
static bool R_DevoGI_ProbeCube( const vec3_t point, bool withDirect, float cube[6][3], float *sunVis )
{
	if ( gi_live.probes.empty() || gi_live.probeValid.empty() )
		return false;
	const int *dims = gi_live.probeDims;
	if ( dims[0] <= 0 || dims[1] <= 0 || dims[2] <= 0
		|| gi_live.probes.size() < (size_t)dims[0] * dims[1] * dims[2] * 18
		|| gi_live.probeValid.size() < (size_t)dims[0] * dims[1] * dims[2] )
		return false;	// NicJK: never index past a short probe block
	float f[3];
	int c0[3];
	for ( int k = 0; k < 3; k++ ) {
		const float g = ( point[k] - gi_live.probeOrigin[k] ) / gi_live.probeSpacing;
		c0[k] = Com_Clampi( 0, Q_max( 0, dims[k] - 2 ), (int)floorf( g ) );
		f[k] = Com_Clamp( 0.0f, 1.0f, g - c0[k] );
	}
	memset( cube, 0, sizeof( float ) * 18 );
	float sun = 0, wsum = 0;
	for ( int corner = 0; corner < 8; corner++ ) {
		const int x = Q_min( dims[0] - 1, c0[0] + ( corner & 1 ) );
		const int y = Q_min( dims[1] - 1, c0[1] + ( ( corner >> 1 ) & 1 ) );
		const int z = Q_min( dims[2] - 1, c0[2] + ( corner >> 2 ) );
		float w = ( ( corner & 1 ) ? f[0] : 1 - f[0] ) * ( ( corner & 2 ) ? f[1] : 1 - f[1] ) * ( ( corner & 4 ) ? f[2] : 1 - f[2] );
		const size_t i = ( (size_t)z * dims[1] + y ) * dims[0] + x;
		if ( !gi_live.probeValid[i] )
			w *= 0.05f;		// a probe inside a wall only counts if nothing better is near
		for ( int a = 0; a < 6; a++ ) {
			for ( int k = 0; k < 3; k++ ) {
				float v = R_DevoGI_Half( gi_live.probes[i * 18 + a * 3 + k] );
				if ( withDirect )
					v += R_DevoGI_Half( gi_live.probesDirect[i * 18 + a * 3 + k] );
				cube[a][k] += w * v;
			}
		}
		sun += w * ( gi_live.probeSun.size() > i ? gi_live.probeSun[i] / 255.0f : 1.0f );
		wsum += w;
	}
	if ( wsum <= 0 )
		return false;
	for ( int a = 0; a < 6; a++ )
		for ( int k = 0; k < 3; k++ )
			cube[a][k] /= wsum;
	*sunVis = sun / wsum;
	return true;
}

qboolean R_DevoGI_EntityLighting( const vec3_t point, vec3_t ambient, vec3_t directed, vec3_t lightDir, float *sunVis )
{
	const bool withDirect = gi_live.probesDirect.size() == gi_live.probes.size();
	float cube[6][3];
	if ( !R_DevoGI_ProbeCube( point, withDirect, cube, sunVis ) )
		return qfalse;
	const float shift = R_DevoGI_Shift();
	for ( int a = 0; a < 6; a++ )
		for ( int k = 0; k < 3; k++ )
			cube[a][k] *= shift;

	if ( !withDirect ) {
		// only the soft bounce light, the same from all sides
		for ( int k = 0; k < 3; k++ ) {
			ambient[k] = ( cube[0][k] + cube[1][k] + cube[2][k] + cube[3][k] + cube[4][k] + cube[5][k] ) / 6.0f;
			directed[k] = 0;
		}
		return qtrue;
	}

	// where most light comes from: the brightness difference between opposite sides
	auto luma = []( const float *c ) { return 0.2126f * c[0] + 0.7152f * c[1] + 0.0722f * c[2]; };
	vec3_t dir = { luma( cube[0] ) - luma( cube[1] ), luma( cube[2] ) - luma( cube[3] ), luma( cube[4] ) - luma( cube[5] ) };
	if ( VectorNormalize( dir ) < 1e-3f )
		VectorSet( dir, 0, 0, 1 );
	// the ambient cube seen from a direction n: sum of n.x^2 * (+X or -X side) and so on
	auto look = [&]( const vec3_t n, float out[3] ) {
		for ( int k = 0; k < 3; k++ ) {
			out[k] = n[0] * n[0] * cube[n[0] > 0 ? 0 : 1][k]
				   + n[1] * n[1] * cube[n[1] > 0 ? 2 : 3][k]
				   + n[2] * n[2] * cube[n[2] > 0 ? 4 : 5][k];
		}
	};
	vec3_t back = { -dir[0], -dir[1], -dir[2] };
	float lit[3], shade[3];
	look( dir, lit );
	look( back, shade );
	for ( int k = 0; k < 3; k++ ) {
		ambient[k] = shade[k];							// the dark side gets this
		directed[k] = Q_max( 0.0f, lit[k] - shade[k] );	// the lit side gets this on top
	}
	VectorCopy( dir, lightDir );
	return qtrue;
}

/*
===========================================================================
R_DevoGI_PatchVertexColors

Copies the baked vertex colours into the loaded map data, right before the
renderer builds its surfaces from it (called from RE_LoadWorldMap_Actual), and
moves the surfaces that got their own lightmap spot (see dgLightmapMove).
Only the BSP in memory changes; the file on disk is never written.
===========================================================================
*/

void R_DevoGI_PatchVertexColors( byte *fileBase, const dheader_t *header )
{
	// surfaces that shared a lightmap spot with another one, or get more detail, move
	if ( !gi_lightmapMoves.empty() )
		DG_ApplyLightmapMoves( fileBase, gi_lightmapMoves );
	// round walls made of flat faces shade smoothly, as in the bake
	if ( gi_smoothMapNormals )
		DG_SmoothMapNormals( fileBase );
	gi_smoothMapNormals = false;
	gi_lightmapMoves.clear();
	gi_lightmapMoves.shrink_to_fit();

	const lump_t &lv = header->lumps[LUMP_DRAWVERTS];
	const int numVerts = lv.filelen / (int)sizeof( mapVert_t );
	if ( gi_vertexColors.size() == (size_t)numVerts * 4 ) {
		mapVert_t *dv = (mapVert_t *)( fileBase + lv.fileofs );
		for ( int v = 0; v < numVerts; v++ ) {
			dv[v].color[0][0] = gi_vertexColors[(size_t)v * 4 + 0];
			dv[v].color[0][1] = gi_vertexColors[(size_t)v * 4 + 1];
			dv[v].color[0][2] = gi_vertexColors[(size_t)v * 4 + 2];
		}
	}
	gi_vertexColors.clear();
	gi_vertexColors.shrink_to_fit();
}

/*
===========================================================================
DevoLights - the map's own light sources

devogi_core.cpp finds them when DevoGI relights a map (R_DevoGI_Process).
===========================================================================
*/

// console command "devolights": lists the sun and the strongest lights of the current map
void R_DevoLights_List_f( void )
{
	const int numLights = DG_NumLights();
	const char *map = DG_LightsMapName();
	ri.Printf( PRINT_ALL, "DevoLights for %s: %d lights\n", map && map[0] ? map : "(no map)", numLights );

	float dir[3], color[3], intensity;
	if ( DG_GetSun( dir, color, &intensity ) )
		ri.Printf( PRINT_ALL, "  sun: dir ( %.2f %.2f %.2f ) colour ( %.2f %.2f %.2f ) intensity %.0f\n",
			dir[0], dir[1], dir[2], color[0], color[1], color[2], intensity );
	else
		ri.Printf( PRINT_ALL, "  sun: none\n" );

	std::vector<dgLightInfo> lights( numLights );
	std::vector<int> order( numLights );
	for ( int i = 0; i < numLights; i++ ) {
		DG_GetLight( i, lights[i] );
		order[i] = i;
	}
	std::sort( order.begin(), order.end(), [&]( int a, int b ) { return lights[a].photons > lights[b].photons; } );
	const int show = Q_min( 30, numLights );
	for ( int k = 0; k < show; k++ ) {
		const dgLightInfo &lt = lights[order[k]];
		ri.Printf( PRINT_ALL, "  %3d: ( %6.0f %6.0f %6.0f ) radius %5.0f colour ( %.2f %.2f %.2f )\n",
			order[k], lt.origin[0], lt.origin[1], lt.origin[2], lt.radius, lt.color[0], lt.color[1], lt.color[2] );
	}
	if ( numLights > show )
		ri.Printf( PRINT_ALL, "  ... %d more\n", numLights - show );
}

/*
===========================================================================
NicJK console commands

devogi_rebake [map]       the next load of the map (default: the current one) bakes again
devogi_deletecache [map]  deletes the map's bake files from the home folder

The renderer cannot reload the map itself (vid_restart unloads this DLL), so
devogi_rebake asks for a vid_restart or a map reload afterwards.
===========================================================================
*/

// "maps/<name>" without extension, from the command's argument or the loaded map; false: none
static bool R_DevoGI_CommandMap( char *base, int size )
{
	const char *arg = ri.Cmd_Argc() > 1 ? ri.Cmd_Argv( 1 ) : NULL;
	char name[MAX_QPATH];
	if ( arg && arg[0] ) {
		if ( !Q_stricmpn( arg, "maps/", 5 ) )
			Q_strncpyz( name, arg, sizeof( name ) );
		else
			Com_sprintf( name, sizeof( name ), "maps/%s", arg );
	} else if ( tr.world && tr.world->name[0] ) {
		Q_strncpyz( name, tr.world->name, sizeof( name ) );
	} else {
		return false;
	}
	COM_StripExtension( name, base, size );
	return true;
}

void R_DevoGI_Rebake_f( void )
{
	ri.Cvar_Set( "r_devoGI_rebuild", "1" );
	char base[MAX_QPATH];
	if ( !r_devoGI || !r_devoGI->integer )
		ri.Printf( PRINT_ALL, "DevoGI is off (r_devoGI 0): set r_devoGI 1 first\n" );
	if ( R_DevoGI_CommandMap( base, sizeof( base ) ) )
		ri.Printf( PRINT_ALL, "DevoGI: %s bakes again on its next load: type vid_restart (or load the map again)\n", base );
	else
		ri.Printf( PRINT_ALL, "DevoGI: the next map that loads bakes again\n" );
}

void R_DevoGI_DeleteCache_f( void )
{
	char base[MAX_QPATH];
	if ( !R_DevoGI_CommandMap( base, sizeof( base ) ) ) {
		ri.Printf( PRINT_ALL, "usage: devogi_deletecache [map] (no map loaded)\n" );
		return;
	}
	char homePath[MAX_OSPATH], game[MAX_QPATH];
	ri.Cvar_VariableStringBuffer( "fs_homepath", homePath, sizeof( homePath ) );
	ri.Cvar_VariableStringBuffer( "fs_game", game, sizeof( game ) );
	if ( !game[0] )
		Q_strncpyz( game, "base", sizeof( game ) );
	if ( !homePath[0] ) {
		ri.Printf( PRINT_ALL, "DevoGI: no home folder (fs_homepath), nothing deleted\n" );
		return;
	}
	static const char *suffixes[] = { "_LO_GI.DAT", "_HI_GI.DAT", ".devogi", ".live.devogi" };
	int deleted = 0;
	for ( const char *suffix : suffixes ) {
		char qpath[MAX_QPATH];
		Com_sprintf( qpath, sizeof( qpath ), "%s%s", base, suffix );
		// only the home folder's own copy: shipped bakes (in a pk3 or the base folder) stay
		if ( !ri.FS_FileExists( qpath ) ) {
			if ( ri.FS_ReadFile( qpath, NULL ) > 0 )
				ri.Printf( PRINT_ALL, "DevoGI: %s is shipped with the game or a pk3, not deleted\n", qpath );
			continue;
		}
		char osPath[MAX_OSPATH];
		Com_sprintf( osPath, sizeof( osPath ), "%s/%s/%s", homePath, game, qpath );
		if ( remove( osPath ) == 0 ) {
			ri.Printf( PRINT_ALL, "DevoGI: deleted %s\n", osPath );
			deleted++;
		} else {
			ri.Printf( PRINT_ALL, "DevoGI: could not delete %s\n", osPath );
		}
	}
	if ( !deleted )
		ri.Printf( PRINT_ALL, "DevoGI: no bake file of %s in the home folder\n", base );
	else
		ri.Printf( PRINT_ALL, "DevoGI: %s keeps its current lighting until it loads again\n", base );
}
