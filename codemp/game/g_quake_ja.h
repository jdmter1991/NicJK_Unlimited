/* GPL-2.0. Server hooks for native players in an imported session. */
#ifndef G_QUAKE_JA_H
#define G_QUAKE_JA_H
int GQ_Jedi(void);
int GQ_Hybrid(void);
int GQ_Ally(int a,int b);
int GQ_Freeze(int slot);
int GQ_NativeSpawn(int slot);
int GQ_Campaign(void);
void GQ_SpawnPose(int slot,vec3_t origin,vec3_t angles);
void GQ_Equip(int slot);
void GQ_PreMove(int slot);
int GQ_Damage(int target,int attacker,int damage,int mod,const vec3_t direction);
void GQ_Force(int slot,int power);
int GQ_Lightning(int slot,int target,const vec3_t direction,int reduced);
int GQ_GripBegin(int slot,int target);
int GQ_GripTick(int slot);
#endif
