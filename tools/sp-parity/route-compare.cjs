// Compare step-scoped ICARUS traces, retaining partial and failed runs.
const fs=require('node:fs'),path=require('node:path');
const run=path.resolve(process.argv[2]||'.'),out=path.resolve(process.argv[3]||path.join(run,'report'));
fs.mkdirSync(out,{recursive:true});
const plan=JSON.parse(fs.readFileSync(process.argv[4]||path.join(run,'route-plan.json')));
const text=f=>fs.existsSync(f)?fs.readFileSync(f,'latin1'):'';
const csv=(name,rows)=>fs.writeFileSync(path.join(out,name+'.csv'),rows.map(r=>r.map(v=>{
 const s=String(v??'').replace(/[\r\n]/g,' ');return '"'+(/^[=+@-]/.test(s)&&isNaN(Number(s))?"'":'')+s.replaceAll('"','""')+'"';
}).join(',')).join('\r\n')+'\r\n');
const count=(rows,field)=>rows.reduce((a,r)=>{const k=r[field];a[k]=(a[k]||0)+1;return a},{});
const clean=s=>s.toLowerCase().replace(/\.000000\b/g,'').replace(/\s+/g,' ').replace(/\\/g,'/').trim();
const commands=/^DEBUG: (.*?)\((\d+)\): (camera\(.*?|set\( "SET_(?:ANIM_\w+|LOOK_TARGET|NAVGOAL|WALKING|WEAPON|SABER\w*|FACE\w+|INVISIBLE|SOLID|MORELIGHT|YAW_LOCK|VIEWTARGET|VIEWENTITY|CINEMATIC_SKIPSCRIPT)".*?|sound\(.*?)\s*;\s*\[(\d+)\]/gm;
const sceneInfo=s=>plan.maps.find(m=>m.map===s.map)?.scenes||[];
const key=r=>[r.map,r.method,r.method==='entry'?'':r.script].join('|');
const diagnostics=[['Engine','Index','Map','Requested script','Message']];
const transitions=[['Engine','Index','Map','From','To','At ms','Boundary','Skip script']];
const paths=[['Engine','Index','Map','Camera path','Start ms','Samples','Max travel from first sample','Status']];
function pathReview(a,side,log){
 const warnings=[];
 const failed=/^(?:ROFF camera playback failed|Could not open \.ROF file|camera roff .*missing)/i;
 let segment=null;
 function flush(){
  if(!segment)return;
  const {name,at,n,max,error}=segment;
  const state=error?'load error':side==='sp'?'SP command only':n<2?'insufficient samples':max<0.1?'stationary, inspect':'movement observed';
  paths.push([side,a.idx,a.map,name,at,n,n?max.toFixed(2):'',state]);
  if(state==='stationary, inspect')warnings.push('Stationary camera path '+name);
  segment=null;
 }
 for(const line of log.split(/\r?\n/)){
  if(failed.test(line)){warnings.push(line);if(segment)segment.error=true}
  if(/^DEBUG: .*?: camera\( (?:ENABLE|DISABLE|MOVE|PATH)\b/.test(line))flush();
  const cmd=line.match(/^DEBUG: .*?: camera\( PATH, "([^"]+)"\s*\);\s*\[(\d+)\]/);
  if(cmd)segment={name:cmd[1],at:+cmd[2],n:0,max:0};
  if(!segment)continue;
  const lens=line.match(/^CAMPLENS (\d+) .*?origin=([\d.-]+),([\d.-]+),([\d.-]+)/);
  // The client clock resets on a devmap in a running local server.
  // Read updates in emitted order and drop the first transitional sample.
  if(!lens)continue;
  if(!segment.started){segment.started=true;continue}
  const pos=lens.slice(2).map(Number);
  if(!segment.n)segment.origin=pos;
  segment.n++;
  segment.max=Math.max(segment.max,Math.hypot(...pos.map((v,i)=>v-segment.origin[i])));
 }
 flush();return [...new Set(warnings)];
}
function boundary(a,log,prev,who,at,offset){
 const owner=who.toLowerCase(),between=log.slice(prev.offset,offset),before=clean(log.slice(0,offset));
 // A setup camera can hand control to an explicitly triggered runner.
 // Require the BSP bindings, the exact caller and target, and the same tick.
 const owners=name=>sceneInfo(a).filter(s=>s.bindings.some(b=>b.owner===name&&b.file===s.script));
 const trigger=between.split(/\r?\n/).some(line=>clean(line)==='debug: '+prev.actor+'('+prev.id+'): use( "'+owner+'" ); ['+at+']');
 if(prev.actor!==owner&&trigger&&owners(prev.actor).length===1&&owners(owner).length===1)return ['handoff',''];
 // A skip handler may re-enable then immediately disable the active camera.
 // Old SP captures lack the controller marker. Retain the intro evidence
 // but never attribute the handler itself from the binding alone.
 const binding=[...before.matchAll(/"set_cinematic_skipscript", "([^"]+)"/g)].at(-1)?.[1];
 const handler=sceneInfo(a).find(s=>s.mode==='alternate'&&s.script===binding&&s.count===1);
 const close=log.slice(offset).match(/camera\( DISABLE \);\s*\[(\d+)\]/);
 if(a.status==='skipped'&&handler&&close&&Number(close[1])===at&&sceneInfo(a).some(s=>s.skip&&clean(s.skip)===binding)){
  const marker=between.split(/\r?\n/).includes('QA_SKIP_'+a.idx)||clean(between).includes('script scripts/'+binding+' executed by ');
  return ['skip',marker?binding:''];
 }
 return ['unresolved',''];
}
// Require two different camera positions in script order, in one take,
// with no other scene on this map using the same ordered pair.
function taggedShot(a,scene){
 const expected=scene.tagMoves||[];
 if(expected.length<2)return false;
 const same=(x,y)=>x.every((v,i)=>Math.abs(v-y[i])<.02);
 function pair(list,x,y){
  const first=list.findIndex(v=>same(v,x));
  return first>=0&&list.some((v,i)=>i>first&&same(v,y));
 }
 for(const t of a.traces){
  const seen=t.events.flatMap(e=>{
   const m=e.cmd.match(/^camera\( move, <([-\d.]+) ([-\d.]+) ([-\d.]+)>/);
   return m?[m.slice(1).map(Number)]:[];
  });
  for(let i=0;i<expected.length-1;i++)for(const y of expected.slice(i+1)){
   const x=expected[i];
   if(same(x,y)||!pair(seen,x,y))continue;
   const ambiguous=sceneInfo(a).some(other=>{
    if(other===scene)return false;
    const points=[...(other.tagMoves||[]),...other.moves.filter(m=>m[0]===59&&m[1]===1096810496).map(m=>m.slice(2,5))];
    return points.some(v=>same(v,x))&&points.some(v=>same(v,y));
   });
   if(!ambiguous)return true;
  }
 }
 return false;
}
function read(side){
 const dir=path.join(run,side),list=text(path.join(dir,'attempts.jsonl')).split(/\r?\n/).filter(Boolean).map(s=>JSON.parse(s));
 let current='',rate='',gender='',model='';
 for(const a of list){
  const log=text(path.join(dir,'step-'+a.idx+'.log')),lc=clean(log);
  for(const [,name,value] of log.matchAll(/^Cvar (mapname|timescale|sex|model) = "([^"]*)"/gm)){
   if(name==='mapname')current=value.toLowerCase();if(name==='timescale')rate=+value;if(name==='sex')gender=value;if(name==='model')model=value;
  }
  a.verified=current===a.map&&a.speed===rate&&/^(m|male)$/i.test(gender)&&/^nicsithsidious_vanilla(\/default)?$/i.test(model);
  a.config=[current,rate,gender,model].join(' ');
  a.warn=[...new Set(log.split(/\r?\n/).filter(s=>/^(?:WARNING: |ERROR: |ICARUS WARNING|.*invalid affect|.*unknown command|.*Can't find scripts\/|.*ERROR:.*(?:ICARUS|script|animation))/i.test(s)&&!/^(?:WARNING: CM_AddFacetBevels|Unknown command "cg_drawFPS")/.test(s)))];
  a.warn.push(...pathReview(a,side,log));
  for(const w of a.warn)diagnostics.push([side,a.idx,a.map,a.script,w]);
  const start=log.indexOf('QA_READY_'),before=start<0?'':log.slice(0,start);
  a.overlap=a.method!=='entry'&&before.lastIndexOf('camera( ENABLE )')>before.lastIndexOf('camera( DISABLE )');
  a.traces=[];let currentScene=null,skipProof='';
  for(let m of log.matchAll(commands)){
   const [full,who,id,cmd,when]=m,kind=cmd.match(/^set\( "(SET_\w+)"/)?.[1]||cmd.match(/^camera\( (\w+)/)?.[1]||'sound';
   if(kind==='ENABLE'){
    let origin=+when;
    if(currentScene){
     const [type,skip]=boundary(a,log,currentScene,who,+when,m.index);
     transitions.push([side,a.idx,a.map,currentScene.actor,who,+when,type,skip]);
     if(type==='unresolved')a.overlap=true;
     else {currentScene.end=+when;origin=currentScene.start;if(skip)skipProof=skip}
    }
    currentScene={actor:who.toLowerCase(),id,offset:m.index,start:origin,events:[],order:{},end:null};
    a.traces.push(currentScene);
   }
   if(!currentScene)continue;
   const actor=cmd.startsWith('camera(')?'camera':who.toLowerCase();
   if(actor==='(null)'||!actor)continue;
   const label=actor+'/'+kind,tick=currentScene.order[label]=(currentScene.order[label]||0)+1;
   currentScene.events.push({label:label+'/'+tick,cmd:clean(cmd),ms:+when-currentScene.start,actor,id});
   if(kind==='DISABLE'){currentScene.end=+when;currentScene=null}
  }
  a.proof={};
  if(a.traces.length&&a.ready&&a.verified&&!a.overlap&&!a.late){
   for(const scene of sceneInfo(a)){
    const why=[];
    if(skipProof===scene.script)why.push('skip input and camera reset');
    const match=s=>lc.includes('run( "'+s+'"')||lc.includes('script scripts/'+s+' executed by ')||lc.includes('bset_use ('+s+')')||lc.includes('bset_spawn ('+s+')');
    if(match(scene.script))why.push('script');
    if(scene.skip&&lc.includes('"set_cinematic_skipscript", "'+clean(scene.skip)+'"')&&sceneInfo(a).filter(s=>s.skip&&clean(s.skip)===clean(scene.skip)).length===1)why.push('skip binding');
    const owners=scene.bindings.filter(b=>b.file===scene.script).map(b=>b.owner).filter(Boolean);
    if(owners.some(o=>a.traces.some(t=>t.actor===o))&&sceneInfo(a).filter(s=>s.bindings.some(b=>owners.includes(b.owner))).length===1)why.push('camera owner');
    const coords=scene.moves.filter(v=>v[0]===59&&v[1]===1096810496);
    if(coords.some(v=>a.traces.some(t=>t.events.some(e=>{
     let m=e.cmd.match(/^camera\( move, <([-\d.]+) ([-\d.]+) ([-\d.]+)>/);
     return m&&[1,2,3].every(i=>Math.abs(Number(m[i])-v[i+1])<.02);
    }))))why.push('camera coordinates');
     if(taggedShot(a,scene))why.push('ordered camera tags');
     if(why.length)a.proof[scene.script]=why.join(', ');
   }
  }
  a.cues=a.traces.flatMap((t,i)=>t.events.map(e=>({...e,key:(i+1)+'/'+e.label})));
  a.log=log;
 }
 return new Map(list.map(a=>[key(a),a]));
}
const sp=read('sp'),nic=read('nic');
const header=['Map','Route','Requested script','Method','Command','SP step','NicJK step','SP outcome','NicJK outcome','SP starts','NicJK starts','SP cues','NicJK cues','Equal cues','Changed cues','SP only','NicJK only','SP warnings','NicJK warnings','SP identified scripts','NicJK identified scripts','Result','Timing eligible','Peak ms','SP settings','NicJK settings'];
const report=[header],diff=[['Map','Route','Cue','OpenJK SP','NicJK','SP relative ms','NicJK relative ms','Difference ms','Evidence class']],group=[];
const names=o=>Object.keys(o?.proof||{}).join(' | ');
const mapEvents=a=>new Map(a?.cues.map(e=>[e.key,e.cmd])||[]);
const perActor=[['Map','Route','Actor or camera','Equal cues','Changed cues','SP only','NicJK only','Largest absolute timing difference for equal cues (ms)','Timing eligible']];
const intervals=[['Map','Route','Take','Actor','Goal','Task','Next command','Value','Occurrence','SP interval ms','NicJK interval ms','Difference ms']];
for(const id of new Set([...sp.keys(),...nic.keys()])){
 const a=sp.get(id),b=nic.get(id),r=a||b,l=mapEvents(a),h=mapEvents(b);
 const both=a&&b,shared=both?Object.keys(a.proof).filter(k=>b.proof[k]):[];
 let state=!both?'not paired':!a.ready||!b.ready||[a,b].some(s=>['client-exit','load-timeout','blocked-by-camera'].includes(s.status))?'interrupted or blocked':a.overlap||b.overlap?'overlapping cameras':!a.cam&&!b.cam?'no camera observed':!a.cam||!b.cam?'one camera missing':!a.verified||!b.verified||a.speed!==b.speed?'check runtime settings':!shared.length?'unconfirmed scene':a.status!=='disabled'||b.status!=='disabled'?'partial or skipped':'complete';
 const timing=state==='complete'&&!a.late&&!b.late&&a.speed===1&&b.speed===1&&a.traces.every(t=>t.end!=null)&&b.traces.every(t=>t.end!=null);
 if(timing)for(const row of require('./route-intervals.cjs').pairedIntervals(a.log,b.log))intervals.push([r.map,r.idx,...row]);
 if(both&&(a.status==='needs-setup'||b.status==='needs-setup'))state='needs setup';
 if(both&&(a.late||b.late))state='trace began after load';
 if(both&&a.method==='conveyor'&&a.status==='sampled'&&b.status==='sampled'&&!a.cam&&!b.cam)
  state='brush observation only';
 let same=0,changed=0,left=0,right=0,peak=0,other=0;
 const actors=new Map();
 const am=new Map(a?.cues.map(e=>[e.key,e.ms])||[]),bm=new Map(b?.cues.map(e=>[e.key,e.ms])||[]);
 if(both&&a.cam&&b.cam&&state!=='needs setup')for(const k of new Set([...l.keys(),...h.keys()])){
  const x=l.get(k),y=h.get(k),dt=x&&y?bm.get(k)-am.get(k):'';
  const actor=k.split('/').slice(1,-2).join('/');
  if(!actors.has(actor))actors.set(actor,[0,0,0,0,0]);
  const totals=actors.get(actor);
  totals[x===y?0:x&&y?1:x?2:3]++;
  if(x===y&&timing)totals[4]=Math.max(totals[4],Math.abs(dt));
  if(x===y){same++;peak=Math.max(peak,Math.abs(dt));if(!timing||Math.abs(dt)<=100)continue}
  else if(x&&y)changed++;else if(x)left++;else right++;
  const ambient=sceneInfo(r).some(s=>s.randomWaits&&shared.includes(s.script))&&/\/npc_jedi\d+\//.test(k);
  const moved=(!x||!y)&&(x||y).startsWith('sound(')&&[...(x?nic:sp).values()].find(s=>s.map===r.map&&key(s)!==id&&clean(s.log).includes(x||y));
  if(moved)other++;
  diff.push([r.map,r.script||'entry',k,x,y,am.get(k),bm.get(k),timing?dt:'',moved?'same sound logged in step '+moved.idx:ambient?'student with random waits in scene':state]);
 }
 if(state==='complete')state=changed+left+right?'command differences':a.warn.length+b.warn.length?'inspect warnings':timing?'commands equal at 1x':'commands equal at speed';
 if(state==='command differences'&&other===changed+left+right)state='sound in adjacent step';
 for(const [actor,[equal,changed,left,right,peak]] of actors)
  perActor.push([r.map,r.idx,actor,equal,changed,left,right,timing&&equal?peak:'',timing?'yes':'no']);
 group.push({state});
 report.push([r.map,r.idx,r.script,r.method,r.cmd,a?.idx,b?.idx,a?.status,b?.status,a?.cam,b?.cam,a?.cues.length,b?.cues.length,same,changed,left,right,a?.warn.length,b?.warn.length,names(a),names(b),state,timing?'yes':'no',timing?peak:'',a?.config,b?.config]);
}
const sites=[['Map','Camera script','Enable ordinal','ICARUS instruction (0-based)','Route type','Candidate command','SP evidence','NicJK evidence','Both identified','Needs branch proof','Actor prerequisites to check','Random waits']];
const found=(list,m,s,n)=>[...list.values()].filter(r=>r.map===m&&r.proof[s.script]&&(s.count===1||new RegExp('\\bescape'+n+'\\b','i').test(r.log))).map(r=>r.idx+' '+r.proof[s.script]+' ('+r.status+')').join(' | ');
for(const m of plan.maps)for(const s of m.scenes)for(let i=0;i<s.count;i++){
 const a=found(sp,m.map,s,i+1),b=found(nic,m.map,s,i+1);
 sites.push([m.map,s.script,i+1,s.sites[i],s.mode,s.cmd,a,b,a&&b?'yes':'no',s.count>1||/_(?:d|l|ds|ls)$|side|skip/.test(s.script)?'yes':'',(s.requires||[]).join(' '),s.randomWaits??'']);
}
const helpers=[['Map','Script','Kind','SP dispatch logged','NicJK dispatch logged']];
for(const e of [...plan.support,...plan.shared.filter(script=>!plan.maps.some(m=>m.scenes.some(s=>s.script===script))).map(script=>({map:'shared',script}))]){
 const dispatched=map=>[...map.values()].filter(r=>(e.map===r.map||e.map==='shared')&&new RegExp('(?:run\\( "|bset_\\w+ \\(|script scripts/)'+e.script.replace(/[.*+?^\x24{}()|[\]\\]/g,'\\$&')+'(?=[" )])','i').test(r.log)).map(a=>a.map+' step '+a.idx).join(' | ');
 helpers.push([e.map,e.script,e.map==='shared'?'shared camera start':'camera helper',dispatched(sp),dispatched(nic)]);
}
const summary={maps:plan.maps.length,spSteps:sp.size,nicSteps:nic.size,spReadyMaps:new Set([...sp.values()].filter(s=>s.ready&&s.verified).map(s=>s.map)).size,nicReadyMaps:new Set([...nic.values()].filter(s=>s.ready&&s.verified).map(s=>s.map)).size,spCameras:[...sp.values()].reduce((n,r)=>n+r.cam,0),nicCameras:[...nic.values()].reduce((n,r)=>n+r.cam,0),mappedSites:sites.length-1,pairedIdentification:sites.filter(s=>s[8]==='yes').length,outcomes:count(group,'state')};
csv('routes',report);csv('differences',diff);csv('diagnostics',diagnostics);csv('camera-sites',sites);csv('helper-scripts',helpers);
csv('camera-transitions',transitions);
csv('actor-cues',perActor);
csv('movement-intervals',intervals);
csv('camera-paths',paths);
fs.writeFileSync(path.join(out,'summary.json'),JSON.stringify(summary,null,2));
console.log(JSON.stringify(summary));
