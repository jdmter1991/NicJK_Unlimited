/* GPL-2.0. All state belongs to one game module on its server simulation thread.
 * This translation unit intentionally does not include JA or platform headers. */
#include "q1.h"
#include "nav.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <limits>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

namespace q1 {
using byte = unsigned char;
using vec3_t = float[3];
using qboolean = int;
using std::string;
using std::vector;
using std::abs;
using std::min;
using std::max;
#include "physics/pr_comp.h"
#include "physics/progdefs.q1"
#include "physics/constants.h"

constexpr int MAX_ED = 8192, WORDS = 512;
static_assert(sizeof(float) == 4 && sizeof(int) == 4 && sizeof(dstatement_t)==8 &&
              sizeof(dfunction_t)==36 && sizeof(entvars_t) < WORDS * 4, "unexpected VM ABI");
constexpr int PITCH=0, YAW=1, ROLL=2;
#ifndef M_PI
constexpr double M_PI=3.14159265358979323846;
#endif
constexpr float deg = float(M_PI / 180.);
constexpr int CVAR_ARCHIVE=0, CVAR_NONE=0, CVAR_NOTIFY=0, CVAR_SERVERINFO=0;
struct cvar_t {
    float value;
    cvar_t(const char *,const char *v,int) : value(float(std::atof(v))) {}
};
constexpr float ON_EPSILON=.1f, DIST_EPSILON=.03125f;
vec3_t vec3_origin;
struct usercmd_t { float forwardmove, sidemove, upmove; };
struct client_t {
    int active, bot;
    usercmd_t cmd;
    q1_usercmd_t input;
    float parms[16];
};
struct link_t { link_t *prev, *next; };
struct mplane_t { vec3_t normal; float dist; int type; };
struct mclipnode_t { int planenum, children[2]; };
struct hull_t {
    mclipnode_t *clipnodes;
    mplane_t *planes;
    int firstclipnode, lastclipnode;
    vec3_t clip_mins, clip_maxs;
};
constexpr int mod_brush=1;
struct qmodel_t { int type; vec3_t mins, maxs; hull_t hulls[3]; };
struct edict_t {
    link_t area;
    int free, serial, source, oldframe, sendinterval;
    float oldthinktime, freetime;
    union { entvars_t v; int w[WORDS]; float f[WORDS]; };
};
struct trace_t {
    int allsolid, startsolid, inopen, inwater;
    float fraction;
    vec3_t endpos;
    mplane_t plane;
    edict_t *ent;
};
union eval_t { int _int; float _float; };
struct {
    edict_t *edicts;
    qmodel_t *worldmodel;
    int num_edicts;
    double time;
} sv;
struct { int maxclients; client_t clients[Q1_SEATS]; } svs;
edict_t pool[MAX_ED];
client_t *host_client;
float host_frametime;
q1_config_t cfg;
// Engine movement is attached to a live controller, never to a stored slot.
static bool nativeController[Q1_SEATS];
q1_state_t stats;
static char errorText[512];
static bool loaded, spawning;
static unsigned rng;
static uint32_t programId, mapId, collisionId;
extern "C" unsigned Q1_CollisionID() { return collisionId; }
static uint32_t checksum(const void *p,size_t n);
static int budget, depth, vmFields, vmGlobals;
static int sharedKeys;
static int activeFunction;
static std::deque<q1_event_t> events;
static vector<mplane_t> planes;
static vector<mclipnode_t> nodes, clips;
static vector<qmodel_t> models;
static vector<string> modelNames;
struct ExternalBrush {
    vector<mplane_t> planes;
    vector<mclipnode_t> nodes,clips;
    vector<qmodel_t> models;
};
static std::map<string,ExternalBrush> externalBrushes;
static std::array<string, 64> lights;
static std::map<string,int> fields, functions, globals;
static std::map<string,float> options;
static vector<dfunction_t> fn;
static vector<dstatement_t> code;
static vector<ddef_t> fieldDefs;
static vector<char> strings;
// Spawning and name changes may intern more strings while a frame's
// presentation records still point to short strings in this container.
static std::deque<string> engineStrings;
static std::map<string,int> ids;
static int rawGlobals[65536+3];
static globalvars_t *const pr_global_struct = reinterpret_cast<globalvars_t *>(rawGlobals);
static globalvars_t &g = *pr_global_struct;
#define G_FLOAT(x) (reinterpret_cast<float *>(rawGlobals)[(x)])
#define EDICT_FROM_AREA(l) (reinterpret_cast<edict_t *>(l))
#define NEXT_EDICT(e) ((e)+1)
#define IS_NAN(x) (!std::isfinite(x))

template<size_t N> void copy(char (&dst)[N], const char *s) {
    std::snprintf(dst,N,"%s",s?s:"");
}
[[noreturn]] void fail(const char *fmt,...) {
    char text[512];
    va_list ap; va_start(ap,fmt); vsnprintf(text,sizeof(text),fmt,ap); va_end(ap);
    throw std::runtime_error(text);
}
#define Host_Error fail
#define Sys_Error fail
static int bounded(float v, int lo, int hi) {
    if (!std::isfinite(v) || double(v)<lo || double(v)>hi) fail("out of range number %.3g",v);
    return int(v);
}
static unsigned simRand() {
    rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
    return rng & 32767;
}
static float anglemod(float a) { return a - 360.f*std::floor(a/360.f); }
static int Q_rint(float v) { return int(std::round(v)); }
static float DotProduct(const float *a,const float *b) {
    return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];
}
static double DoublePrecisionDotProduct(const float *a,const float *b) {
    return double(a[0])*b[0]+double(a[1])*b[1]+double(a[2])*b[2];
}
static void CrossProduct(const float *a,const float *b,float *c) {
    vec3_t t={a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};
    std::memcpy(c,t,sizeof(t));
}
static void VectorClear(float *a) { a[0]=a[1]=a[2]=0; }
static void VectorCopy(const float *a,float *b) { std::memmove(b,a,sizeof(vec3_t)); }
static void VectorAdd(const float *a,const float *b,float *c) { for(int i=0;i<3;i++) c[i]=a[i]+b[i]; }
static void VectorSubtract(const float *a,const float *b,float *c) { for(int i=0;i<3;i++) c[i]=a[i]-b[i]; }
static void VectorScale(const float *a,float k,float *c) { for(int i=0;i<3;i++) c[i]=a[i]*k; }
static void VectorMA(const float *a,float k,const float *b,float *c) { for(int i=0;i<3;i++) c[i]=a[i]+b[i]*k; }
static bool VectorCompare(const float *a,const float *b) { return a[0]==b[0]&&a[1]==b[1]&&a[2]==b[2]; }
static float VectorLength(const float *a) { return std::sqrt(DotProduct(a,a)); }
static float VectorNormalize(float *a) { float n=VectorLength(a); if(n) VectorScale(a,1/n,a); return n; }
static void AngleVectors(const float *a,float *f,float *r,float *u) {
    const float sp=sin(a[0]*deg), cp=cos(a[0]*deg), sy=sin(a[1]*deg), cy=cos(a[1]*deg),
        sr=sin(a[2]*deg), cr=cos(a[2]*deg);
    if(f) { f[0]=cp*cy; f[1]=cp*sy; f[2]=-sp; }
    if(r) { r[0]=-sr*sp*cy+cr*sy; r[1]=-sr*sp*sy-cr*cy; r[2]=-sr*cp; }
    if(u) { u[0]=cr*sp*cy+sr*sy; u[1]=cr*sp*sy-sr*cy; u[2]=cr*cp; }
}
static float V_CalcRoll(const float *a,const float *v) {
    vec3_t r; AngleVectors(a,nullptr,r,nullptr);
    return std::clamp(DotProduct(v,r)*.01f,-2.f,2.f);
}
static void ClearLink(link_t *l) { l->next=l->prev=l; }
static void RemoveLink(link_t *l) { l->next->prev=l->prev; l->prev->next=l->next; }
static void InsertLinkBefore(link_t *l,link_t *p) {
    l->next=p; l->prev=p->prev; p->prev->next=l; p->prev=l;
}
alignas(16) static byte scratch[4*1024*1024];
static int used;
static int Hunk_LowMark() { return used; }
static void Hunk_FreeToLowMark(int n) { used=n; }
static void *Hunk_Alloc(size_t n) {
    n=(n+15)&~size_t(15);
    if(n>sizeof(scratch)-used) fail("recursive collision callbacks");
    void *p=scratch+used; used+=int(n); return p;
}
static const char *PR_GetString(int s) {
    if(s>=0 && size_t(s)<strings.size()) return &strings[s];
    if(s<0 && size_t(~s)<engineStrings.size()) return engineStrings[~s].c_str();
    fail("invalid string %d",s);
}
static int intern(const string &s) {
    if(s.empty()) return 0;
    auto it=ids.find(s); if(it!=ids.end()) return it->second;
    if(engineStrings.size()>=65536 || s.size()>8192) fail("too many or oversized VM strings");
    int n=~int(engineStrings.size()); engineStrings.push_back(s); ids[s]=n; return n;
}
static int lookup(const std::map<string,int> &table,const string &key,int def=-1) {
    auto it=table.find(key); return it==table.end()?def:it->second;
}
static eval_t *GetEdictFieldValue(edict_t *e,const char *s) {
    int ofs=lookup(fields,s);
    return ofs<0?nullptr:reinterpret_cast<eval_t *>(&e->w[ofs]);
}
static int idOf(const edict_t *e) { return e?int(e-pool):0; }
static int EDICT_TO_PROG(const edict_t *e) { return e?e->serial*MAX_ED+idOf(e):0; }
static edict_t *PROG_TO_EDICT(int ref) {
    int id=ref&(MAX_ED-1);
    // A vanished player must not alias a new controller. Null is the QC world.
    return (id<sv.num_edicts && pool[id].serial==ref/MAX_ED && ref>=0)?pool+id:pool;
}
static qmodel_t *brushFor(int id) {
    if(id<=0 || size_t(id)>=modelNames.size()) return nullptr;
    if(size_t(id)<=models.size()) return &models[id-1];
    auto b=externalBrushes.find(modelNames[id]);
    return b==externalBrushes.end()?nullptr:&b->second.models[0];
}
static qmodel_t *checkedModel(float n) {
    int id=bounded(n,1,Q1_MODELS-1);
    auto *m=brushFor(id);
    if(!m) fail("unavailable collision model %g (%s)",n,Q1_Model(id));
    return m;
}
static bool client(const edict_t *e) { return e && e>pool && e<=pool+svs.maxclients; }
static int seatOf(const edict_t *e) { return client(e)?idOf(e)-1:-1; }
static bool skipCollision(edict_t *a,edict_t *b) {
    return cfg.mode==Q1_COOP && !cfg.blocking && client(a) && client(b);
}
static bool skipTouch(edict_t *,edict_t *);
static void PR_ExecuteProgram(int);
static q1_event_t &event(int kind,int seat=-1,const char *text="") {
    if(events.size()>=2048) fail("VM event budget");
    events.emplace_back();
    auto &ev=events.back(); ev.kind=kind; ev.seat=seat; copy(ev.text,text); return ev;
}
static void Con_Printf(const char *fmt,...) {
    char buf[512]; va_list v; va_start(v,fmt); vsnprintf(buf,sizeof(buf),fmt,v); va_end(v);
    event(Q1_LOG,-1,buf);
}
static void Con_DPrintf(const char *,...) {}
static void SV_StartSound(edict_t *e,int channel,const char *sample,int volume,float atten) {
    auto &s=event(Q1_SOUND,-1,sample);
    s.entity=EDICT_TO_PROG(e); s.channel=channel; s.volume=volume/255.f; s.attenuation=atten;
    for(int i=0;i<3;i++) s.origin[i]=e->v.origin[i]+(e->v.mins[i]+e->v.maxs[i])*.5f;
}
trace_t SV_Move(vec3_t,vec3_t,vec3_t,vec3_t,int,edict_t *);
#include "physics/world.inc"
#include "physics/sv_move.inc"
#include "physics/sv_phys.inc"
#include "physics/sv_user.inc"

#include "loader.inc"
#include "program.inc"
#include "session.inc"
#include "native.inc"
#include "snapshot.inc"
#ifdef Q1_BUILD_GRID
#include "grid.inc"
#endif
} // namespace q1

