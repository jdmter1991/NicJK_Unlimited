// Pass a checkout path and a fresh .cpp filename. Build with assertions enabled.
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const [root,out]=process.argv.slice(2);
const file=n=>fs.readFileSync(path.join(root,process.argv[4]==='flat'?'':'codemp/game',n+'.c'),'latin1').replaceAll('\r','');
const w=file('g_weapon'),c=file('NPC_combat');
function block(text,begin,end,include=0){
 const a=text.indexOf(begin),b=text.indexOf(end,a);
 assert(a>=0&&b>a,begin);return text.slice(a,b+include);
}
const fn=(text,k)=>block(text,k,'\n}',2);
const fire=fn(w,'static void WP_FireConcussion( gentity_t *ent )'),alt=fn(w,'static void WP_FireConcussionAlt( gentity_t *ent )');
const delay=block(c,'case WP_CONCUSSION:\n\t\tent->NPC->aiFlags','case WP_THERMAL:');
const code=[
 '#include <cassert>','#include <cmath>','#include <initializer_list>',
 'constexpr int GT_SINGLE_PLAYER=2, MAX_CLIENTS=32, CLASS_VEHICLE=11, NPCAI_BURST_WEAPON=4, SCF_ALT_FIRE=8, WP_CONCUSSION=15;',
 'constexpr int PMF_TIME_KNOCKBACK=64, PITCH=0, YAW=1, CONC_DAMAGE=75, CONC_SPLASH_DAMAGE=40, CONC_SPLASH_RADIUS=200, CONC_VELOCITY=3000, JK2O_TWEAKWEAPONS=0, WT_TRIBES=4, JK2O_WEAPONDAMAGESCALE=1, JK2O_SPLASHDAMAGESCALE=1, JK2O_PROJVELOCITYSCALE=1, MV_TRIBES=4;',
 'using qboolean=bool;using vec3_t=float[3];struct Client {int NPC_class;struct{int pm_time,pm_flags;}ps;struct{int raceMode,movementStyle;}sess;} cl;',
 'struct AI {int aiFlags,scriptFlags,burstSpacing,currentAim;} ai;struct gentity_t {AI *NPC;Client *client;struct{int number;}s;};',
 'struct {int gametype;} level; struct {int integer;} g_npcspskill;vec3_t forward;int aimed;',
 'void vectoangles(const float*,float *a){a[0]=a[1]=0;}void AngleVectors(const float *a,float *v,void*,void*){aimed++;v[0]=a[0];v[1]=a[1];}float Q_flrand(float,float b){return b;}',
 fn(w,'static qboolean SPW_IsCampaignShooter( const gentity_t *ent )'),
 'bool academy=false;bool G_CampaignIsAcademy(){return academy&&level.gametype==GT_SINGLE_PLAYER;}',
 fn(w,'static qboolean SPW_UseCampaignConcussion( const gentity_t *ent )'),
 fn(w,'static int SPW_SkillDamage( gentity_t *ent, int easy, int normal, int hard, int player )\n{'),
 fn(w,'static void SPW_ConcussionAim( const gentity_t *ent )'),
 'void spacing(gentity_t *ent){switch(WP_CONCUSSION){',delay,'}}',
 'struct Result {int direct,splash,radius,speed;};Result primary(gentity_t *ent){',
 block(fire,'vec3_t\tstart;', 'VectorCopy( muzzle, start );'),
 'const int radius='+block(fire,'missile->splashRadius = ',';').split(' = ')[1]+';',
 'return {damage,splashDamage,radius,(int)vel};}',
 'int alternate(gentity_t *ent){int damage=25;const qboolean campaignRifle=SPW_UseCampaignConcussion(ent);',
 block(alt,'if ( campaignRifle ) {','} else if (JK2O_TWEAKWEAPONS',1),'return damage;}',
 'int main(){gentity_t e{&ai,&cl,{33}};level.gametype=GT_SINGLE_PLAYER;',
 'const int dmg[]={15,30,50,50},beam[]={10,20,30,30},gap[]={2300,1800,1200,1200};',
 'for(int i=0;i<4;i++){g_npcspskill.integer=i;ai={4,0,0,3};cl={};aimed=0;Result r=primary(&e);spacing(&e);',
 'assert(r.direct==dmg[i] && r.splash==50 && r.radius==300 && r.speed==3000);assert(cl.ps.pm_time==300 && (cl.ps.pm_flags&PMF_TIME_KNOCKBACK));',
 'assert(ai.burstSpacing==gap[i] && !ai.aiFlags);ai.scriptFlags=SCF_ALT_FIRE;spacing(&e);assert(ai.burstSpacing==1200);',
 'assert(alternate(&e)==beam[i] && aimed==2 && std::abs(forward[0]-1.45f)<0.0001f && forward[0]==forward[1]);}',
 'for(int i=0;i<3;i++){aimed=0;ai={4,0,600,0};cl={};level.gametype=i==0?0:GT_SINGLE_PLAYER;cl.NPC_class=i==1?CLASS_VEHICLE:0;if(i==2){e.NPC=nullptr;e.s.number=0;}',
 'Result r=primary(&e);assert(r.direct==75 && r.splash==40 && r.radius==200 && r.speed==3000 && !cl.ps.pm_time);',
 'assert(alternate(&e)==25 && !aimed);if(e.NPC){spacing(&e);assert(ai.burstSpacing==600);}}',
 'academy=true;for(int slot : {0,7,31}){for(int i=0;i<4;i++){g_npcspskill.integer=i;e.s.number=slot;cl={};aimed=0;',
 'Result r=primary(&e);assert(r.direct==150&&r.splash==50&&r.radius==300&&r.speed==3000);',
 'assert(cl.ps.pm_time==300&&(cl.ps.pm_flags&PMF_TIME_KNOCKBACK));assert(alternate(&e)==225&&!aimed);}}',
 'cl={};e.s.number=32;assert(primary(&e).direct==75&&alternate(&e)==25);',
 'level.gametype=0;e.s.number=0;assert(primary(&e).direct==75&&alternate(&e)==25&&!cl.ps.pm_time);',
 '}'
].join('\n');
fs.writeFileSync(out,code,{flag:'wx'});
