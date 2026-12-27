// Check the uninterrupted Wedge escape and the grounded portion of the
// second escape. Scripted jumps remain enabled. Other movement and timings
// are reported separately by the full camera and actor comparisons.
'use strict';
const assert=require('node:assert/strict');
const {recordings}=require('./replay-actors.cjs');
function check(log){
 const rows=[];
 for(const site of [60,61,62]){
  const pieces=log.split('QA_SITE '+site+';');
  assert.equal(pieces.length,2,'Need one full escape at site '+site);
  const scene=pieces[1].split('QA_SITE ')[0].split('camera( DISABLE');
  assert(scene.length>1,'No return from the escape at '+site);
  const t=scene[0],start=+t.match(/\[(\d+)\]/)[1];
  const cmds=Array.from(t.matchAll(/^DEBUG: npc_fakeplayer\((\d+)\): set\( "SET_(\w+)", "([^"]+)" \); \[(\d+)\]/gim),
   m=>({id:m[1],key:m[2].toLowerCase(),value:m[3].toLowerCase(),ms:+m[4]-start}));
  const take=(key,value)=>cmds.find(q=>q.key===key&&(value===undefined||q.value===value));
  const show=take('invisible','false'),hide=take('invisible','true'),saber=take('saberactive','false');
  const nav=take('navgoal','nav_escape'+(site-59)+'a'),turn=take('dyaw'),jump=take('behavior_state','bs_jump');
  assert(show&&nav&&turn&&saber&&hide,'Missing actor cue at '+site);
  assert(show.ms<=nav.ms&&nav.ms<turn.ms&&turn.ms<=saber.ms&&saber.ms<hide.ms);
  if(site>60)assert(jump&&jump.ms<=turn.ms,'Missing the scripted jump');
  assert(cmds.every(q=>q.id===show.id),'Actor changed in the shot');
  const samples=Array.from(t.matchAll(/^CAMPFRAME (\d+) (\d+) .*?pos=([-\d.,]+)/gm)).filter(m=>m[2]===show.id)
   .map(m=>({ms:+m[1]-start,xyz:m[3].split(',').map(Number)})).filter(q=>q.ms>=0&&q.ms<=hide.ms);
  assert(samples.length>25&&samples[0].ms<800&&samples.at(-1).ms>hide.ms-1000,'Incomplete actor samples at '+site);
  assert(samples.every(q=>q.xyz.length===3&&q.xyz.every(Number.isFinite)&&q.xyz[2]>300),'Actor fell below the escape route');
  const flat=site===61?samples.filter(q=>q.ms>=500&&q.ms<jump.ms-150):[];
  if(site===61){
   assert(flat.length>=20&&flat[0].ms<=750&&flat.at(-1).ms>jump.ms-500,'Missing the grounded portion');
   for(let i=1;i<flat.length;i++)assert(flat[i].ms-flat[i-1].ms<=250,'Gap in the grounded portion');
  }
  rows.push({site,turn:turn.ms,bladeOff:saber.ms,hidden:hide.ms,
   floor:flat.map(q=>q.xyz[2]),final:samples.at(-1).xyz});
 }
 return rows;
}
function compare(ref,nic){
 const a=check(ref),b=check(nic);
 const height=a[1].floor[0];
 for(const row of [a[1],b[1]])assert(row.floor.every(z=>Math.abs(z-height)<0.25),
  'An actor left the platform before the scripted jump at site 61');
 return b.map((r,i)=>({site:r.site,turnDeltaMs:r.turn-a[i].turn,bladeDeltaMs:r.bladeOff-a[i].bladeOff,
  hideDeltaMs:r.hidden-a[i].hidden,finalDistance:+Math.hypot(...r.final.map((v,k)=>v-a[i].final[k])).toFixed(2)}));
}
if(require.main===module){
 const [sp,nic=sp]=process.argv.slice(2);
 const log=(dir,side)=>recordings(dir,side).find(p=>p.rec.map==='t2_wedge')?.data;
 console.log(compare(log(sp,'sp'),log(nic,'nic')));
}
module.exports={check,compare};
