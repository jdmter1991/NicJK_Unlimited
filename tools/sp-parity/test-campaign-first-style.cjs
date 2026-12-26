// node test-campaign-first-style.cjs <g_campaign.c> <fresh.cpp>
'use strict';
const fs=require('node:fs'),assert=require('node:assert/strict');
const [file,out]=process.argv.slice(2);
const src=fs.readFileSync(file,'latin1').replaceAll('\r','');
const a=src.indexOf('static void Campaign_InitialStyle('),b=src.indexOf('\n}',a);
assert(a>0&&b>a);
assert(src.includes('Campaign_Capture( ent, &campaignSnap[n] );\n\tCampaign_InitialStyle( client, &campaignSnap[n] );'));
const s=`#include <cassert>
enum {SS_FAST=1,SS_MEDIUM,SS_STRONG,SS_DESANN,SS_TAVION,SS_DUAL,SS_STAFF};
enum {WP_SABER=3,SABER_SINGLE=1,CAMPAIGN_SINGLE_STYLES=14};
struct saberInfo_t {char model[8];int type,numBlades,stylesLearned,stylesForbidden;};
struct campaignSaber_t {int known,style,hilt[2],color[2];};
struct campaignLoadout_t {int weapons;campaignSaber_t saber;};
struct gclient_t {saberInfo_t saber[2];struct {struct {int saberAnimLevelBase,saberAnimLevel,saberDrawAnimLevel;} fd;} ps;int saberCycleQueue;};
static bool campaignAcademy;
`+src.slice(a,b+2)+`
int main(){
 for(int test=0;test<13;test++){
  campaignAcademy=test!=1;
  gclient_t c={};campaignLoadout_t l={};l.weapons=1<<WP_SABER;
  c.saber[0].model[0]='x';c.saber[0].type=SABER_SINGLE;c.saber[0].numBlades=1;
  c.ps.fd.saberAnimLevelBase=c.ps.fd.saberDrawAnimLevel=c.ps.fd.saberAnimLevel=SS_FAST;
  c.saberCycleQueue=SS_STRONG;
  if(test==2)l.weapons=1;
  if(test==3)l.saber={14,SS_STRONG,{4}, {5}};
  if(test==4)c.saber[1].model[0]='x';
  if(test==5)c.saber[0].model[0]=0;
  if(test==6)c.saber[0].type=2;
  if(test==7)c.saber[0].numBlades=2;
  if(test==8)c.saber[0].stylesForbidden=4;
  if(test==9)c.saber[0].stylesLearned=10;
  if(test==10)c.saber[0].stylesLearned=8;
  if(test==11){c.saber[0].stylesLearned=10;c.saber[0].stylesForbidden=2;}
  if(test==12)l.saber={6,SS_FAST};
  Campaign_InitialStyle(&c,&l);
  if(test==0||(test>=9&&test<=11)){
   int style=test==0?SS_MEDIUM:test==9?SS_FAST:SS_STRONG;
   assert(l.saber.known==(test==0?4:test==9?14:12));
   assert(l.saber.style==style&&!l.saber.hilt[0]&&!l.saber.hilt[1]);
   assert(c.ps.fd.saberAnimLevelBase==style&&c.ps.fd.saberDrawAnimLevel==style);
   assert(c.ps.fd.saberAnimLevel==style&&!c.saberCycleQueue);
  }else{
   assert(c.ps.fd.saberAnimLevel==SS_FAST&&c.saberCycleQueue==SS_STRONG);
   if(test==3)assert(l.saber.known==14&&l.saber.style==SS_STRONG&&l.saber.hilt[0]==4&&l.saber.color[0]==5);
   else if(test==12)assert(l.saber.known==6&&l.saber.style==SS_FAST);
   else assert(!l.saber.known);
  }
 }
}
`;
fs.writeFileSync(out,s,{flag:'wx'});
