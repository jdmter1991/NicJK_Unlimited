/* GPL-2.0. In-process Quake server interface. No pointers retained from the caller.
 * Seat s = VM entity s + 1. Engine client numbers are deliberately absent. */
#ifndef NICJK_QUAKE_H
#define NICJK_QUAKE_H
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
enum { Q1_SOLO, Q1_COOP, Q1_DM, Q1_TDM };
enum { Q1_CLASSIC, Q1_JA, Q1_HYBRID };
enum { Q1_LOG, Q1_PRINT, Q1_CENTER, Q1_SOUND, Q1_AMBIENT, Q1_LIGHT,
       Q1_PARTICLE, Q1_INTERMISSION, Q1_FINALE, Q1_TRACK, Q1_CHANGE, Q1_EXIT, Q1_DAMAGE };
enum { Q1_SEATS=32, Q1_MODELS=4096, Q1_TICKS=72, Q1_VERSION=1 };
typedef struct {
    int mode, rules, skill, capacity, flags, friendlyFire, blocking, confirmExit;
    unsigned seed;
    char map[48], profile[40], manifest[65];
} q1_config_t;
typedef struct { const void *bytes; size_t length; } q1_blob_t;
typedef struct { const char *name; q1_blob_t bsp; } q1_brush_t;
typedef struct {
    float angles[3], forward, side, up;
    int attack, jump, impulse;
} q1_usercmd_t;
typedef struct {
    int kind, seat, entity, channel, value;
    float origin[3], direction[3], volume, attenuation;
    char text[512];
} q1_event_t;
typedef struct {
    int id, ref, source, model, frame, skin, effects, flags, solid, move, owner;
    float origin[3], angles[3], mins[3], maxs[3], velocity[3], health, damageable, nextthink;
    const char *classname, *name, *target, *targetname, *destination;
} q1_entity_t;
typedef struct {
    int active, bot, dead, weapon, weaponModel, weaponFrame, items, water, fixangle;
    float angles[3], view[3], punch[3], health, armor, ammo[4], currentAmmo, frags;
} q1_player_t;
typedef struct {
    int entities, inhibited, missing, flags, kills, monsters, secrets, totalSecrets, track;
    int skill, keys, exitSeat, pending, intermission;
    float time;
    char destination[48];
} q1_state_t;
typedef struct { float parms[16]; int valid; } q1_carry_t;
typedef struct { float fraction, end[3], normal[3]; int hit, allsolid, startsolid, contents; } q1_trace_t;

const char *Q1_Error(void);
int Q1_Load(const q1_config_t *config, q1_blob_t program, q1_blob_t bsp, q1_blob_t ent);
int Q1_LoadProfile(const q1_config_t *config, q1_blob_t program, q1_blob_t bsp, q1_blob_t ent,
                   const q1_brush_t *brushes, int count);
void Q1_Unload(void);
int Q1_Join(int seat, const char *name, int bot, const q1_carry_t *carry);
int Q1_Leave(int seat);
int Q1_Control(int seat, const char *name, int bot);
int Q1_Carry(int seat, q1_carry_t *carry);
int Q1_Input(int seat, const q1_usercmd_t *cmd);
int Q1_Step(void);
int Q1_Confirm(int action);
int Q1_State(q1_state_t *out);
int Q1_Player(int seat, q1_player_t *out);
/* Seconds before the campaign's own drowning deadline, if defined. */
int Q1_AirRemaining(int seat, float *seconds);
/* Reading player state is side-effect free. Acknowledge a forced view only
 * after its server controller has picked up the change. */
int Q1_AckView(int seat);
int Q1_Entity(int id, q1_entity_t *out);
/* Seconds until the next local pusher callback, also while moving.
 * Check velocity separately when the callback must be a departure. */
float Q1_MoverWait(int id);
int Q1_Event(q1_event_t *out);
int Q1_Trace(const float *start, const float *end, const float *mins, const float *maxs,
             int ignoreId, int worldOnly, q1_trace_t *result);
const char *Q1_Model(int index);
const char *Q1_Light(int index);
size_t Q1_Save(void *data, size_t maxBytes);
int Q1_Restore(q1_blob_t data);
#ifdef __cplusplus
}
#endif
#endif

