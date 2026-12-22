// Compare the script clock with the first client sample of each new cinematic.
// The existing client trace emits a frame on a change of animation ID.
// A repeated assignment to an already playing ID needs a phase trace instead.
const fs=require('node:fs'),path=require('node:path');
const assert=require('node:assert/strict');
const {parse,wrap}=require('./compare-actor-paths.cjs');
function entry(log){
 const rows=[['Actor','Animation','Script ms','First match ms','Delay ms','First root frame','First torso frame','Type']];
 const events=parse(log),last=new Map();
 const data=[...log.matchAll(/^CAMPFRAME (\d+) (\d+) (\w+) ([-\d.]+) (\w+) ([-\d.]+)/gm)];
 for(const e of events.values()){
  if(e.kind!=='ANIM_BOTH')continue;
  const kind=e.rel===0?'opening':last.get(e.id)===e.value?'repeated':'new';
  last.set(e.id,e.value);
  const x=data.find(m=>m[2]===e.id&&+m[1]>=e.t&&+m[1]<e.until&&m[3].toLowerCase()===e.value&&m[5].toLowerCase()===e.value);
  rows.push([e.name,e.value,e.t,x?.[1]??'',x&&kind!=='repeated'?+x[1]-e.t:'',x?.[4]??'',x?.[6]??'',x?kind:'missing']);
 }
 return rows;
}
function yaw(samples,time){
 for(let i=1;i<samples.length;i++){
  const a=samples[i-1],b=samples[i];
  if(a.t<=time&&time<=b.t&&b.t>a.t&&b.t-a.t<=175){
   return wrap(a.yaw+wrap(b.yaw-a.yaw)*(time-a.t)/(b.t-a.t));
  }
 }
}
function pivot(sp,nic){
 const get=log=>[...parse(log).values()].find(e=>e.name==='npc_luke1'&&e.kind==='ANIM_BOTH'&&e.value==='both_cin_17');
 const a=get(sp),b=get(nic);
 assert(a&&b,'Expected Luke pivot in both scenes');
 const rows=[['Local time ms','SP yaw','NicJK yaw','Absolute yaw delta']];
 for(let dt=100;dt<Math.min(a.until-a.t,b.until-b.t);dt+=50){
  const u=yaw(a.samples,a.t+dt),v=yaw(b.samples,b.t+dt);
  if(u===undefined||v===undefined)continue;
  rows.push([dt,u.toFixed(2),v.toFixed(2),Math.abs(wrap(v-u)).toFixed(2)]);
 }
 assert(rows.length>10,'No contiguous pivot samples');
 return rows;
}
if(require.main===module){
 const [sp,nic,dir]=process.argv.slice(2);
 const s=fs.readFileSync(sp,'latin1'),m=fs.readFileSync(nic,'latin1');
 fs.mkdirSync(dir,{recursive:true});
 const csv=(name,rows)=>fs.writeFileSync(path.join(dir,name+'.csv'),rows.map(r=>r.join(',')).join('\r\n')+'\r\n');
 const frames=entry(m),turn=pivot(s,m);
 csv('clip-entry',frames);csv('luke-pivot',turn);
 const delays=frames.filter(x=>x[7]==='new').map(x=>x[4]);
 const errors=turn.slice(1).map(x=>+x[3]);
 const avg=x=>+(x.reduce((s,n)=>s+n,0)/x.length).toFixed(2);
 console.log('New clip delays',delays.join(','),'mean',avg(delays),'ms. Mean pivot yaw delta',avg(errors),'peak',Math.max(...errors));
}
module.exports={entry,yaw,pivot};
