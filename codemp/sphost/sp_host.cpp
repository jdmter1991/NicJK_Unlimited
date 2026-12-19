/*
===========================================================================
NicJK unified engine - the SP host layer: entry point, commands and the frame.
Copyright (C) 2026, NicJK contributors. GPLv2 (see LICENSE.txt).

Compiled twice (codemp/CMakeLists.txt):
 - sphost_ja: SP layout from code/                       -> SPHost_JA_GetAPI, namespace sphost_ja
 - sphost_jo: SP layout from code/ with JK2_MODE (JO)    -> SPHost_JO_GetAPI, namespace sphost_jo
Everything SP lives inside the namespace (sp_ns_begin.h): the original SP server, collision and savegame code
(sp_server_ns.cpp) and the SP engine functions they need, implemented on nicjk_services_t (sp_qcommon_ns.cpp).
===========================================================================
*/

#include "sphost/sp_ns_begin.h"
#include "sphost/sp_services.h"

namespace SPHOST_NAMESPACE {
#include "server/server.h"
#include "sphost/sp_host_local.h"
} // namespace SPHOST_NAMESPACE

#ifdef JK2_MODE
#	define SPHOST_GETAPI	SPHost_JO_GetAPI
#	define SPHOST_MODE		NICJK_GAMEMODE_JOSP
#	define SPHOST_NAME		"Jedi Outcast SinglePlayer"
#	define SPHOST_GAMEDLL	"jospgame"
#else
#	define SPHOST_GETAPI	SPHost_JA_GetAPI
#	define SPHOST_MODE		NICJK_GAMEMODE_JASP
#	define SPHOST_NAME		"Jedi Academy SinglePlayer"
#	define SPHOST_GAMEDLL	"jaspgame"
#endif

namespace SPHOST_NAMESPACE {

const nicjk_services_t *svc = nullptr;
static bool initialized = false;

// sphost_status: what the SP host has
static void Status_f( void ) {
	Com_Printf( "SP host: %s (stage 3)\n", SPHOST_NAME );
	Com_Printf( "  SP layout: playerState_t %d bytes, entityState_t %d bytes, usercmd_t %d bytes, MAX_GENTITIES %d\n",
		(int)sizeof( playerState_t ), (int)sizeof( entityState_t ), (int)sizeof( usercmd_t ), MAX_GENTITIES );
	Com_Printf( "  game module: %s%s\n", SPHOST_GAMEDLL, ge ? " (loaded)" : " (not loaded)" );
	Com_Printf( "  server: %s, map \"%s\", %d entities\n", sv.state == SS_GAME ? "running" : "not running", sv_mapname ? sv_mapname->string : "",
		ge ? ge->num_entities : 0 );
}

static int Init( void ) {
	if ( initialized ) {
		return 1;
	}
	initialized = true;
	SPHost_InitQCommon();		// SP cvar mirrors, memory, commands
	SPHost_InitRefServer();		// the server side of the SP renderer interface: Ghoul2, models, skins
	SV_Init();					// the original SP server: its cvars and commands (map, devmap, load, save, ...)
	SPHost_AddCommand( "sphost_status", Status_f );
	Com_Printf( "^5SP host: %s started (stage 3 - the game module runs; nothing is drawn yet)\n", SPHOST_NAME );
	return 1;
}

static void Shutdown( void ) {
	if ( !initialized ) {
		return;
	}
	SV_Shutdown( "Server quit\n" );
	SPHost_ShutdownQCommon();
	initialized = false;
}

static void Frame( int msec ) {
	SPHost_SyncCvars();
	SV_Frame( msec, 1.0f );
}

static int IsActive( void ) {
	return sv.state == SS_GAME ? 1 : 0;
}

static nicjk_sphost_t api = {
	NICJK_SPHOST_API_VERSION,
	SPHOST_MODE,
	SPHOST_NAME,
	Init,
	Shutdown,
	Frame,
	IsActive,
};

} // namespace SPHOST_NAMESPACE

extern "C" const nicjk_sphost_t *SPHOST_GETAPI( const nicjk_services_t *services ) {
	if ( !services || services->version != NICJK_SERVICES_VERSION || services->gameMode != SPHOST_MODE ) {
		return nullptr;
	}
	SPHOST_NAMESPACE::svc = services;
	return &SPHOST_NAMESPACE::api;
}
