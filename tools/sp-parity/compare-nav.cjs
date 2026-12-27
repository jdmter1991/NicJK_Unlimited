// Compare the same named actor's visits to a scripted point. The time
// interval covers sampled movement only, not the subsequent task signal.
'use strict';
const fs=require('node:fs'),assert=require('node:assert/strict');
const {csv}=require('./speed-report.cjs');
function visits(log){
 const result=new Map(),last=new Map(),counts=new Map();
 // Earlier NicJK drivers marked the mission menu as a camera lock too.
 // Bound the trace by the script commands so menu holds cannot create
 // phantom movements after the last shot.
 let active=false;
 for(const line of log.split(/\r?\n/)){
  if(/^DEBUG: .*?: camera\( (ENABLE|DISABLE) \); \[\d+\]$/.test(line)){
   active=line.includes('camera( ENABLE )');
   last.clear();
  }
  if(!active)continue;
  if(!line.startsWith('SPEED_NAV '))continue;
  const fields=line.trim().split(/\s+/);
  assert.equal(fields.length,20,line);
  const [time,id,actor,...a]=fields.slice(1).map((v,i)=>i===2?v.toLowerCase():Number(v));
  assert([time,id,...a].every(Number.isFinite),line);
  const dest=a.slice(7,10),key=[actor,...dest].join('|');
  let r=last.get(id);
  if(!r||r.key!==key||time-r.end>150||time<r.end){
   const visit=(counts.get(key)||0)+1;
   counts.set(key,visit);
   r={key,actor,dest,visit,start:time,end:time,walk:a[15],radius:a[10],max:0,distance:0,turn:0,n:0};
   last.set(id,r);result.set(key+'|'+visit,r);
  }
  if(r.n){
   r.distance+=Math.hypot(...r.xyz.map((x,i)=>x-a[i]));
   r.turn+=Math.abs(((a[6]-r.yaw+540)%360+360)%360-180);
  }
  r.xyz=a.slice(0,3);r.yaw=a[6];r.end=time;r.n++;
  r.max=Math.max(r.max,Math.hypot(a[3],a[4]));
  r.remaining=Math.hypot(...r.xyz.map((x,i)=>dest[i]-x));
 }
 return result;
}
function compare(a,b){
 const rows=[],summary=r=>r?[r.n,r.end-r.start,r.walk,r.radius,...[r.max,r.distance,r.remaining,r.turn].map(v=>+v.toFixed(2))]:Array(8).fill('');
 for(const key of new Set([...a.keys(),...b.keys()])){
  const x=a.get(key),y=b.get(key),r=x||y;
  rows.push([r.actor,...r.dest,r.visit,x&&y?y.end-y.start-(x.end-x.start):'',...summary(x),...summary(y)]);
 }
 return rows;
}
module.exports={visits,compare};
if(require.main===module){
 const [sp,nic,out]=process.argv.slice(2);
 const [a,b]=[sp,nic].map(f=>visits(fs.readFileSync(f,'utf8')));
 assert(a.size&&b.size,'Need navigation samples on both engines');
 const h=['Samples','Span ms','Walk speed','Radius','Peak XY speed','Distance','Final gap','Yaw travel'];
 const rows=compare(a,b);
 fs.writeFileSync(out,csv([['Actor','Goal X','Goal Y','Goal Z','Visit','NicJK minus SP ms',...['SP','NicJK'].flatMap(s=>h.map(k=>s+' '+k))],...rows]));
 console.log(rows.length,'visits,',rows.filter(r=>r[5]!=='').length,'paired');
}
