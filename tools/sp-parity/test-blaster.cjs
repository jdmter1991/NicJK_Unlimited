// Generate a small host fixture from the real NicJK and OpenJK SP rifle functions.
// The stubs capture missile parameters and deterministic angle offsets before physics.
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict')
const [nic,sp,out]=process.argv.slice(2)
function read(p){return fs.readFileSync(p,'latin1').replace(/\r\n/g,'\n')}
function get(s,signature){
 const start=s.indexOf(signature)
 assert(start>=0,signature)
 const end=s.indexOf('\n}',start)
 assert(end>start)
 return s.slice(start,end+2)
}
const source=read(nic),ref=read(path.join(sp,'wp_blaster_rifle.cpp')),defines=read(path.join(sp,'weapons.h'))
const values=['BLASTER_MAIN_SPREAD','BLASTER_ALT_SPREAD','BLASTER_NPC_SPREAD','BLASTER_VELOCITY','BLASTER_NPC_VEL_CUT','BLASTER_NPC_HARD_VEL_CUT','BLASTER_DAMAGE','BLASTER_NPC_DAMAGE_EASY','BLASTER_NPC_DAMAGE_NORMAL','BLASTER_NPC_DAMAGE_HARD','ATST_MAIN_VEL'].map(name=>{
 const match=defines.match(new RegExp('^#define\\s+'+name+'\\s+(\\S+)','m'))
 assert(match,name)
 return '#define '+name+' '+match[1]
}).join('\n')
const bow=read(path.join(sp,'wp_bowcaster.cpp'))
const bowValues=['BOWCASTER_VELOCITY','BOWCASTER_NPC_DAMAGE_EASY','BOWCASTER_NPC_DAMAGE_NORMAL','BOWCASTER_NPC_DAMAGE_HARD','BOWCASTER_SIZE','BOWCASTER_ALT_SPREAD','BOWCASTER_VEL_RANGE','BOWCASTER_CHARGE_UNIT'].map(name=>{
 const match=defines.match(new RegExp('^#define\\s+'+name+'\\s+(\\S+)','m'))
 assert(match,name)
 return '#define '+name+' '+match[1]
}).join('\n')
const c=String.raw`#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
typedef float vec3_t[3];
typedef int qboolean;
enum {qfalse=0,qtrue=1,GT_SINGLE_PLAYER=5,CLASS_VEHICLE=11,CLASS_BOBAFETT,CLASS_STORMTROOPER,CLASS_SWAMPTROOPER,ET_NPC=8,MAX_CLIENTS=32,PITCH=0,YAW=1,FP_SEE=2, FORCE_LEVEL_2=2,WP_BLASTER=0,DAMAGE_DEATH_KNOCKBACK=1,MOD_BLASTER=3,MOD_BLASTER_ALT=4,MASK_SHOT=1,CONTENTS_LIGHTSABER=2,MV_COOP_JKA=50,TR_GRAVITY=4,WT_TRIBES=1,WT_PROJECTILE_GRAVITY=2,WT_PSEUDORANDOM_FIRE=4};
struct {int gametype,time;} level;
struct skill {int integer;} g_npcspskill,*g_spskill=&g_npcspskill;
enum {WP_BOWCASTER=1,MOD_BOWCASTER=5,MOD_BOWCASTER_ALT=6,EF_BOUNCE=8,FL_BOUNCE=8};
struct {int damage,altDamage,splashDamage,splashRadius,altSplashDamage,altSplashRadius;} weaponData[2]={{20,20},{45,45}};
#define VectorCopy(a,b) memcpy(b,a,sizeof(vec3_t))
#define VectorSet(a,x,y,z) do{a[0]=x;a[1]=y;a[2]=z;}while(0)
#define VectorScale(a,k,b) do{for(int idx=0;idx<3;idx++)b[idx]=a[idx]*k;}while(0)
struct fd_t {int forcePowersActive,forcePowerLevel[8];};
struct ps_t : fd_t {fd_t fd;int speed,clientNum,jetpackFuel,weaponChargeTime;};
struct client_t {int NPC_class; ps_t ps;struct {int movementStyle,raceMode;struct {int shotsFired;}missionStats;} sess;int overheatDebReduce;};
struct npc_t {int currentAim;};
struct gentity_t {client_t *client;npc_t *NPC;struct {int number,eType,weapon,eFlags;struct {int trType;} pos;} s;const char *classname;int damage,dflags,methodOfDeath,clipmask,bounceCount,splashDamage,splashRadius,splashMethodOfDeath,flags;vec3_t mins,maxs;struct {vec3_t mins,maxs;}r;};
vec3_t vec3_origin,forwardVec,forward,muzzle;
int JK2O_TWEAKWEAPONS=0;
#define JK2O_PROJVELOCITYSCALE 1
#define JK2O_WEAPONDAMAGESCALE 1
#define BLASTER_SPREAD 1.6f
#define M_PI 3.14159265
struct shot_t {int trace,random,inherit,count;float vel,pitch,yaw; gentity_t missile;float volley[5][4];} shot;
float Q_flrand(float,float){return ++shot.random%2?1.f:-1.f;}
float Q_random(int*){return .5f;} float Q_crandom(int*){return .1f;}
void vectoangles(vec3_t,vec3_t out){memset(out,0,sizeof(vec3_t));}
void AngleVectors(vec3_t a,vec3_t,void*,void*){shot.pitch=a[0];shot.yaw=a[1];}
void WP_TraceSetStart(gentity_t*,vec3_t,vec3_t,vec3_t){shot.trace++;}
bool WP_MissileTargetHint(gentity_t*,vec3_t,vec3_t){return false;}
gentity_t* CreateMissileNew(vec3_t,vec3_t,float vel,int,gentity_t*,int alt,int inherit,int){assert(shot.count<5);float *v=shot.volley[shot.count++];v[0]=vel;v[1]=shot.pitch;v[2]=shot.yaw;v[3]=alt;shot.vel=vel;shot.inherit=inherit;return &shot.missile;}
gentity_t* CreateMissile(vec3_t a,vec3_t b,float vel,int t,gentity_t* e,int alt=0){return CreateMissileNew(a,b,vel,t,e,alt,0,0);}
`+values+'\n'+bowValues+'\nnamespace openjk {\n'+get(bow,'static void WP_BowcasterMainFire(')+'\n'+get(bow,'static void WP_BowcasterAltFire(')+String.raw`
}
`+'\nnamespace openjk {\n'+get(ref,'void WP_FireBlasterMissile(')+'\n'+get(ref,'void WP_FireBlaster( ')+'\n}\nnamespace nicjk {\n'+[
 get(source,'static int SPW_SkillDamage( gentity_t *ent, int easy, int normal, int hard, int player )\n{'),
 get(source,'static qboolean SPW_IsCampaignShooter('),get(source,'static int SPW_BlasterVelocity('),get(source,'static void SPW_BlasterAim('),
 get(source,'static void SPW_FireNPCBowcaster('),
 get(source,'void WP_FireBlasterMissile('),get(source,'static void WP_FireBlaster(')
].join('\n')+String.raw`
}
int main(){
 client_t client={};npc_t npc={};gentity_t e={};e.NPC=&npc;e.client=&client;e.s.number=client.ps.clientNum=81;e.s.eType=ET_NPC;
 level.gametype=GT_SINGLE_PLAYER;
 int checks=0;
 for(int k=0;k<3;k++)for(int cl=CLASS_BOBAFETT;cl<=CLASS_SWAMPTROOPER+1;cl++)
 for(int sight=0;sight<3;sight++)for(int aim=0;aim<=6;aim++)for(int alt=0;alt<2;alt++){
  g_npcspskill.integer=k;client.NPC_class=cl;npc.currentAim=aim;
  client.ps.forcePowersActive=sight?1<<FP_SEE:0;client.ps.forcePowerLevel[FP_SEE]=sight;client.ps.fd=client.ps;
  shot={};openjk::WP_FireBlaster(&e,alt);auto sp=shot;
  shot={};nicjk::WP_FireBlaster(&e,alt,0);
  assert(shot.vel==sp.vel&&shot.missile.damage==sp.missile.damage);
  assert(shot.pitch==sp.pitch&&shot.yaw==sp.yaw&&shot.random==sp.random);
  assert(shot.trace==sp.trace&&!shot.inherit&&shot.missile.clipmask==sp.missile.clipmask&&shot.missile.bounceCount==sp.missile.bounceCount);
  checks++;
 }
 int volleys=0;
 for(int k=0;k<3;k++)for(int sight=0;sight<3;sight++)for(int aim=-7;aim<=6;aim++)for(int alt=0;alt<2;alt++)for(int units=0;units<=6;units++){
  g_npcspskill.integer=k;npc.currentAim=aim;level.time=units*200;
  client.ps.forcePowersActive=sight?1<<FP_SEE:0;client.ps.forcePowerLevel[FP_SEE]=sight;client.ps.fd=client.ps;
  shot={};if(alt)openjk::WP_BowcasterAltFire(&e);else openjk::WP_BowcasterMainFire(&e);auto sp=shot;
  shot={};nicjk::SPW_FireNPCBowcaster(&e,alt);
  assert(shot.count==sp.count&&shot.trace==sp.trace&&!shot.inherit&&shot.random==sp.random);
  assert(!memcmp(shot.volley,sp.volley,sizeof(sp.volley)));
  assert(shot.missile.damage==sp.missile.damage&&shot.missile.clipmask==sp.missile.clipmask);
  assert(shot.missile.bounceCount==sp.missile.bounceCount&&shot.missile.flags==sp.missile.s.eFlags);
  assert(shot.missile.r.mins[0]==sp.missile.mins[0]&&shot.missile.r.maxs[2]==sp.missile.maxs[2]);
  volleys++;
 }
 printf("%d SP bowcaster comparisons passed\n",volleys);
 level.gametype=0;shot={};nicjk::WP_FireBlaster(&e,0,0);
 assert(shot.vel==2300&&shot.missile.damage==10&&shot.random==0&&shot.trace==0&&shot.inherit);
 level.gametype=GT_SINGLE_PLAYER;e.NPC=nullptr;e.s.eType=0;e.s.number=0;
 shot={};nicjk::WP_FireBlaster(&e,0,0);assert(shot.vel==2300&&shot.missile.damage==20&&shot.random==0&&shot.inherit);
 e.client=nullptr;shot={};nicjk::WP_FireBlasterMissile(&e,muzzle,forward,0);assert(shot.vel==2300&&shot.trace==0);
 printf("%d comparisons against SP and 3 non-campaign-NPC controls passed\n",checks);
}
`
fs.writeFileSync(out,c,'latin1')
