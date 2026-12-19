// NicJK unified engine - engine-side game mode and SP host entry points (MP headers side).
// See docs/NICJK_UNIFIED_GAME_ARCHITECTURE.md.
#pragma once

void		Com_InitGameMode( void );			// after the command line, before FS_InitFilesystem
int			Com_GameMode( void );				// nicjkGameMode_t (sp_services.h): 0 mp, 1 jasp, 2 josp
const char *Com_GameModeTitle( void );
const char *Com_GameModeConfigName( void );		// nicjk.cfg / nicjk_jasp.cfg / nicjk_josp.cfg (nicjk_server.cfg on the dedicated server)
const char *Com_GameModeDefaultConfig( void );	// mpdefault.cfg in MP, default.cfg in the SP modes (also the game-data probe)
void		Com_StartSPHost( void );			// end of Com_Init (SP modes only)
void		Com_SPHostFrame( int msec );
void		Com_ShutdownSPHost( void );
