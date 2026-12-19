// NicJK unified engine: original SP qcommon code that depends on the SP layout (message delta encoding of the SP
// playerState / entityState / usercmd, the loopback net channel, q_shared helpers, StringEd and JO's strip strings),
// compiled unchanged inside the SP host namespace.
#include "sphost/sp_ns_begin.h"

namespace SPHOST_NAMESPACE {
#include "qcommon/q_shared.cpp"
#include "qcommon/msg.cpp"
#include "qcommon/net_chan.cpp"
#include "qcommon/stringed_ingame.cpp"
#include "qcommon/stringed_interface.cpp"
// strip.cpp (JO strings) is its own translation unit: sp_strip_ns.cpp
} // namespace SPHOST_NAMESPACE
