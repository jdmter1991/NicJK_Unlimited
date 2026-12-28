/* GPL-2.0. Opaque checkpoint envelope. Only the game module supplies paths. */
#ifndef NICJK_Q1_STORE_H
#define NICJK_Q1_STORE_H
#include "q1.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct {
    int id, companion, fixed, order, leader, target;
    float mark[3];
    char label[32];
    q1_carry_t carry;
} q1_member_t;
typedef struct {
    q1_config_t game;
    char alias[48], campaign[65];
    int sequence, nextMember, transition, practice;
    q1_member_t members[Q1_SEATS];
} q1_party_t;
/* Relative durations, stable ability indices and counts only. Controller
 * numbers, target pointers and projectile entity IDs are deliberately absent. */
typedef struct {
    int member,force,style,holster,selected,regen,weapon,owned,weaponTime,block;
    int rank[32],duration[32],cooldown[32],ammo[32];
} q1_loadout_t;
typedef struct { q1_loadout_t seat[Q1_SEATS]; } q1_equipment_t;
const char *Q1_StorageError(void);
int Q1_SaveParty(const char *home,const char *slot,const q1_party_t *party,const q1_equipment_t *gear);
int Q1_ReadParty(const char *home,const char *slot,int mode,q1_party_t *party,int restore,q1_equipment_t *gear);
int Q1_SaveSlot(const char *home, const char *slot, const q1_party_t *party);
int Q1_ReadSlot(const char *home, const char *slot, int mode, q1_party_t *party, int restore);
#ifdef __cplusplus
}
#endif
#endif

