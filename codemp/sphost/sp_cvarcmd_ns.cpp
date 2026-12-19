// NicJK unified engine: the original SP cvar and command code (code/qcommon/cvar.cpp, cmd.cpp) and MD4, compiled
// unchanged inside the SP host namespace. The SP cvar_t objects are the ones the SP game module reads; the bridge in
// sp_qcommon_ns.cpp keeps each of them registered in, and in step with, the NicJK cvar system. Renamed here (the
// wrappers with the original names live in sp_qcommon_ns.cpp):
//   Cvar_Get          -> takes the NicJK value of a new cvar, or registers it in NicJK
//   Cmd_AddCommand    -> also registers the command in the NicJK console (dispatched back to Cmd_ExecuteString)
//   Cmd_RemoveCommand -> also removes it there
//   Cbuf_*            -> the NicJK command buffer
#include "sphost/sp_ns_begin.h"

namespace SPHOST_NAMESPACE {
#include "server/server.h"

#define Cvar_Get			SPHost_CvarGetLocal
#define Cvar_Init			SPHost_CvarInitUnused
#define Cmd_AddCommand		SPHost_CmdAddLocal
#define Cmd_RemoveCommand	SPHost_CmdRemoveLocal
#define Cmd_Init			SPHost_CmdInitUnused
#define Cbuf_Init			SPHost_CbufInitUnused
#define Cbuf_AddText		SPHost_CbufAddTextUnused
#define Cbuf_InsertText		SPHost_CbufInsertTextUnused
#define Cbuf_ExecuteText	SPHost_CbufExecuteTextUnused
#define Cbuf_Execute		SPHost_CbufExecuteUnused
cvar_t *SPHost_CvarGetLocal( const char *var_name, const char *var_value, int flags );
void SPHost_CmdAddLocal( const char *cmd_name, xcommand_t function );
void SPHost_CmdRemoveLocal( const char *cmd_name );
void SPHost_CbufAddTextUnused( const char *text );
void SPHost_CbufInsertTextUnused( const char *text );
void SPHost_CbufExecuteTextUnused( int exec_when, const char *text );
void SPHost_CbufExecuteUnused( void );
#include "qcommon/cvar.cpp"
#include "qcommon/cmd.cpp"
#undef Cvar_Get
#undef Cvar_Init
#undef Cmd_AddCommand
#undef Cmd_RemoveCommand
#undef Cmd_Init
#undef Cbuf_Init
#undef Cbuf_AddText
#undef Cbuf_InsertText
#undef Cbuf_ExecuteText
#undef Cbuf_Execute

#include "qcommon/md4.cpp"
} // namespace SPHOST_NAMESPACE
