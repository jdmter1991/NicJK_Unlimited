// Compare native script traffic. A matching prefix, or even a complete camera
// list, cannot certify that the mission ended. Preserve every partial attempt.
const fs=require('node:fs'),path=require('node:path'),crypto=require('node:crypto');
const read=f=>fs.readFileSync(f,'utf8'),exists=fs.existsSync;
const csv=rows=>rows.map(row=>row.map(v=>{
 const s=String(v??'').replace(/[\r\n]+/g,' ');
 return '"'+(/^[=+@-]/.test(s)&&isNaN(Number(s))?"'":'')+s.replaceAll('"','""')+'"';
}).join(',')).join('\r\n')+'\r\n';
const normalize=s=>s.toLowerCase().replace(/\\/g,'/').replace(/\s+/g,' ').trim();
function events(log){
 const data={camera:[],voice:[],anim:[]};
 let first;
 for(const l of log.split(/\r?\n/)){
  const m=/^DEBUG: (.*?)\((\d+)\): (.*?); \[(\d+)\]$/.exec(l);
  if(!m)continue;
  const [,who,id,cmd,ms]=m;
  if(cmd==='camera( ENABLE )'&&first===undefined)first=Number(ms);
  const channel=cmd.startsWith('camera(')?'camera':/^sound\("CHAN_VOICE/.test(cmd)?'voice':/^set\( "SET_ANIM_(?:BOTH|UPPER|LOWER)"/.test(cmd)?'anim':'';
  if(!channel)continue;
  data[channel].push({who:normalize(who),time:+ms,cmd:normalize(cmd)});
 }
 for(const channel of Object.values(data))for(const e of channel)e.relative=first===undefined?null:e.time-first;
 return data;
}
function compare(a,b){
 let first='',peak=null;
 for(let i=0;i<Math.max(a.length,b.length);i++){
  if(!a[i]||!b[i]||a[i].cmd!==b[i].cmd||a[i].who!==b[i].who){first=i+1;break}
 }
 if(!first&&a.length&&a[0].relative!==null&&b[0].relative!==null){
  peak=Math.max(...a.map((e,j)=>Math.abs(e.relative-b[j].relative)));
 }
 return {first,peak,verified:!first&&a.length>0};
}
function byActor(a,b){
 const actors=new Set([...a,...b].map(e=>e.who));
 return [...actors].filter(w=>compare(a.filter(e=>e.who===w),b.filter(e=>e.who===w)).first!=='');
}
function errors(base){
 const result=new Map(),z=require('node:zlib');
 for(const name of fs.readdirSync(base).filter(x=>/^raw-\d+-\d+\.gz$/.test(x))){
  const raw=z.gunzipSync(fs.readFileSync(path.join(base,name))).toString('latin1');
  let k=null;
  for(let line of raw.split(/\r?\n/)){
   const l=line.replace(/\^[0-9]/g,'').replace(/^\d{4}-\d\d-\d\d \d\d:\d\d:\d\d /,'').trim();
   const tag=/^SPEED_BEGIN_(\d+)$/.exec(l);
   if(tag){k=Number(tag[1]);if(!result.has(k))result.set(k,new Set())}
   if(/^SPEED_EXIT /.test(l))k=null;
   if(k===null||/[a-z]:[\\/]|\\Users\\/i.test(l))continue;
   if(/invalid affect\(\) target|^ERROR:|^WARNING: .*(?:no such|script|ICARUS|not an NPC|bad target|not a client|overflow|not implemented|unable to find)|^Com_Error|^Could not open \.ROF/i.test(l))result.get(k).add(l);
  }
 }
 return result;
}
function report(out,runs){
 fs.mkdirSync(out,{recursive:true});
 const maps=new Map(),exe=[],failures=[],stats=[],inputs=[],commands=[],poses=[],milestones=[],runsSeen=new Set();
 const save=(file,header,data)=>fs.writeFileSync(path.join(out,file+'.csv'),csv([header,...data]));
 for(const dir of runs){
  const run=path.basename(dir);
  if(runsSeen.has(run))throw Error('Use distinct run tags');runsSeen.add(run);
  for(const s of ['sp','nic']){
   const base=path.join(dir,s),index=path.join(base,'attempts.jsonl');if(!exists(index))continue;
   const other=errors(base);
   const modules=['base/jagamex86_64.dll','sp-bin/openjk_sp.x86_64.exe','nicjk/jampgamex86_64.dll','nicjk/cgamex86_64.dll','nicjk/uix86_64.dll'];
   for(const name of modules){
    const f=path.join(base,name);
    if(exists(f))exe.push([run,s,name,crypto.createHash('sha256').update(fs.readFileSync(f)).digest('hex')]);
   }
   const pf=path.join(base,'process.log'),codes=exists(pf)?read(pf).trim().split(/\r?\n/).map(x=>x.match(/exit code (-?\d+)/)?.[1]).filter(x=>x&&Number(x)!==0):[];
   for(const a of read(index).trim().split('\n').filter(Boolean).map(JSON.parse)){
    const map=a.map,key=[run,s,map,a.idx],log=read(path.join(base,'step-'+a.idx+'.log'));
    if(!maps.has(map))maps.set(map,{map});
    const o=maps.get(map);if(o[s])throw Error('Separate repeat runs into a new report: '+map);
    const q=o[s]={a,ev:events(log),run};
    const tail=log.trim().split('\n').filter(l=>/^DEBUG: |^INFO: /.test(l)).at(-1)||'';
    const code=a.status==='client-exit'?codes.shift():'';
    q.code=code?'0x'+(Number(code)>>>0).toString(16).toUpperCase():'';
    const steps=log.split('\n').filter(l=>/^SPEED_(?:GOAL|DETOUR) /.test(l));
    const detours=steps.filter(l=>l.startsWith('SPEED_DETOUR ')).length;
    const attained=steps.length-detours;
    const observed=log.match(/^SPEED_EXIT (\S+) (\d+) (\S+)/m);
    const exit=a.status==='exit-trigger'&&a.exit&&observed&&
     observed[1].toLowerCase().replace(/^maps\//,'').replace(/\.bsp$/,'')===map&&
     observed[3]===a.exit&&Number(observed[2])===a.exitTime;
    const launches=log.match(/^SPEED_LOAD .*/gm)||[];
    const failed=log.match(/^DEBUG: .*?: set\( "SET_MISSIONFAILED".*$/gmi)||[];
    if(launches.length>1)failures.push([...key,'map restarted',q.code,launches.join(' | ')]);
    for(let f of failed)failures.push([...key,'mission failed',q.code,f]);
    q.passed=!!((a.requestedSkill===undefined||a.skill===a.requestedSkill)&&exit&&launches.length===1&&!failed.length&&a.profile&&a.scale==='1'&&Number(a.fixed)===(a.speed===1?0:50)&&a.loaded&&a.frames);
    // ICARUS time can span a devmap while level.time restarts at zero.
    // Compute intervals only from script commands on the same clock.
    const enable=q.ev.camera.find(e=>e.cmd==='camera( enable )');
    const use=[...log.matchAll(/^DEBUG: .*?: use\( "(?:end_level|changelevel)" \); \[(\d+)\]$/gmi)].at(-1);
    q.dt=q.passed&&enable&&use&&+use[1]>=enable.time?+use[1]-enable.time:null;
    if(a.status==='client-exit'||a.status.includes('timeout')||a.status==='scene-stalled')failures.push([...key,a.status,q.code,tail]);
    for(const issue of new Set([...a.issues,...(other.get(a.idx)||[])]))failures.push([...key,/unknown command headmodel/i.test(issue)?'early probe query':'console','',issue]);
    stats.push([...key,a.status,q.code,a.exit,q.passed,a.profile,a.fixed,a.scale,a.elapsed,a.frames,a.starts,a.stops,a.voices,attained,detours,a.total,a.hp,a.pos?.join(' '),tail,a.requestedSkill,a.skill]);
    for(let [channel,list] of Object.entries(q.ev))for(const [i,e] of list.entries())commands.push([...key,channel,i+1,e.who,e.time,e.relative,e.cmd]);
    for(let line of log.split('\n')){
     if(line.startsWith('SPEED_FRAME '))poses.push([...key,...line.split(' ').slice(2)]);
     if(/^SPEED_(?:GOAL|DETOUR|AIM|EXIT|LOAD|MIX) /.test(line))inputs.push([...key,line]);
     const cue=/^DEBUG: (.*?)\((\d+)\): (.*?); \[(\d+)\]$/.exec(line);
     if(cue&&/^(?:use\(|signal\(|camera\( (?:ENABLE|DISABLE)|set\( "(?:SET_OBJECTIVE_\w+|SET_NAVGOAL|numDeadRemotes)")/i.test(cue[3]))
      milestones.push([...key,cue[4],cue[1],cue[2],cue[3]]);
    }
   }
  }
 }
 const pairs=[],rows=[];
 for(let {map,sp,nic} of maps.values()){
  const x={map,sp:sp?.a.status||'missing',nic:nic?.a.status||'missing',exit:'',both:false};
  x.both=!!(sp?.passed&&nic?.passed&&sp.a.skill===nic.a.skill&&normalize(sp.a.exit)===normalize(nic.a.exit));
  if(x.both)x.exit=sp.a.exit;
  const ca=compare(sp?.ev.camera||[],nic?.ev.camera||[]),vo=compare(sp?.ev.voice||[],nic?.ev.voice||[]);
  const actors=byActor(sp?.ev.anim||[],nic?.ev.anim||[]);
  x.camera=ca.verified;x.voice=vo.verified;x.camMs=ca.peak;x.voiceMs=vo.peak;
  x.actorDifferences=actors;x.cameras=[sp?.ev.camera.length,nic?.ev.camera.length];x.voices=[sp?.ev.voice.length,nic?.ev.voice.length];
  x.codes=[sp?.code,nic?.code];x.times=[sp?.dt,nic?.dt];x.idx=[sp?.a.idx,nic?.a.idx];
  pairs.push([map,x.sp,x.nic,x.both,x.exit,...x.cameras,ca.first,ca.peak,...x.voices,vo.first,vo.peak,...x.times,actors.join(' | ')]);
  rows.push(x);
 }
 save('pairs',['Map','SP outcome','NicJK outcome','Verified same exit','Exit','SP camera commands','NicJK camera commands','First camera mismatch','Peak camera delta ms','SP voice commands','NicJK voice commands','First voice mismatch','Peak voice delta ms','SP enable to exit ms','NicJK enable to exit ms','Actors with different animation requests'],pairs);
 const head=['Run','Engine','Map','Index'];
 save('attempts',[...head,'Outcome','Abnormal process code','Exit target','Exit observed with profile and clocks','Profile','Fixed step ms','Timescale','Wall seconds','Input samples','Starts','Disables','Voices','Reached waypoints','Detours','Planned points','Last health','Last position','Last script event','Requested difficulty','Engine difficulty'],stats);
 save('messages',[...head,'Kind','Abnormal process code','Message'],failures);
 save('commands',[...head,'Channel','Index in channel','Actor','Script time','Relative to first camera enable ms','Command'],commands);
 save('movement',[...head,'Map time','In camera or menu','Current point index','Planned points','X','Y','Z','Yaw','Health','Weapon ID'],poses);
 save('actions',[...head,'Observed action'],inputs);
 save('milestones',[...head,'Script time','Actor','Entity','Script event'],milestones);
 save('modules',['Run','Engine','Local module','SHA256'],exe);
 fs.writeFileSync(path.join(out,'compare.json'),JSON.stringify(rows,null,1));
 require('./speed-page.cjs')(rows,path.join(out,'index.html'));
 const all=rows.filter(x=>x.both);
 console.log(rows.length,'maps;',all.length,'matching exits;',all.reduce((a,x)=>a+x.cameras[0],0),'camera commands and',all.reduce((a,x)=>a+x.voices[0],0),'voice commands on those maps.');
 for(const x of rows)if(x.codes.some(Boolean)||x.cameras[0]!==x.cameras[1])console.log(x.map,x.sp,x.nic,x.codes.filter(Boolean).join(),x.cameras.join('/'));
 return rows;
}
if(require.main===module)report(process.argv[2],process.argv.slice(3));
module.exports={events,compare,report,byActor,errors,csv};
