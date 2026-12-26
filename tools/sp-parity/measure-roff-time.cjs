// Diagnostic only. Do not shift the paired camera samples or change verdicts.
'use strict';
const fs=require('node:fs'),path=require('node:path');
const assert=require('node:assert/strict');
function* rows(file){
 const text=fs.readFileSync(file,'utf8').replace(/^\uFEFF/,'').trim();
 for(const l of text.split(/\r?\n/).slice(1))yield l.slice(1,-1).split('","').map(f=>f.replaceAll('""','"'));
}
function examine(dir,assets){
 const by=new Map();
 for(const [run,side,map,idx,id,n,approach,ch,t,owner,cmd] of rows(path.join(dir,'commands.csv'))){
  if(ch!=='camera')continue;
  const m=/^camera\( path, "([^"]+)"\)/i.exec(cmd);
  if(!m)continue;
  const key=[run,map,id,n].join('|'),clip='scripts/'+m[1].toLowerCase().replace(/\\/g,'/')+'.rof',data=assets.get(clip);
  if(!data)continue;
  if(!by.has(key))by.set(key,{run,map,id,n,clip,span:data.span,samples:new Map()});
  const c=by.get(key);
  if(c[side]!==undefined||c.clip!==clip)c.multiple=true;
  c[side]=+t;
 }
 for(const [run,map,id,n,t,...v] of rows(path.join(dir,'camera-samples.csv'))){
  const c=by.get([run,map,id,n].join('|'));
  if(c&&!c.multiple&&Number.isFinite(c.sp)&&Number.isFinite(c.nic))c.samples.set(+t,v.map(Number));
 }
 return [...by.values()].filter(c=>c.samples.size>0);
}
function report(c){
 const shifts=[-100,-50,0,50,100],stats=shifts.map(()=>[]);
 const wrap=n=>((n+180)%360+360)%360-180;
 const p90=a=>a.length?Number(a.sort((x,y)=>x-y)[Math.floor(.90*a.length)].toFixed(3)):'';
 for(const [t,row] of c.samples){
  const dt=t-c.sp;
  if(dt<200||dt>c.span-200)continue;
  const ns=shifts.map(s=>c.samples.get(dt+c.nic+s));
  if(ns.some(v=>!v))continue;
  for(let i=0;i<ns.length;++i){
   const b=ns[i],p=Math.hypot(...[1,2,3].map(j=>row[j]-b[j+7])),a=Math.max(...[4,5,6].map(j=>Math.abs(wrap(row[j]-b[j+7]))));
   assert(Number.isFinite(p)&&Number.isFinite(a));
   stats[i].push([p,a]);
  }
 }
 const pos=stats.map(a=>p90(a.map(v=>v[0]))),ang=stats.map(a=>p90(a.map(v=>v[1])));
 return [c.run,c.map,c.id,c.n,c.sp,c.nic,stats[0].length,...pos,...ang];
}
module.exports={examine,report};
if(require.main===module){
 const [out,...dirs]=process.argv.slice(2);
 assert(out&&dirs.length,'Use out.csv and one or more trigger reports.');
 const assets=new Map();
 for(const [,idx,file,pack,version,frames,ms,valid] of rows(path.join(__dirname,'camera-assets.csv'))){
  if(valid==='True')assets.set(file.toLowerCase(),{span:Number(frames)*Number(ms)});
 }
 const shifts=[-100,-50,0,50,100],data=dirs.flatMap(d=>examine(d,assets).map(report));
 const header=['Run','Map','Camera','Occurrence','SP command ms','NicJK command ms','Common samples',...['Position','Angles'].flatMap(label=>shifts.map(s=>label+' P90 at '+s+' ms'))];
 fs.writeFileSync(out,require('./speed-report.cjs').csv([header,...data]));
 console.log(data.length+' timed camera paths. No shift applied to the audit.');
}
