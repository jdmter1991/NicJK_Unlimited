// Compare equivalent instants on rendered camera traces. Do not extrapolate,
// snap to the nearest shot, shift a trace to hide a delay, or count empty tests.
const fs=require('fs'),p=require('path');
const read=f=>fs.readFileSync(f,'utf8'),json=f=>JSON.parse(read(f));
function lines(d,side,map){
 for(const path of d.split(',').reverse()){
  let dir=p.join(path,side),index=p.join(dir,'steps.jsonl');
  if(!fs.existsSync(index))continue;
  const r=read(index).trim().split('\n').filter(Boolean).map(JSON.parse).reverse().find(r=>r.map===map&&r.status==='done');
  if(r)return read(p.join(dir,r.name));
 }
 return '';
}
function group(log,id){
 let start=log.indexOf('CAMQA_START_'+id+'"'),end=log.indexOf('CAMQA_STOP_'+id+'"',start);
 if(start<0||end<0)return '';
 return log.slice(start,end);
}
const wrap=a=>((a+180)%360+360)%360-180;
function parse(log,pathCuts){
 const clock=log.match(/^(?:CAMPCLOCK|SPCLOCK) map=(-?\d+)(?: server=(\d+))?/m);
 const server=Number(clock?.[2]??clock?.[1]),epoch=Number(clock?.[1]);
 const samples=[...log.matchAll(/^CAMPLENS (\d+) fov=([-\d.]+) origin=([-\d.]+),([-\d.]+),([-\d.]+) pitch=([-\d.]+) yaw=([-\d.]+)(?: roll=([-\d.]+))?/gm)].map(x=>[+x[1],...x.slice(2,8).map(Number),Number(x[8]||0)]);
 const cmd=[...log.matchAll(/camera\(\s*([A-Z]+)([^;\n]*)\);/g)].map(x=>[x[1],...(x[1]==='PATH'?[x[2].trim()]:[...x[2].matchAll(/-?\d+(?:\.\d+)?/g)].map(a=>+a[0]))]);
 const enable=Number(log.match(/camera\( ENABLE \); \[(\d+)\]/)?.[1]);
 const cuts=new Set();
 for(const m of log.matchAll(/camera\( (MOVE|PAN|ZOOM), [^;\n]*?, ([-.\d]+)\); \[(\d+)\]/g)){
  if(Number(m[2])===0&&Number(m[3])>enable)cuts.add(Number(m[3])-enable);
 }
 const pathJumps=[];
 if(pathCuts&&Number.isFinite(enable)){
  for(const [,file,stamp] of log.matchAll(/camera\( PATH,\s*"([^"]+)"\s*\); \[(\d+)\]/g)){
   const key='scripts/'+file.toLowerCase().replaceAll('\\','/').replace(/\.rof$/,'')+'.rof';
   if(!Object.hasOwn(pathCuts,key))continue;
   const offset=Number(stamp)-enable;
   if(!Array.isArray(pathCuts[key])||!pathCuts[key].every(x=>Number.isSafeInteger(x)&&x>=0))
    throw Error('Invalid camera cut index for '+key);
   for(const time of pathCuts[key])if(offset>=0)pathJumps.push(offset+time);
  }
 }
 return {epoch,server,cmd,samples,cuts:[...cuts],pathJumps,zoomStops:zoomStops(log)};
}
// A sample exactly on a cut is still a real measurement. Only interpolated
// samples with a bracket spanning a documented cut are undefined.
function acrossPathCut(v,dt){
 if(!v.pathJumps?.length)return;
 const t=v.server+dt,i=v.samples.findIndex(q=>q[0]>=t);
 if(i<1||v.samples[i][0]===t)return;
 const lo=v.samples[i-1][0]-v.server,hi=v.samples[i][0]-v.server;
 const cut=v.pathJumps.find(c=>lo<c&&hi>=c);
 if(cut!==undefined)return [cut,lo,hi];
}
function at(samples,t){
 const i=samples.findIndex(q=>q[0]>=t);if(i<0)return;
 const b=samples[i];if(b[0]===t)return b.slice(1);
 if(!i)return;
 const a=samples[i-1];if(b[0]-a[0]>160)return;
 return b.slice(1).map((v,j)=>a[j+1]+(j>=4?wrap(v-a[j+1]):v-a[j+1])*(t-a[0])/(b[0]-a[0]));
}
const rnd=x=>Number(x.toFixed(3));
function metrics(a,b,native=false,max=1400){
 const ticks=[],diffs=[],omitted=[];
 // All timed controls in the short fixture run on the ENABLE tick.
 // A chord between a moving frame and a held endpoint is not the path.
 const stops=native?[]:[...a.cmd,...b.cmd].filter(q=>['MOVE','PAN','ZOOM'].includes(q[0])&&q.at(-1)>0).map(q=>q.at(-1));
 const cuts=native?[...new Set([...(a.cuts||[]),...(b.cuts||[])])]:[...new Set(stops)];
 function crosses(c,dt){
  const ref=native?c.server:c.epoch;
  const i=c.samples.findIndex(q=>q[0]>=ref+dt);
  if(i<1||c.samples[i][0]===ref+dt)return false;
  return cuts.some(t=>c.samples[i-1][0]<ref+t&&c.samples[i][0]>=ref+t);
 }
 for(let dt=250;dt<=max;dt+=50){
  if(cuts.length&&(crosses(a,dt)||crosses(b,dt))){omitted.push(dt);continue}
  let x=at(a.samples,(native?a.server:a.epoch)+dt),y=at(b.samples,b.server+dt);
  if(!x||!y)continue;
  let d=x.map((v,j)=>Math.abs(j>=4?wrap(v-y[j]):v-y[j]));
  let err=[Math.hypot(...d.slice(1,4)),...d.slice(4),d[0]];
  if(!err.every(Number.isFinite))throw Error('Nonfinite');
  diffs.push(err);ticks.push([dt,...x.map(rnd),...y.map(rnd),...err.map(rnd)]);
 }
 const peak=diffs.length?diffs[0].map((q,i)=>rnd(Math.max(...diffs.map(r=>r[i])))):[null,null,null,null,null];
 return {ticks,peak,omitted};
}
function commands(a,b,want){
 if(a.length!==want.length||a.length!==b.length)return 'count';
 for(let i=0;i<a.length;i++){
  if(a[i][0]!==want[i]||a[i][0]!==b[i][0])return 'order';
  if(a[i].length!==b[i].length||a[i].slice(1).some((v,j)=>typeof v==='string'?v!==b[i][j+1]:Math.abs(a[i][0]==='PAN'&&j<3?wrap(v-b[i][j+1]):v-b[i][j+1])>.015))return 'arguments';
 }
 return 'match';
}
function test(s,sp,nic){
 const l=lines(sp,'sp',s.map),r=lines(nic,'nic',s.map),a=parse(group(l,s.id)),b=parse(group(r,s.id));
 const {ticks,peak,omitted}=metrics(a,b,false,s.shot?1400:400);
 const ops=commands(a.cmd,b.cmd,[...s.shots.map(q=>q.op),'DISABLE']);
 const model=[l,r].every(t=>t.includes('nicsithsidious_vanilla/default')&&t.includes('= "saber_sidious_hd"')&&t.includes('zzzsaber_sidious_hd.pk3'));
 let status=!a.samples.length||!b.samples.length?'missing':ops!=='match'||!model?'review':!s.shot?'transition':ticks.length<20?'sparse':peak[0]>1||Math.max(...peak.slice(1))>.15?'difference':'within';
 return {id:s.id,key:s.key,map:s.map,helper:s.helper,mode:s.mode,shot:s.shot,status,ops,model,sp:a.samples.length,nic:b.samples.length,spClock:a.epoch,nicClock:b.epoch,peak,ticks,omitted};
}
function csv(rows){return rows.map(r=>r.map(v=>'"'+String(v??'').replace(/"/g,'""')+'"').join(',')).join('\r\n')+'\r\n'}
function summary(data){
 console.log(data.reduce((o,r)=>(o[r.status]=(o[r.status]||0)+1,o),{}));
 for(const r of data.filter(r=>!['within','transition','missing'].includes(r.status)).slice(0,20))console.log(r.id,r.key,r.status,r.ops,r.model,r.peak.join('/'),r.ticks.length);
}
if(require.main===module){
 let [dir,sp,nic,out]=process.argv.slice(2);
 const starts=json(p.join(dir,'starts.json')),data=starts.map(s=>test(s,sp,nic));summary(data);
 if(out){
  fs.mkdirSync(out,{recursive:true});
  fs.writeFileSync(p.join(out,'comparison.json'),JSON.stringify(data));
  fs.writeFileSync(p.join(out,'starts.csv'),csv([['ID','Map','Script#instruction','Trigger','Delegated view','Result','Command list','Model and hilt','SP frames','NicJK frames','Samples','Position max','Pitch max','Yaw max','Roll max','FOV max'],...data.map(r=>[r.id,r.map,r.key,r.mode,r.helper,r.status,r.ops,r.model,r.sp,r.nic,r.ticks.length,...r.peak])]));
  const fields=['FOV','X','Y','Z','pitch','yaw','roll'];
  fs.writeFileSync(p.join(out,'frames.csv'),csv([['ID','Milliseconds',...fields.map(k=>'SP '+k),...fields.map(k=>'NicJK '+k),'Position error','Pitch error','Yaw error','Roll error','FOV error'],...data.flatMap(r=>r.ticks.map(t=>[r.id,...t]))]));
 }
}
// An SP zoom can finish between two logged frames. A straight chord over
// that interval would keep the lens moving after the actual stop. Accept
// a breakpoint only with an explicit same-tick start, the recorded SP
// client clock, and samples verifying both sides of the linear ramp.
function zoomStops(log){
 const result=[];
 if(!log.includes('SPCLOCK '))return result;
 let start=null,active=null,last=null;
 for(const line of log.split(/\r?\n/)){
  const cmd=/camera\( ZOOM, ([\d.]+), ([\d.]+)\); \[(\d+)\]/.exec(line);
  if(cmd){
   const [,angle,duration,time]=cmd;
   active=+duration>0&&start?.time===time?{from:start.value,to:+angle,duration:+duration}:null;
   start=+duration===0?{time,value:+angle}:null;
   last=null;continue;
  }
  if(!active)continue;
  if(/camera\( (?:ENABLE|DISABLE|PATH|ZOOM\w+)/.test(line)){active=last=null;continue}
  if(!line.startsWith('CAMPLENS '))continue;
  const m=/^CAMPLENS (\d+) fov=([\d.]+).*? zt=(\d+)\b/.exec(line);
  if(!m){active=last=null;continue}
  const t=+m[1],fov=+m[2],origin=+m[3],end=origin+active.duration;
  const expected=active.from+(active.to-active.from)*Math.min(1,(t-origin)/active.duration);
  if(t<origin||Math.abs(expected-fov)>.006||last&&(origin!==last.origin||t<=last.t)){
   active=last=null;continue;
  }
  if(t>=end){
   if(last&&last.t<end&&t>end&&t-last.t<=160)
    result.push({lo:last.t,hi:t,end,from:last.fov,to:active.to});
   active=last=null;
  }else last={t,fov,origin};
 }
 return result;
}
function viewAt(view,t){
 const values=at(view.samples,t);
 if(!values)return;
 const stop=view.zoomStops?.find(z=>z.lo<t&&t<z.hi);
 if(stop)values[0]=stop.from+(stop.to-stop.from)*Math.min(1,(t-stop.lo)/(stop.end-stop.lo));
 return values;
}
module.exports={lines,group,parse,metrics,test,summary,commands,csv,at,wrap,viewAt,zoomStops,acrossPathCut};
