'use strict';
const {recordings}=require('./replay-actors.cjs');
const assert=require('node:assert/strict');
function measure(dir,side){
 const log=recordings(dir,side).find(p=>p.rec.map==='t2_wedge').data;
 const t=log.split('QA_SITE 62;')[1].split('QA_SITE ')[0],start=+t.match(/\[(\d+)\]/)[1];
 const cue=t.match(/^DEBUG: npc_fakeplayer\((\d+)\): set\( "SET_NAVGOAL", "nav_escape3a" \); \[(\d+)\]/mi);
 assert(cue);
 const elapsed=+cue[2]-start;
 const frames=Array.from(t.matchAll(/^CAMPFRAME (\d+) (\d+) .*?pos=([-\d.,]+) yaw=([-\d.]+)/gm))
  .filter(q=>q[2]===cue[1]).map(q=>({ms:+q[1]-start-elapsed,p:q[3].split(',').map(Number),yaw:+q[4]}));
 const ledge=frames.filter(q=>q.ms<0&&q.ms>=-500).at(-1);
 assert(ledge);
 const take=frames.findIndex(q=>q.ms>=0&&q.p[2]>ledge.p[2]+2);
 const down=frames.findIndex((q,i)=>i>take&&q.p[2]<ledge.p[2]-400);
 assert(take>=1&&down>take+6,'Insufficient airborne samples');
 const speeds=[];
 for(let i=take+1;i<=down;i++){
  const a=frames[i-1],b=frames[i],dt=b.ms-a.ms;
  assert(dt>0&&dt<=250);
  speeds.push(Math.hypot(b.p[0]-a.p[0],b.p[1]-a.p[1])*1000/dt);
 }
 const standing=frames.filter(q=>q.ms>=5500&&q.ms<=7400);
 assert(standing.length>=6);
 const last=standing.at(-1);
 const wait=frames.filter(q=>q.ms>=-6000&&q.ms<=-300);
 assert(wait.length>20&&wait[0].ms<-5500&&wait.at(-1).ms>-600);
 const headingError=Math.max(...wait.map(q=>Math.abs(((q.yaw+540)%360)-180)));
 return {elapsed,headingError,airStart:frames[take].ms,initial:Math.round(speeds[0]),end:Math.round(speeds.at(-1)),
  farthest:Math.max(...frames.slice(take).map(q=>q.p[0])),yaw:last.yaw,final:last.p};
}
module.exports={measure};
if(require.main===module){
 const [sp,...nic]=process.argv.slice(2);
 const ref=measure(sp,'sp');
 for(const [d,m] of [['SP',ref],...nic.map(d=>[d,measure(d,'nic')])]){
  console.log(d,m.elapsed,m.headingError,m.airStart,m.initial,m.end,m.farthest,m.yaw,
   Math.hypot(...m.final.map((v,i)=>v-ref.final[i])).toFixed(2));
 }
}
