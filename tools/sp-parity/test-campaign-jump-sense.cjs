'use strict';
const fs=require('node:fs'),assert=require('node:assert/strict');
const [file,out]=process.argv.slice(2);
const src=fs.readFileSync(file,'latin1').replaceAll('\r','');
const i=src.indexOf('static qboolean NPC_ScriptedJump('),j=src.indexOf('\n}',i);
assert(i>=0&&j>i);
const head=src.slice(src.indexOf('static void NPC_SmartSense('),src.indexOf('TIMER_Set( self, "smartSense"'));
assert.match(head,/if \( NPC_ScriptedJump\( self \) \)\s+return;/);
const code=`#include <cassert>
using qboolean=int;
enum {GT_SINGLE_PLAYER=2,BS_JUMP=3};
struct ai_t{int behaviorState,tempBehavior;};
struct gentity_t{ai_t* NPC;};
struct level_t{int gametype;}level;
int g_inCamera,academy;
int G_CampaignIsAcademy(){return academy;}
${src.slice(i,j+2)}
int main(){
 for(int mode=0;mode<8;mode++)for(int flags=0;flags<8;flags++)
 for(int main=0;main<8;main++)for(int temp=0;temp<8;temp++){
  level.gametype=mode;g_inCamera=flags&1;academy=flags&2;
  ai_t a={main,temp};gentity_t actor={flags&4?&a:nullptr};
  assert(bool(NPC_ScriptedJump(&actor))==(mode==GT_SINGLE_PLAYER&&flags==7&&(main==BS_JUMP||temp==BS_JUMP)));
 }
}`;
fs.writeFileSync(out,code,{flag:'wx'});
