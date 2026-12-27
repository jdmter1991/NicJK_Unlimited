// Compare the script's target names with actual, time-paired head bolt samples.
// All target angles are relative to the sampled eye position in world space.
const fs=require('node:fs'),path=require('node:path');
const root=path.resolve(process.argv[2]||'.'),dir=path.join(root,'nic'),out=path.resolve(process.argv[3]||path.join(root,'report'));
fs.mkdirSync(out,{recursive:true});
const rows=[['Map','Step','Actor','Entity','Speaking cues','Speaking cues with face reads','Distinct voiced poses','Failed face reads','Eye closes','Eye opens','Hand samples','Max hand displacement','Root samples','Max root displacement']];
const looks=[['Map','Step','Actor','Entity','Target','Script ms','Target ID','Samples','Median absolute yaw error','Median absolute pitch error','Review']];
const speech=[['Map','Step','Actor','Entity','Voice','Script ms','Voiced face reads','Face poses','Review']];
const lighting=[['Map','Step','Actor','Entity','Script ms','Requested','Samples','Matching samples','Last state','Review']];
const kit=require('./route-equipment.cjs'),equipment=[kit.header];
const clocks=[['Map','Step','Session minus map ms','Review']];
const quote=x=>{let s=String(x??'').replace(/[\r\n]/g,' ');if(/^[=@+-]/.test(s)&&!Number.isFinite(Number(s)))s="'"+s;return '"'+s.replaceAll('"','""')+'"'};
const csv=(name,data)=>fs.writeFileSync(path.join(out,name+'.csv'),data.map(r=>r.map(quote).join(',')).join('\r\n')+'\r\n');
const pos=s=>s.split(',').map(Number),wrap=a=>((a%360+540)%360)-180;
const dist=(a,b)=>Math.hypot(...a.map((x,i)=>x-b[i]));
const maxTravel=arr=>arr.length>1?arr.reduce((v,p)=>Math.max(v,dist(p,arr[0])),0).toFixed(2):'';
const median=a=>{if(!a.length)return '';const b=a.slice().sort((x,y)=>x-y);return ((b[Math.floor(b.length/2)]+b[Math.floor((b.length-1)/2)])/2).toFixed(1)};
function analyze(r,log){
 const actors=new Map(),names=new Map(),turns=[],lights=[];
 const actor=id=>{
  if(!actors.has(id))actors.set(id,{id,name:'',lines:[],reads:0,failed:0,closed:0,opened:0,poses:[],roots:[],face:new Set()});
  return actors.get(id);
 };
 let inCamera=false,seq=0;
 for(const line of log.split(/\r?\n/)){
  const cmd=line.match(/^DEBUG: (.*?)\((\d+)\): (.*?);\s*\[(\d+)\]/);
  if(cmd&&cmd[1]&&cmd[1]!=='(null)'){
   const a=actor(cmd[2]);a.name=cmd[1];names.set(a.name.toLowerCase(),a.id);
  }
  if(line.includes(': camera( ENABLE )')){if(!inCamera)seq++;inCamera=true}
  if(line.includes(': camera( DISABLE )')){
   inCamera=false;
   for(const a of actors.values()){a.current=null;a.turn=null;a.look=null;a.light=null}
  }
  if(!inCamera)continue;
  if(cmd){
   const a=actor(cmd[2]),look=cmd[3].match(/^set\( "SET_LOOK_TARGET", "([^"]+)" \)/i);
   if(look){
    a.turn=null;a.look=null;
    if(!/^(?:null|none)$/i.test(look[1])){a.turn={a,target:look[1],t:+cmd[4],samples:[]};turns.push(a.turn)}
   }
   const light=cmd[3].match(/^set\( "SET_MORELIGHT", "(true|false)" \)/i);
   if(light){a.light={a,t:+cmd[4],expected:light[1].toLowerCase()==='true'?1:0,samples:[]};lights.push(a.light)}
   const sound=cmd[3].match(/^sound\("CHAN_VOICE[^"]*", "([^"]+)"/i);
   if(sound){a.current={name:sound[1].split('/').pop(),t:+cmd[4],reads:0,face:new Set()};a.lines.push(a.current)}
   continue;
  }
  let m=line.match(/^CAMPFACE (\d+) actor=(\d+) voice=(-?\d+) anim=(\w+) read=(\d+)/);
  if(m){
   const a=actor(m[2]);if(!+m[5])a.failed++;
   if(+m[5]&&+m[3]>0&&/^FACE_TALK[1-4]$/.test(m[4])){
    a.reads++;a.face.add(m[4]);if(a.current){a.current.reads++;a.current.face.add(m[4])}
   }
   continue;
  }
  m=line.match(/^CAMPEYES \d+ actor=(\d+) closed=(\d+)/);
  if(m){const a=actor(m[1]);if(+m[2])a.closed++;else a.opened++;continue}
  m=line.match(/^CAMPFRAME \d+ (\d+) .*?pos=([-\d.,]+)/);
  if(m){
   const a=actor(m[1]),bit=line.match(/ morelight=([01])\b/);
   a.roots.push(pos(m[2]));if(a.light&&bit)a.light.samples.push(+bit[1]);continue
  }
  m=line.match(/^CAMPLOOK (\d+) (\d+) target=(-?\d+)/);
  if(m){actor(m[2]).look={t:+m[1],target:m[3]};continue}
  m=line.match(/^CAMPPOSE (\d+) (\d+) eyes=([-\d.,]+) yaw=([-\d.]+) pitch=([-\d.]+) hand=([-\d.,]+)/);
  if(m){
   const a=actor(m[2]),p={seq,t:+m[1],eyes:pos(m[3]),yaw:+m[4],pitch:+m[5],hand:pos(m[6]),look:a.look};
   a.poses.push(p);if(a.turn)a.turn.samples.push(p);
  }
 }
 for(const {a,t,expected,samples} of lights){
  const good=samples.filter(v=>v===expected).length;
  const state=!samples.length?'not recorded':samples.at(-1)!==expected?'inspect state':good!==samples.length?'transition':'observed';
  lighting.push([r.map,r.idx,a.name,a.id,t,expected,samples.length,good,samples.at(-1)??'',state]);
 }
 for(const a of actors.values()){
  if(!a.name||(!a.lines.length&&!a.poses.length&&!a.roots.length))continue;
  const hand=a.poses.map(x=>x.hand).filter(v=>v.some(Boolean));
  rows.push([r.map,r.idx,a.name,a.id,a.lines.length,a.lines.filter(l=>l.reads).length,a.face.size,a.failed,a.closed,a.opened,hand.length,maxTravel(hand),a.roots.length,maxTravel(a.roots)]);
  for(const l of a.lines)speech.push([r.map,r.idx,a.name,a.id,l.name,l.t,l.reads,[...l.face].sort().join(' '),l.reads?'observed':'no voiced sample']);
 }
 for(const {a,target,t,samples} of turns){
  const id=names.get(target.toLowerCase()),other=actors.get(id),y=[],p=[];
  let wrong=0,tracked=0;
  for(const s of samples){
   if(s.t-samples[0].t<600||!s.look||s.t-s.look.t>400||!id)continue;
   if(s.look.target!==id){wrong++;continue}
   tracked++;
   const near=other.poses.filter(o=>o.seq===s.seq&&Math.abs(o.t-s.t)<=125).sort((a,b)=>Math.abs(a.t-s.t)-Math.abs(b.t-s.t))[0];
   if(!near)continue;
   const [dx,dy,dz]=near.eyes.map((v,i)=>v-s.eyes[i]);
   if(Math.hypot(dx,dy,dz)<1)continue;
   y.push(Math.abs(wrap(Math.atan2(dy,dx)*180/Math.PI-s.yaw)));
   p.push(Math.abs(wrap(-Math.atan2(dz,Math.hypot(dx,dy))*180/Math.PI-s.pitch)));
  }
  const state=wrong>tracked&&wrong>=3?'inspect target':y.length<3?'insufficient samples':Number(median(y))>35||Number(median(p))>30?'inspect aim':'tracked';
  looks.push([r.map,r.idx,a.name,a.id,target,t,id??'',y.length,median(y),median(p),state]);
 }
}
// Conveyor commands can precede the camera and come into view much
// later. Match in log order, not by comparing server and client clocks.
const shaders=[['Map','Command step','Target','Entity','Server ms','Disabled','Render step','Client ms','Brush','Shader offset (s)','Review']];
const pending=new Map();
let activeMap='';
for(const line of fs.readFileSync(path.join(dir,'attempts.jsonl'),'utf8').trim().split('\n').filter(Boolean)){
 const r=JSON.parse(line),log=fs.readFileSync(path.join(dir,'step-'+r.idx+'.log'),'latin1');
 if(r.cam){
  const clock=require('./route-clock.cjs').sampleClock(log);
  clocks.push([r.map,r.idx,clock.offset,clock.status]);
  if(clock.ok){analyze(r,log);equipment.push(...kit.equipment(r,log))}
  else console.warn(r.map,r.idx,clock.status);
 }
 if(activeMap!==r.map||r.method==='entry'||!r.ready)pending.clear();
 activeMap=r.map;
 for(const s of log.split(/\r?\n/)){
  const command=s.match(/^DEBUG: (.*?)\((\d+)\): set\( "SET_DISABLE_SHADER_ANIM", "(true|false)" \); \[(\d+)\]/i);
  if(command){
   const [,name,id,state,time]=command;
   const row=[r.map,r.idx,name,id,time,Number(state.toLowerCase()==='true'),'','','','','no draw observed'];
   shaders.push(row);pending.set(id,row);
   continue;
  }
  const draw=s.match(/^CAMPSHADER (\d+) entity=(\d+) model=(\d+) disabled=([01]) offset=([-\d.]+)$/);
  if(!draw)continue;
  const [,time,id,model,disabled,offset]=draw,row=pending.get(id);
  if(!row)continue;
  const ok=Number(disabled)===row[5]&&Math.abs(Number(offset)-(row[5]?Number(time)*.001:0))<.001;
  row.splice(6,5,r.idx,time,model,offset,ok?'observed':'inspect shader time');
  pending.delete(id);
 }
}
csv('shader-review',shaders);
csv('equipment',equipment);
csv('clocks',clocks);
csv('actors',rows);csv('gaze',looks);csv('speech',speech);csv('lighting',lighting);
console.log('Actors',rows.length-1,'gaze cues',looks.length-1,'speech cues',speech.length-1);
