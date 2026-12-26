// Compile real sound replacement and cleanup code against a reusable slot pool.
'use strict';
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const [game,out]=process.argv.slice(2);
const source=fs.readFileSync(path.join(game,'g_utils.c'),'latin1').replaceAll('\r','');
function fn(name){
 const a=source.search(new RegExp('^(?:static qboolean|void) '+name+'\\( ','m')),b=source.indexOf('\n}',a);
 assert(a>0&&b>a,name);return source.slice(a,b+2);
}
const a=source.indexOf('if (ed->s.eFlags & EF_SOUNDTRACKER)'),b=source.indexOf('//make sure clientside loop sounds',a);
assert(a>0&&b>a&&b-a<1000);
const free=source.slice(a,b);
assert(free.includes('killSoundEntIndex'));
fs.writeFileSync(out,[
'#include <cassert>','#include <cstdio>','#include <climits>','#include <initializer_list>',
'enum {qfalse,qtrue,MAX_CLIENTS=32,MAX_GENTITIES=2048,ENTITYNUM_WORLD=2046,TRACK_CHANNEL_NONE=50,NUM_TRACK_CHANNELS=56,TRACK_CHANNEL_MAX=6,CHAN_VOICE=2,SVF_BROADCAST=1,EF_SOUNDTRACKER=1<<24,EV_GENERAL_SOUND=3,EV_MUTE_SOUND=4};',
'using qboolean=int;using vec3_t=float[3];vec3_t vec3_origin={};',
'struct client_t{struct {struct {int killSoundEntIndex[TRACK_CHANNEL_MAX];} fd;} ps;};',
'struct gentity_t{int inuse;client_t *client;struct{int number,trickedentindex,trickedentindex2,eFlags,eFlags2,saberEntityNum,eventParm;} s;struct{int svFlags;vec3_t currentOrigin;} r;};',
'static gentity_t g_entities[MAX_GENTITIES];static int releases,mutes;static gentity_t muteEvent;',
'static void G_FreeEntity(gentity_t *ed){assert(ed->inuse&&!ed->client);++releases;',
free,'} *ed={};}',
'static gentity_t *G_TempEntity(vec3_t,int type){assert(type==EV_MUTE_SOUND);++mutes;return &muteEvent;}',
'static gentity_t *G_SoundTempEntity(vec3_t,int type,int){assert(type==EV_GENERAL_SOUND);auto &s=g_entities[110];s={};s.inuse=1;s.s.number=110;return &s;}',
fn('G_MuteSound'),fn('G_TrackSound'),fn('G_Sound'),fn('G_RaceSound'),
'int main(){int cases=0;',
' for(int actor:{0,7,42,527})for(int channel=51;channel<56;++channel)for(int mode=0;mode<9;++mode)for(int race=0;race<2;++race){',
'  client_t client={},other={};auto &owner=g_entities[actor],&old=g_entities[108],&newer=g_entities[110];',
'  owner={};owner.s.number=actor;owner.inuse=1;owner.client=&client;',
'  old={};old.inuse=1;old.s.number=108;old.s.eFlags=EF_SOUNDTRACKER;old.s.trickedentindex=actor;old.s.saberEntityNum=channel;',
'  newer={};newer.inuse=1;newer.s.number=110;',
'  auto &slot=client.ps.fd.killSoundEntIndex[channel-50];slot=108;',
'  if(mode==1){old.client=&other;old.s.eFlags=0;} // A live NPC inherited the old number.',
'  if(mode==2)old.inuse=0;',
'  if(mode==3)old.s.trickedentindex=actor+1;',
'  if(mode==4)old.s.saberEntityNum=channel==51?52:51;',
'  if(mode==5)old.s.eFlags=0;',
'  if(mode==6)old.client=&other;',
'  if(mode==7)slot=110;',
'  if(mode==8)slot=INT_MAX;',
'  int live=old.inuse;releases=mutes=0;',
'  if(race)G_RaceSound(&owner,channel,83,4);else G_Sound(&owner,channel,83);',
'  assert(owner.inuse&&owner.client==&client&&newer.inuse&&slot==110);',
'  assert(old.inuse==(mode==0?0:live)&&releases==(mode==0)&&mutes==releases);',
'  if(mode==0)assert(muteEvent.s.trickedentindex2==108&&muteEvent.s.trickedentindex==CHAN_VOICE);',
'  assert(newer.s.saberEntityNum==channel&&newer.s.trickedentindex==actor&&newer.s.eventParm==83);',
'  assert((newer.s.eFlags&EF_SOUNDTRACKER)&&(newer.r.svFlags&SVF_BROADCAST)&&newer.s.eFlags2==(race?4:0));',
'  G_MuteSound(110,CHAN_VOICE);assert(!newer.inuse&&!slot&&releases==1+(mode==0));',
'  ++cases;',
' }',
' client_t client={};auto &owner=g_entities[0];owner.client=&client;',
' for(int idx:{INT_MIN,-1,0,31,32,2045,2046,2047,2048,INT_MAX}){',
'  auto &old=g_entities[32];old={};old.inuse=1;old.s.eFlags=EF_SOUNDTRACKER;old.s.saberEntityNum=51;old.s.number=32;',
'  client.ps.fd.killSoundEntIndex[1]=idx;releases=mutes=0;G_Sound(&owner,51,13);',
'  assert(releases==(idx==32)&&mutes==releases&&client.ps.fd.killSoundEntIndex[1]==110);++cases;',
' }',
' for(int ch:{INT_MIN,-1,0,1,49,50,56,57,INT_MAX}){gentity_t s={};assert(!G_TrackSound(&owner,&s,ch)&&!s.s.eFlags);++cases;}',
' mutes=0;G_MuteSound(-1,CHAN_VOICE);G_MuteSound(MAX_GENTITIES,CHAN_VOICE);assert(!mutes);',
' std::printf("Verified %d tracked sound cases and out-of-range mute requests.\\n",cases);',
'}',''].join('\n'));
