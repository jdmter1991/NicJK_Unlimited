// Check random ICARUS idle loops against their own authored alternatives.
// A legal loop is not a camera timing pass or evidence of a rendered pose.
'use strict';
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const {parse}=require('./scene-parse.cjs'),{entities}=require('./speed-entities.cjs'),{csv}=require('./speed-report.cjs');
function program(commands){
 const tasks=new Map(),initial=[],loop=[];
 let inLoop=false,repeat;
 for(let i=0;i<commands.length;i++){
  const [op,name,a,b]=commands[i];
  if(op===41){
   assert(!inLoop);
   const action=commands[++i];
   assert.equal(action[1],'SET_ANIM_BOTH');
   assert.equal(commands[++i][0],25);
   tasks.set(name,action[2]);
  }else if(op===27){
   if(name===-1){assert(!inLoop);inLoop=true;continue;}
   assert(inLoop&&!repeat&&Number.isInteger(a)&&Number.isInteger(b)&&a>=0&&a<=b);
   repeat={min:a,max:b};
  }else if(op===25&&inLoop){
   if(!repeat)break;
   repeat=null;
  }else if(op===26&&name==='SET_ANIM_BOTH'){
   if(!inLoop){initial.push(a);continue;}
   assert.equal(commands[++i][1],'SET_ANIM_HOLDTIME_BOTH');
   const [wait,random,min,max]=commands[++i];
   assert(wait===23&&random>0&&Number.isFinite(min)&&max>min);
   loop.push({anim:a,min:1,max:1,range:[min,max]});
  }else if(op===42){
   assert(inLoop&&tasks.has(name));
   assert.deepEqual(commands[++i],[23,name]);
   loop.push({anim:tasks.get(name),wait:name,min:repeat?repeat.min:1,max:repeat?repeat.max:1});
  }
 }
 assert(!repeat&&(loop.length||initial.length));
 return {initial,loop};
}
function cast(map,raw,scripts){
 const ops=k=>parse(scripts['scripts/'+k+'.ibi'],[]);
 if(map==='t1_inter'){
  const code=ops('t1_inter/intermission'),i=code.findIndex(c=>c[0]===19&&c[1]==='sitter02');
  assert(i>0);
  return [{name:'sitter02',...program(code.slice(i+1))}];
 }
 assert.equal(map,'yavin1');
 const students=entities(raw,map).filter(e=>e.classname==='npc_jedi'&&/^yavin1\/jedi_stud_/.test(e.spawnscript));
 assert.equal(students.length,9);
 const intro=ops('yavin1/intro');
 return students.map(e=>{
  const name=e.npc_targetname,index=intro.findIndex(q=>q[0]===19&&q[1]===name&&q[2]===55);
  let inserted;
  if(index>=0){
   const [delay,pose,hold]=intro.slice(index+1,index+4);
   assert(delay[0]===23&&delay.length===2&&pose[1]==='SET_ANIM_BOTH'&&hold[1]==='SET_ANIM_HOLDTIME_BOTH');
   inserted={delay:delay[1],anim:pose[2]};
  }
  return {name,inserted,...program(ops(e.spawnscript))};
 });
}
function audit(log,{name,initial,loop,inserted}){
 const events=[];let id,end,started;
 let stoppedAt,poseAt,returned=false;
 for(const l of log.split(/\r?\n/)){
  const m=/^DEBUG: (.*?)\((\d+)\): (.*?); \[(\d+)\]$/.exec(l);
  if(!m)continue;
  const [_,actor,who,cmd,t]=m;
  if(cmd==='camera( ENABLE )')started=true;
  if(started&&(cmd==='camera( DISABLE )'||cmd==='remove("'+name+'")')){end=+t;break;}
  if(actor.toLowerCase()!==name)continue;
  if(id===undefined)id=who;
  assert.equal(who,id,'Different actor for '+name);
  const a=/^set\( "SET_ANIM_BOTH", "([^"]+)" \)$/.exec(cmd);
  const w=/^wait\((?:"([^"]+)"| (\d+) )\)$/.exec(cmd);
  if(a){
   if(inserted&&a[1]===inserted.anim){
    assert(poseAt===undefined&&+t-stoppedAt>inserted.delay&&+t-stoppedAt<=inserted.delay+50,'Wrong inserted wait for '+name);
    poseAt=+t;
   }else events.push({anim:a[1],t:+t});
  }
  if(w){
   const last=events.at(-1),v=w[1]??Number(w[2]);
   if(inserted&&v===inserted.delay){
    assert(stoppedAt===undefined||stoppedAt===+t);
    stoppedAt=+t;
    continue;
   }
   if(poseAt===+t&&last?.t!==poseAt){
    assert.equal(v,last?.wait,'Did not resume the original wait for '+name);
    returned=true;
    continue;
   }
   assert(last&&last.t===+t&&(last.wait===undefined||last.wait===v),'Unexpected wait on '+name);
   last.wait=v; // NicJK prints some wait commands twice.
  }
 }
 assert(id!==undefined&&end!==undefined,'Incomplete scene for '+name);
 if(inserted)assert(returned,'No return from the inserted task for '+name);
 assert.deepEqual(events.slice(0,initial.length).map(x=>x.anim),initial,'Initial pose of '+name);
 const actions=events.slice(initial.length);
 if(!loop.length){assert.equal(actions.length,0);return {id,assignments:initial.length,random:0,turns:0};}
 assert(actions.length>0&&loop.some(x=>x.min>0),'Empty loop for '+name);
 let stage=0,count=0,random=0,turns=0;
 for(const e of actions){
  let x=loop[stage];
  if(count===x.max||x.anim!==e.anim){
   assert(count>=x.min,'Too few repeats for '+name+' at '+e.t);
   do{
    if(++stage===loop.length){stage=0;turns++;}
    count=0;x=loop[stage];
   }while(x.min===0&&x.anim!==e.anim);
  }
  assert.equal(e.anim,x.anim,'Unexpected pose for '+name+' at '+e.t);
  assert(++count<=x.max,'Too many repeats for '+name);
  if(x.range){assert(e.wait>=x.range[0]&&e.wait<=x.range[1],'Wait outside script range for '+name);random++;}
  else assert.equal(e.wait,x.wait,'Wait task for '+name);
 }
 if(!inserted)assert(turns>0,'Missing a full loop for '+name);
 return {id,assignments:events.length+(inserted?1:0),random,turns};
}
if(require.main===module){
 const [folder,map,sp,nic,out]=process.argv.slice(2);
 const json=name=>JSON.parse(fs.readFileSync(path.join(folder,name+'.json'),'utf8'));
 const roles=cast(map,json('route-raw'),json('scene-raw'));
 const rows=[['Map','Engine','Actor','ID','Animation requests','Timed random waits','Loop restarts']];
 for(const [side,file] of [['sp',sp],['nic',nic]]){
  const log=fs.readFileSync(file,'utf8');
  for(const role of roles){
   const {id,assignments,random,turns}=audit(log,role);
   rows.push([map,side,role.name,id,assignments,random,turns]);
  }
 }
 fs.writeFileSync(out,csv(rows));
 console.log(map,roles.length,'roles per client',rows.slice(1).reduce((n,r)=>n+r[4],0),'animation requests checked');
}
module.exports={program,cast,audit};
