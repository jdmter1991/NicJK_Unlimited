// One visible local devmap per level. Only the trigger probe may relocate
// the player. Both modes leave target activation and scripts to the game.
const fs=require('node:fs'),path=require('node:path'),zlib=require('node:zlib');
const [run,side,game,rate,mode,only,pid]=process.argv.slice(2),speed=Number(rate);
if(!['sp','nic'].includes(side)||mode!=='speedrun'||!Number.isInteger(speed)||speed<1||speed>6)throw Error('engine/speed');
const file=n=>path.join(game,n),log=file('qconsole.log'),out=path.join(run,side),results=path.join(out,'attempts.jsonl');
const plan=JSON.parse(fs.readFileSync(path.join(run,'route-plan.json'))),sp=side==='sp';
const order='yavin1 yavin1b academy1 yavin2 academy2 t1_fatal t1_danger t1_inter t1_rail t1_sour t1_surprise hoth2 hoth3 academy3 t2_dpred t2_rancor t2_rogue t2_trip t2_wedge vjun1 vjun2 vjun3 academy4 t3_bounty t3_byss t3_hevil t3_rift t3_stamp taspir1 taspir2 academy5 academy6 kor1 kor2'.split(' ');
const skill=Number(process.env.NICJK_QA_SKILL??1),escort=process.env.NICJK_QA_ESCORT==='1';
if(![0,1,2].includes(skill))throw Error('Use difficulty 0, 1 or 2');
if(escort&&only!=='t2_rancor')throw Error('Select only t2_rancor for escort tracing');
const skillName=sp?'g_spskill':'g_npcspskill';
const maps=only==='all'?order:only.split(',');
if(!maps.length||maps.some(m=>!plan.maps.some(v=>v.map===m)||!/^\w+$/.test(m)))throw Error('Unknown map');
const routes=JSON.parse(fs.readFileSync(path.join(run,'inputs.json'))),input=path.join(process.env.NICJK_QA_INPUT,'inputs.txt');
const teleport=fs.existsSync(path.join(run,'trigger-plan.json'));
const protectedRun=process.env.NICJK_QA_PROTECT==='1';
if(protectedRun&&(!teleport||maps.length!==1||!['taspir2','vjun3'].includes(only)))throw Error('Protection is for isolated encounter probes only');
const skipMode=process.env.NICJK_QA_INTRO_SKIP||'';
const skipSites={t1_rail:22,t1_sour:27,t2_dpred:46,taspir2:skipMode==='late'?104:103};
if(skipMode==='control'){
 if(!teleport||protectedRun||only!=='vjun1')throw Error('Control room skip requires a single vjun1 trigger run');
}else if(skipMode&&(!teleport||protectedRun||!['early','late'].includes(skipMode)||maps.some(m=>!skipSites[m]||(skipMode==='late'&&m!=='taspir2'))))throw Error('Use early on an intro skip map, or late on taspir2 only');
const darkChoice=teleport&&process.env.NICJK_QA_ROSH_CHOICE==='dark';
const chain=process.env.NICJK_QA_CHAIN==='1';
if(chain&&(!teleport||protectedRun||skipMode||escort||only==='all'||maps.length<2||new Set(maps).size!==maps.length))throw Error('Use an explicit chain of different trigger maps.');
const saved=fs.existsSync(results)?fs.readFileSync(results,'utf8').trim().split('\n').filter(Boolean).map(JSON.parse):[];
let i=saved.length;
if(saved.some((r,j)=>r.map!==maps[j]||r.side!==side||r.speed!==speed||r.requestedSkill!==skill||r.escort!==escort||!!r.protectedRun!==protectedRun||!!r.chain!==chain||(r.skipMode||"")!==skipMode))throw Error('Resume original plan only');
function write(f,s){
 fs.writeFileSync(f+'.tmp',s+'\n');
 for(let n=0;;n++){try{fs.renameSync(f+'.tmp',f);return}catch(e){
  if(n>25||!['EBUSY','EACCES','EPERM'].includes(e.code))throw e;Atomics.wait(new Int32Array(new SharedArrayBuffer(4)),0,0,15);
 }}
}
const slot=k=>'run'+k+'.cfg',check=()=>fs.existsSync(path.join(run,'STOP'));
const archive=()=>{
 if(!fs.existsSync(log))return;
 let zip=path.join(out,'raw-'+i+'-'+Date.now()+'.gz');
 fs.writeFileSync(zip,zlib.gzipSync(fs.readFileSync(log),{level:1}),{flag:'wx'});
 for(let retry=0;;retry++){
  try{fs.unlinkSync(log);break}catch(e){
   if(retry>60||!['EBUSY','EACCES','EPERM'].includes(e.code))throw e;
   Atomics.wait(new Int32Array(new SharedArrayBuffer(4)),0,0,100);
  }
 }
};
function table(m,index){
 const goals=routes[m];if(!goals)throw Error('No input plan for '+m);
 let vals=teleport?goals:goals.map(([x,y,z,reach=53,action=0,ms=0])=>[x,y,z,reach,action,ms]);
 if(teleport&&vals.some(a=>a.length!==8))throw Error('Use trigger coordinates with the trigger probe');
 if(vals.some(a=>a.some(v=>!Number.isFinite(v))))throw Error('invalid goal');
 if(darkChoice&&m==='taspir2')vals=vals.map(a=>a[0]===1218?[1218,9,...a.slice(2)]:a);
 if(skipMode==='control'){
  const approach=vals.find(v=>v[0]===1007);
  if(!approach||approach[1]!==0)throw Error('Missing Vjun control room approach');
  vals=[[1007,15,...approach.slice(2)]];
 }else if(skipMode)vals=[[skipSites[m],10,skipMode==="late"?61000:10000,0,0,0,0,0]];
 const rows=[m,...vals.map(a=>a.join(' '))].join('\n');
 write(path.join(out,'inputs-'+index+'.txt'),rows+'\n');
 return rows;
}
// A map transition can reset the pulse or elapsed clock. Only re-arm the
// recorder after the DLL reports the next map. Carry the player's identity,
// loadout, difficulty and alignment from the game without setting them.
// OpenJK appends maptransition to the command buffer. A recursive vstr
// inserts ahead of it forever. In continuous SP runs the game-side input
// probe appends one pulse at a time, leaving room for the original exit.
function pulse(){
 const next='exec '+slot(i+1);
 return 'set qaPulse "'+(chain&&sp?next:'wait 10;'+next+';vstr qaPulse')+'"';
}
function observeArrival(){
 write(file(slot(i+1)),sp&&teleport&&!darkChoice&&maps[i]==='taspir2'?'vstr qaMercy\nset qaMercy ""':'// running');
 const checks=['developer 1','g_ICARUSDebug 5','com_maxfps '+(speed===1?60:speed*20),'fixedtime '+(speed===1?0:50),'wait 12','mapname',skillName,'fixedtime','timescale',sp?'model':'headmodel','sex',sp?'g_saber\ng_saber2\ng_char_model':'saber1\nsaber2','which models/weapons2/saber_sidious_hd/saber_w.glm','echo SPEED_READY_'+i,pulse()];
 write(file(slot(i)),checks.join('\n'));
}
function setup(){
 const m=maps[i];
 write(input,chain?maps.map(table).join('\n'):table(m,i));
 const mercy=sp&&teleport&&!darkChoice&&m==='taspir2';
 write(file(slot(i+1)),mercy?'vstr qaMercy\nset qaMercy ""':'// running');
 const h=sp?'set g_saber saber_sidious_hd\nset g_saber2 ""\nset g_saber_type single\nset g_saber_color red\nsex m\ng_char_model nicsithsidious_vanilla':'set saber1 saber_sidious_hd\nset saber2 none\nset color1 0\nsex male\nheadmodel nicsithsidious_vanilla/default\ncg_debugAnim 0';
 const late=sp&&m==='t2_rancor';
 const trace=teleport||process.env.NICJK_SPEED_POSES==='1';
 return ['echo SPEED_BEGIN_'+i,'fixedtime 0','timescale 1','g_ICARUSDebug 5','set '+skillName+' '+skill,late?'developer 0':'developer 1','model nicsithsidious_vanilla/default',h,!sp&&trace?'cg_debugAnim -2':'','set sv_crashStacks 1',sp&&teleport?'set qaFollowMaps '+Number(chain):'',chain&&['yavin2,t1_sour','academy3,t2_rogue','academy5,t3_bounty','academy6,taspir1'].includes(maps.slice(0,2).join(','))?'set qaSpPick '+maps[1]:'set qaSpPick ""','devmap '+m,'wait '+(late?20:6),'developer 1','g_ICARUSDebug 5','com_maxfps '+(speed===1?60:speed*20),'fixedtime '+(speed===1?0:50),'wait 12',protectedRun?'wait 90\ngod':'',mercy?'set qaMercy ""':'','mapname',skillName,'fixedtime','timescale',sp?'model':'headmodel','sex',sp?'g_saber\ng_saber2\ng_char_model':'saber1\nsaber2\nwhich models/players/_humanoid/_humanoid.gla','which models/weapons2/saber_sidious_hd/saber_w.glm','echo SPEED_READY_'+i,pulse()].join('\n');
}
if(pid==='prepare'){
 // QA_FILE is compiled into each game DLL. A relocated probe otherwise
 // reads stale commands and can report an empty route as a success.
 const dll=file(sp?'jagamex86_64.dll':'jampgamex86_64.dll');
 const expected=path.resolve(input).replaceAll('\\','/')+'\0';
 if(!fs.readFileSync(dll).includes(Buffer.from(expected)))
  throw Error('Probe input path mismatch. Rebuild the '+side+' probe in '+path.dirname(input));
 archive();
 if(i>=maps.length||check()||(chain&&saved.length)){console.log(-1);process.exit(0)}
 const local=sp?'':[1,2,3,4,5].map(k=>'set sv_master'+k+' ""\n').join('');
 write(file('route.cfg'),local+setup()+'\nvstr qaPulse');console.log(i);process.exit(0);
}
const {nativeMovie,inputTimeout}=require('./speed-movies.cjs');
const now=Date.now,pause=ms=>new Promise(r=>setTimeout(r,ms));
let cursor=0,pending='',r;
function reset(){r={side,speed,chain,requestedSkill:skill,escort,map:maps[i],idx:i,start:now(),ready:0,loaded:0,first:0,last:0,cam:false,frames:0,goals:0,total:0,starts:0,stops:0,voices:0,progress:0,lastEvent:0,events:[],exit:'',issues:[],profile:false};}
function consume(){
 if(!fs.existsSync(log))return;
 const size=fs.statSync(log).size;if(size<cursor)cursor=0;if(size===cursor)return;
 const fd=fs.openSync(log,'r');let b=Buffer.alloc(Math.min(size-cursor,4*1024*1024));
 try{let n=fs.readSync(fd,b,0,b.length,cursor);cursor+=n;b=b.subarray(0,n)}finally{fs.closeSync(fd)}
 if(b.length&&!r.loaded)r.lastLoadOutput=now();
 const lines=(pending+b.toString('latin1')).split(/\r?\n/);pending=lines.pop();
 for(let line of lines){
  let s=line.replace(/\^[0-9]/g,'').replace(/^\d{4}-\d\d-\d\d \d\d:\d\d:\d\d /,'').trim();
  if(s==='SPEED_BEGIN_'+i)r.begun=true;
  if(!r.begun)continue;
  if(s.startsWith('trFMV::play')||s.startsWith('CAMPVIDEO ')||s.includes('SET_VIDEO_PLAY')||s==='finished cinematic'||s==='In-game Cinematic Stopped')
   nativeMovie(r,s,now());
  if(chain&&r.from&&!r.arrived&&/^SPEED_(?:FRAME|INSIDE|LAND|USE|LEAVE) /.test(s)&&s.split(' ')[1]===r.from)continue;
  if(chain&&r.from&&!r.arrived&&s.startsWith('SPEED_LOAD ')){
   const [,map,,count]=s.split(' ');
   if(map!==r.map||+count!==routes[r.map].length){r.failure='unexpected arrival '+map+' ('+count+' goals)';r.issues.push(r.failure);continue}
   r.arrived=true;observeArrival();
  }
  if(s.startsWith('SPEED_UNFINISHED ')){
   const [,time,goal,entity,hp]=s.split(' ').map(Number);
   (r.unfinished??=[]).push({time,goal,entity,hp});
   r.issues.push('Encounter timed out at '+goal+' with '+hp+' HP remaining. Camera evidence only.');
  }
  // A scripted failure can reload a map with a living player. Never join
  // the next set of camera commands to the failed attempt.
  if(r.failure)continue;
  if(!r.exit&&r.loaded){
   const failed=s.match(/^DEBUG: .*?: set\(\s*"SET_MISSIONFAILED"\s*,\s*"([^"]+)"\s*\);/i);
   if(failed||s.toLowerCase()==='campaign: restarting '+r.map){
    r.failure=failed?failed[1]:'campaign restart';
    r.issues.push('Mission failed: '+r.failure);
    r.events.push(s);
    continue;
   }
  }
  if(skipMode&&s.startsWith('SPEED_SKIP '+r.map+' '))r.skipAt=Number(s.split(' ')[2]);
  if(s==='SPEED_READY_'+i)r.ready=now();
  if(chain&&i+1<maps.length&&/^SPEED_EXIT /.test(s)&&s.split(' ')[3]?.startsWith('+')){
   r.menu=s.split(' ')[3];r.menuTime=+s.split(' ')[2];r.events.push(s);continue;
  }
  if(chain&&sp&&r.menu&&s.startsWith('SPEED_MENU_GO ')){
   r.events.push(s);r.lastFrame=now();
   const [,asked,op,name]=s.toLowerCase().split(' ');
   if(asked!==maps[i+1]||op!=='maptransition'||name!==asked){r.failure='unexpected menu destination '+s;r.issues.push(r.failure);continue}
   r.chosen=asked;continue;
  }
  if(chain&&sp&&r.menu&&s.startsWith('SPEED_LOAD ')){
   const [,arrive]=s.split(' ');
   if(!r.chosen||arrive!==r.chosen||!r.loaded||r.death){r.failure='unexpected menu arrival '+s;r.issues.push(r.failure);continue}
   const from=r.map;r.exit=arrive;r.exitTime=r.last;save('exit-trigger');i++;reset();r.from=from;r.begun=true;
   if(+s.split(' ')[3]!==routes[r.map].length){r.failure='wrong route after menu';r.issues.push(r.failure);continue}
   r.arrived=true;observeArrival();
  }
  if(chain&&r.menu){
   if(/^SPEED_MENU |^CAMPMENU |^CAMPSABER /.test(s)){r.events.push(s);r.lastFrame=now();continue}
   const chosen=s.match(/^Campaign: to ([a-z0-9_]+) \((\d+) player state\(s\) saved\)/i);
   if(chosen){
    r.events.push(s);r.exit=chosen[1];r.menuSaved=+chosen[2];r.exitTime=r.last;
    if(r.exit!==maps[i+1]||!r.loaded||r.death||!r.menuSaved){r.failure='unexpected menu decision '+s;r.issues.push(r.failure);continue}
    const from=r.map;save('exit-trigger');i++;reset();r.from=from;r.begun=true;continue;
   }
  }
  if(/^SPEED_EXIT /.test(s)&&s.split(' ')[1].toLowerCase().replace(/^maps\//,'').replace(/\.bsp$/,'')===r.map){r.exit=s.split(' ')[3];r.exitTime=+s.split(' ')[2];r.events.push(s);
   if(chain&&r.loaded&&!r.death&&i+1<maps.length&&r.exit.toLowerCase()===maps[i+1]){
    const from=r.map;save('exit-trigger');i++;reset();r.from=from;r.begun=true;
   }else if(chain&&i+1<maps.length){
    r.failure='unexpected exit '+r.exit+', expected '+maps[i+1];r.issues.push(r.failure);
   }
   continue;
  }
  if(r.exit)continue;
  if(teleport&&r.map==='kor2'&&r.loaded){
   const credit=/^DEBUG: .*?: set\( "SET_CLOSINGCREDITS", "DEFAULT" \); \[(\d+)\]$/i.exec(s);
   if(credit)r.creditsCommand=+credit[1];
   if(/^SPEED_CREDITS [01]$/.test(s)){
    if(r.creditsCommand&&s.endsWith(' 1')&&!r.death)r.creditsAt=r.last;
    else r.issues.push('Credits failed to initialize after scripted ending');
   }
  }
  if(/^SPEED_SKILL -?\d+$/.test(s))r.skill=Number(s.split(' ')[1]);
  // The saber droid unlocks 121 only after combat. Keep a live duel
  // distinct from a stalled movement command or a new camera.
  if(teleport&&((r.map==='t1_surprise'&&/^SPEED_DUEL t1_surprise \d+ 730 \d+ \d+$/.test(s))||
    (r.map==='vjun3'&&/^SPEED_DUEL vjun3 \d+ (?:582|87) \d+ \d+$/.test(s))||
    (r.map==='t3_bounty'&&/^SPEED_BOBA \d+ \d+ \d+ \d+ /.test(s))||
    (r.map==='kor2'&&/^SPEED_DUEL kor2 \d+ 331 \d+ \d+$/.test(s))||
    (r.map==='taspir2'&&/^SPEED_DUEL taspir2 \d+ 1218 \d+ \d+$/.test(s))||
    (r.map==='t1_sour'&&/^SPEED_DUEL t1_sour \d+ (?:555|556|544) \d+ \d+$/.test(s))||
    (r.map==='yavin2'&&/^SPEED_DUEL yavin2 \d+ 126 \d+ \d+$/.test(s))||
    (r.map==='yavin1b'&&/^SPEED_DUEL yavin1b \d+ 21 \d+ \d+$/.test(s)))){
   r.lastDuel=+s.split(' ')[s.startsWith('SPEED_BOBA ')?1:2];
  }
  if(teleport&&r.map==='taspir2'&&/^QA_CHOICE_MERCY \d+$/.test(s))r.mercyAt=+s.split(' ')[1];
  if(teleport&&/^SPEED_ENGAGE \w+ \d+ \d+ [1-9]\d*$/.test(s)&&s.split(' ')[1]===r.map)r.lastDuel=+s.split(' ')[2];
  if(/^SPEED_FRAME /.test(s)){
   let [,m,t,c,k,n,x,y,z,yaw,hp,weapon]=s.split(' ');if(m.toLowerCase()!==r.map)continue;
   if(!r.loaded){r.loaded=now();r.first=+t;r.progress=+t}
   if(+k>r.goals||r.cam!==!!+c)r.progress=+t;
   r.frames++;r.last=+t;r.lastFrame=now();r.goals=+k;r.total=+n;r.cam=!!+c;r.hp=+hp;r.pos=[+x,+y,+z];r.weapon=+weapon;
   if(+hp<=0&&!r.cam&&!r.death)r.death=+t;
  }
  if(/DEBUG: .*?: camera\( ENABLE \)/.test(s))r.starts++;
  if(/DEBUG: .*?: camera\( DISABLE \)/.test(s))r.stops++;
  if(/DEBUG: .*?: sound\(.*VOICE/.test(s))r.voices++;
  // A camera may release the player while a conversation continues.
  // Allow the actors to signal the next door before declaring a block.
  if(/DEBUG: .*?: (?:sound\(.*VOICE|use\(|signal\(|camera\( DISABLE)/.test(s))r.lastCue=r.last;
  // A reached action can take several seconds after the approach.
  if(!teleport&&s.startsWith('SPEED_GOAL '+r.map+' ')){
   const [, ,t,k]=s.split(' ');
   r.progress=Number(t)+Number(routes[r.map][Number(k)]?.[5]||0);
  }
  if(/DEBUG: .*?: (?:camera\(|sound\(|signal\(|use\()/.test(s))r.lastEvent=r.last;
  if(/(?:ERROR:|bad (?:pointer|entity|index)|ICARUS WARNING|WARNING: .*script|unknown command|not a valid|couldn.t find target|^Can.t find scripts\/|^ROFF camera playback failed|^WARNING: .*?overflow|^ASSERT|^Com_Error)/i.test(s)&&r.issues.length<80&&!r.issues.includes(s)&&!/[a-z]:[\\/]|\\Users\\/i.test(s))r.issues.push(s);
  if(/^(?:SPEED_|Cvar |DEBUG: |INFO: .*(?:Script scripts\/|attempting to run bSet)|Campaign: |CAMPCLOCK|SPCLOCK|CAMPHILT|CAMPLENS|.*zzzsaber_sidious_hd.pk3|.*AnimRemap: nicsithsidious)/i.test(s)&&!/[a-z]:[\\/]|\\Users\\/i.test(s))r.events.push(s);
 }
}
function save(status){
 const {events,...a}=r;const content=events.join('\n')+'\n';
 if(a.skill!==skill)a.issues.push('Difficulty not verified. Requested '+skill+', observed '+(a.skill??'unknown'));
 a.skipMode=skipMode;a.protectedRun=protectedRun;a.status=status;a.elapsed=+((now()-r.start)/1000).toFixed(2);
 a.profile=/^Cvar (?:g_saber|saber1) = "saber_sidious_hd"/m.test(content)&&/^Cvar (?:g_saber2|saber2) = "(?:none)?"/m.test(content)&&/^Cvar (?:model|headmodel) = "nicsithsidious_vanilla\/default"/m.test(content)&&/^Cvar sex = "m(?:ale)?"/m.test(content);
 a.fixed=content.match(/^Cvar fixedtime = "([^"]+)"/m)?.[1];a.scale=content.match(/^Cvar timescale = "([^"]+)"/m)?.[1];
 fs.writeFileSync(path.join(out,'step-'+i+'.log'),content);
 fs.appendFileSync(results,JSON.stringify(a)+'\n');
 console.log(side,i+1,r.map,status,r.exit||'-',r.starts,r.stops,r.goals+'/'+r.total,r.pos,a.elapsed,a.profile,a.fixed);
}
async function runClient(){
 reset();
 for(;;){
  await pause(125);
  try{consume()}catch(e){if(!['EBUSY','EACCES','EPERM'].includes(e.code))throw e}
  let alive=true;try{process.kill(Number(pid),0)}catch(e){if(e.code==='ESRCH')alive=false;else throw e}
  if(check()){if(alive)write(file(slot(i+1)),'quit');return}
  let status='';
  if(r.failure)status='mission-failed';
  else if(r.exit)status='exit-trigger';
  else if(r.creditsAt&&!r.death&&r.last-r.creditsAt>=14000)status='credits';
  else if(!alive)status='client-exit';
  // Cold asset loads may still be writing to the console at 65 seconds.
  // Keep the original quiet timeout and cap even a chatty load at 3 minutes.
  else if(!r.loaded&&(now()-r.start>180000||now()-(r.lastLoadOutput||r.start)>65000))status='load-timeout';
  else if(inputTimeout(r,now()))status='input-timeout';
  // Keep the post-death grace period for mission scripts. A route timeout
  // during that period must never classify a dead player as a clean finish.
  else if(r.death){
   if(r.last-r.death>1300||now()-r.start>360000||
     (escort&&r.goals>=r.total&&r.last-r.progress>=35000))status='death';
  }
  else if(skipMode&&r.skipAt&&!r.cam&&r.hp>0&&r.last-Math.max(r.progress,r.skipAt)>=3000)status='skip-return';
  else if(r.cam&&r.last-Math.max(r.lastEvent,r.progress)>85000)status='scene-stalled';
  else if(escort&&teleport&&r.map==='t2_rancor'&&!r.cam&&r.loaded&&r.goals>=r.total){if(r.last-r.progress>=35000)status='route-end';}
  else if(teleport&&!r.cam&&r.loaded&&r.goals>=r.total&&r.last-r.progress>13000&&r.last-(r.lastCue||0)>10000)status='route-end';
  else if(!r.cam&&r.loaded&&!(r.lastDuel&&r.last-r.lastDuel<4500)&&r.last-r.progress>(r.goals<r.total?24000:15000)&&
    (r.last-r.progress>180000||r.last-(r.lastCue||0)>33000))status=r.goals<r.total?'blocked':'route-end';
  else if(now()-r.start-Math.min(300000,(r.movieMs||0)+(r.movie?now()-r.movie.start:0))>(speed===1?540000:360000)||r.last-r.first>1100000)status='budget';
  if(!status)continue;
  save(status);i++;
  const dest=file(slot(chain&&r.from&&!r.arrived?i-1:i));
  if(!alive||/timeout/.test(status)){process.exitCode=2;return}
  if(chain||i>=maps.length||r.exit||r.failure||fs.statSync(log).size>45000000){write(dest,'fixedtime 0\nquit');process.exitCode=2;return}
  reset();write(dest,setup());
 }
}
runClient().catch(e=>{console.error(e);process.exitCode=1});
