// Compare paired normal-speed single-camera recordings. Use the script's names,
// not entity numbers. Each turn and animation starts its own local clock.
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const wrap=a=>((a+540)%360+360)%360-180;
const dist=(a,b)=>Math.hypot(...a.map((v,i)=>v-b[i]));
const xyz=s=>s.split(',').map(Number);
function near(samples,time,limit=110){
 let best,dt=Infinity;
 for(const p of samples){
  const gap=Math.abs(p.t-time);
  if(gap<=limit&&gap<dt){best=p;dt=gap}
  if(p.t>time+limit)break;
 }
 return best;
}
function parse(log){
 const names=new Map(),actors=new Map(),events=new Map(),count=new Map();
 let start,end;
 for(const line of log.split(/\r?\n/)){
  const c=/^DEBUG: (.*?)\((\d+)\): (.*?);\s*\[(\d+)\]/.exec(line);
  if(c&&c[3]==='camera( ENABLE )'){assert.equal(start,undefined,'Pass only one camera at a time');start=+c[4]}
  if(c&&c[3]==='camera( DISABLE )'&&start!==undefined)end=+c[4];
  if(start===undefined||end!==undefined)continue;
  if(c){
   const name=c[1].toLowerCase();
   if(name&&name!=='(null)')names.set(name,c[2]);
   const cue=/^set\( "SET_(LOOK_TARGET|ANIM_BOTH|ANIM_UPPER|ANIM_LOWER)", "([^"]+)" \)/i.exec(c[3]);
   if(!cue)continue;
   const lane=name+'|'+cue[1],idx=(count.get(lane)||0)+1;
   count.set(lane,idx);
   if(idx>1)events.get(lane+'|'+(idx-1)).until=+c[4];
   events.set(lane+'|'+idx,{name,id:c[2],kind:cue[1],value:cue[2].toLowerCase(),t:+c[4]});
   continue;
  }
  const m=/^CAMPPOSE (\d+) (\d+) eyes=([-\d.,]+) yaw=([-\d.]+) pitch=([-\d.]+) hand=([-\d.,]+)/.exec(line);
  if(m){
   if(!actors.has(m[2]))actors.set(m[2],[]);
   actors.get(m[2]).push({t:+m[1],eye:xyz(m[3]),yaw:+m[4],pitch:+m[5],hand:xyz(m[6])});
  }
 }
 assert(Number.isFinite(start)&&end>start,'Incomplete camera');
 assert(actors.size,'No recorded poses');
 for(const e of events.values()){
  e.rel=e.t-start;e.until??=end;
  e.samples=(actors.get(e.id)||[]).filter(s=>s.t>=e.t&&s.t<e.until);
  e.targets=actors.get(names.get(e.value))||[];
 }
 return events;
}
function quantile(a,q){
 if(!a.length)return '';
 const b=[...a].sort((a,b)=>a-b),i=q*(b.length-1),lo=Math.floor(i);
 return (b[lo]+(b[Math.ceil(i)]-b[lo])*(i-lo)).toFixed(2);
}
function gaze(p,list){
 const other=near(list,p.t);
 if(!other)return;
 const [x,y,z]=other.eye.map((v,i)=>v-p.eye[i]);
 if(Math.hypot(x,y,z)<1)return;
 return Math.abs(wrap(Math.atan2(y,x)*180/Math.PI-p.yaw));
}
function compare(a,b){
 assert.equal(a.size,b.size,'Assignment counts differ');
 const rows=[['Actor','Command','Value','SP start ms','NicJK start ms','Duration ms','Sample pairs','Early yaw median delta','Settled yaw median delta','Settled yaw p90 delta','Settled pitch median delta','SP median yaw to target','NicJK median yaw to target','Target samples','Eye median units','Eye p90 units','Right hand median units','Right hand p90 units','Observation']];
 for(const [key,r] of a){
  const n=b.get(key);assert(n&&n.value===r.value,'Assignment differs for '+key);
  const duration=Math.min(r.until-r.t,n.until-n.t),early=[],yaw=[],pitch=[],eyes=[],hand=[],sp=[],nic=[];
  for(const s of r.samples){
   const t=s.t-r.t;if(t>=duration)continue;
   const v=near(n.samples,n.t+t,75);if(!v)continue;
   const delta=Math.abs(wrap(v.yaw-s.yaw));
   eyes.push(dist(s.eye,v.eye));hand.push(dist(s.hand,v.hand));
   if(t<600){early.push(delta);continue}
   yaw.push(delta);pitch.push(Math.abs(wrap(v.pitch-s.pitch)));
   if(r.kind!=='LOOK_TARGET')continue;
   const d=gaze(s,r.targets),e=gaze(v,n.targets);
   if(d!==undefined&&e!==undefined){sp.push(d);nic.push(e)}
  }
  const status=duration<=0?'superseded':!eyes.length?'no pair':yaw.length<3?'short sample':'measured';
  rows.push([r.name,r.kind,r.value,r.rel,n.rel,duration,eyes.length,quantile(early,.5),quantile(yaw,.5),quantile(yaw,.9),quantile(pitch,.5),quantile(sp,.5),quantile(nic,.5),sp.length,quantile(eyes,.5),quantile(eyes,.9),quantile(hand,.5),quantile(hand,.9),status]);
 }
 return rows;
}
if(require.main===module){
 const [sp,nic,dest]=process.argv.slice(2);
 const rows=compare(...[sp,nic].map(f=>parse(fs.readFileSync(f,'latin1'))));
 const file=path.resolve(dest);
 fs.mkdirSync(path.dirname(file),{recursive:true});
 fs.writeFileSync(file,rows.map(r=>r.map(x=>'"'+String(x).replaceAll('"','""')+'"').join(',')).join('\r\n')+'\r\n');
 console.log(rows.length-1,'paired assignments');
}
module.exports={wrap,parse,compare,near};
