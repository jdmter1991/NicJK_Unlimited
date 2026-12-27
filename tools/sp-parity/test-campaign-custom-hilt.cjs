// Run node test-campaign-custom-hilt.cjs <g_campaign.c> <cg_campaignui.c> <bg_campaign_save.h> <fresh.cpp>
'use strict';
const fs=require('node:fs'),assert=require('node:assert/strict');
const [g,c,h,out]=process.argv.slice(2);
function extract(f,sig){
 const src=fs.readFileSync(f,'latin1').replaceAll('\r','');
 const a=src.indexOf(sig),b=src.indexOf('\n}',a);
 assert(a>=0&&b>a,'missing '+sig);
 return src.slice(a,b+2);
}
const menu=extract(g,'static void Campaign_MenuInfo( char *info ) {');
assert.match(menu,/Info_SetValueForKey\( info, "keep", keep \)/);
const commit=extract(c,'static void Mission_Commit( void )');
assert.match(commit,/ms.training == 2 && ms.hilt\[0\] \? ms.blade\[0\] : 0/);
const preview=extract(c,'static void Mission_Preview(');
assert.match(preview,/Q_strncpyz\( path, current->model/);
assert.match(preview,/current->blade\[0\].color/);
const ui=fs.readFileSync(c,'latin1');
assert(ui.includes('ms.form != MS_SINGLE && !ms.hilt[0]'));
assert(ui.includes('ms.keepHilt = ms.training == 2 &&'));
assert(ui.includes('ms.hilt[0] = ms.keepHilt ? 0 : 1;'));
fs.writeFileSync(out,`#include <cassert>
#include <cstring>
#include <cctype>
typedef bool qboolean;
const bool qtrue=true,qfalse=false;
enum {SS_NONE,SS_FAST,SS_MEDIUM,SS_STRONG,SS_DESANN,SS_TAVION,SS_DUAL,SS_STAFF};
enum {SABER_NONE,SABER_SINGLE,SABER_STAFF};
enum {SABER_RED,SABER_ORANGE,SABER_YELLOW,SABER_GREEN,SABER_BLUE,SABER_PURPLE};
enum {MS_SINGLE,MS_DUAL,MS_STAFF};
#define CAMPAIGN_SINGLE_STYLES ((1<<SS_FAST) | (1<<SS_MEDIUM) | (1<<SS_STRONG))
struct saberInfo_t {const char *name,*model;int type,numBlades,stylesForbidden;};
struct gclient_t {saberInfo_t saber[2];};
struct gentity_t {struct {int number;} s;gclient_t *client;} g_entities[2];
struct campaignSaber_t {int known,style,hilt[2],color[2];};
struct {int training;} campaignMenu;
struct {int form,hilt[2],blade[2],focus;bool keepHilt;} ms;
static int Q_stricmpn(const char*a,const char*b,int n){for(int i=0;i<n;++i){int d=tolower(a[i])-tolower(b[i]);if(d||!a[i])return d;}return 0;}
static bool overrideHilt;
static const char *G_CampaignHilt(int n,int hand){assert(n==0&&hand==0);return overrideHilt?"single_3":nullptr;}
static int Campaign_KnownStyles(int n){return (1<<SS_MEDIUM)|(1<<SS_FAST);}
${extract(h,'static qboolean Campaign_ValidSaber(')}
${extract(g,'static qboolean Campaign_KeepCustomHilt(')}
${extract(g,'static qboolean Campaign_TrainingPick(')}
${extract(c,'static int Mission_FieldCount(')}
${extract(c,'static void Mission_Adjust(')}
int main(){
 gclient_t p={{{"custom","custom.glm",SABER_SINGLE,1,0},{"none","",SABER_NONE,0,0}}};
 auto *ent=&g_entities[0];ent->client=&p;campaignMenu.training=2;
 campaignSaber_t pick={};
 int keep[]={SS_STRONG,0,0,0,0},dual[]={SS_DUAL,1,SABER_BLUE,2,SABER_GREEN},staff[]={SS_STAFF,5,SABER_PURPLE,0,0},single[]={SS_STRONG,9,SABER_BLUE,0,0};
 assert(Campaign_TrainingPick(ent,keep,&pick)&&pick.known==CAMPAIGN_SINGLE_STYLES&&!pick.hilt[0]);
 assert(!Campaign_KeepCustomHilt(1));
 keep[2]=SABER_BLUE;assert(!Campaign_TrainingPick(ent,keep,&pick));keep[2]=0;
 keep[0]=SS_DUAL;assert(!Campaign_TrainingPick(ent,keep,&pick));keep[0]=SS_STAFF;assert(!Campaign_TrainingPick(ent,keep,&pick));keep[0]=SS_STRONG;
 overrideHilt=true;assert(!Campaign_TrainingPick(ent,keep,&pick));overrideHilt=false;
 p.saber[1].model="other";assert(!Campaign_TrainingPick(ent,keep,&pick));p.saber[1].model="";
 p.saber[0].type=SABER_STAFF;assert(!Campaign_TrainingPick(ent,keep,&pick));p.saber[0].type=SABER_SINGLE;
 p.saber[0].numBlades=2;assert(!Campaign_TrainingPick(ent,keep,&pick));p.saber[0].numBlades=1;
 p.saber[0].stylesForbidden=1<<SS_FAST;assert(!Campaign_TrainingPick(ent,keep,&pick));p.saber[0].stylesForbidden=0;
 p.saber[0].name="SINGLE_1";assert(!Campaign_TrainingPick(ent,keep,&pick));
 assert(Campaign_TrainingPick(ent,dual,&pick)&&Campaign_TrainingPick(ent,staff,&pick)&&Campaign_TrainingPick(ent,single,&pick));
 campaignMenu.training=1;assert(Campaign_TrainingPick(ent,keep,&pick));assert(!Campaign_TrainingPick(ent,staff,&pick));
 for(int available=0;available<=1;++available)for(int form=0;form<3;++form){
  ms.keepHilt=available;ms.form=form;int first=(available&&form==MS_SINGLE)?0:1,top=(form==MS_STAFF)?5:9;
  ms.hilt[0]=first;ms.hilt[1]=1;ms.blade[0]=SABER_BLUE;ms.blade[1]=SABER_PURPLE;
  if(!first){assert(Mission_FieldCount()==4);Mission_Adjust(4,1);assert(ms.blade[0]==SABER_BLUE);}
  for(int dir=-1;dir<=1;dir+=2){
   for(int i=0;i<=top-first;++i){Mission_Adjust(3,dir);assert(ms.hilt[0]>=first&&ms.hilt[0]<=top);}
   assert(ms.hilt[0]==first);
  }
  if(form==MS_DUAL){Mission_Adjust(5,-1);assert(ms.hilt[1]==9);Mission_Adjust(6,1);assert(ms.blade[1]==1);}
 }
}
`,{flag:'wx'});
