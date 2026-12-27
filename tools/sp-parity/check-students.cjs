// Check independently timed Academy students against the local map, IBI and
// animation definitions. Keep strict paired command counts in trigger-report.
'use strict';
const fs=require('node:fs'),path=require('node:path');
const {entities}=require('./speed-entities.cjs');
const {parse}=require('./scene-parse.cjs');
const {csv}=require('./speed-report.cjs');
const invariant=(ok,msg)=>{if(!ok)throw Error(msg)};
function definition(map,raw,scripts){
 invariant(/^academy[246]$/.test(map),'Unsupported assembly');
 const cast=entities(raw,map).filter(e=>e.classname==='npc_jedi'&&/^academy2\/studentspawn\d*$/.test(e.spawnscript));
 const tasks={},loop=[],script=parse(scripts['scripts/academy2/studentspawn5.ibi'],[]);
 const cfg=Buffer.from(scripts['models/players/_humanoid_'+map+'/animation.cfg'],'base64').toString('latin1');
 const durations={};
 for(const line of cfg.split(/\r?\n/)){
  const [name,first,num,repeat,fps]=line.trim().split(/\s+/);
  if(/^BOTH_CIN_\d+$/.test(name))durations[name]=(Number(num)-1)*Math.ceil(1000/Math.abs(Number(fps)));
 }
 let current,active=false;
 for(const [code,key,a,b] of script){
  if(code===41){current=key;continue}
  if(code===25){current=null;continue}
  if(code===27&&key===-1)active=true;
  if(code===26&&key==='SET_ANIM_BOTH'){
   if(current)tasks[current]=a;
   else if(active)loop.push({anim:a});
  }
  if(active&&code===42)loop.push({anim:tasks[key]});
  if(active&&code===23){
   const step=loop.at(-1);
   invariant(step&&!step.wait,'Unexpected wait');
   if(typeof key==='string'){
    invariant(tasks[key]===step.anim&&durations[step.anim]>0,'Missing task or animation duration '+key);
    step.wait={task:key,duration:durations[step.anim]};
   }else{
    invariant(Number.isFinite(a)&&b>a,'Unrecognized random wait');
    step.wait={min:a,max:b};
   }
  }
 }
 invariant(loop.length===6&&loop.every(s=>s.anim&&s.wait),'Missing loop steps');
 const intro=parse(scripts['scripts/'+map+'/intro.ibi'],[]);
 for(const e of cast){
  e.name=e.npc_targetname||'(null)';
  if(e.spawnscript==='academy2/studentspawn5'){
   e.loop=loop;
   // AFFECT may insert another task list or flush the student's idle loop.
   for(let i=0;i<intro.length;i++){
    const [cmd,name,mode]=intro[i];
    if(cmd!==19||name.toLowerCase()!==e.name)continue;
    const [next,key,value]=intro[i+1];
    if(mode===56&&key==='SET_WALKING')e.walk=true;
    if(mode===55&&next===23&&intro[i+2][0]===27)e.gaze=key;
    if(mode===55&&next===23&&intro[i+2][1]==='SET_LOOK_TARGET')
     e.turn=[key,intro[i+2][2],intro[i+3][1]];
    if(mode===55&&key==='SET_NO_ACROBATICS'&&intro[i+2][1]==='SET_ORIGIN')e.move=true;
   }
  }
  else{
   const a=parse(scripts['scripts/'+e.spawnscript+'.ibi'],[]).filter(q=>q[1]==='SET_ANIM_BOTH');
   invariant(a.length===1,'Unsupported student script '+e.spawnscript);
   e.pose=a[0][2];
  }
 }
 invariant(cast.some(e=>e.loop),'Missing map actors');
 return cast;
}
function audit(log,cast,frame=50){
 const events=new Map(),names=new Set(cast.map(c=>c.name));
 let end,start;
 for(const line of log.split(/\r?\n/)){
  const match=/^DEBUG: (.*?)\((\d+)\): (.*?); \[(\d+)\]$/.exec(line);
  if(!match)continue;
  const [,who,id,cmd,t]=match,ms=Number(t);
  if(cmd==='camera( ENABLE )'&&start===undefined)start=ms;
  if(cmd==='camera( DISABLE )'&&start!==undefined){end=ms;break}
  if(!names.has(who))continue;
  const a=/^set\( "SET_ANIM_(BOTH|LOWER|UPPER)", "([^"]+)" \)$/.exec(cmd),
    w=/^wait\(\s*(?:"([^"]+)"|(\d+))\s*\)$/.exec(cmd);
  const flag=/^set\( "(SET_LOOK_TARGET|SET_WALKING|SET_ANGLES|SET_ORIGIN)", "([^"]+)" \)$/.exec(cmd);
  if(!a&&!w&&!flag)continue;
  if(!events.has(id))events.set(id,{who,id,seq:[],flags:[]});
  const actor=events.get(id);
  invariant(actor.who===who,'Entity reused '+id);
  if(flag)actor.flags.push({key:flag[1],value:flag[2],ms});
  if(a)actor.seq.push({ms,anim:a[1]==='BOTH'?a[2]:a[1]+' '+a[2],waits:[]});
  // NicJK prints the same wait twice at the same instant.
  if(w&&actor.seq.length){
   const waits=actor.seq.at(-1).waits;
   const value=w[1]??Number(w[2]);
   if(!waits.some(q=>q.ms===ms&&q.value===value))waits.push({ms,value});
  }
 }
 invariant(end>start,'Missing complete assembly');
 const players=[...events.values()].filter(e=>e.seq.length&&e.seq[0].ms<=start);
 // Named actors bind individually. Anonymous actors bind by initial dispatch
 // order, before the first random wait can change the order of later events.
 const anonymous=players.filter(p=>p.who==='(null)');
 invariant(anonymous.length===cast.filter(e=>e.name==='(null)').length,'Missing or extra unnamed student');
 const used=new Set();
 const result=cast.map(e=>{
  const p=e.name==='(null)'?anonymous.shift():players.find(q=>q.who===e.name);
  invariant(p&&!used.has(p.id),'Missing or duplicate student at map entity '+e.id);
  used.add(p.id);
  const title='Map entity '+e.id+', runtime '+p.id+': ';
  let random=0,completed=0,maxDelta=0;
  if(!e.loop){
   invariant(p.seq[0].anim===e.pose,title+'wrong initial pose');
   if(e.name==='(null)')invariant(p.seq.length===1,title+'unexpected extra gesture');
  }else{
   const find=(key,value,since=0)=>p.flags.find(x=>x.key===key&&(value===undefined||x.value===value)&&x.ms>=since)?.ms;
   let stop=end;
   const resumes=new Map();
   if(e.walk){
    stop=find('SET_WALKING','true');
    invariant(stop>start&&stop<=end,title+'missing scripted departure');
   }
   if(e.gaze){
    const w=p.seq[0].waits[1];
    invariant(w?.value===e.gaze&&w.ms<=start,title+'missing inserted gaze loop');
    stop=w.ms;
   }
   if(e.turn){
    const [delay,who,duration]=e.turn;
    const at=find('SET_LOOK_TARGET',who),back=find('SET_LOOK_TARGET','NULL',at);
    const waits=p.seq.flatMap(q=>q.waits);
    const turn=waits.find(x=>x.value===delay&&at-x.ms>=delay&&at-x.ms<=delay+frame);
    invariant(turn&&waits.some(x=>x.ms===at&&x.value===duration)&&back-at>=duration&&back-at<=duration+frame,
     title+'missing or mistimed look at '+who);
    resumes.set(turn.ms,back);
   }
   if(e.move){
    const at=find('SET_ORIGIN');
    invariant(at>start&&at===find('SET_ANGLES'),title+'missing scripted move');
    resumes.set(at,at);
   }
   for(let i=0;i<p.seq.length;i++){
   const step=e.loop[i%e.loop.length],q=p.seq[i],next=p.seq[i+1];
   invariant(q.ms<=stop,title+'idle animation continued after scripted departure');
   invariant(step.anim===q.anim,title+'wrong animation '+(i+1)+' at '+q.ms);
   invariant(q.waits[0]?.ms===q.ms,title+'missing wait at '+q.ms);
   const v=q.waits[0].value;
   if(step.wait.task){
    invariant(v===step.wait.task,title+'wrong task at '+q.ms);
   }else{
    invariant(typeof v==='number'&&v>=step.wait.min&&v<=step.wait.max,title+'wait out of range at '+q.ms);
    random++;
   }
   const expected=step.wait.duration??v;
   let from=q.ms;
   for(const [at,back] of resumes){
    if(at<from||at>=(next?.ms??stop))continue;
    invariant(at-from<=expected+frame,title+'late interruption at '+at);
    if(!step.wait.task){
     invariant(q.waits.some(x=>x.ms===back&&x.value===v),title+'random wait changed on resume');
     from=back;
    }else if(back>from+expected)from=back-expected;
   }
   invariant(q.waits.slice(1).every(x=>x.ms>=stop||[...resumes].some(([at,back])=>x.ms>=at&&x.ms<=back)),
    title+'unexplained wait at '+q.ms);
   const delta=(next?.ms??stop)-from-expected;
   if(next){
    invariant(delta>=0&&delta<=frame,title+'wait completion offset '+delta+' ms at '+q.ms);
    completed++;maxDelta=Math.max(maxDelta,delta);
   }else invariant(delta<=frame,title+'stopped before the script relinquished the actor');
   }
  }
  return {entity:e.id,runtime:p.id,who:e.name,script:e.spawnscript,pose:p.seq[0].anim,
   steps:e.loop?p.seq.length:1,random,completed,maxDelta};
 });
 invariant(anonymous.length===0,'Extra unnamed student');
 return result;
}
module.exports={definition,audit};
if(require.main===module){
 const [folder,map,sp,nic,out]=process.argv.slice(2);
 const json=name=>JSON.parse(fs.readFileSync(path.join(folder,name+'.json'),'utf8'));
 const cast=definition(map,json('route-raw'),json('scene-raw'));
 const rows=[['Map','Engine','Map entity','Runtime ID','Name','Script','Initial pose','Checked animations','Random waits','Completed waits','Worst overshoot ms']];
 for(const [side,file] of [['sp',sp],['nic',nic]]){
  const checks=audit(fs.readFileSync(file,'utf8'),cast);
  for(const x of checks)rows.push([map,side,...Object.values(x)]);
  const sum=k=>checks.reduce((n,x)=>n+x[k],0);
  console.log(side,checks.length,'students',sum('steps'),'animation commands',sum('random'),'random waits',sum('completed'),'completions');
 }
 fs.writeFileSync(out,csv(rows));
}
