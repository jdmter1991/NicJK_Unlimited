// Pass a checkout and an unused .cpp path. Compile with assertions on.
// Test the actual squad bookkeeping against removed or recycled entity slots.
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const [root,out]=process.argv.slice(2);
const read=name=>fs.readFileSync(path.join(root,'codemp/game',name+'.c'),'latin1').replaceAll('\r','');
const a=read('NPC_AI_Utils'),free=read('g_utils'),st=read('NPC_AI_Stormtrooper');
function part(src,first,last,n=0){
 const start=src.indexOf(first),end=src.indexOf(last,start);
 assert(start>=0&&end>start,first);return src.slice(start,end+n);
}
const fn=name=>part(a,name,'\n}',2);
const release=part(free,'if ( ed->neverFree )','// A scripted breakable');
assert.ok(release.includes('AI_DeleteSelfFromGroup( ed );'));
const leader=part(st,'if ( !AI_IsActiveGroupMember( group, group->commander ) )','AI_SetNewGroupCommander( group );','AI_SetNewGroupCommander( group );'.length);
assert.ok(st.indexOf(leader)<st.indexOf('if ( !group->commander || group->commander->NPC->rank'));
assert.equal(st.match(/!AI_IsActiveGroupMember\( group, member \)/g).length,2);
fs.writeFileSync(out,[
 '#include <cassert>','#include <cstring>','using qboolean=int;enum{qfalse,qtrue};',
 'struct AIGroupInfo_t;struct AI {int rank,squadState;AIGroupInfo_t *group;};',
 'struct gentity_t {bool inuse;int health;void *client;AI *NPC;struct{int number;}s;bool neverFree;}g_entities[8];',
 'struct AIGroupInfo_t {gentity_t *commander;struct{int number;}member[8];int numGroup,activeMemberNum,numState[3];};',
 fn('qboolean AI_IsActiveGroupMember('),fn('void AI_InsertGroupMember('),
 fn('void AI_SetNewGroupCommander('),fn('void AI_DeleteGroupMember('),fn('void AI_DeleteSelfFromGroup('),
 'void release(gentity_t *ed){',release,'*ed={};}',
 'void elect(AIGroupInfo_t *group){',leader,'}',
 'int prune(AIGroupInfo_t *group){int i;gentity_t *member;',
 part(a,'// Validate the slot before merging groups','//see if we should merge with another group'),
 'return qtrue;}',
 'int main(){AIGroupInfo_t g{},other{};AI ai[8]{};',
 'for(int i=1;i<=5;i++){ai[i].rank=i;g_entities[i]={true,100,&ai[i],&ai[i],{i},false};AI_InsertGroupMember(&g,&g_entities[i]);}',
 'assert(g.numGroup==5&&g.commander==g_entities+5);g.activeMemberNum=4;',
 'g_entities[5].neverFree=true;release(&g_entities[5]);assert(g.numGroup==5);',
 'g_entities[5].neverFree=false;release(&g_entities[5]);assert(g.numGroup==4&&g.commander==g_entities+4&&!ai[5].group);',
 'g_entities[4].NPC=nullptr;elect(&g);assert(g.commander==g_entities+3);',
 'g_entities[1].inuse=false;g_entities[3].health=0;AI_SetNewGroupCommander(&g);assert(g.commander==g_entities+2);',
 'assert(prune(&g)&&g.numGroup==1&&g.member[0].number==2);',
 'ai[2].group=&other;assert(!prune(&g));assert(g.numGroup==0&&!g.commander&&ai[2].group==&other);',
 'g_entities[4].NPC=&ai[4];g.commander=g_entities+5;AI_InsertGroupMember(&g,g_entities+4);assert(g.commander==g_entities+4);',
 'g_entities[4].client=nullptr;elect(&g);assert(!g.commander);assert(!prune(&g));}',
].join('\n')+'\n',{flag:'wx'});
