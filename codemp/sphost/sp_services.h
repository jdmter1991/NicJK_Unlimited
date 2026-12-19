/*
===========================================================================
NicJK unified engine - the interface between the NicJK engine and the SP host layer.
Copyright (C) 2026, NicJK contributors. GPLv2 (see LICENSE.txt).

This header is the ONLY thing the NicJK engine (codemp/, MP-layout headers) and the SP host
(codemp/sphost/, SP-layout headers from code/ or code/ + JK2_MODE) have in common. It uses plain C
types only, so neither side's q_shared.h is needed here and the ~560 engine function names both
engines define can never meet. See docs/NICJK_UNIFIED_GAME_ARCHITECTURE.md.

Rules:
 - only append to the structs; bump the version when a field changes meaning
 - no MP or SP structure passes through here; handles are ints, strings are UTF-8 / ASCII
===========================================================================
*/
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#define NICJK_SERVICES_VERSION	3
#define NICJK_SPHOST_API_VERSION	1

typedef enum {
	NICJK_GAMEMODE_MP = 0,		// JA multiplayer (the NicJK MP game, cgame and UI modules)
	NICJK_GAMEMODE_JASP = 1,	// Jedi Academy SinglePlayer (jaspgame + the JA SP host)
	NICJK_GAMEMODE_JOSP = 2,	// Jedi Outcast SinglePlayer (jospgame + the JO SP host)
	NICJK_GAMEMODE_COUNT
} nicjkGameMode_t;

// what the engine offers the SP host
typedef struct nicjk_services_s {
	int		version;			// NICJK_SERVICES_VERSION
	int		gameMode;			// nicjkGameMode_t

	// console and errors
	void	(*Print)( const char *text );
	void	(*DPrint)( const char *text );			// shown with developer 1 only
	void	(*Error)( int fatal, const char *text );	// fatal 0 = drop to the menu, 1 = quit; does not return

	// time
	int		(*Milliseconds)( void );

	// cvars by name (the SP host keeps its own SP-layout cvar_t mirrors, see sp_cvar)
	void	(*CvarRegister)( const char *name, const char *defaultValue, unsigned int nicjkFlags );
	void	(*CvarSet)( const char *name, const char *value );	// forced: the SP host owns the rules (ROM, INIT, LATCH, cheats)
	void	(*CvarGetString)( const char *name, char *buffer, int bufferSize );
	int		(*CvarGetInteger)( const char *name );
	float	(*CvarGetFloat)( const char *name );
	int		(*CvarModificationCount)( const char *name );

	// commands
	void	(*CmdAdd)( const char *name, void (*function)( void ) );	// replaces a NicJK command of the same name (map, load, save, ...)
	void	(*CmdRemove)( const char *name );
	int		(*CmdArgc)( void );
	void	(*CmdArgv)( int index, char *buffer, int bufferSize );
	void	(*CmdArgs)( char *buffer, int bufferSize );
	void	(*CbufAddText)( const char *text );
	void	(*CbufExecuteNow)( const char *text );

	// filesystem (paths are game paths; the mode's search path and save root are already set)
	int		(*FSReadFile)( const char *path, void **buffer );	// returns the length, -1 if missing; buffer may be NULL
	void	(*FSFreeFile)( void *buffer );
	int		(*FSOpenRead)( const char *path, int *handle );	// returns the length, -1 if missing
	int		(*FSOpenWrite)( const char *path );				// returns a handle, 0 on failure
	int		(*FSRead)( void *buffer, int length, int handle );
	int		(*FSWrite)( const void *buffer, int length, int handle );
	void	(*FSClose)( int handle );
	int		(*FSGetFileList)( const char *path, const char *extension, char *listBuffer, int bufferSize );
	int		(*FSFileExists)( const char *path );
	void	(*FSDelete)( const char *path );				// files under the save root only

	// memory (the SP host maps its memory tags onto these)
	void *	(*Malloc)( int size, int clear );
	void	(*Free)( void *pointer );

	// modules (v2): a library next to nicjk.exe; returns a handle (NULL on failure) and the address of one symbol
	void *	(*LoadModule)( const char *fileName, const char *symbol, void **symbolAddress );
	void	(*UnloadModule)( void *handle );

	// filesystem (v3)
	int		(*FSOpenAppend)( const char *path );			// returns a handle, 0 on failure
	void	(*FSRename)( const char *from, const char *to );	// files under the save root only

	// later stages append: collision, sound, input / key catchers, window and video mode, renderer SP interface
} nicjk_services_t;

// what an SP host offers the engine
typedef struct nicjk_sphost_s {
	int		version;			// NICJK_SPHOST_API_VERSION
	int		gameMode;			// the mode this host was compiled for
	const char *name;			// "Jedi Academy SinglePlayer" / "Jedi Outcast SinglePlayer"

	int		(*Init)( void );			// after the engine's filesystem and config; returns 0 on failure
	void	(*Shutdown)( void );
	void	(*Frame)( int msec );		// once per engine frame while this mode is active
	int		(*IsActive)( void );		// a game is running (map loaded)
} nicjk_sphost_t;

// each host library exports exactly one function (unique names: both can be linked into nicjk.exe)
const nicjk_sphost_t *SPHost_JA_GetAPI( const nicjk_services_t *services );
const nicjk_sphost_t *SPHost_JO_GetAPI( const nicjk_services_t *services );

#ifdef __cplusplus
}
#endif
