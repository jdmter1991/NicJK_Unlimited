// Read in emitted order, even when a map change resets the client clock.
const fs=require('node:fs'),path=require('node:path');
const src=path.resolve(process.argv[2]||'.'),out=path.resolve(process.argv[3]||path.join(src,'report'));
fs.mkdirSync(out,{recursive:true});
const rows=[['Map','Step','Actor','ID','Server ms','Track','Requested','First client ms','Last client ms','Samples','Sampled legs and torso','Same tick','Status']];
const angles=[['Map','Step','Actor','ID','Server ms','Requested yaw','First yaw','Best difference','Samples','Review']];
function analyze(log,map,index){
 const turns=[],pending=new Map();
 const active=new Map(),assignments=[],removed=new Map();let inCamera=false;
 for(const s of log.split(/\r?\n/)){
  if(s.includes(': camera( ENABLE )'))inCamera=true;
  if(s.includes(': camera( DISABLE )')){
   const at=s.match(/\[(\d+)\]\s*$/)?.[1];
   for(const a of new Set(active.values()))if(a.time===at)a.events.add('camera disabled');
   inCamera=false;active.clear();pending.clear();removed.clear();
  }
  if(!inCamera)continue;
  const removal=s.match(/^DEBUG: .*?: remove\(\s*"([^"]+)"\s*\); \[(\d+)\]/);
  if(removal){
   const who=removal[1].toLowerCase(),time=removal[2];
   removed.set(who,time);
   for(const a of new Set(active.values()))if(a.time===time&&a.actor.toLowerCase()===who)a.events.add('remove requested');
  }
  const facing=s.match(/^DEBUG: (.*?)\((\d+)\): set\( "SET_ANGLES", "[-\d.]+ ([-\d.]+) [-\d.]+" \); \[(\d+)\]/);
  if(facing){
   const [,actor,id,yaw,time]=facing;
   const change={actor,id,yaw:+yaw,time,values:[]};
   pending.set(id,change);turns.push(change);
  }
  const reset=s.match(/^DEBUG: .*?\((\d+)\): set\( "SET_(?:DYAW|VIEWTARGET|NAVGOAL|VIEWENTITY)"/);
  if(reset)pending.delete(reset[1]);
  const yaw=s.match(/^CAMPFRAME \d+ (\d+) .*? yaw=([-\d.]+)/);
  if(yaw&&pending.has(yaw[1])){
   const request=pending.get(yaw[1]);
   request.values.push(Number(yaw[2]));
   if(request.values.length>=4)pending.delete(yaw[1]);
  }
  const release=s.match(/^DEBUG: .*?\((\d+)\): set\( "SET_ANIM_HOLDTIME_(BOTH|UPPER|LOWER)", "0(?:\.0+)?" \); \[(\d+)\]/);
  if(release){
   for(const part of ['LOWER','UPPER'])if(release[2]==='BOTH'||release[2]===part){
    const activeCue=active.get(release[1]+'/'+part);
    if(activeCue?.time===release[3])activeCue.immediateRelease=true;
   }
  }
  const cue=s.match(/^DEBUG: (.*?)\((\d+)\): set\( "SET_ANIM_(BOTH|UPPER|LOWER)", "(\w+)" \); \[(\d+)\]/);
  if(cue){
   const [,actor,id,track,anim,time]=cue;
   const obj={actor,id,track,anim:anim.toUpperCase(),time,frames:[],events:new Set()};
   if(removed.get(actor.toLowerCase())===time)obj.events.add('remove requested');
   for(const part of ['LOWER','UPPER'])if(track==='BOTH'||track===part){
    const key=id+'/'+part,before=active.get(key);
    if(before?.time===time)before.events.add(part+' reassigned to '+obj.anim);
    active.set(key,obj);
   }
   assignments.push(obj);continue;
  }
  const m=s.match(/^CAMPFRAME (\d+) (\d+) (\w+) \S+ (\w+) /);
  if(!m)continue;
  const [,client,id,legs,torso]=m;
  const lo=active.get(id+'/LOWER'),hi=active.get(id+'/UPPER');
  for(const a of new Set([lo,hi]))if(a){
   const match=(a!==lo||a.anim===legs)&&(a!==hi||a.anim===torso);
   a.frames.push({ms:+client,legs,torso,match});
  }
 }
 for(const {actor,id,time,yaw,values} of turns){
  const delta=Math.min(...values.map(v=>Math.abs(((v-yaw)%360+540)%360-180)));
  angles.push([map,index,actor,id,time,yaw,values[0]??'',values.length?delta.toFixed(2):'',values.length,delta<=2?'observed':values.length<2?'insufficient samples':'inspect heading']);
 }
 for(const a of assignments){
  const n=a.frames.length,first=a.frames[0]?.ms,last=a.frames.at(-1)?.ms;
  const seen=[...new Set(a.frames.map(f=>f.legs===f.torso?f.legs:f.legs+'/'+f.torso))];
  const state=a.frames.some(f=>f.match)?'observed':a.immediateRelease?'released in same tick':n<2||last-first<300?'insufficient samples':'inspect pose';
  const actor=/^[=+@-]/.test(a.actor)?"'"+a.actor:a.actor;
  rows.push([map,index,actor,a.id,a.time,a.track,a.anim,first,last,n,seen.join(' | '),[...a.events].join(' | '),state]);
 }
}
if(fs.statSync(src).isFile())analyze(fs.readFileSync(src,'latin1'),path.basename(src),0);
else{
 const base=path.join(src,'nic');
 for(const line of fs.readFileSync(path.join(base,'attempts.jsonl'),'utf8').trim().split('\n').filter(Boolean)){
  const r=JSON.parse(line);
  if(r.cam)analyze(fs.readFileSync(path.join(base,'step-'+r.idx+'.log'),'latin1'),r.map,r.idx);
 }
}
fs.writeFileSync(path.join(out,'pose-review.csv'),rows.map(r=>r.map(v=>'"'+String(v??'').replaceAll('"','""')+'"').join(',')).join('\r\n')+'\r\n');
fs.writeFileSync(path.join(out,'heading-review.csv'),angles.map(r=>r.map(v=>'"'+String(v??'').replaceAll('"','""')+'"').join(',')).join('\r\n')+'\r\n');
console.log(rows.slice(1).reduce((a,r)=>{const k=r.at(-1);a[k]=(a[k]||0)+1;return a},{}));
