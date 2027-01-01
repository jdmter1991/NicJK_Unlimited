/* GPL-2.0. Server-only boundary with NicJK movement and combat. */
#ifndef NICJK_Q1_NATIVE_H
#define NICJK_Q1_NATIVE_H
#ifdef __cplusplus
extern "C" {
#endif
/* Every ref below is a generation-checked VM reference. 0 is the world. */
enum { Q1_STRIKE, Q1_FORCE_PUSH, Q1_PULL, Q1_GRIP, Q1_REFLECT, Q1_USE };
typedef struct {
    float origin[3],velocity[3],angles[3],eye;
    int ground,heal;
} q1_pose_t;
/* Accept native healing even on the first frame before pose sync. */
void Q1_ApplyHeal(int seat,int amount);
int Q1_Pose(int seat,const q1_pose_t *pose);
int Q1_Impact(int seat,int ref);
int Q1_Strike(int seat,int ref,int mode,int amount,const float *direction);
float Q1_Gravity(void);
/* Server-local hook for a live native controller. Returns absorbed points.
 * Called only for a monster hitting a living campaign player. The handler
 * must not re-enter the VM. Never serialized or exposed to the program. */
typedef int (*q1_protect_t)(int seat,int damage);
void Q1_SetProtect(q1_protect_t filter);

/* Standard JA Protect ranks. Pay for at most the available portion of a
 * hit. Uncovered points still reach QuakeC for armor, pain and death. */
static inline int Q1_ProtectHit(int rank,int boon,int *energy,int damage) {
    int scale,limit,part,covered;
    if(rank<1 || rank>3 || !energy || *energy<=0 || damage<=0)return 0;
    scale=(1<<(rank-1))*(boon?2:1);
    limit=100<<(rank-1);
    part=damage<limit?damage:limit;
    if(*energy<(part+scale-1)/scale)part=*energy*scale;
    covered=part*(rank+1)/5;
    if(covered)*energy-=(part+scale-1)/scale;
    return covered;
}
#ifdef __cplusplus
}
#endif
#endif
