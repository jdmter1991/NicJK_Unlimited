// Run node test-campaign-spawns.cjs <NPC_spawn.c> <SP NPC_spawn.cpp> <fresh.cpp>.
// Compile the generated fixture with assertions enabled. Both implementations
// use the same stub random stream and the same complete set of low spawnflags.
'use strict';
const fs=require('node:fs'),assert=require('node:assert/strict');
const [nic,sp,out]=process.argv.slice(2);
const names=['Kyle','Reborn_New','Cultist_Saber','Cultist_Saber_Powers','Cultist_Destroyer','Human_Merc','ImpWorker','Rebel'];
function take(file,ns){
 const s=fs.readFileSync(file,'latin1').replaceAll('\r','').replace(/\/\*[\s\S]*?\*\//g,'').replace(/\/\/[^\n]*/g,'');
 return 'namespace '+ns+' {\n'+names.map(x=>{
  const n=s.indexOf('void SP_NPC_'+x+'('),e=s.indexOf('\n}',n);
  assert(n>=0&&e>n,x);return s.slice(n,e+2);
 }).join('\n')+'\n}\n';
}
let s=`#include <cassert>
#include <cstdio>
#include <cstring>
struct gentity_t {int spawnflags; const char *NPC_type; const char *message;};
enum {GT_SINGLE_PLAYER=5,CLASS_KYLE=6};
static struct {int gametype;} level;
static bool academy,outcast,player;
static int pick;
static int Q_irand(int a,int b){return a+pick%(1+b-a);}
static bool G_CampaignIsAcademy(){return academy;}
static bool G_CampaignIsOutcast(){return outcast;}
static void SP_NPC_Player(gentity_t*){player=true;}
static void SP_NPC_spawner(gentity_t*){}
static void WP_SetSaberModel(void*,int){}
`+take(nic,'nic')+take(sp,'ref')+`
using spawn_t=void(*)(gentity_t*);
struct compare_t {const char *name;spawn_t actual, expected;};
compare_t checks[]={
`+names.map(x=>' {"'+x+'",nic::SP_NPC_'+x+',ref::SP_NPC_'+x+'},').join('\n')+`
};
int main(){
 int count=0;
 level.gametype=GT_SINGLE_PLAYER;academy=true;
 for(auto check:checks)for(int flags=0;flags<16;flags++)
 for(int message=0;message<2;message++)for(int typed=0;typed<2;typed++)
 for(pick=0;pick<3;pick++){
  gentity_t a{flags,typed?"explicit":nullptr,message?"key":nullptr},b=a;
  check.actual(&a);check.expected(&b);
  assert(!player&&a.NPC_type&&b.NPC_type);
  if(std::strcmp(a.NPC_type,b.NPC_type)){
   std::fprintf(stderr,"%s %d: %s vs %s\\n",check.name,flags,a.NPC_type,b.NPC_type);return 1;
  }
  ++count;
 }
 academy=false;outcast=true;
 gentity_t k{1,nullptr,nullptr};
 nic::SP_NPC_Kyle(&k);assert(player);
 player=false;outcast=false;level.gametype=0;
 nic::SP_NPC_Kyle(&k);assert(!player&&!std::strcmp(k.NPC_type,"Kyle"));
 gentity_t r{9,nullptr,nullptr};nic::SP_NPC_Reborn_New(&r);assert(!std::strcmp(r.NPC_type,"reborn_dual"));
 gentity_t m{1,nullptr,"key"};nic::SP_NPC_Human_Merc(&m);assert(!std::strcmp(m.NPC_type,"human_merc_bow"));
 std::printf("Compared %d Academy spawns\\n",count);
}
`;
fs.writeFileSync(out,s,{flag:'wx'});
