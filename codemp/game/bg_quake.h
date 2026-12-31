/* GPL-2.0. Shared wire contract for private local campaign packs. */
#ifndef BG_QUAKE_H
#define BG_QUAKE_H
#include "../quake/q1.h"
#define CS_QUAKE_LOCAL 26
#define Q1_PRESENT 229
#define Q1_MEDIA 512
#define Q1_ANIMS 1024
#define Q1_SOUND_COUNT 1024

/* These slots have no JA meaning in Classic. They are read only for CS_QUAKE_LOCAL. */
#define Q1_PS_WEAPON 1
#define Q1_PS_FRAME 2
#define Q1_PS_ITEMS_LO 3
#define Q1_PS_AMMO 6
#define Q1_PS_ITEMS_HI 7
#define Q1_PS_KILLS 9
#define Q1_PS_TOTAL 10
#define Q1_PS_SECRETS 12
#define Q1_PS_TOTAL_SECRETS 13
#define Q1_PS_SECONDS 14
#define Q1_PS_FLAGS 15

typedef struct {
    char name[96];
    int kind, flags, frames, skins;
    float mins[3], maxs[3], unit;
} q1_media_t;
typedef struct {
    int model, skin, first, frame, count;
    float times[64];
} q1_animation_t;
typedef struct {
    char map[48], group[24], alias[48], hash[65], campaign[65];
    float scale;
    int logic, modelCount, soundCount, animCount;
    q1_media_t models[Q1_MEDIA];
    q1_animation_t anims[Q1_ANIMS];
    char sound[Q1_SOUND_COUNT][96];
} q1_bank_t;

int BG_Q1Name(const char *text, int length);
int BG_Q1File(const char *path, int maximum, void **out);
int BG_Q1Manifest(q1_bank_t *bank, const char *alias, int assets);
int BG_Q1Model(const q1_bank_t *bank,const char *name);
int BG_Q1Sound(const q1_bank_t *bank,const char *name);
int BG_Q1AFrame(const q1_bank_t *bank,int model,int frame,int skin,int time);

#ifdef _GAME
int GQ_Active(void);
int GQ_Classic(void);
void GQ_Init(const char *map);
void GQ_Shutdown(void);
void GQ_Frame(void);
void GQ_Begin(int slot);
void GQ_Disconnect(int slot);
int GQ_Command(int slot,const char *cmd);
void GQ_ClientConnect(int slot,int firstTime);
#else
int CGQ_Active(void);
int CGQ_Classic(void);
int CGQ_SourceMovement(void);
int CGQ_Campaign(void);
float CGQ_Party(float y);
void CGQ_Init(void);
void CGQ_Ack(void);
int CGQ_Command(const char *cmd);
int CGQ_Render(centity_t *cent);
void CGQ_Weapon(void);
void CGQ_Hud(void);
void CGQ_Music(void);
#endif
#endif

