// Compile the actual cgame movie lifecycle and drive its imports deterministically.
'use strict';
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const [src,out]=process.argv.slice(2);
const camera=fs.readFileSync(path.join(src,'cg_camera.c'),'latin1').replaceAll('\r','');
const keys=fs.readFileSync(path.join(src,'cg_newDraw.c'),'latin1').replaceAll('\r','');
const a=camera.lastIndexOf('static struct {',camera.indexOf('} cgVideo = { -1 };'));
const end=camera.indexOf('\n}',camera.indexOf('qboolean CG_CampaignVideoDraw( void )',a))+2;
assert(a>=0&&end>a);
const key=keys.indexOf('void CG_KeyEvent(int key, qboolean down) {');
const esc=keys.indexOf('void CG_EventHandling(int type) {');
assert(key>0&&esc>0);
const keyCode=keys.slice(key,keys.indexOf('if ( CG_MissionKey(',key))+'forwarded++;}';
const escCode=keys.slice(esc,keys.indexOf('if ( type == CGAME_EVENT_NONE && CG_MissionKey(',esc))+'forwarded++;}';
const code=String.raw`
#include <cassert>
#include <cstdlib>
#include <cstring>
#include <cstdio>
using qboolean=int;using e_status=int;using vec4_t=float[4];
enum {qfalse=0,qtrue=1,GT_SINGLE_PLAYER=5,KEYCATCH_CGAME=4,KEYCATCH_UI=2,CGAME_EVENT_NONE=0,MAX_QPATH=64,
 SCREEN_WIDTH=640,SCREEN_HEIGHT=480,FMV_EOF=0,FMV_IDLE=1,FMV_PLAY=2,CAMF_SKIPPING=8};
struct clientInfo_t {bool infoValid;int botSkill;};
struct {int gametype,maxclients;bool localServer;clientInfo_t clientinfo[2];} cgs;
struct {bool demoPlayback;int clientNum,time;} cg;
struct {int integer;} cg_debugAnim;
struct centity_t {struct {int generic1;} currentState;} entity;
centity_t *CG_CampaignCameraEnt(){return &entity;}
static int paused,catcher,clockMs,handle,status,stops,frames,forwarded;
static float alpha;
static void Com_Printf(const char*,...){}
const char *CG_Argv(int i){return i==1?"test":"1";}
void Q_strncpyz(char *buf,const char *s,int size){std::snprintf(buf,size,"%s",s);}
void Q_strcat(char *buf,int,const char *s){std::strcat(buf,s);}
void CG_FillRect(int,int,int,int,vec4_t color){alpha=color[3];}
struct Imports{
 int Key_GetCatcher(){return catcher;}
 void Key_SetCatcher(int x){catcher=x;}
 int Milliseconds(){return clockMs;}
 void Cvar_VariableStringBuffer(const char* k,char* buf,int size){assert(!std::strcmp(k,"cl_paused"));std::snprintf(buf,size,"%d",paused);}
 void Cvar_Set(const char*k,const char*v){assert(!std::strcmp(k,"cl_paused"));paused=std::atoi(v);}
 int CIN_PlayCinematic(const char*s,int,int,int,int,int){assert(!std::strcmp(s,"test.roq"));return handle;}
 void CIN_StopCinematic(int h){assert(h>=0);stops++;}
 e_status CIN_RunCinematic(int h){assert(h>=0);return status;}
 void CIN_DrawCinematic(int h){assert(h>=0);frames++;}
} imports,*trap=&imports;
`;
const main=String.raw`
int main(){
 cgs.gametype=GT_SINGLE_PLAYER;cgs.maxclients=2;cgs.localServer=true;cg.time=500;
 cgs.clientinfo[0]={true,-1};handle=0;status=FMV_PLAY;clockMs=2000;
 for(int n=0;n<2;++n){
  CG_CampaignVideo_f();assert(paused&&catcher==4&&CG_CampaignVideoPlaying());
  clockMs+=500;assert(CG_CampaignVideoDraw());assert(alpha==0.5f&&cg.time==500);
  int before=frames;status=n?FMV_IDLE:FMV_EOF;assert(!CG_CampaignVideoDraw());
  assert(stops==0&&before==frames&&!paused&&!catcher&&!CG_CampaignVideoPlaying());
  status=FMV_PLAY;
 }
 handle=-1;CG_CampaignVideo_f();assert(!paused&&!catcher&&!CG_CampaignVideoPlaying());
 handle=5;CG_CampaignVideo_f();CG_KeyEvent(1,0);assert(paused);CG_KeyEvent(1,1);
 assert(!paused&&!catcher&&!forwarded&&stops==1);
 CG_CampaignVideo_f();CG_EventHandling(CGAME_EVENT_NONE);assert(!paused&&!catcher&&!forwarded&&stops==2);
 CG_CampaignVideo_f();entity.currentState.generic1=CAMF_SKIPPING;assert(!CG_CampaignVideoDraw()&&stops==3&&!paused);
 entity.currentState.generic1=0;CG_CampaignVideo_f();CG_CampaignVideo_f();assert(paused&&stops==4);
 CG_CampaignVideoStop();CG_CampaignVideoStop();assert(stops==5&&!paused);
 CG_KeyEvent(1,1);CG_EventHandling(0);assert(forwarded==2);
 cgs.localServer=false;CG_CampaignVideo_f();assert(!paused&&!catcher);CG_CampaignVideoStop();
 cgs.localServer=true;cg.demoPlayback=true;CG_CampaignVideo_f();assert(!paused&&!catcher);CG_CampaignVideoStop();
 cg.demoPlayback=false;cgs.clientinfo[1]={true,-1};CG_CampaignVideo_f();assert(!paused&&!catcher);CG_CampaignVideoStop();
 cgs.clientinfo[1]={true,3};CG_CampaignVideo_f();assert(paused&&catcher);
 cgs.clientinfo[1].botSkill=-1;assert(CG_CampaignVideoDraw());assert(!paused&&!catcher);CG_CampaignVideoStop();
 cgs.clientinfo[1].infoValid=false;
 paused=1;CG_CampaignVideo_f();CG_CampaignVideoStop();assert(paused&&!catcher);
 paused=0;catcher=KEYCATCH_UI;CG_CampaignVideo_f();CG_CampaignVideoStop();assert(!paused&&catcher==KEYCATCH_UI);
 catcher=1;CG_CampaignVideo_f();assert(catcher==5);CG_CampaignVideoStop();assert(catcher==1&&!paused);
 cgs.gametype=0;CG_CampaignVideo_f();assert(!paused&&catcher==1);CG_CampaignVideoStop();
 puts("Movie pause, fade, dismissal, cleanup and multiplayer checks passed");
}
`;
fs.writeFileSync(out,[code,camera.slice(a,end),keyCode,escCode,main].join('\n'),{flag:'wx'});
