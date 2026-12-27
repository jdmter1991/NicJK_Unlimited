// Compare the opening orientation and measured travel against a probed SP run.
// Use the first frame from each client, then compare the same script intervals.
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const {parse,compare,wrap}=require('./compare-actor-paths.cjs');
const dist=(a,b)=>Math.hypot(...a.map((v,i)=>v-b[i]));
const maxTravel=a=>Math.max(...a.map(p=>dist(p,a[0])));
function sample(log){
 const cues=parse(log),actors=new Map();
 for(const role of ['luke','jaden','kyle']){
  const name='npc_'+role+'1',entry=cues.get(name+'|ANIM_BOTH|1');
  assert(entry&&entry.rel===0,'Missing opening role '+name);
  const frames=[];
  const end=Number(log.match(/: camera\( DISABLE \); \[(\d+)\]/)[1]);
  for(const m of log.matchAll(/^CAMPFRAME (\d+) (\d+) .*?pos=([-\d.,]+) yaw=([-\d.]+)/gm))
   if(m[2]===entry.id&&+m[1]>=entry.t&&+m[1]<end)frames.push({t:+m[1],root:m[3].split(',').map(Number),yaw:+m[4]});
  const poses=[...cues.values()].filter(e=>e.id===entry.id&&e.kind==='ANIM_BOTH').flatMap(e=>e.samples);
  assert(poses.length>=100&&frames.length>=100,'Missing samples for '+role);
  assert(poses[0].t-entry.t<=500&&frames[0].t-entry.t<=500,'Missing first half second for '+role);
  actors.set(role,{yaw:frames[0].yaw,first:poses[0],root:frames[0].root,t:poses[0].t-entry.t,
    travel:maxTravel(frames.map(f=>f.root)),gesture:maxTravel(poses.map(p=>p.hand))});
 }
 return {cues,actors};
}
function checks(sp,nic,strict){
 const rows=[['Actor','First SP pose ms','First NicJK pose ms','SP facing','NicJK facing','Facing delta degrees','First eye distance units','First root distance units','SP root travel','NicJK root travel','SP hand travel','NicJK hand travel']];
 const cues=compare(sp.cues,nic.cues).slice(1);
 assert.equal(cues.filter(x=>x[1]==='ANIM_BOTH').length,15);
 assert.equal(cues.filter(x=>x[1]==='LOOK_TARGET').length,21);
 for(const [role,p] of sp.actors){
  const n=nic.actors.get(role),yaw=Math.abs(wrap(n.yaw-p.yaw)),eye=dist(n.first.eye,p.first.eye),root=dist(n.root,p.root);
  rows.push([role,p.t,n.t,p.yaw,n.yaw,yaw,eye,root,p.travel,n.travel,p.gesture,n.gesture].map(v=>typeof v==='number'?v.toFixed(2):v));
  if(!strict)continue;
  assert(yaw<1&&eye<2&&root<1,'Opening placement mismatch for '+role);
  if(role==='kyle')assert(n.travel<1&&Math.abs(n.gesture-p.gesture)<3,'Stationary root or seated gesture mismatch');
  else assert(n.travel>150,'Missing exit for '+role);
 }
 return rows;
}
if(require.main===module){
 const [sp,nic,report,mode]=process.argv.slice(2);
 const rows=checks(...[sp,nic].map(x=>sample(fs.readFileSync(x,'latin1'))),mode!=='--baseline');
 fs.mkdirSync(path.dirname(report),{recursive:true});
 fs.writeFileSync(report,rows.map(r=>r.join(',')).join('\r\n')+'\r\n');
 console.log('Recorded opening and movement for all three roles.');
}
module.exports={sample,checks};
