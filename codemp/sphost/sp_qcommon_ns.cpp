/*
===========================================================================
NicJK unified engine - the SP engine functions that the original SP server, collision, savegame, message, cvar and
command code call, implemented on nicjk_services_t. Compiled inside the SP host namespace.
Copyright (C) 2026, NicJK contributors. GPLv2 (see LICENSE.txt).

  console / errors / time        -> services
  files                          -> services (the mode's search path and save root are set by the engine)
  memory (SP tags)               -> services Malloc/Free, with a tag header so Z_TagFree works
  cvars                          -> the original SP cvar.cpp, bridged both ways to NicJK cvars (SPHost_SyncCvars)
  commands                       -> the original SP cmd.cpp, each command also registered in the NicJK console
  client / cgame / cinematics    -> stubs until stage 6; renderer and Ghoul2 -> stubs until stage 5
===========================================================================
*/

#include "sphost/sp_ns_begin.h"
#include "sphost/sp_services.h"

namespace SPHOST_NAMESPACE {
#include "server/server.h"
#include "client/client.h"
#include "client/vmachine.h"
#include "sphost/sp_host_local.h"

cvar_t *SPHost_CvarGetLocal( const char *var_name, const char *var_value, int flags );	// sp_cvarcmd_ns.cpp
void SPHost_CmdAddLocal( const char *cmd_name, xcommand_t function );
void SPHost_CmdRemoveLocal( const char *cmd_name );
extern cvar_t *cvar_vars;			// cvar.cpp: the SP cvar list

/*
==============================================================================
globals the SP code shares (in the SP engine they live in common.cpp, cl_main.cpp, ...)
==============================================================================
*/
cvar_t		*com_speeds;
cvar_t		*com_sv_running;
cvar_t		*com_cl_running;
cvar_t		*com_version;
cvar_t		*com_buildScript;
cvar_t		*cl_paused;
cvar_t		*cl_newClock;
cvar_t		*cl_shownet;
int			time_game;
int			timeInPVSCheck;
int			com_frameTime;
qboolean	com_errorEntered;

/*
==============================================================================
console, errors, time
==============================================================================
*/
void QDECL Com_Printf( const char *fmt, ... ) {
	char text[MAXPRINTMSG];
	va_list ap;
	va_start( ap, fmt );
	Q_vsnprintf( text, sizeof( text ), fmt, ap );
	va_end( ap );
	svc->Print( text );
}

void QDECL Com_DPrintf( const char *fmt, ... ) {
	char text[MAXPRINTMSG];
	va_list ap;
	va_start( ap, fmt );
	Q_vsnprintf( text, sizeof( text ), fmt, ap );
	va_end( ap );
	svc->DPrint( text );
}

void NORETURN QDECL Com_Error( int code, const char *fmt, ... ) {
	char text[MAXPRINTMSG];
	va_list ap;
	va_start( ap, fmt );
	Q_vsnprintf( text, sizeof( text ), fmt, ap );
	va_end( ap );
	if ( !com_errorEntered ) {
		com_errorEntered = qtrue;
		// what the SP engine's Com_Error does for its own server before the engine unwinds
		if ( code != ERR_FATAL ) {
			SV_Shutdown( va( "Server crashed: %s\n", text ) );
		}
		com_errorEntered = qfalse;
	}
	svc->Error( code == ERR_FATAL ? 1 : 0, text );
	for ( ;; ) {}	// svc->Error does not return
}

int Sys_Milliseconds( bool baseTime ) { (void)baseTime; return svc->Milliseconds(); }
int Sys_Milliseconds2( void ) { return svc->Milliseconds(); }
int Com_Milliseconds( void ) { return svc->Milliseconds(); }
qboolean Sys_LowPhysicalMemory( void ) { return qfalse; }

void Com_WriteCam( const char *text ) { (void)text; }	// the ICARUS camera dump (developer only)
void Com_FlushCamFile( void ) {}

void Info_Print( const char *s ) {
	char key[BIG_INFO_KEY], value[BIG_INFO_VALUE];
	if ( *s == '\\' ) s++;
	while ( *s ) {
		char *o = key;
		while ( *s && *s != '\\' ) *o++ = *s++;
		*o = 0;
		if ( !*s ) { Com_Printf( "%-20s MISSING VALUE\n", key ); return; }
		o = value; s++;
		while ( *s && *s != '\\' ) *o++ = *s++;
		*o = 0;
		if ( *s ) s++;
		Com_Printf( "%-20s %s\n", key, value );
	}
}

// from the SP engine's common.cpp, unchanged
const char *Com_StringContains(const char *str1, const char *str2, int casesensitive) {
	int len, i, j;

	len = strlen(str1) - strlen(str2);
	for (i = 0; i <= len; i++, str1++) {
		for (j = 0; str2[j]; j++) {
			if (casesensitive) {
				if (str1[j] != str2[j]) {
					break;
				}
			}
			else {
				if (toupper(str1[j]) != toupper(str2[j])) {
					break;
				}
			}
		}
		if (!str2[j]) {
			return str1;
		}
	}
	return NULL;
}

int Com_Filter(const char *filter, const char *name, int casesensitive) {
	char buf[MAX_TOKEN_CHARS];
	const char *ptr;
	int i, found;

	while(*filter) {
		if (*filter == '*') {
			filter++;
			for (i = 0; *filter; i++) {
				if (*filter == '*' || *filter == '?') break;
				buf[i] = *filter;
				filter++;
			}
			buf[i] = '\0';
			if (strlen(buf)) {
				ptr = Com_StringContains(name, buf, casesensitive);
				if (!ptr) return qfalse;
				name = ptr + strlen(buf);
			}
		}
		else if (*filter == '?') {
			filter++;
			name++;
		}
		else if (*filter == '[' && *(filter+1) == '[') {
			filter++;
		}
		else if (*filter == '[') {
			filter++;
			found = qfalse;
			while(*filter && !found) {
				if (*filter == ']' && *(filter+1) != ']') break;
				if (*(filter+1) == '-' && *(filter+2) && (*(filter+2) != ']' || *(filter+3) == ']')) {
					if (casesensitive) {
						if (*name >= *filter && *name <= *(filter+2)) found = qtrue;
					}
					else {
						if (toupper(*name) >= toupper(*filter) &&
							toupper(*name) <= toupper(*(filter+2))) found = qtrue;
					}
					filter += 3;
				}
				else {
					if (casesensitive) {
						if (*filter == *name) found = qtrue;
					}
					else {
						if (toupper(*filter) == toupper(*name)) found = qtrue;
					}
					filter++;
				}
			}
			if (!found) return qfalse;
			while(*filter) {
				if (*filter == ']' && *(filter+1) != ']') break;
				filter++;
			}
			filter++;
			name++;
		}
		else {
			if (casesensitive) {
				if (*filter != *name) return qfalse;
			}
			else {
				if (toupper(*filter) != toupper(*name)) return qfalse;
			}
			filter++;
			name++;
		}
	}
	return qtrue;
}

void Field_CompleteCommand( char *cmd, qboolean doCommands, qboolean doCvars ) { (void)cmd; (void)doCommands; (void)doCvars; }

void Field_CompleteFilename( const char *dir, const char *ext, qboolean stripExt, qboolean allowNonPureFilesOnDisk ) {
	(void)dir; (void)ext; (void)stripExt; (void)allowNonPureFilesOnDisk;	// completion is the NicJK console's own
}

/*
==============================================================================
memory: SP tags on the NicJK zone
==============================================================================
*/
#define SPHOST_ZONE_MAGIC	0x53505A4Bu	// "SPZK"
typedef struct spZoneHeader_s {
	unsigned int			magic;
	int						tag;
	int						size;
	int						pad0;
	struct spZoneHeader_s	*prev, *next;
} spZoneHeader_t;	// 32 bytes on 64-bit, so the block after it stays 16-byte aligned
static spZoneHeader_t *zoneTags[256];

void *Z_Malloc( int iSize, memtag_t eTag, qboolean bZeroit, int iAlign ) {
	(void)iAlign;
	spZoneHeader_t *h = (spZoneHeader_t *)svc->Malloc( iSize + (int)sizeof( spZoneHeader_t ), bZeroit ? 1 : 0 );
	h->magic = SPHOST_ZONE_MAGIC;
	h->tag = (int)eTag & 0xFF;
	h->size = iSize;
	h->prev = nullptr;
	h->next = zoneTags[h->tag];
	if ( h->next ) h->next->prev = h;
	zoneTags[h->tag] = h;
	return h + 1;
}

static spZoneHeader_t *Z_Header( const void *p ) {
	if ( !p ) return nullptr;
	spZoneHeader_t *h = (spZoneHeader_t *)p - 1;
	return h->magic == SPHOST_ZONE_MAGIC ? h : nullptr;
}

int Z_Free( void *pvAddress ) {
	spZoneHeader_t *h = Z_Header( pvAddress );
	if ( !h ) {
		return 0;
	}
	const int size = h->size;
	if ( h->prev ) h->prev->next = h->next; else zoneTags[h->tag] = h->next;
	if ( h->next ) h->next->prev = h->prev;
	h->magic = 0;
	svc->Free( h );
	return size;
}

void Z_TagFree( memtag_t eTag ) {
	const int tag = (int)eTag & 0xFF;
	while ( zoneTags[tag] ) {
		Z_Free( zoneTags[tag] + 1 );
	}
}

qboolean Z_IsFromZone( const void *pvAddress, memtag_t eTag ) {
	spZoneHeader_t *h = Z_Header( pvAddress );
	return ( h && h->tag == ( (int)eTag & 0xFF ) ) ? qtrue : qfalse;
}

int Z_MemSize( memtag_t eTag ) {
	int total = 0;
	for ( spZoneHeader_t *h = zoneTags[(int)eTag & 0xFF]; h; h = h->next ) total += h->size;
	return total;
}

void Z_MorphMallocTag( void *pvAddress, memtag_t eDesiredTag ) {
	spZoneHeader_t *h = Z_Header( pvAddress );
	if ( !h ) return;
	if ( h->prev ) h->prev->next = h->next; else zoneTags[h->tag] = h->next;
	if ( h->next ) h->next->prev = h->prev;
	h->tag = (int)eDesiredTag & 0xFF;
	h->prev = nullptr;
	h->next = zoneTags[h->tag];
	if ( h->next ) h->next->prev = h;
	zoneTags[h->tag] = h;
}

int Z_Validate( void ) { return 0; }
void Hunk_Clear( void ) {}
void Hunk_SetMark( void ) {}

void *S_Malloc( int iSize ) { return Z_Malloc( iSize, TAG_SMALL, qfalse, 4 ); }

char *CopyString( const char *in ) {
	char *out = (char *)Z_Malloc( (int)strlen( in ) + 1, TAG_SMALL, qfalse, 4 );
	strcpy( out, in );
	return out;
}

/*
==============================================================================
files
==============================================================================
*/
long FS_ReadFile( const char *qpath, void **buffer ) { return svc->FSReadFile( qpath, buffer ); }
void FS_FreeFile( void *buffer ) { svc->FSFreeFile( buffer ); }
long FS_FOpenFileRead( const char *filename, fileHandle_t *file, qboolean uniqueFILE ) {
	(void)uniqueFILE;
	int handle = 0;
	const int length = svc->FSOpenRead( filename, &handle );
	if ( file ) *file = handle;
	return length;
}
fileHandle_t FS_FOpenFileWrite( const char *filename, qboolean safe ) { (void)safe; return svc->FSOpenWrite( filename ); }
int FS_FOpenFileByMode( const char *qpath, fileHandle_t *f, fsMode_t mode ) {
	switch ( mode ) {
	case FS_READ: return (int)FS_FOpenFileRead( qpath, f, qtrue );
	case FS_WRITE: *f = svc->FSOpenWrite( qpath ); return *f ? 0 : -1;
	case FS_APPEND:
	case FS_APPEND_SYNC: *f = svc->FSOpenAppend( qpath ); return *f ? 0 : -1;
	default: break;
	}
	Com_Error( ERR_FATAL, "FS_FOpenFileByMode: bad mode" );
}
int FS_Read( void *buffer, int len, fileHandle_t f ) { return svc->FSRead( buffer, len, f ); }
int FS_Write( const void *buffer, int len, fileHandle_t f ) { return svc->FSWrite( buffer, len, f ); }
void FS_FCloseFile( fileHandle_t f ) { svc->FSClose( f ); }
int FS_GetFileList( const char *path, const char *extension, char *listbuf, int bufsize ) {
	return svc->FSGetFileList( path, extension, listbuf, bufsize );
}

char **FS_ListFiles( const char *directory, const char *extension, int *numfiles ) {
	static const int listSize = 256 * 1024;
	char *list = (char *)Z_Malloc( listSize, TAG_FILESYS, qfalse, 4 );
	const int count = svc->FSGetFileList( directory, extension, list, listSize );
	char **out = (char **)Z_Malloc( ( count + 1 ) * (int)sizeof( char * ), TAG_FILESYS, qtrue, 4 );
	char *p = list;
	for ( int i = 0; i < count; i++ ) {
		out[i] = CopyString( p );
		p += strlen( p ) + 1;
	}
	out[count] = nullptr;
	Z_Free( list );
	if ( numfiles ) *numfiles = count;
	return out;
}

void FS_FreeFileList( char **list ) {
	if ( !list ) return;
	for ( int i = 0; list[i]; i++ ) Z_Free( list[i] );
	Z_Free( list );
}

const char *FS_GetCurrentGameDir( bool emptybase ) {
	static char dir[MAX_QPATH];
	svc->CvarGetString( "fs_game", dir, sizeof( dir ) );
	if ( !dir[0] && !emptybase ) Q_strncpyz( dir, BASEGAME, sizeof( dir ) );
	return dir;
}

qboolean FS_MoveUserGenFile( const char *filename_src, const char *filename_dst ) {
	svc->FSRename( filename_src, filename_dst );
	return svc->FSFileExists( filename_dst ) ? qtrue : qfalse;
}

void FS_DeleteUserGenFile( const char *filename ) { svc->FSDelete( filename ); }

/*
==============================================================================
cvars: the original SP cvar.cpp owns the SP-layout cvar_t objects the game module reads; each one is also a NicJK
cvar, so the NicJK console, configs (nicjk_jasp.cfg / nicjk_josp.cfg) and the command line work on it.
==============================================================================
*/
static const int SPHOST_SHARED_CVAR_FLAGS = CVAR_ARCHIVE | CVAR_CHEAT;	// the same bits in both engines
typedef struct { cvar_t *var; int spCount; int nicjkCount; } cvarBridge_t;
static cvarBridge_t bridges[4096];
static int numBridges = 0;

static cvarBridge_t *Bridge_Find( const cvar_t *var ) {
	for ( int i = 0; i < numBridges; i++ ) {
		if ( bridges[i].var == var ) return &bridges[i];
	}
	return nullptr;
}

static void Bridge_Add( cvar_t *var ) {
	if ( Bridge_Find( var ) || numBridges >= (int)ARRAY_LEN( bridges ) ) return;
	cvarBridge_t *b = &bridges[numBridges++];
	b->var = var;
	if ( svc->CvarModificationCount( var->name ) < 0 ) {
		// new to NicJK: register it there with the SP default
		svc->CvarRegister( var->name, var->resetString ? var->resetString : var->string, (unsigned int)( var->flags & SPHOST_SHARED_CVAR_FLAGS ) );
		if ( var->resetString && strcmp( var->resetString, var->string ) ) {
			svc->CvarSet( var->name, var->string );
		}
	} else {
		// NicJK already has it (config, command line): that value wins, also for INIT and ROM cvars
		char value[MAX_CVAR_VALUE_STRING];
		svc->CvarGetString( var->name, value, sizeof( value ) );
		if ( strcmp( value, var->string ) ) {
			Cvar_Set2( var->name, value, qtrue );
		}
	}
	b->spCount = var->modificationCount;
	b->nicjkCount = svc->CvarModificationCount( var->name );
}

cvar_t *Cvar_Get( const char *var_name, const char *var_value, int flags ) {
	cvar_t *var = SPHost_CvarGetLocal( var_name, var_value, flags );
	if ( var ) Bridge_Add( var );
	return var;
}

// once per frame: new SP cvars get bridged, SP changes go to NicJK, NicJK changes (console, configs) come to SP
void SPHost_SyncCvars( void ) {
	for ( cvar_t *var = cvar_vars; var; var = var->next ) {
		cvarBridge_t *b = Bridge_Find( var );
		if ( !b ) { Bridge_Add( var ); continue; }
		const int nicjkCount = svc->CvarModificationCount( var->name );
		if ( var->modificationCount != b->spCount ) {
			svc->CvarSet( var->name, var->string );
		} else if ( nicjkCount != b->nicjkCount ) {
			char value[MAX_CVAR_VALUE_STRING];
			svc->CvarGetString( var->name, value, sizeof( value ) );
			if ( strcmp( value, var->latchedString ? var->latchedString : var->string ) ) {
				// a user change, with the SP rules: ROM / INIT refused, LATCH latched, cheats checked
				Cvar_Set2( var->name, value, qfalse );
				if ( strcmp( value, var->latchedString ? var->latchedString : var->string ) ) {
					svc->CvarSet( var->name, var->string );	// refused: NicJK shows the SP value again
				}
			}
		}
		b->spCount = var->modificationCount;
		b->nicjkCount = svc->CvarModificationCount( var->name );
	}
}

/*
==============================================================================
commands: the original SP cmd.cpp keeps the SP command list; the NicJK console gets each name, and its dispatcher
runs the line through the SP Cmd_ExecuteString (with its cvar / game-command fallbacks)
==============================================================================
*/
static void Cmd_NicJKDispatch( void ) {
	char line[MAX_STRING_CHARS], arg[MAX_STRING_CHARS];
	line[0] = 0;
	const int argc = svc->CmdArgc();
	for ( int i = 0; i < argc; i++ ) {
		svc->CmdArgv( i, arg, sizeof( arg ) );
		if ( i ) Q_strcat( line, sizeof( line ), " \"" );
		Q_strcat( line, sizeof( line ), arg );
		if ( i ) Q_strcat( line, sizeof( line ), "\"" );
	}
	SPHost_SyncCvars();		// a command sees the console's latest cvar values
	Cmd_ExecuteString( line );
	SPHost_SyncCvars();
}

void Cmd_AddCommand( const char *cmd_name, xcommand_t function ) {
	SPHost_CmdAddLocal( cmd_name, function );
	svc->CmdAdd( cmd_name, Cmd_NicJKDispatch );
}

void Cmd_RemoveCommand( const char *cmd_name ) {
	SPHost_CmdRemoveLocal( cmd_name );
	svc->CmdRemove( cmd_name );
}

void SPHost_AddCommand( const char *name, xcommand_t function ) {
	Cmd_AddCommand( name, function );
}

void Cbuf_AddText( const char *text ) { svc->CbufAddText( text ); }
void Cbuf_InsertText( const char *text ) { svc->CbufExecuteNow( text ); }
void Cbuf_ExecuteText( int exec_when, const char *text ) {
	if ( exec_when == EXEC_NOW ) svc->CbufExecuteNow( text ); else svc->CbufAddText( text );
}
void Cbuf_Execute( void ) {}

/*
==============================================================================
the SP game module, next to nicjk.exe: jaspgame<arch> / jospgame<arch>
==============================================================================
*/
void *Sys_LoadSPGameDll( const char *name, GetGameAPIProc **GetGameAPI ) {
	char fileName[MAX_OSPATH];
	Com_sprintf( fileName, sizeof( fileName ), "%s" ARCH_STRING DLL_EXT, name );
	void *symbol = nullptr;
	void *handle = svc->LoadModule( fileName, "GetGameAPI", &symbol );
	*GetGameAPI = (GetGameAPIProc *)symbol;
	return handle;
}

void Sys_UnloadDll( void *handle ) {
	if ( handle ) {
		svc->UnloadModule( handle );
	}
}

/*
==============================================================================
client side: stage 6 (the SP cgame runs inside the game module; snapshots, input, cinematics)
==============================================================================
*/
vm_t cgvm;
intptr_t QDECL VM_Call( int callnum, ... ) { (void)callnum; return 0; }
qboolean CL_InitCGameVM( void *gameLibrary ) { (void)gameLibrary; return qfalse; }
void CL_ShutdownCGame( void ) {}
void CL_MapLoading( void ) {}
qboolean CL_IsRunningInGameCinematic( void ) { return qfalse; }
void SCR_StopCinematic( qboolean bAllowRefusal ) { (void)bAllowRefusal; }
qboolean CL_GameCommand( void ) { return qfalse; }
qboolean UI_GameCommand( void ) { return qfalse; }
void CL_ForwardCommandToServer( void ) {
	// stage 6: unknown commands go to the SP server as client commands (give, noclip, ...)
	Com_Printf( "Unknown command \"%s\"\n", Cmd_Argv( 0 ) );
}
// savegame screenshots: stage 5 / 8
byte *SCR_GetScreenshot( qboolean *qValid ) { if ( qValid ) *qValid = qfalse; return nullptr; }
void SCR_SetScreenshot( const byte *pbData, int w, int h ) { (void)pbData; (void)w; (void)h; }
void SCR_PrecacheScreenshot( void ) {}
void SCR_UnprecacheScreenshot( void ) {}
byte *SCR_TempRawImage_ReadFromFile( const char *psLocalFilename, int *piWidth, int *piHeight, byte *pbReSampleBuffer, qboolean qbVertFlip ) {
	(void)psLocalFilename; (void)pbReSampleBuffer; (void)qbVertFlip; *piWidth = *piHeight = 0; return nullptr;
}
void SCR_TempRawImage_CleanUp( void ) {}

/*
==============================================================================
sound: stage 6
==============================================================================
*/
int s_entityWavVol[MAX_GENTITIES];
void Music_SetLevelName( const char *psLevelName ) { (void)psLevelName; }

/*
==============================================================================
renderer and Ghoul2: stage 5 (the renderer's SP interface). Until then the SP refexport is empty.
==============================================================================
*/
refexport_t re;

/*
==============================================================================
startup / shutdown
==============================================================================
*/
void SPHost_InitQCommon( void ) {
	com_speeds = Cvar_Get( "com_speeds", "0", 0 );
	com_sv_running = Cvar_Get( "sv_running", "0", CVAR_ROM );
	com_cl_running = Cvar_Get( "cl_running", "0", CVAR_ROM );	// the SP client side starts in stage 6
	com_version = Cvar_Get( "version", "NicJK SP host", CVAR_ROM );
	com_buildScript = Cvar_Get( "com_buildScript", "0", 0 );
	cl_paused = Cvar_Get( "cl_paused", "0", CVAR_ROM );
	cl_newClock = Cvar_Get( "cl_newClock", "1", 0 );
	cl_shownet = Cvar_Get( "cl_shownet", "0", CVAR_TEMP );
}

void SPHost_ShutdownQCommon( void ) {
	for ( int tag = 0; tag < 256; tag++ ) {
		Z_TagFree( (memtag_t)tag );
	}
	numBridges = 0;
}

} // namespace SPHOST_NAMESPACE
