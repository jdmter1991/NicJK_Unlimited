/*
===========================================================================
NicJK unified engine - the SP host layer (stage 2: entry point and mode check).
Copyright (C) 2026, NicJK contributors. GPLv2 (see LICENSE.txt).

Compiled twice (codemp/CMakeLists.txt):
 - sphost_ja: SP layout from code/                       -> SPHost_JA_GetAPI, namespace sphost_ja
 - sphost_jo: SP layout from code/ with JK2_MODE (JO)    -> SPHost_JO_GetAPI, namespace sphost_jo
It includes SP headers only and reaches the engine only through nicjk_services_t (sp_services.h).
Later stages add: the game import table (v10), SP cvar mirrors, memory tags, the SP server,
snapshots for the SP cgame, savegames and cinematics (docs/NICJK_UNIFIED_GAME_ARCHITECTURE.md).
===========================================================================
*/

#include "qcommon/q_shared.h"		// the SP q_shared.h (code/qcommon), never the MP one
#include "sphost/sp_services.h"

#ifdef JK2_MODE
#	define SPHOST_NAMESPACE	sphost_jo
#	define SPHOST_GETAPI	SPHost_JO_GetAPI
#	define SPHOST_MODE		NICJK_GAMEMODE_JOSP
#	define SPHOST_NAME		"Jedi Outcast SinglePlayer"
#	define SPHOST_GAMEDLL	"jospgame"
#else
#	define SPHOST_NAMESPACE	sphost_ja
#	define SPHOST_GETAPI	SPHost_JA_GetAPI
#	define SPHOST_MODE		NICJK_GAMEMODE_JASP
#	define SPHOST_NAME		"Jedi Academy SinglePlayer"
#	define SPHOST_GAMEDLL	"jaspgame"
#endif

#include <stdio.h>
#include <stdarg.h>

namespace SPHOST_NAMESPACE {

static const nicjk_services_t *svc = nullptr;
static bool initialized = false;

static void HostPrintf( const char *fmt, ... ) {
	char text[2048];
	va_list ap;
	va_start( ap, fmt );
	vsnprintf( text, sizeof( text ), fmt, ap );
	va_end( ap );
	svc->Print( text );
}

// sphost_status: what the SP host has (stage 2: the SP layout it was compiled with)
static void Status_f( void ) {
	HostPrintf( "SP host: %s (stage 2 stub)\n", SPHOST_NAME );
	HostPrintf( "  SP layout: playerState_t %d bytes, entityState_t %d bytes, usercmd_t %d bytes, MAX_GENTITIES %d\n",
		(int)sizeof( playerState_t ), (int)sizeof( entityState_t ), (int)sizeof( usercmd_t ), MAX_GENTITIES );
	HostPrintf( "  game module: %s (loaded from stage 3 on)\n", SPHOST_GAMEDLL );
}

static int Init( void ) {
	if ( initialized ) {
		return 1;
	}
	initialized = true;
	svc->CmdAdd( "sphost_status", Status_f );
	HostPrintf( "^5SP host: %s started (stage 2 - campaigns are not playable yet)\n", SPHOST_NAME );
	Status_f();
	return 1;
}

static void Shutdown( void ) {
	if ( !initialized ) {
		return;
	}
	svc->CmdRemove( "sphost_status" );
	initialized = false;
}

static void Frame( int msec ) {
	(void)msec;
}

static int IsActive( void ) {
	return 0;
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
