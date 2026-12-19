/*
===========================================================================
NicJK unified engine - the engine side of the SP host layer: the game mode and nicjk_services_t.
Copyright (C) 2026, NicJK contributors. GPLv2 (see LICENSE.txt).

This file is compiled with the MP (codemp) headers. It never includes SP headers; the SP host
libraries are reached only through sp_services.h. See docs/NICJK_UNIFIED_GAME_ARCHITECTURE.md.
===========================================================================
*/

#include "qcommon/qcommon.h"
#include "sphost/sp_engine.h"
#include "sphost/sp_services.h"
#include "sys/sys_loadlib.h"

static nicjkGameMode_t gameMode = NICJK_GAMEMODE_MP;
static cvar_t *com_gameMode = NULL;
static const nicjk_sphost_t *spHost = NULL;
static nicjk_services_t services;

static const struct {
	const char *name;		// com_gameMode value
	const char *title;
	const char *folder;		// fs_game: this mode's configs and saves
	const char *config;		// its config file
} gameModes[NICJK_GAMEMODE_COUNT] = {
	{ "mp",		"Jedi Academy Multiplayer",		NULL,			Q3CONFIG_CFG },
	{ "jasp",	"Jedi Academy SinglePlayer",	"nicjk_jasp",	"nicjk_jasp.cfg" },
	{ "josp",	"Jedi Outcast SinglePlayer",	"nicjk_josp",	"nicjk_josp.cfg" },
};

/*
==================
Com_InitGameMode

Right after the command line is parsed, before the filesystem starts: the mode decides the fs_game
folder, the config file and, for JO, the base path. It can only be set on the command line
(+set com_gameMode jasp), so a running engine never changes mode under its game data.
==================
*/
void Com_InitGameMode( void ) {
	com_gameMode = Cvar_Get( "com_gameMode", "mp", CVAR_INIT | CVAR_PROTECTED,
		"Game to run: mp (Jedi Academy Multiplayer), jasp (Jedi Academy SinglePlayer), josp (Jedi Outcast SinglePlayer). Command line only." );

	gameMode = NICJK_GAMEMODE_MP;
#ifndef DEDICATED
	for ( int i = 0; i < NICJK_GAMEMODE_COUNT; i++ ) {
		if ( !Q_stricmp( com_gameMode->string, gameModes[i].name ) || ( Q_isanumber( com_gameMode->string ) && atoi( com_gameMode->string ) == i ) ) {
			gameMode = (nicjkGameMode_t)i;
		}
	}
#endif
	// the dedicated server is multiplayer only
	if ( gameMode == NICJK_GAMEMODE_MP ) {
		return;
	}

	// isolation: each SP mode keeps its configs and saves in its own folder, whatever fs_game the command line had
	const char *folder = gameModes[gameMode].folder;
	cvar_t *fsGame = Cvar_Get( "fs_game", "", CVAR_INIT | CVAR_SYSTEMINFO, NULL );
	if ( fsGame->string[0] && Q_stricmp( fsGame->string, folder ) ) {
		Com_Printf( "com_gameMode %s: fs_game \"%s\" replaced by \"%s\"\n", gameModes[gameMode].name, fsGame->string, folder );
	}
	Cvar_Set2( "fs_game", folder, 0, qtrue );
	// the NicJK client forces its MP mod folder on top (fs_forcegame nicjk): in the SP modes the mode's own folder
	// takes that place, so nothing of the MP mod (game modules, japro assets, configs) is loaded or written
	Cvar_Get( "fs_forcegame", folder, CVAR_INIT, NULL );
	Cvar_Set2( "fs_forcegame", folder, 0, qtrue );

	// JO data lives in its own install: com_joBasePath points at its GameData folder (the one with base/)
	if ( gameMode == NICJK_GAMEMODE_JOSP ) {
		cvar_t *joBase = Cvar_Get( "com_joBasePath", "", CVAR_INIT | CVAR_ARCHIVE_ND,
			"Jedi Outcast GameData folder (with base/assets0.pk3) for com_gameMode josp. Command line only." );
		if ( joBase->string[0] ) {
			Cvar_Get( "fs_basepath", joBase->string, CVAR_INIT | CVAR_PROTECTED, NULL );
			Cvar_Set2( "fs_basepath", joBase->string, 0, qtrue );
		} else {
			Com_Printf( S_COLOR_YELLOW "com_gameMode josp: com_joBasePath is not set - the Jedi Outcast data will not be found\n" );
		}
	}
}

int Com_GameMode( void ) {
	return gameMode;
}

const char *Com_GameModeTitle( void ) {
	return gameModes[gameMode].title;
}

const char *Com_GameModeConfigName( void ) {
	return gameModes[gameMode].config;
}

// the default config executed before the user config, and the file that proves the game data was found:
// mpdefault.cfg in MP, the original SP default.cfg in JA SP and JO SP
const char *Com_GameModeDefaultConfig( void ) {
	return gameMode == NICJK_GAMEMODE_MP ? "mpdefault.cfg" : "default.cfg";
}

/*
==================
the services
==================
*/

static void Svc_Print( const char *text ) { Com_Printf( "%s", text ); }
static void Svc_DPrint( const char *text ) { Com_DPrintf( "%s", text ); }
static void Svc_Error( int fatal, const char *text ) { Com_Error( fatal ? ERR_FATAL : ERR_DROP, "%s", text ); }
static int Svc_Milliseconds( void ) { return Sys_Milliseconds(); }

static void Svc_CvarRegister( const char *name, const char *defaultValue, unsigned int flags ) { Cvar_Get( name, defaultValue, flags, NULL ); }
static void Svc_CvarSet( const char *name, const char *value ) { Cvar_Set2( name, value, 0, qtrue ); }
static void Svc_CvarGetString( const char *name, char *buffer, int size ) { Cvar_VariableStringBuffer( name, buffer, size ); }
static int Svc_CvarGetInteger( const char *name ) { return Cvar_VariableIntegerValue( name ); }
static float Svc_CvarGetFloat( const char *name ) { return Cvar_VariableValue( name ); }
static int Svc_CvarModificationCount( const char *name ) { return Cvar_ModificationCount( name ); }

static void Svc_CmdAdd( const char *name, void (*function)( void ) ) {
	Cmd_RemoveCommand( name );		// the SP command replaces the MP one in the SP modes (map, devmap, load, save, ...)
	Cmd_AddCommand( name, function, NULL );
}
static void Svc_CmdRemove( const char *name ) { Cmd_RemoveCommand( name ); }
static int Svc_CmdArgc( void ) { return Cmd_Argc(); }
static void Svc_CmdArgv( int index, char *buffer, int size ) { Cmd_ArgvBuffer( index, buffer, size ); }
static void Svc_CmdArgs( char *buffer, int size ) { Cmd_ArgsBuffer( buffer, size ); }
static void Svc_CbufAddText( const char *text ) { Cbuf_AddText( text ); }
static void Svc_CbufExecuteNow( const char *text ) { Cbuf_ExecuteText( EXEC_NOW, text ); }

static int Svc_FSReadFile( const char *path, void **buffer ) { return (int)FS_ReadFile( path, buffer ); }
static void Svc_FSFreeFile( void *buffer ) { FS_FreeFile( buffer ); }
static int Svc_FSOpenRead( const char *path, int *handle ) {
	fileHandle_t f = 0;
	const long length = FS_FOpenFileRead( path, &f, qtrue );
	*handle = f;
	return f ? (int)length : -1;
}
static int Svc_FSOpenWrite( const char *path ) { return FS_FOpenFileWrite( path, qtrue ); }
static int Svc_FSRead( void *buffer, int length, int handle ) { return FS_Read( buffer, length, handle ); }
static int Svc_FSWrite( const void *buffer, int length, int handle ) { return FS_Write( buffer, length, handle ); }
static void Svc_FSClose( int handle ) { FS_FCloseFile( handle ); }
static int Svc_FSGetFileList( const char *path, const char *ext, char *list, int size ) { return FS_GetFileList( path, ext, list, size ); }
static int Svc_FSFileExists( const char *path ) { return FS_ReadFile( path, NULL ) > 0 ? 1 : 0; }
static void Svc_FSDelete( const char *path ) { FS_HomeRemove( path ); }
fileHandle_t FS_FOpenFileAppend( const char *filename );	// files.cpp (no header declaration)
static int Svc_FSOpenAppend( const char *path ) { return FS_FOpenFileAppend( path ); }
static void Svc_FSRename( const char *from, const char *to ) { FS_Rename( from, to ); }

static void *Svc_LoadModule( const char *fileName, const char *symbol, void **symbolAddress ) {
	void *handle = Sys_LoadDll( fileName, qfalse );	// next to nicjk.exe (then the working directory)
	*symbolAddress = handle ? (void *)Sys_LoadFunction( handle, symbol ) : NULL;
	if ( handle && !*symbolAddress ) {
		Com_Printf( S_COLOR_YELLOW "%s has no %s\n", fileName, symbol );
		Sys_UnloadDll( handle );
		handle = NULL;
	}
	return handle;
}
static void Svc_UnloadModule( void *handle ) { Sys_UnloadDll( handle ); }

static void *Svc_Malloc( int size, int clear ) { return Z_Malloc( size, TAG_GENERAL, clear ? qtrue : qfalse ); }
static void Svc_Free( void *pointer ) { Z_Free( pointer ); }

static void Com_FillServices( void ) {
	memset( &services, 0, sizeof( services ) );
	services.version = NICJK_SERVICES_VERSION;
	services.gameMode = gameMode;
	services.Print = Svc_Print;
	services.DPrint = Svc_DPrint;
	services.Error = Svc_Error;
	services.Milliseconds = Svc_Milliseconds;
	services.CvarRegister = Svc_CvarRegister;
	services.CvarSet = Svc_CvarSet;
	services.CvarGetString = Svc_CvarGetString;
	services.CvarGetInteger = Svc_CvarGetInteger;
	services.CvarGetFloat = Svc_CvarGetFloat;
	services.CvarModificationCount = Svc_CvarModificationCount;
	services.CmdAdd = Svc_CmdAdd;
	services.CmdRemove = Svc_CmdRemove;
	services.CmdArgc = Svc_CmdArgc;
	services.CmdArgv = Svc_CmdArgv;
	services.CmdArgs = Svc_CmdArgs;
	services.CbufAddText = Svc_CbufAddText;
	services.CbufExecuteNow = Svc_CbufExecuteNow;
	services.FSReadFile = Svc_FSReadFile;
	services.FSFreeFile = Svc_FSFreeFile;
	services.FSOpenRead = Svc_FSOpenRead;
	services.FSOpenWrite = Svc_FSOpenWrite;
	services.FSRead = Svc_FSRead;
	services.FSWrite = Svc_FSWrite;
	services.FSClose = Svc_FSClose;
	services.FSGetFileList = Svc_FSGetFileList;
	services.FSFileExists = Svc_FSFileExists;
	services.FSDelete = Svc_FSDelete;
	services.LoadModule = Svc_LoadModule;
	services.UnloadModule = Svc_UnloadModule;
	services.FSOpenAppend = Svc_FSOpenAppend;
	services.FSRename = Svc_FSRename;
	services.Malloc = Svc_Malloc;
	services.Free = Svc_Free;
}

/*
==================
Com_StartSPHost

At the end of Com_Init in the SP modes: hand the SP host its services and start it.
==================
*/
void Com_StartSPHost( void ) {
	if ( gameMode == NICJK_GAMEMODE_MP ) {
		return;
	}
	Com_FillServices();
	spHost = NULL;
#ifdef NICJK_SPHOST_JA
	if ( gameMode == NICJK_GAMEMODE_JASP ) spHost = SPHost_JA_GetAPI( &services );
#endif
#ifdef NICJK_SPHOST_JO
	if ( gameMode == NICJK_GAMEMODE_JOSP ) spHost = SPHost_JO_GetAPI( &services );
#endif
	if ( !spHost ) {
		Com_Error( ERR_FATAL, "This NicJK build has no %s host (build with -DBuildJASPGame=ON / -DBuildJOSPGame=ON)",
			Com_GameModeTitle() );
	}
	if ( spHost->version != NICJK_SPHOST_API_VERSION || !spHost->Init() ) {
		spHost = NULL;
		Com_Error( ERR_FATAL, "The %s host failed to start", Com_GameModeTitle() );
	}
}

void Com_SPHostFrame( int msec ) {
	if ( spHost ) {
		spHost->Frame( msec );
	}
}

void Com_ShutdownSPHost( void ) {
	if ( spHost ) {
		spHost->Shutdown();
		spHost = NULL;
	}
}
