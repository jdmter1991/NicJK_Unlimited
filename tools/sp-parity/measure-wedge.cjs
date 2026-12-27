'use strict';
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const {recordings}=require('./replay-actors.cjs');
function get(dir,side){
 const shot=recordings(dir,side).find(p=>p.rec.map==='t2_wedge').data.split('QA_SITE 60;');
 assert.equal(shot.length,2);
 const s=shot[1].split('QA_SITE 61;')[0],time=+s.match(/\[(\d+)\]/)[1];
 const id=s.match(/npc_fakeplayer\((\d+)\): set\( "SET_NAVGOAL", "nav_escape1a"/i)[1];
 const turn=+s.match(/npc_fakeplayer\(\d+\): set\( "SET_DYAW".*; \[(\d+)\]/i)[1]-time;
 const samples=[];
 for(const m of s.matchAll(/^CAMPFRAME (\d+) (\d+) .*?pos=([-\d.,]+)/gm)){
  if(m[2]!==id)continue;
  const t=+m[1]-time,p=m[3].split(',').map(Number);
  if(t<0||t>turn+300)continue;
  const prev=samples.at(-1);
  if(prev&&prev.t===t)continue;
  assert(!prev||t>prev.t&&t-prev.t<=250);
  assert(p.length===3&&p.every(Number.isFinite));
  samples.push({t,p});
 }
 assert(samples.length>25&&samples[0].t<=200&&samples.at(-1).t>=turn-100);
 return {turn,samples};
}
function compare(ref,nic,first,last){
 const errors=[];
 for(const a of ref.samples){
  if(a.t<first)continue;
  if(a.t>last)break;
  const k=nic.samples.findIndex(b=>b.t>=a.t);
  if(k===0)continue;
  // After the turn we cannot extrapolate. Report truncated coverage.
  if(k<0)break;
  const b=nic.samples[k],c=nic.samples[k-1],f=(a.t-c.t)/(b.t-c.t);
  errors.push(Math.hypot(...a.p.map((x,j)=>x-(c.p[j]+f*(b.p[j]-c.p[j])))));
 }
 assert(errors.length>=25);
 return {turnDelta:nic.turn-ref.turn,samples:errors.length,mean:+(errors.reduce((a,b)=>a+b)/errors.length).toFixed(2),peak:+Math.max(...errors).toFixed(2)};
}
const [reference,...runs]=process.argv.slice(2);
const sp=get(reference,'sp');
const recordingsByRun=runs.map(dir=>get(dir,'nic'));
const first=Math.max(...recordingsByRun.map(r=>r.samples[0].t));
const last=Math.min(sp.turn,...recordingsByRun.map(r=>r.samples.at(-1).t));
for(const [i,r] of recordingsByRun.entries())console.log(path.basename(runs[i]),compare(sp,r,first,last));
