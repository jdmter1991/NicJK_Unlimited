// Run node test-campaign-saber-rate.cjs <w_saber.c> <fresh.cpp> and compile the result.
'use strict';
const fs=require('node:fs'),assert=require('node:assert/strict');
const [file,out]=process.argv.slice(2);
const src=fs.readFileSync(file,'latin1').replaceAll('\r','');
const start=src.indexOf('static qboolean SaberCampaignTraceDue('),end=src.indexOf('\n}',start);
assert(start>=0&&end>start,'missing cadence logic');
const body=src.slice(end+2);
const decision=body.indexOf('traceDue = SaberCampaignTraceDue( self, rSaberNum );');
const loop=body.indexOf('while (rSaberNum < MAX_SABERS)',decision);
const locate=body.indexOf('blade[rBladeNum].storageTime = level.time;',loop);
const guard=body.indexOf('if ( !traceDue )',locate);
const trace=body.indexOf('CheckSaberDamage(',locate);
const update=body.indexOf('blade[rBladeNum].trail.lastTime = level.time;',locate);
assert(decision>=0 && decision<loop && loop<locate && locate<guard && guard<trace && trace<update);
assert.match(body.slice(guard,trace),/rBladeNum\+\+;\s+continue;/);
assert.equal(body.split('SaberCampaignTraceDue(').length,2);
fs.writeFileSync(out,`#include <cassert>
typedef bool qboolean;
const bool qtrue=true,qfalse=false;
struct {int time;} level;
struct Blade {struct {int lastTime;} trail;};
struct Client {bool hasCurrentPosition;struct {Blade blade[2];} saber[2];};
struct gentity_t { Client *client; };
static bool academy;
static bool G_CampaignIsAcademy(){return academy;}
${src.slice(start,end+2)}
int main(){
  Client a={},b={};gentity_t one={&a},two={&b};academy=true;
  level.time=10;
  assert(SaberCampaignTraceDue(&one,0));
  a.hasCurrentPosition=true;b.hasCurrentPosition=true;
  a.saber[0].blade[0].trail.lastTime=100;
  a.saber[1].blade[0].trail.lastTime=42;
  b.saber[0].blade[0].trail.lastTime=60;
  level.time=125;
  assert(!SaberCampaignTraceDue(&one,0));
  assert(SaberCampaignTraceDue(&one,1));
  assert(SaberCampaignTraceDue(&two,0));
  level.time=25;assert(SaberCampaignTraceDue(&one,0));
  for (int step=1;step<=100;step++){
    int next=0,count=0;
    a.hasCurrentPosition=false;
    for(level.time=0;level.time<=2000;level.time+=step){
      academy=false;assert(SaberCampaignTraceDue(&one,0));academy=true;
      bool due=SaberCampaignTraceDue(&one,0);
      assert(due==(level.time>=next));
      if(due){a.hasCurrentPosition=true;a.saber[0].blade[0].trail.lastTime=level.time;next=level.time+50;count++;}
    }
    if(step==25||step==50)assert(count==41);
  }
}
`,{flag:'wx'});
