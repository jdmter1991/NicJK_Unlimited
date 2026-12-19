// NicJK unified engine: the original SP server, collision and savegame code (code/server, code/qcommon cm_*,
// ojk_saved_game), compiled unchanged inside the SP host namespace. What they call outside themselves is
// provided by sp_qcommon_ns.cpp on top of nicjk_services_t.
#include "sphost/sp_ns_begin.h"

namespace SPHOST_NAMESPACE {
#include "server/exe_headers.cpp"
#include "server/sv_ccmds.cpp"
#include "server/sv_client.cpp"
// NicJK's shared/sys has no SP loader; the host provides it (sp_qcommon_ns.cpp)
void *Sys_LoadSPGameDll( const char *name, GetGameAPIProc **GetGameAPI );
#include "server/sv_game.cpp"
#include "server/sv_init.cpp"
#include "server/sv_main.cpp"
#include "server/sv_savegame.cpp"
#include "server/sv_snapshot.cpp"
#include "server/sv_world.cpp"
#include "qcommon/cm_load.cpp"
#include "qcommon/cm_patch.cpp"
#include "qcommon/cm_polylib.cpp"
#include "qcommon/cm_test.cpp"
#include "qcommon/cm_trace.cpp"
#include "qcommon/ojk_saved_game.cpp"
} // namespace SPHOST_NAMESPACE
