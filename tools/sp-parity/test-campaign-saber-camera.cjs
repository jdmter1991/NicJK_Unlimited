// node test-campaign-saber-camera.cjs <w_saber.c> <fresh.cpp>
'use strict';
const fs=require('node:fs'),assert=require('node:assert/strict');
const [file,out]=process.argv.slice(2);
const src=fs.readFileSync(file,'latin1').replaceAll('\r','');
const a=src.indexOf('static qboolean SaberCampaignCameraHold('),b=src.indexOf('\n}',a);
const hold=src.indexOf('if ( SaberCampaignCameraHold( self, mySaber ) )');
const skip=src.indexOf('if (returnAfterUpdate && saberNum)',hold);
const pose=src.indexOf('G_UpdateClientAnims(self, animSpeedScale);',skip);
assert(a>0&&b>a&&b<hold&&skip>hold&&pose>skip);
assert.match(src.slice(hold,skip),/returnAfterUpdate = 1;/);
assert(src.indexOf('goto finalUpdate;',skip)<src.indexOf('WP_JK2SaberDamage(self,',skip));
assert(src.indexOf('traceDue = SaberCampaignTraceDue(',skip)<pose);
assert(src.indexOf('finalUpdate:',skip)<pose);
const t=`#include <cassert>
typedef int qboolean;
enum {qtrue=1,qfalse=0,MAX_CLIENTS=32,CONTENTS_LIGHTSABER=256};
struct gclient_t {int hasCurrentPosition,olderIsValid,lastSaberStorageTime;struct {int saberInFlight;} ps;};
struct gentity_t {gclient_t *client;struct {int number;} s;struct {int contents;} r;void *NPC;};
static bool camera,academy;
static bool G_CampaignInCamera(){return camera;}
static bool G_CampaignIsAcademy(){return academy;}
`+src.slice(a,b+2)+`
int main(){
 for(int i=0;i<64;i++){
  academy=i&1;camera=i&2;
  gclient_t cl{1,1,123,{i&4}};
  gentity_t s{},p{&cl};p.s.number=i&8?MAX_CLIENTS:1;p.NPC=i&16?&p:nullptr;
  s.r.contents=4|CONTENTS_LIGHTSABER;
  bool active=academy&&camera&&!(i&24);
  assert(!!SaberCampaignCameraHold(&p,i&32?nullptr:&s)==active);
  assert(!!cl.hasCurrentPosition==!active&&!!cl.olderIsValid==!active);
  assert(cl.lastSaberStorageTime==(active?0:123));
  assert(s.r.contents==(active&&!(i&36)?4:4|CONTENTS_LIGHTSABER));
  camera=false;
  assert(!SaberCampaignCameraHold(&p,&s));
 }
}
`;
fs.writeFileSync(out,t,{flag:'wx'});
