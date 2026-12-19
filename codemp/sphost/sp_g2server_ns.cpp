// NicJK unified engine: the server-side Ghoul2 of the SP host - the original SP Ghoul2 and model-loading code
// (code/rd-vanilla G2_*, tr_ghoul2, tr_model, tr_skin), compiled unchanged inside the SP host namespace. As in NicJK MP,
// the server has its own Ghoul2 next to the renderer's: the game module's bolts, bones, animations and collision run
// here without drawing anything. Shaders and images are not loaded (sp_refserver_ns.cpp answers those calls).
#include "sphost/sp_ns_begin.h"
#if defined( _WIN32 )
#	include <windows.h>
#	include <GL/gl.h>
#elif defined( MACOS_X )
#	include <OpenGL/gl.h>
#else
#	include <GL/gl.h>
#endif

namespace SPHOST_NAMESPACE {
#include "rd-vanilla/G2_API.cpp"
#include "rd-vanilla/G2_bolts.cpp"
#include "rd-vanilla/G2_bones.cpp"
#include "rd-vanilla/G2_misc.cpp"
#include "rd-vanilla/G2_surfaces.cpp"
#include "rd-vanilla/tr_ghoul2.cpp"
#include "rd-vanilla/tr_model.cpp"
#include "rd-vanilla/tr_skin.cpp"
} // namespace SPHOST_NAMESPACE
// matcomp (MC_*) has C linkage and is the same code in both engines: the NicJK one is used.
// tr_subs.cpp (the renderer's Com_Printf / R_Malloc wrappers) is replaced by sp_refserver_ns.cpp.
