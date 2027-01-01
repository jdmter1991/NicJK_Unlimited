/* GPL-2.0. Directions are significant. All coordinates in source units. */
#ifndef NICJK_Q1_NAV_H
#define NICJK_Q1_NAV_H
#include "q1.h"
#ifdef __cplusplus
extern "C" {
#endif
enum {Q1_WALK=0,Q1_STEP=1,Q1_JUMP=2,Q1_DROP=4,Q1_SWIM=8,Q1_DOOR=16,Q1_PLATFORM=32,
      Q1_TELEPORT=64,Q1_HAZARD=128,Q1_PUSH=256,Q1_DIVE=512,Q1_LADDER=1024,Q1_FORCEJUMP=2048};
/* Runtime only. Permit a checked descent through an already open floor
 * when following a living party member onto the lower level. */
enum {Q1_FOLLOW_DROP=4096,Q1_FOLLOW_CAR=8192};
/* Transient input state, never serialized into a navigation link. */
enum {Q1_JUMP_READY=16384};
typedef struct { float origin[3]; int first,count,flags; } q1_node_t;
typedef struct { int to,flags,source; float cost; } q1_link_t;
typedef struct { unsigned magic,version,collision,cell,nodes,edges; } q1_nav_header_t;
typedef struct {
    int nodes,edges,searches,expanded,failed;
    float peakMs;
} q1_nav_stats_t;
typedef struct {
    int id,link,source,status;
    float point[3],distance;
} q1_goal_t;
/* Only used from the MapForge build tool, before host connections exist. */
int Q1_BuildGrid(q1_blob_t bsp,int cell,const char *output);
unsigned Q1_CollisionID(void);
void Q1_NavClear(void);
void Q1_NavRelease(int seat);
int Q1_NavLoad(q1_blob_t nav);
int Q1_NavStats(q1_nav_stats_t *stats);
int Q1_NavRoute(int seat,const float *destination,int flags,int previous,q1_goal_t *goal);
/* Pick a supported, unobstructed formation spot in the leader's room. */
int Q1_NavEscort(int seat,int leader,int seats,float yaw,float *destination);
/* Keep boarding and steering active even inside the formation radius. */
int Q1_NavOnTrain(int seat,int leader);
int Q1_NavAtLift(int seat,int leader);
int Q1_NavLiftNudge(int seat,float *velocity);
int Q1_NavYieldLift(int seat,q1_usercmd_t *out);
// 1: occupied upper deck, 2: occupied lower car with a live button.
int Q1_NavLiftHelp(int seat,int leader);
// 1: let the upper timer expire, 2: allow a short boarding window below.
int Q1_NavLiftQueued(int car,int occupant,float now,int lowTrigger,int bot);
int Q1_NavCrossingSill(int seat,int leader);
/* Only from inside a damaging liquid. Never unlocks a hazard link. */
int Q1_NavEscape(int seat,q1_usercmd_t *out,q1_goal_t *goal);
/* Find a breathing spot and reserve its checked course for Q1_NavMove. */
int Q1_NavAir(int seat,float *destination);
int Q1_NavMove(int seat,const float *destination,int flags,int previous,int aiming,
               q1_usercmd_t *out,q1_goal_t *goal);
#ifdef __cplusplus
}
#endif
#endif
