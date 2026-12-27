// Run with a NicJK source root, a new .cpp output path and optionally an
// OpenJK source root. Compile the generated C++ unit with assertions enabled.
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const [root,out,sp]=process.argv.slice(2);
const read=file=>fs.readFileSync(file,'latin1').replaceAll('\r','');
const game=file=>read(path.join(root,'codemp/game',file));
const campaign=game('g_campaign.c'),force=game('w_force.c');
function part(s,start,end,more=0) {
 const i=s.indexOf(start),j=s.indexOf(end,i);
 assert.ok(i>=0&&j>i,start);return s.slice(i,j+more);
}
const fn=(s,start)=>part(s,start,'\n}',2);
const menu=game('bg_campaign_maps.h');
const ids=part(read(path.join(root,'codemp/qcommon/q_shared.h')),'FP_HEAL = 0','NUM_FORCE_POWERS');
const powers=ids.match(/\bFP_[A-Z_]+\b/g);
assert.equal(powers.length,18);
const levels={HEAL:2,LEVITATION:2,SPEED:2,PUSH:1,PULL:1,TELEPATHY:2,GRIP:2,LIGHTNING:1,
 RAGE:1,PROTECT:1,ABSORB:1,DRAIN:1,SEE:1,SABER_OFFENSE:3,SABER_DEFENSE:3,SABERTHROW:2};
if(sp) {
 const init=fn(read(path.join(sp,'code/game/wp_saber.cpp')),'void WP_InitForcePowers( gentity_t *ent )');
 const ref=Object.fromEntries([...init.matchAll(/forcePowerLevel\[FP_([A-Z_]+)\]\s*=\s*FORCE_LEVEL_(\d)/g)].map(m=>[m[1],Number(m[2])]));
 assert.deepEqual(ref,levels);
}
const script=part(campaign,'void G_CampaignInit( void ) {','\tCampaign_MenuReset();')+'}';
const spawn=fn(campaign,'void G_CampaignClientSpawn( gentity_t *ent, gentity_t *spawnPoint ) {');
assert.ok(spawn.includes('if ( campaignAcademy && sv_cheats.integer ) {\n\t\t\tCampaign_DevPowers( client );'));
assert.match(spawn,/if \( campaignSnap\[n\].valid \) \{\s+Campaign_Apply[\s\S]+?return;[\s\S]+?if \( campaignArrival\[n\].valid \) \{\s+Campaign_Apply[\s\S]+?\n\t\} else \{\s+if \( campaignAcademy && sv_cheats.integer \)/);
assert.ok(campaign.includes('Campaign_SetForceRanks( client, l->forceLevel, l->forceKnown );'));
const update=part(force,'// Yavin removes Force Jump','\n\t}',3);
fs.writeFileSync(out,[
 '#include <cassert>','#include <cstring>','#include <algorithm>',
 '#define ARRAY_LEN(x) (sizeof(x)/sizeof(*x))','#define Q_stricmp strcmp',
 'using qboolean=bool;enum{qfalse,qtrue};enum{GT_SINGLE_PLAYER=5,GT_SIEGE=7,MAX_QPATH=64};',
 'enum{'+ids+'NUM_FORCE_POWERS};enum{FORCE_LEVEL_0,FORCE_LEVEL_1,FORCE_LEVEL_2,FORCE_LEVEL_3};',
 'int Com_Clampi(int a,int b,int x){return std::max(a,std::min(b,x));}',
 'struct Force{int forcePowerLevel[NUM_FORCE_POWERS],forcePowerBaseLevel[NUM_FORCE_POWERS],forcePowersKnown,forceUsingAdded,forcePowerSelected;};',
 'struct gclient_t{struct{Force fd;}ps;} c;struct gentity_t{gclient_t *client;bool NPC;} e{&c,false};',
 'const char *map;struct API{void Cvar_VariableStringBuffer(const char *,char *d,int n){assert(strlen(map)<n);strcpy(d,map);}} api,*trap=&api;',
 'struct {int gametype;} level;static qboolean campaignAcademy;',menu,script,
 fn(campaign,'qboolean G_CampaignIsAcademy( void ) {'),
 fn(campaign,'static void Campaign_SetForceRanks('),fn(campaign,'static void Campaign_DevPowers('),
 'void tick(gentity_t *self){',update,'}',
 'int main(){level.gametype=GT_SINGLE_PLAYER;',
 'assert(ARRAY_LEN(academyMaps)==34);for(auto a:academyMaps){map=a.map;G_CampaignInit();assert(G_CampaignIsAcademy());}',
 'for(auto a:outcastMaps){map=a.map;G_CampaignInit();assert(!G_CampaignIsAcademy());}',
 'map="custom";G_CampaignInit();assert(!G_CampaignIsAcademy());map="vjun2";G_CampaignInit();',
 'auto &fd=c.ps.fd;fd.forcePowerSelected=FP_TEAM_HEAL;fd.forceUsingAdded=1;fd.forcePowersKnown=-1;',
 'for(int &x:fd.forcePowerLevel)x=3;Campaign_DevPowers(&c);',
 'int expected[]={'+powers.map(p=>levels[p.slice(3)]??0).join(',')+'};int known=0;',
 'for(int i=0;i<NUM_FORCE_POWERS;i++){if(expected[i])known|=1<<i;assert(fd.forcePowerLevel[i]==expected[i]&&fd.forcePowerBaseLevel[i]==expected[i]);}',
 'assert(fd.forcePowersKnown==known&&fd.forcePowerSelected==FP_HEAL&&!fd.forceUsingAdded);',
 'expected[FP_LEVITATION]=0;expected[FP_PULL]=2;expected[FP_PUSH]=17;expected[FP_GRIP]=-2;fd.forcePowerSelected=FP_PULL;',
 'Campaign_SetForceRanks(&c,expected,1<<FP_TELEPATHY);tick(&e);assert(fd.forcePowerSelected==FP_PULL&&fd.forcePowerBaseLevel[FP_PULL]==2);',
 'assert(fd.forcePowerLevel[FP_PUSH]==3&&fd.forcePowerLevel[FP_GRIP]==0);assert(!fd.forcePowerLevel[FP_LEVITATION]&&!(fd.forcePowersKnown&(1<<FP_LEVITATION)));',
 'e.NPC=true;tick(&e);assert(fd.forcePowerLevel[FP_LEVITATION]==1);e.NPC=false;',
 'fd={};level.gametype=0;G_CampaignInit();assert(!G_CampaignIsAcademy());tick(&e);assert(fd.forcePowerLevel[FP_LEVITATION]==1);',
 'fd={};level.gametype=GT_SIEGE;G_CampaignInit();tick(&e);assert(!fd.forcePowerLevel[FP_LEVITATION]);}',
].join('\n')+'\n',{flag:'wx'});
