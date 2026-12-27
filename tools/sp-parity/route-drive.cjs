// Per-client driver. Send only local game console commands via the isolated homepath.
const fs=require('node:fs'),path=require('node:path');
const [run,side,game,rate,mode,only,pid]=process.argv.slice(2),speed=Number(rate);
if(!['sp','nic'].includes(side)||!Number.isInteger(speed)||speed<1||speed>6)throw Error('engine/speed');
const file=n=>path.join(game,n),log=file('qconsole.log'),out=path.join(run,side),results=path.join(out,'attempts.jsonl');
const plan=JSON.parse(fs.readFileSync(path.join(run,'route-plan.json')));
const selected=only==='all'?plan.maps:only.split(',').map(k=>plan.maps.find(m=>m.map===k));
if(!selected.length||selected.some(m=>!m||!/^[a-z0-9_]+$/.test(m.map)))throw Error('Unknown map');
const steps=[];
const door=mode==='door',dark=mode==='dark'||door;
if((dark||door)&&(speed!==1||selected.length!==1||selected[0].map!=='kor1'))throw Error('Use '+mode+' only with kor1 at 1x');
const conveyors={
 t3_stamp:['setviewpos -7632 -960 165 90','wait 30','noclip','wait 90','setviewpos -7632 -960 -190 90'],
 taspir2:['setviewpos -3264 888 1700 180','wait 60','noclip','wait 6','setviewpos -5760 3780 1700 -90']
};
if(mode==='conveyors'&&(speed!==1||selected.some(m=>!conveyors[m.map])))throw Error('Use conveyors only at 1x on t3_stamp and/or taspir2');
for(const m of selected){
 const push=(list)=>{for(const s of list){
   if(!/^(?:setviewpos -?\d+ -?\d+ -?\d+ 0|use [\w.-]+|runscript [\w./-]+(?: [\w./-]+)?)$/.test(s.cmd)||s.cmd.includes('..'))throw Error('Invalid scene command');
   const wallSwitch=m.map==='hoth2'&&s.script==='common/switch_once_doorcam';
   steps.push({map:m.map,script:s.script,method:wallSwitch?'switch':s.mode,cmd:s.cmd,requires:s.requires||[]});
 }};
 steps.push({map:m.map,method:'entry',script:m.scenes.filter(s=>s.mode==='entry').map(s=>s.script).join('|')});
 if(dark)steps.at(-1).script='kor1/encounter1_d';
 if(dark&&!door)continue;
 if(door){
  // Cross the authored npc15, npc16 and npc17 trigger volumes. Send the
  // two breakable targets' uses to the original counter in the same game.
  const cmds=['setviewpos -1256 -32 -3992 0','wait 36','setviewpos 192 -32 -3670 0','wait 36',
   'setviewpos 992 -32 -3670 0','wait 50','use exitdoor_counter','wait 15','use exitdoor_counter'];
  steps.push({map:m.map,method:'door',script:'kor1/camera_door',cmd:cmds.join('\n')});
  continue;
 }
 if(mode==='conveyors'){
  steps.push({map:m.map,script:m.map==='t3_stamp'?'t3_stamp/crane_move':'taspir2/gauntlet',method:'conveyor',cmd:conveyors[m.map].join('\n')});
  continue;
 }
 if(mode==='entry')continue;
 const checkpoints=m.scenes.filter(s=>!['entry','alternate'].includes(s.mode));
 const end=s=>/\/(?:end|outro|lightsideend|darksideend|theclosing|preoutro)/.test(s.script);
 const ord=s=>end(s)?8:/tauntingalora/.test(s.script)?Number(s.script.slice(-1)):4;
 push(checkpoints.sort((a,b)=>ord(a)-ord(b)));
}
let idx=fs.existsSync(results)?fs.readFileSync(results,'utf8').trim().split('\n').filter(Boolean).length:0;
const saved=fs.existsSync(results)?fs.readFileSync(results,'utf8').trim().split('\n').filter(Boolean).map(s=>JSON.parse(s)):[];
const needsPrep=s=>s.method!=='entry'&&((s.requires||[]).length||s.method==='isolated'||s.method==='owner'||(s.script==='vjun3/bossintro_cams'&&(mode!=='route'||speed!==1)));
function action(s){
 // Hoth 2 has an unnamed switch. Running its script on the player loses
 // the authored target and PARM values. Use the actual switch instead.
 if(s.map==='hoth2'&&s.script==='common/switch_once_doorcam'){
  // The SP command subtracts 25 from the requested Z before teleport.
  if(side==='sp')return ['setviewpos 6440 -3456 1469 0','wait 36','viewpos','screenshot hothpanel','+use','wait 12','-use'].join('\n');
  return ['setviewpos 6440 -3456 1444 0','wait 20','+use','wait 12','-use'].join('\n');
 }
 // Follow the recorded last-door approach. Directly using the camera
 // runner bypasses the doors, room triggers and setup of the actors.
 if(s.script==='vjun3/bossintro_cams')return ['noclip','wait 20','setviewpos -10365 -1700 4030 -90','wait 20','noclip','wait 50','setviewpos -10365 -1633 4030 -90','wait 150','runscript run_unlock_lastdoor vjun3/unlock_lastdoor','wait 100','setviewpos -10368 -1828 4030 -90'].join('\n');
 return s.cmd;
}
if(saved.some((r,i)=>r.idx!==i||r.side!==side||r.speed!==speed||r.mode!==mode||r.map!==steps[i]?.map||r.cmd!==steps[i]?.cmd))throw Error('Use the original route, speed and mode when resuming');
// Windows can briefly lock a cfg while the client reads it. Retry the
// atomic replacement, never truncate a cfg that the client may be parsing.
const waitBuffer=new Int32Array(new SharedArrayBuffer(4));
const write=(k,s)=>{
 const a=file(k+'.tmp');fs.writeFileSync(a,s+'\n');
 for(let retry=0;;retry++){
  try{fs.renameSync(a,file(k));return}
  catch(e){if(!['EBUSY','EACCES','EPERM'].includes(e.code)||retry>=30)throw e;Atomics.wait(waitBuffer,0,0,15+retry*3)}
 }
};
const next=i=>'rtest'+i+'.cfg';
const hilt=side==='sp'?'set g_saber saber_sidious_hd\nset g_saber2 ""\nset g_saber_type single\nset g_saber_color red':'set saber1 saber_sidious_hd\nset saber2 none\nset color1 0';
const settings='g_ICARUSDebug 5;timescale '+speed+';'+(side==='sp'?'sex m;g_char_model nicsithsidious_vanilla':'sex male;model nicsithsidious_vanilla/default;headmodel nicsithsidious_vanilla/default;set cg_drawFPS 0');
function cfg(i,load){
 const s=steps[i];
 write(next(i+1),'// ready');
 write('hold'+i+'.cfg','// taking a sample');
 write('after'+i+'.cfg','// skip in progress');
 write('action'+i+'.cfg','// check campaign state');
 const commands=['echo QA_BEGIN_'+i,load?settings.replace('timescale '+speed,'timescale 1'):settings];
 // On the local SP reference, logging during fakePlayerSpawn can stop
 // T2 Rancor before it reaches the first frame. Record the late start.
 const delayTrace=load&&side==='sp'&&s.map==='t2_rancor';
 if(delayTrace)commands.push('developer 0','g_ICARUSDebug 0');
 // Provide the saved choice to the level. The retail intro still has to
 // choose the encounter, spawn its cast and take control of the camera.
 if(load&&dark&&side==='nic')commands.push('set g_campaignLightSide "1 2"');
 if(load)commands.push(hilt,'devmap '+s.map,delayTrace?'wait 20':'wait 10','developer 1',settings,'wait 30','mapname','timescale','sex','model',side==='sp'?'g_saber\ng_saber2\ng_saber_color':'saber1\nsaber2\ncolor1','which models/weapons2/saber_sidious_hd/saber_w.glm','god');
 // A fresh SP connection reinitializes sessionobj0. Apply the original
 // one-command choice script on an idle owner before kor1/intro branches.
 if(load&&dark&&side==='sp')commands.splice(commands.indexOf('devmap '+s.map)+1,0,'wait 3','runscript DSencounter taspir2/setdark');
 if(delayTrace)commands.push('echo QA_DELAYED_TRACE');
 if(load&&side==='nic')commands.push('which shaders/SFX_SabersROTS.shader','which models/players/_humanoid/_humanoid.gla','which models/players/_humanoid/animation.cfg');
 commands.push('echo QA_READY_'+i);
 if(s.cmd&&load)commands.push('set qaPulse "wait 18;exec action'+i+'.cfg;vstr qaPulse"');
 else if(s.cmd)commands.push(action(s));
 if(s.cmd&&load)return commands.join('\n');
 commands.push('set qaPulse "wait 18;exec '+next(i+1)+';vstr qaPulse"');
 return commands.join('\n');
}
if(pid==='prepare'){
 while(idx<steps.length&&needsPrep(steps[idx])){
  fs.appendFileSync(results,JSON.stringify({idx,...steps[idx],side,speed,mode,status:'needs-setup',cam:0,ready:false,elapsed:0})+'\n');idx++;
 }
 if(idx===steps.length){console.log(-1);process.exit(0)}
 if(fs.existsSync(log))fs.renameSync(log,path.join(out,'raw-before-'+idx+'-'+Date.now()+'.log'));
 const localOnly=side==='nic'?[1,2,3,4,5].map(i=>'set sv_master'+i+' ""').join('\n')+'\n':'';
 // The base packs lack NicJK's optional movie-style saber shaders.
 const stockSaber=side==='nic'&&!fs.existsSync(file('japro-assets.pk3'))?'set cg_SFXSabers 0\n':'';
 write('route.cfg',localOnly+stockSaber+cfg(idx,true)+'\nvstr qaPulse');
 console.log(idx);process.exit(0);
}
const now=()=>Date.now(),pause=ms=>new Promise(r=>setTimeout(r,ms));
let start=now(),cursor=0,pending='',record=[],begun=false,ready=0,cam=0,done=0,first=0,last=0;
let connected=side==='sp',ack=false,late=false;
function consume(){
 if(!fs.existsSync(log))return;
 const size=fs.statSync(log).size;if(size<cursor)cursor=0;
 if(size===cursor)return;
 const fd=fs.openSync(log,'r');let b=Buffer.alloc(Math.min(size-cursor,4*1024*1024));
 try{let n=fs.readSync(fd,b,0,b.length,cursor);cursor+=n;b=b.subarray(0,n)}finally{fs.closeSync(fd)}
 const lines=(pending+b.toString('latin1')).replace(/\^[0-9]/g,'').split(/\r?\n/);pending=lines.pop();
 for(let s of lines){
  s=s.replace(/^\d{4}-\d\d-\d\d \d\d:\d\d:\d\d /,'');
  if(s.trim()==='QA_BEGIN_'+idx){begun=true;}
  if(!begun)continue;
  if(/^(?:ROFF camera playback failed|Could not open \.ROF file|camera roff .*missing)/i.test(s)){
   if(!/[a-z]:[\\/]|\\Users\\/i.test(s))record.push(s);
   continue;
  }
  if(/^(?:SPCLOCK |CAMPCLOCK |CAMPSHADER |CAMPHILT |CAMPBLADE |Cvar (?:g_saber2?|g_saber_color|saber[12]|color1) )/.test(s)){record.push(s);continue}
  if(/^File "models\/weapons2\/saber_sidious_hd\/saber_w\.glm" found in .*[/\\]zzzsaber_sidious_hd\.pk3"/i.test(s)){
   record.push('QA_HILT_PACK zzzsaber_sidious_hd.pk3');continue;
  }
  if(s.trim()==='QA_SKIP_'+idx){record.push(s.trim());continue}
  if(s.trim()==='QA_DELAYED_TRACE'){late=true;record.push(s);continue}
  s=s.replace(/^model is set to (\S+)\s*$/i,'Cvar model = "$1"');
  if(/^ModelScale: Loaded nicsithsidious_vanilla |^AnimRemap: nicsithsidious_vanilla\//i.test(s)){record.push(s);continue}
  if(side==='nic'&&s.includes('Going from CS_PRIMED to CS_ACTIVE')){
   connected=true;if(ack)ready=now();record.push('QA_CLIENT_ACTIVE');continue;
  }
  if(s.trim()==='QA_READY_'+idx){ack=true;if(connected)ready=now();record.push(s);continue}
  if(!/^(?:DEBUG: |INFO: .*(?:attempting to run bSet|Script scripts\/)|WARNING: .*(?:invalid|target|script|ICARUS)|Cvar (?:mapname|timescale|sex|model|g_char_model) |CAMP(?:FRAME|PROP|FACECUE|LENS|FEET|POSE|FACE|LOOK|VOICE|EYES|FACEIDLE) |Campaign: (?:to |menu |map )|.*(?:ERROR:|ICARUS WARNING|WARNING: .*script|not a valid|couldn.t find target|not found for|unknown command|^Can.t find scripts\/|^Wrote screenshots\/))/i.test(s))continue;
  if(/DEBUG: .*?: camera\( ENABLE \)/.test(s)){cam++;if(!first)first=now();done=0}
  if(/DEBUG: .*?: camera\( DISABLE \)/.test(s))done=now();
  if(/DEBUG: .*?: (?:camera\(|sound\(|signal\()/.test(s))last=now();
  if(!/[a-z]:[\\/]|\\Users\\/i.test(s))record.push(s);
 }
}
function save(status){
 const s=steps[idx];
 const stored=side==='nic'?require('./route-clock.cjs').mapTime(record):record;
 fs.writeFileSync(path.join(out,'step-'+idx+'.log'),stored.join('\n')+'\n');
 const result={idx,...s,side,speed,mode,status,cam,ready:!!ready,elapsed:Math.round((now()-start)/100)/10,actual:status==='needs-setup'||status==='blocked-by-camera'?'':action(s),late:late&&!!ready};
 fs.appendFileSync(results,JSON.stringify(result)+'\n');
 console.log(side,idx+1+'/'+steps.length,s.map,s.script||'spawn',status,cam,result.elapsed);
}
async function runClient(){
 let snap=false,skipped=0,needsAction=!!steps[idx].cmd,shots=0,shotAt=0;
 while(idx<steps.length){
  await pause(125);
  try{consume()}catch(e){if(!['EBUSY','EACCES','EPERM'].includes(e.code))throw e;continue}
  let alive=true;try{process.kill(Number(pid),0)}catch(e){if(e.code==='ESRCH')alive=false}
  const active=needsAction?'action'+idx+'.cfg':skipped?'after'+idx+'.cfg':snap?'hold'+idx+'_'+shots+'.cfg':next(idx+1);
  if(fs.existsSync(path.join(run,'STOP'))){write(active,'quit');return}
  let status='';
  if(!alive)status='client-exit';
  else if(!ready&&now()-start>90000)status='load-timeout';
  else if(ready&&needsAction){
   if(cam&&!done)status='blocked-by-camera';
   else{
    write(active,action(steps[idx])+'\nset qaPulse "wait 18;exec '+next(idx+1)+';vstr qaPulse"');
    needsAction=false;ready=now();continue;
   }
  }
  else if(ready){
   const elapsed=now()-ready,delay=now()-(last||ready);
   const belt=steps[idx].method==='conveyor';
   if((late||belt)&&!first)first=ready;
   if(first&&!done&&!skipped&&now()-first>400&&(!snap||(speed===1&&now()-shotAt>3000))){
    const name='route'+idx+(snap?'_'+shots:'');
    shots++;const slot='hold'+idx+'_'+shots+'.cfg';write(slot,'// ready');
    write(active,'screenshot '+name+'\nset qaPulse "wait 20;exec '+slot+';vstr qaPulse"');
    snap=true;shotAt=now();continue;
   }
   if(belt&&elapsed>(steps[idx].map==='t3_stamp'?8000:40000))status='sampled';
   else if(belt)continue;
   else if(late&&(done&&now()-done>450||elapsed>(mode==='survey'?7000:180000/speed)))status='late-trace';
   else if(late)continue;
   else if(done&&now()-done>450)status=skipped?'skipped':'disabled';
   else if(skipped&&now()-skipped>5000)status='skip-timeout';
   else if(skipped)continue;
   else if(cam&&snap&&mode==='survey'&&elapsed>6900&&steps[idx+1]?.map===steps[idx].map){
    write(active,'echo QA_SKIP_'+idx+'\n+use\nwait 10\n-use\nwait 12\ntimescale '+speed+'\nset qaPulse "wait 18;exec after'+idx+'.cfg;vstr qaPulse"');
    skipped=now();continue;
   }
   else if(!cam&&elapsed>(steps[idx].method==='entry'?Math.max(2400,8000/speed):steps[idx].script==='vjun3/bossintro_cams'?16000:Math.max(1500,4400/speed)))status='unreached';
   else if(cam&&elapsed>(mode==='survey'?7000:Math.max(42000,180000/speed)))status='budget';
   else if(cam&&delay>Math.max(9500,27000/speed))status='stalled';
  }
  if(!status)continue;
  if(status==='client-exit'&&!ready&&idx>0){
   const guard=path.join(out,'restart-'+idx+'.txt');
   if(!fs.existsSync(guard)){fs.writeFileSync(guard,'Client exited before the next checkpoint began. Retrying once in a fresh client.');process.exitCode=2;return}
  }
  if(dark&&steps[idx].method==='entry'&&status==='disabled'&&!require('./route-branch.cjs').darkOpening(record))status='wrong-branch';
  if(door&&steps[idx].method==='door'&&status==='disabled'&&!require('./route-branch.cjs').exitDoor(record))status='check-door';
  save(status);
  if(['load-timeout','client-exit'].includes(status)){process.exitCode=begun||idx>0?2:1;return}
  const dest=active;
  const prev=idx;
  idx++;
  if(['budget','stalled','blocked-by-camera','skip-timeout','late-trace'].includes(status)){
   while(idx<steps.length&&steps[idx].map===steps[prev].map){
    record=[];cam=0;ready=0;start=now();save('blocked-by-camera');idx++;
   }
  }
  // Only accept a live follower on the next touch in this same client.
  // A fresh map load, a skipped intro or a stale actor name cannot qualify.
  const handoff=record.slice(record.findLastIndex(s=>s.includes('camera( DISABLE )'))+1);
  const follow=s=>mode==='route'&&speed===1&&status==='disabled'&&steps[prev].method==='entry'&&
   steps[prev].map===s.map&&s.method==='touch'&&s.requires?.length===1&&handoff.some((line,i)=>{
    const m=/^DEBUG: (\w+)\((\d+)\): set\( "SET_LEADER", "player" \)/i.exec(line);
    if(!m||m[1].toLowerCase()!==s.requires[0])return false;
    const actor=m[1]+'('+m[2]+'): ';
    if(!handoff.some(l=>l.includes(actor+'set( "SET_BEHAVIOR_STATE", "BS_FOLLOW_LEADER"')))return false;
    if(handoff.slice(i+1).some(l=>/\b(?:remove|kill)\(/i.test(l)||l.includes(actor)&&/SET_(?:LEADER|INVISIBLE|BEHAVIOR_STATE)/.test(l)))return false;
    s.follower={name:m[1],id:Number(m[2]),from:prev};return true;
   });
  while(idx<steps.length&&((door&&status!=='disabled')||(needsPrep(steps[idx])&&!follow(steps[idx])))){
   record=[];cam=0;ready=0;start=now();save('needs-setup');idx++;
  }
  if(idx===steps.length){write(dest,'quit');return}
  const load=steps[idx].method==='entry'||steps[idx].map!==steps[idx-1].map||['stalled','budget'].includes(status);
  const content=cfg(idx,load);
  start=now();record=[];begun=false;ready=0;cam=0;done=0;first=0;last=0;snap=false;skipped=0;needsAction=load&&!!steps[idx].cmd;
  connected=side==='sp'||!load;ack=false;shots=0;shotAt=0;late=false;
  write(dest,content);
 }
}
runClient().catch(e=>{console.error(e);process.exitCode=1});
