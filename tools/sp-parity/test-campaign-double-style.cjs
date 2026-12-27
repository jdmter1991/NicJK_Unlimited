// Compile the actual style handoff with deliberate NPC choices and missing players.
'use strict';
const fs=require('node:fs'),assert=require('node:assert/strict');
const [file,out]=process.argv.slice(2),src=fs.readFileSync(file,'latin1').replaceAll('\r','');
const i=src.indexOf('static void NPC_CampaignDoubleStyle('),j=src.indexOf('\n}',i);
assert(i>0&&j>i);
const start=src.indexOf('static void NPC_CampaignPlayerSabers(');
assert.match(src.slice(start,src.indexOf('\n}',start)),/NPC_CampaignDoubleStyle\( npc->client, player \);/);
const pre=[
 '#include <cassert>','#include <cstdio>','#include <cstring>',
 'enum {SS_NONE,SS_FAST,SS_MEDIUM,SS_STRONG,SS_DESANN,SS_TAVION,SS_DUAL,SS_STAFF,SS_NUM_SABER_STYLES};',
 'enum { CLASS_JEDI,CLASS_PLAYER };',
 'struct FD {int saberAnimLevelBase,saberAnimLevel,saberDrawAnimLevel;};',
 'struct gclient_t{int NPC_class;struct{FD fd;int weapon,saberHolstered;}ps;};',
 'static bool academy=false;bool G_CampaignIsAcademy(){return academy;}'
];
const test=[
 'int main(){ int n=0;',
 ' for(int a=0;a<2;a++)for(int c=0;c<2;c++)for(int absent=0;absent<2;absent++)',
 ' for(int old=0;old<SS_NUM_SABER_STYLES;old++)for(int style=-1;style<=SS_NUM_SABER_STYLES;style++){',
 '   academy=a;gclient_t player{CLASS_PLAYER,{{17,style,20},1,2}},actor{c,{{3,old,4},5,6}};',
 '   auto expect=actor,keep=player;',
 '   NPC_CampaignDoubleStyle(&actor,absent?nullptr:&player);',
 '   if(a&&c&&!absent&&!old&&style>SS_NONE&&style<SS_NUM_SABER_STYLES)expect.ps.fd={style,style,style};',
 '   assert(!std::memcmp(&expect,&actor,sizeof(actor)));assert(!std::memcmp(&keep,&player,sizeof(player)));n++;',
 ' }',
 ' std::printf("Verified %d cinematic player style combinations.\\n",n);',
 '}'
];
fs.writeFileSync(out,[...pre,src.slice(i,j+2),...test].join('\n')+'\n');
