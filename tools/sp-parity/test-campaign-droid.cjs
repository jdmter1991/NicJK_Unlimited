// Run node test-campaign-droid.cjs <w_saber.c> <fresh.cpp> [AI_SaberDroid.cpp].
// The optional local SP reference is used only in the temporary comparison unit.
'use strict';
const fs=require('node:fs'),assert=require('node:assert/strict');
const [file,out,ref]=process.argv.slice(2);
const read=f=>fs.readFileSync(f,'latin1').replaceAll('\r','');
function extract(s,sig){
 const start=s.indexOf(sig),end=s.indexOf('\n}',start);
 assert(start>=0&&end>start,'missing '+sig);
 return s.slice(start,end+2);
}
const src=read(file),unit=extract(src,'static int SaberCampaignDroidPower(');
assert.match(src,/if \( self->client->NPC_class == CLASS_SABER_DROID && G_CampaignIsAcademy\(\) \)\s+attackStr = SaberCampaignDroidPower\( self \);\s+else\s+attackStr = G_PowerLevelForSaberAnim\( self, rSaberNum, qfalse \);/);
const reference=ref?extract(read(ref),'int SaberDroid_PowerLevelForSaberAnim( gentity_t *self )'):'';
const template=`
#ifdef NDEBUG
#error Enable assertions
#endif
#include <cassert>
enum {FORCE_LEVEL_0,FORCE_LEVEL_1,FORCE_LEVEL_2,FORCE_LEVEL_3};
enum animNumber_t {BOTH_A2_TR_BL,BOTH_A1_BL_TR,BOTH_A1__L__R,BOTH_A3__L__R,BOTH_STAND1};
struct playerState_t {int torsoTimer,torsoAnimTimer,legsAnim;};
struct Client {playerState_t ps;struct {int animFileIndex;} clientInfo;};
struct gentity_t {int localAnimIndex;Client *client;};
int duration,which;
int BG_AnimLength(int idx,animNumber_t anim){assert(idx==12&&anim==which);return duration;}
int PM_AnimLength(int idx,animNumber_t anim){return BG_AnimLength(idx,anim);}
${unit}
${reference}
int main(){
 Client c={};gentity_t d={12,&c};c.clientInfo.animFileIndex=12;
 int wind[]={200,200,150,300,0},recover[]={200,300,250,200,0},power[]={2,1,1,3,0};
 for(which=0;which<5;++which){
  c.ps.legsAnim=which;
  for(duration=0;duration<=2400;duration+=50){
   for(int t=-1;t<=duration+1;++t){
    c.ps.torsoTimer=c.ps.torsoAnimTimer=t;
    int answer=SaberCampaignDroidPower(&d);
    assert(answer==(t>recover[which]&&duration-t>=wind[which]?power[which]:0));
    ${ref?'assert(answer==SaberDroid_PowerLevelForSaberAnim(&d));':''}
   }
  }
 }
}
`;
fs.writeFileSync(out,template,{flag:'wx'});
