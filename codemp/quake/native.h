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
int Q1_Pose(int seat,const q1_pose_t *pose);
int Q1_Impact(int seat,int ref);
int Q1_Strike(int seat,int ref,int mode,int amount,const float *direction);
float Q1_Gravity(void);
#ifdef __cplusplus
}
#endif
#endif
