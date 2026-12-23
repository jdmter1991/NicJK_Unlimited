// node test-campaign-breakables.cjs <g_combat.c> <fresh.cpp>
'use strict';
const fs=require('node:fs'),assert=require('node:assert/strict');
const [file,out]=process.argv.slice(2),src=fs.readFileSync(file,'latin1').replaceAll('\r','');
const start=src.indexOf('static qboolean G_BreakableDamageAllowed('),end=src.indexOf('\n}',start);
assert(start>=0&&end>start);
const damage=src.slice(src.indexOf('void G_Damage( gentity_t *targ,')),call=damage.indexOf('if ( !G_BreakableDamageAllowed( targ, attacker, mod ) )');
for(const k of ['FL_SHIELDED','FL_DMG_BY_SABER_ONLY','FL_DMG_BY_HEAVY_WEAP_ONLY'])assert(damage.indexOf(k)>=0&&damage.indexOf(k)<call);
const code=`
#ifdef NDEBUG
#error Enable assertions
#endif
#include <cassert>
#include <cstring>
#ifdef _WIN32
#define Q_stricmp _stricmp
#else
#include <strings.h>
#define Q_stricmp strcasecmp
#endif
enum { FL_BBRUSH=1,MOD_MELEE=10,MOD_DEMP2,MOD_DEMP2_ALT,MOD_BRYAR_PISTOL,MOD_BRYAR_PISTOL_ALT,MOD_SABER,MOD_BLASTER };
using qboolean=bool;
const bool qtrue=true,qfalse=false;
struct gentity_t {int flags;bool client;const char *classname,*NPC_targetname,*targetname;};
bool academy,siege;
bool G_CampaignIsAcademy(){return academy;}
bool G_HeavyMelee(gentity_t *ent){return ent&&siege;}
${src.slice(start,end+2)}
int main(){
 gentity_t target={FL_BBRUSH,false,"func_breakable","beast",nullptr};
 gentity_t actor={0,true,"NPC",nullptr,"BEAST"},player={0,true,"player",nullptr,nullptr};
 const char *names[]={"beast","npc_rax","wedge"};
 academy=true;
 for(int k=0;k<2;k++){
  target.flags=k?0:FL_BBRUSH;target.classname=k?"MISC_MODEL_BREAKABLE":"func_breakable";
  for(int m=MOD_MELEE;m<=MOD_BLASTER;m++){
   for(auto n:names){
    target.NPC_targetname=n;actor.targetname=n;
    assert(G_BreakableDamageAllowed(&target,&actor,m));
    assert(!G_BreakableDamageAllowed(&target,nullptr,m));
    assert(!G_BreakableDamageAllowed(&target,&player,m));
    actor.targetname="wrong";
    assert(!G_BreakableDamageAllowed(&target,&actor,m));
   }
   actor.targetname="BEAST";target.NPC_targetname="beast";
   assert(G_BreakableDamageAllowed(&target,&actor,m));
   target.NPC_targetname=nullptr;
   assert(G_BreakableDamageAllowed(&target,&player,m));
  }
 }
 target.NPC_targetname="beast";target.classname="misc_turret";
 assert(G_BreakableDamageAllowed(&target,nullptr,MOD_BLASTER));
 target.classname="misc_model_breakable";target.client=true;
 assert(G_BreakableDamageAllowed(&target,&player,MOD_BLASTER));
 target.client=false;academy=false;
 for(int i=0;i<2;i++){
  siege=i!=0;
  for(int m=MOD_MELEE;m<=MOD_BLASTER;m++){
   target.flags=FL_BBRUSH;
   assert(G_BreakableDamageAllowed(&target,&player,m)==(m>=MOD_SABER||(siege&&m==MOD_MELEE)));
   target.flags=0;
   assert(G_BreakableDamageAllowed(&target,&player,m));
  }
 }
}
`;
fs.writeFileSync(out,code,{flag:'wx'});
