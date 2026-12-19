// NicJK unified engine - SP host internals. Included INSIDE the SP host namespace, after the SP headers.
#pragma once

extern const nicjk_services_t *svc;		// the NicJK engine (sp_host.cpp)

void SPHost_InitQCommon( void );			// sp_qcommon_ns.cpp
void SPHost_ShutdownQCommon( void );
void SPHost_SyncCvars( void );				// once per frame: NicJK cvar values -> the SP-layout mirrors
void SPHost_AddCommand( const char *name, xcommand_t function );
