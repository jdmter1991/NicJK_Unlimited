// Pass the NicJK root and a fresh scratch .cpp path. Build with and without USE_OPENAL.
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const [root,out]=process.argv.slice(2);
const file=n=>fs.readFileSync(path.join(root,'codemp',n),'latin1').replaceAll('\r','');
const mix=file('client/snd_dma.cpp'),cg=file('cgame/cg_event.c'),cam=file('game/g_camera.c');
function fn(text,start){
 const a=text.indexOf(start);assert(a>=0,start);
 const b=text.indexOf('\n}',a);assert(b>a);return text.slice(a,b+2);
}
const skip=fn(cam,'static void G_CampaignCameraStartSkip( void )\n{');
assert(skip.includes('njkvoicecut')&&skip.indexOf('njkvoicecut')<skip.indexOf('ICARUS_RunScript'));
const suppress=skip.slice(skip.indexOf('for ( int i = MAX_CLIENTS'),skip.indexOf('skippingCinematic = qtrue;'));
assert(suppress.includes('SVF_NOCLIENT'));
const tracking=cg.slice(cg.indexOf('DEBUGNAME("EV_ENTITY_SOUND");')+'DEBUGNAME("EV_ENTITY_SOUND");'.length,cg.indexOf('//somewhat of a hack - weapon is the caller'));
assert(tracking.includes('campaignSpeakers['));
const source=`#include <cassert>
#include <cstdio>
#include <cstring>
using qboolean=int;
enum {qfalse=0,qtrue=1,MAX_CHANNELS=16,MAX_GENTITIES=32,MAX_CLIENTS=4,CHAN_VOICE=1,CHAN_VOICE_ATTEN,CHAN_VOICE_GLOBAL,CHAN_WEAPON,CHAN_MUSIC,GT_SINGLE_PLAYER,EV_ENTITY_SOUND,ET_EVENTS=100,SVF_NOCLIENT=1,AL_BUFFER=1};
struct channel_t {int entnum,entchannel,startSample,master_vol,leftvol,rightvol,alSource;void* thesfx;bool bLooping,bProcessed,bPlaying,bStreaming;char MP3StreamHeader[8];};
channel_t s_channels[MAX_CHANNELS];
bool s_UseOpenAL=false,s_soundStarted=true;
int s_numChannels=MAX_CHANNELS,stops=0,unbinds=0,allocs=0,captions=0;
int s_entityWavVol[MAX_GENTITIES],s_entityWavVol_back[MAX_GENTITIES];
void alSourceStop(int){stops++;}
void alSourcei(int,int,int){unbinds++;}
channel_t *S_PickChannel(int,int){allocs++;return nullptr;}
struct State {int eType,trickedentindex,clientNum;};
struct gentity_t {bool inuse,freeAfterEvent;State s;struct {int svFlags;}r;} g_entities[10];
struct {int num_entities;}level={10};
struct {int gametype;}cgs={GT_SINGLE_PLAYER};
void CG_CaptionTextStop(){captions++;}
`+fn(mix,'static qboolean S_CheckChannelStomp( int chan1')+'\n'+fn(mix,'void S_MuteSound(int entityNum, int entchannel)\n{')+`
struct Calls {void (*S_MuteSound)(int,int);} api={S_MuteSound},*trap=&api;
`+fn(cg,'static qboolean campaignSpeakers[MAX_GENTITIES];')+`
void registerEvent(State *es){`+tracking+`}
void pending(){`+suppress+`}
int main(){
 for(int i=4;i<10;i++){auto &e=g_entities[i];e.inuse=true;e.freeAfterEvent=true;e.s.eType=ET_EVENTS+EV_ENTITY_SOUND;e.s.trickedentindex=i-3;}
 g_entities[9].s.trickedentindex=CHAN_VOICE;g_entities[9].freeAfterEvent=false;
 pending();
 for(int i=4;i<10;i++)assert(bool(g_entities[i].r.svFlags)==(i<=6));
 for(int backend=0;backend<2;backend++){
  s_UseOpenAL=backend!=0;stops=unbinds=captions=allocs=0;
  for(int i=1;i<=6;i++){
   auto &v=s_channels[i];v.entnum=i==4?1:i;v.entchannel=i==6?CHAN_VOICE:i;
   v.thesfx=&v;v.bStreaming=true;v.MP3StreamHeader[0]=1;
   s_entityWavVol[i]=s_entityWavVol_back[i]=42;
   if(i<6){State evt={0,v.entchannel,v.entnum};registerEvent(&evt);}
  }
  State expired={0,CHAN_VOICE,12};registerEvent(&expired);
  cgs.gametype=0;CG_CampaignVoiceCut_f();assert(!captions&&s_channels[1].thesfx);
  cgs.gametype=GT_SINGLE_PLAYER;CG_CampaignVoiceCut_f();
  for(int i=1;i<=3;i++){
   assert(!s_channels[i].thesfx&&!s_channels[i].MP3StreamHeader[0]);
   assert(!s_entityWavVol[i]&&!s_entityWavVol_back[i]);
  }
  for(int i=4;i<=6;i++)assert(s_channels[i].thesfx);
  assert(!allocs&&captions==1);
#ifdef USE_OPENAL
  assert(stops==backend*3&&unbinds==stops);
#endif
  s_channels[1].thesfx=&s_channels[1];s_channels[1].entnum=1;s_channels[1].entchannel=CHAN_VOICE;
  CG_CampaignVoiceCut_f();assert(s_channels[1].thesfx);
  State next={0,CHAN_VOICE,1};registerEvent(&next);CG_CampaignVoiceCut_f();assert(!s_channels[1].thesfx);
 }
 puts("Skip audio regression passed");
}
`;
fs.writeFileSync(out,source,{flag:'wx'});
