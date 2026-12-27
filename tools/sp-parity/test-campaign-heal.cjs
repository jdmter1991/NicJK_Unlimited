// Usage: node test-campaign-heal.cjs <NicJK root> <new .cpp path>
// Compile the extracted code with assertions enabled and run the binary.
'use strict';
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const text=fs.readFileSync(path.join(process.argv[2],'codemp/game/w_force.c'),'latin1').replace(/\r/g,'');
const block=(a,b)=>{const s=text.indexOf(a),e=text.indexOf(b,s);assert(s>=0&&e>s,a);return text.slice(s,e)};
const funcs=block('static int AcademyHealLimit(', 'void WP_AddToClientBitflags(');
const check=block('if ( forcePower == FP_HEAL && G_CampaignIsAcademy() )','if (self->client->ps.stats[STAT_RESTRICTIONS]');
const cost=block('// An Academy heal spends Force','self->client->ps.fd.forcePowerDebounce[forcePower] = 0;');
assert(check.includes('overrideAmt ? overrideAmt : 20')&&cost.includes('return;'));
assert.match(text,/case FP_HEAL:\s*if \( G_CampaignIsAcademy\(\) \)\s*\{\s*AcademyRunHeal\( self, cmd \);\s*break;/);
assert.match(text,/case FP_HEAL:\s*if \( G_CampaignIsAcademy\(\) && \(self->client->ps.fd.forcePowersActive & \(1 << FP_HEAL\)\) \)\s*\{\s*AcademyEndHeal\( self \);/);
const src=`
#ifdef NDEBUG
#error Enable assertions before building
#endif
#include <cassert>
#include <cstdio>
#include <cstring>
enum {FP_HEAL,STAT_MAX_HEALTH,CHAN_ITEM,CHAN_VOICE,WP_NONE,WP_SABER,
 BLOCKED_NONE,LS_READY,BOTH_FORCEHEAL_START,BOTH_FORCEHEAL_STOP,BOTH_FORCEHEAL_QUICK,
 MAX_INFO_STRING=128,TID_CHAN_VOICE,MAX_CLIENTS=32};
enum {FORCE_LEVEL_1=1,FORCE_LEVEL_2,FORCE_LEVEL_3};
enum {SETANIM_LEGS=1,SETANIM_TORSO=2,SETANIM_BOTH=3,SETANIM_FLAG_OVERRIDE=4,SETANIM_FLAG_HOLD=8};
enum {BUTTON_ATTACK=1,BUTTON_ALT_ATTACK=2,qfalse=0,qtrue=1};
struct usercmd_t{int buttons,rightmove,forwardmove,upmove;};
struct playerState_t{
 int stats[3],torsoAnim,legsAnim,torsoTimer,legsTimer,weaponTime,weapon,saberLockTime,saberMove,saberBlocked;
 struct {int forcePower,forcePowersActive,forcePowerLevel[1],forcePowerDebounce[1],forceHealAmount;}fd;
};
struct gclient_t{playerState_t ps;struct{usercmd_t cmd;}pers;};
struct gentity_t{struct{int number;}s;gclient_t *client;int health,painDebounceTime;bool NPC;};
using sharedEntity_t=gentity_t;
struct{int time;}level;struct{int integer;}g_npcspskill;
bool academy=true,locked=false,holstered=false,jk=false;
int startSound,completion,legacyCount;char requestedSex,soundName[128];
struct API{
 bool ICARUS_TaskIDPending(sharedEntity_t*,int){return locked;}
 void GetUserinfo(int,char* b,int){b[0]=requestedSex;b[1]=0;}
}mock,*trap=&mock;
char* Info_ValueForKey(char* b,const char*){return b;}
bool G_CampaignIsAcademy(){return academy;}
bool JK2SABER(){return jk;}
void ForceHeal_JK2(gentity_t*){legacyCount++;}
void G_SPForceAnim(gentity_t*,int,int){}
bool G_SPForceAnimOK(gentity_t*,bool,bool){return false;}
void BG_ForcePowerDrain(playerState_t*,int,int){legacyCount++;}
void G_SetAnim(gentity_t *self,usercmd_t*,int parts,int anim,int,int){
 if(parts&SETANIM_LEGS)self->client->ps.legsAnim=anim;
 if(parts&SETANIM_TORSO)self->client->ps.torsoAnim=anim;
}
void G_SPSaberOff(gentity_t*){holstered=true;}
int G_SoundIndex(const char*){return 1;}
void G_Sound(gentity_t*,int ch,int){if(ch==CHAN_VOICE)completion++;else startSound++;}
const char* va(const char* fmt,int i,int sex){snprintf(soundName,sizeof(soundName),fmt,i,sex);return soundName;}
int Q_irand(int a,int){return a;}
bool available(gentity_t* self,int forcePower,int overrideAmt){
${check}
 return true;
}
bool WP_ForcePowerUsable(gentity_t* e,int p){return !e->client->ps.fd.forcePowersActive&&available(e,p,0);}
void WP_ForcePowerStart(gentity_t* self,int forcePower,int){
 self->client->ps.fd.forcePowersActive=1;
${cost}
 legacyCount++;
}
void WP_ForcePowerStop(gentity_t*,int);
${funcs}
void WP_ForcePowerStop(gentity_t* e,int){
 AcademyEndHeal(e);e->client->ps.fd.forcePowersActive=0;e->client->ps.fd.forceHealAmount=0;
}
int main(){
 gclient_t c={};gentity_t e={};auto &ps=c.ps;auto &fd=ps.fd;usercmd_t cmd={};
 auto reset=[&](int rank,int skill,int hp=5){
  c={};e={};cmd={};e.client=&c;e.health=hp;e.s.number=4;ps.stats[STAT_MAX_HEALTH]=100;ps.weapon=WP_SABER;
  fd.forcePower=100;fd.forcePowerLevel[0]=rank;level.time=900;g_npcspskill.integer=skill;
  completion=startSound=legacyCount=0;locked=holstered=jk=false;academy=true;requestedSex='m';
 };
 auto tick=[&](int t){level.time=t;AcademyRunHeal(&e,&cmd);};
 for(int rank=1;rank<=3;rank++)for(int s=0;s<3;s++){
  reset(rank,s);ForceHeal(&e);
  assert(fd.forcePowersActive&&fd.forcePower==100&&startSound==1&&!legacyCount);
  assert(holstered==(rank==1));assert(rank!=1||ps.legsTimer==200*(3-s)*25+2000);
  assert(ps.legsAnim==(rank==1?BOTH_FORCEHEAL_START:0));
  int interval=rank==3?50:200;
  tick(900);assert(e.health==5+3-s&&fd.forcePower==96);
  tick(900+interval);assert(fd.forcePower==96);
  for(int n=1;n<25;n++)tick(900+n*(interval+1));
  assert(e.health==5+(3-s)*25&&fd.forcePower==0);
  tick(level.time+1);assert(!fd.forcePowersActive&&completion==1);
  assert(strstr(soundName,"heal1_m.mp3")&& (rank>1||ps.torsoAnim==BOTH_FORCEHEAL_STOP));
 }
 reset(2,0);fd.forcePower=19;ForceHeal(&e);assert(!fd.forcePowersActive);
 fd.forcePower=20;ForceHeal(&e);assert(fd.forcePowersActive);
 for(int i=0;i<6;i++)tick(900+i*250);
 assert(!fd.forcePowersActive&&e.health==20&&fd.forcePower==0&&completion==0);
 reset(2,0,99);requestedSex='f';ForceHeal(&e);tick(900);tick(901);
 assert(e.health==100&&completion==1&&strstr(soundName,"heal1_f.mp3"));
 reset(2,0,99);locked=true;ForceHeal(&e);tick(900);tick(901);assert(e.health==100&&!completion);
 reset(1,1);ForceHeal(&e);cmd.forwardmove=1;tick(900);
 assert(!fd.forcePowersActive&&fd.forcePower==100&&ps.legsAnim==BOTH_FORCEHEAL_STOP);
 reset(2,1);ForceHeal(&e);cmd.forwardmove=1;tick(900);assert(fd.forcePowersActive&&e.health==7);
 cmd.buttons=BUTTON_ALT_ATTACK;tick(901);assert(!fd.forcePowersActive);
 reset(2,1);ps.weaponTime=1;ForceHeal(&e);assert(!fd.forcePowersActive);
 ps.weapon=WP_NONE;ForceHeal(&e);assert(fd.forcePowersActive);
 e.painDebounceTime=950;tick(900);assert(!fd.forcePowersActive);
 reset(3,0);ps.saberLockTime=1100;ForceHeal(&e);assert(!fd.forcePowersActive);
 ps.saberLockTime=0;ForceHeal(&e);cmd.buttons=BUTTON_ATTACK;tick(900);assert(e.health==8&&fd.forcePowersActive);
 reset(3,0);e.NPC=true;e.s.number=MAX_CLIENTS;ForceHeal(&e);
 for(int i=0;i<26;i++)tick(900+i*100);
 assert(fd.forcePower==100&&!fd.forcePowersActive&&e.health==30&&!completion);
 reset(2,0);academy=false;ForceHeal(&e);
 assert(!fd.forcePowersActive&&legacyCount==1&&e.health==15);
 reset(2,0);jk=true;ForceHeal(&e);assert(legacyCount==1&&e.health==5);
}
`;
fs.writeFileSync(process.argv[3],src,{flag:'wx'});
