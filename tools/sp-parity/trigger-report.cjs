// Compare authenticated ICARUS ENABLE sites, never the closest trigger or nth shot.
const fs=require('node:fs'),path=require('node:path');
const {events,compare,byActor,errors,csv}=require('./speed-report.cjs');
const {parse,viewAt,wrap,acrossPathCut}=require('./camera-compare.cjs');
const read=f=>fs.readFileSync(f,'utf8'),json=f=>JSON.parse(read(f)),exists=fs.existsSync;
const closed=x=>!!x&&/^(?:credits|disable|handoff:\d+|exit:\+?[\w-]+)$/.test(x.end)&&x.end!=='handoff:0';
const sides=['sp','nic'];
const basename=x=>x.toLowerCase().replace(/^maps\//,'').replace(/\.bsp$/,'');
// An interpolated position between two shots does not represent a rendered
// frame. Keep the actual view samples near cuts in a separate evidence file.
function viewDifferences(a,b,span){
 const cuts=Array.from(new Set([...a.cuts,...b.cuts]));
 const ticks=[],edge=[],brackets=[],peak=[null,null,null,null,null],round=x=>Number(x.toFixed(3));
 let eligible=0;
 const near=t=>cuts.some(c=>Math.abs(t-c)<=150);
 for(const [side,v] of [['sp',a],['nic',b]])for(const [t,...values] of v.samples){
  if(near(t-v.server)||v.pathJumps?.some(c=>Math.abs(t-v.server-c)<=160))edge.push([side,t-v.server,...values]);
 }
 for(let dt=250;dt<span;dt+=50){
  if(near(dt))continue;
  const left=acrossPathCut(a,dt),right=acrossPathCut(b,dt);
  if(left||right){
   brackets.push([dt,...(left||['','','']),...(right||['','',''])]);
   continue;
  }
  eligible++;
  const x=viewAt(a,a.server+dt),y=viewAt(b,b.server+dt);
  if(!x||!y)continue;
  const delta=x.map((v,k)=>Math.abs(k>=4?wrap(v-y[k]):v-y[k]));
  const err=[Math.hypot(...delta.slice(1,4)),...delta.slice(4),delta[0]].map(round);
  if(!err.every(Number.isFinite))throw Error('Nonfinite view measurement');
  err.forEach((v,k)=>peak[k]=Math.max(peak[k]??0,v));
  ticks.push([dt,...x.map(round),...y.map(round),...err]);
 }
 return {ticks,peak,edge,eligible,brackets};
}
function extract(plan,goals,a,log){
 const found=[],probes=[],invalid=[],loads=[],warnings=new Set(a.issues||[]);
 let clip=null,mark=null,active=null,last=0;
 const map=a.map;
 function finish(end,t){
  if(!clip)return;
  const block=clip.lines.join('\n'),view=parse(block,plan.pathCuts);
  clip.ev=events(block);clip.end=end;clip.view=view;
  clip.ms=Number.isFinite(t)?t-clip.start:null;
  if(end.startsWith('exit:')||!closed(clip))clip.ms=Number.isFinite(view.server)?t-view.server:null;
  if(!Number.isFinite(clip.ms)||clip.ms<0)clip.ms=null;
  delete clip.lines;
  if(clip.no)found.push(clip);
  clip=null;
 }
 for(const l of log.split(/\r?\n/)){
  const [type,m,t,i,id,phase,...p]=l.split(' ');
  if(type==='SPEED_LOAD'){
   if(loads.length){finish('reload',last);active=null;mark=null}
   loads.push([basename(m),+i]);last=+t;continue;
  }
  if(type==='SPEED_FRAME'&&basename(m)===map){
   last=+t;
   if(active&&!active.check&&last-active.time>=150&&last-active.time<=1400&&!+i){
    const xyz=p.slice(0,3).map(Number);
    active.check=xyz;
    active.snapped=Math.hypot(...xyz.map((v,k)=>v-active.pos[k]))>400&&!active.inside&&!active.seen.length;
   }
  }
  if(type==='SPEED_CREDITS'&&map==='kor2'&&m==='1'&&clip?.creditsCommand&&
     a.status==='credits'&&a.creditsCommand===clip.creditsCommand&&a.creditsAt===last&&
     Number.isFinite(a.last)&&a.last-last>=14000&&!a.death&&!a.failure&&
     log.includes('SPEED_FRAME kor2 '+a.last+' ')){
   finish('credits',clip.creditsCommand);break;
  }
  if(type==='SPEED_EXIT'&&basename(m)===map){
   const real=a.status==='exit-trigger'&&((a.exit===i&&a.exitTime===+t)||
    (a.menu===i&&a.menuTime===+t&&require('./mission-route.cjs').menuConfirmed(a)));
   finish(real?'exit:'+basename(i):'unconfirmed-exit',+t);break;
  }
  if(/^SPEED_(LAND|INSIDE|USE|LEAVE)$/.test(type)){
   if(basename(m)!==map||goals[+i]?.[0]!==+id){warnings.add('Unexpected input '+l);continue}
   if(type==='SPEED_LAND'){
    active={id:+id,index:+i,time:+t,phase:+phase,pos:p.map(Number),inside:false,use:false,seen:[]};
    probes.push(active);if(!active.phase)active=null;
   }else if(active?.id===+id){
    if(type==='SPEED_USE')active.use=true;
    if(type==='SPEED_INSIDE')active.inside=true;
    if(type==='SPEED_LEAVE'){active.leave=+t;active=null}
   }
   continue;
  }
  const b=/^DEBUG: (.*?)\((\d+)\): (.*?); \[(\d+)\]$/.exec(l);
  if(b){
   const [,actor,id,cmd,stamp]=b;
   if(clip&&/^set\( "SET_CLOSINGCREDITS", "DEFAULT" \)$/i.test(cmd)&&
      plan.sites.some(x=>x.no===clip.no&&x.map===map&&x.key==='kor2/theclosingcredits#0'))clip.creditsCommand=+stamp;
   if(cmd.startsWith('QA_SITE ')){
    mark={actor,id,stamp,no:Number(cmd.slice(8))};continue;
   }
   if(cmd==='camera( ENABLE )'){
    const site=plan.sites.find(s=>s.no===mark?.no&&s.map===map);
    const no=site&&mark.actor===actor&&mark.id===id&&mark.stamp===stamp?site.no:0;
    finish('handoff:'+no,+stamp);
    if(!no)invalid.push([stamp,actor,mark?.no??'missing']);
    clip={no,start:+stamp,actor,lines:[],trigger:active?.id??null};
    if(no&&active)active.seen.push(no);
   }
   mark=null;
   if(cmd==='camera( DISABLE )'&&clip){clip.lines.push(l);finish('disable',+stamp);continue}
  }
  if(clip&&/^(?:DEBUG: |CAMPLENS |CAMPCLOCK |SPCLOCK )/.test(l))clip.lines.push(l);
 }
 finish('open-'+a.status,last);
 const issues=[];
 if(a.profile!==true)issues.push('player profile');
 if(a.requestedSkill!==undefined){
  const readings=[...log.matchAll(/^SPEED_SKILL (-?\d+)\r?$/gm)];
  if(a.skill!==a.requestedSkill||![0,1,2].includes(a.skill)||readings.length!==1||+readings[0][1]!==a.skill)issues.push('difficulty');
 }
 if(a.fixed!==(a.speed===1?'0':'50')||a.scale!=='1')issues.push('clock');
 if(loads.length!==1||loads[0]?.[0]!==map||loads[0]?.[1]!==goals.length)issues.push('map or inputs');
 if(a.starts!==found.length+invalid.length||invalid.length)issues.push('unidentified start');
 if(!a.begun||!a.ready||!a.loaded)issues.push('incomplete load');
 if(a.status==='client-exit'||a.status.includes('timeout'))issues.push(a.status);
 return {found,probes,invalid,issues,warnings:[...warnings]};
}
function paired(sp,nic){
 if(!sp||!nic)return {state:sp?'SP only':nic?'NicJK only':'Unseen',match:false};
 if(sp.skillError||nic.skillError||sp.skill!==nic.skill)return {state:'Incomplete',why:'Difficulty mismatch or unverified setting',match:false};
 const result={state:'Review',match:false};
 if(!closed(sp)||!closed(nic))return {...result,state:'Incomplete',why:sp.end+' / '+nic.end};
 const c=compare(sp.ev.camera,nic.ev.camera),v=compare(sp.ev.voice,nic.ev.voice),anim=byActor(sp.ev.anim,nic.ev.anim);
 Object.assign(result,{first:c.first,drift:c.peak,voice:v.first,voiceDrift:v.peak,anim:anim.join(', ')});
 result.details=[];
 function explain(name,x,y,test){
  if(!(test.first||test.peak>100))return;
  const i=test.first?test.first-1:x.findIndex((e,j)=>Math.abs(e.relative-y[j].relative)===test.peak);
  const description=z=>z?z.relative+' ms · '+z.who+' · '+z.cmd:'missing';
  result.details.push([name+' '+(i+1),description(x[i]),description(y[i])]);
 }
 explain('Camera',sp.ev.camera,nic.ev.camera,c);explain('Voice',sp.ev.voice,nic.ev.voice,v);
 for(const who of anim){
  const x=sp.ev.anim.filter(e=>e.who===who),y=nic.ev.anim.filter(e=>e.who===who);
  explain('Animation for '+who,x,y,compare(x,y));
 }
 if(sp.error||nic.error)return {...result,why:[sp.error,nic.error].filter(Boolean).join(' / ')};
 if(sp.trigger!==nic.trigger)return {...result,why:'Different approaches'};
 if(sp.end!==nic.end)return {...result,why:'Different camera endings'};
 if(!c.verified)return {...result,why:'Camera command '+(c.first||'missing')};
 result.match=true;
 const reasons=[];
 if(v.first)reasons.push('voice cue '+v.first);
 if(anim.length)reasons.push('animation on '+anim.join(', '));
 if(c.peak>100)reasons.push('command timing');
 if(v.peak>100)reasons.push('voice timing');
 if(sp.ms===null||nic.ms===null||Math.abs(sp.ms-nic.ms)>100)reasons.push('duration');
 const span=Math.min(sp.ms,nic.ms);
 let lens={ticks:[],peak:[null,null,null,null,null],edge:[],eligible:0};
 if(span&&Number.isFinite(sp.view.server)&&Number.isFinite(nic.view.server)){
  lens=viewDifferences(sp.view,nic.view,Math.min(span,1100000));
 }
 result.lens=lens;
 if(!lens.ticks.length)reasons.push('no paired view samples');
 else{
  if(lens.ticks.length<lens.eligible*.9)reasons.push('sparse view samples');
  if(lens.peak[0]>1||lens.peak.slice(1).some(n=>n>.15))reasons.push('view difference');
  const outside=t=>t[15]>1||t.slice(16).some(n=>n>.15);
  result.inRange=lens.ticks.filter(t=>!outside(t)).length;
  const t=lens.ticks.find(outside);
  if(t)result.details.push(['First view difference at '+t[0]+' ms',t.slice(1,8).join(' / '),t.slice(8,15).join(' / ')]);
 }
 if(reasons.length)result.why=reasons.join(' · ');else result.state='Within limits';
 return result;
}
const unique=a=>[...new Set(a)];
function report(out,runs,reference){
 if(!runs.length)throw Error('Provide at least one trigger run');
 fs.mkdirSync(out,{recursive:true});
 const plan=json(path.join(runs[0],'trigger-plan.json'));
 const fixtures=reference?json(reference):[];
 if(reference&&(!Array.isArray(fixtures)||fixtures.length!==plan.sites.length||plan.sites.some(q=>fixtures.filter(v=>v.key===q.key&&v.map===q.map).length!==1)))throw Error('Different controlled camera inventory');
 for(const dir of runs.slice(1)){
  const next=json(path.join(dir,'trigger-plan.json'));
  if(JSON.stringify(next.sites)!==JSON.stringify(plan.sites))throw Error('Different site inventories');
  for(const [map,pts] of Object.entries(next.points)){
   const same=plan.points[map];
   if(!same)throw Error('Different maps');
   for(const p of pts){
    const ref=same.find(q=>q.id===p.id);
    const identity=q=>JSON.stringify([q.id,q.kind,q.entity,q.flags,q.name,q.pos,q.min,q.max,Object.keys(q.links).sort(),q.support]);
    if(ref&&identity(ref)!==identity(p))throw Error('Changed location '+map+' '+p.id);
    if(!ref){if(!p.support)throw Error('Changed trigger inventory');same.push(p)}
   }
  }
 }
 const save=(file,header,data)=>fs.writeFileSync(path.join(out,file+'.csv'),csv([header,...data]));
 const sets=new Map(),reports=[],attempts=[],messages=[],approaches=[],commands=[],frames=[],observations=[],pairs=[],landed={},steps=[],totals={},actors=[],cast=[];
 const keyHeader=['Run','Engine','Map','Step'];
 const tags=new Set(),brackets=[];
 for(const dir of runs){
  const run=path.basename(dir);
  if(tags.has(run))throw Error('Use distinct run tags');tags.add(run);
  const inputs=json(path.join(dir,'inputs.json'));
  // Use only this run's own path metadata. Older runs without an index
  // retain all their original interpolation results.
  const localPlan={...plan,pathCuts:json(path.join(dir,'trigger-plan.json')).pathCuts};
  for(const s of sides){
   const base=path.join(dir,s),index=path.join(base,'attempts.jsonl');if(!exists(index))continue;
   const extra=errors(base),pf=path.join(base,'process.log');
   if(exists(pf))for(const l of read(pf).trim().split(/\r?\n/)){
    const code=l.match(/exit code (-?\d+)/)?.[1];
    if(code&&+code)messages.push([run,s,'','','process','0x'+(+code>>>0).toString(16).toUpperCase()]);
   }
   for(const a of read(index).trim().split('\n').filter(Boolean).map(JSON.parse)){
    if(a.protectedRun)throw Error('Use compare-protected.cjs for protected encounters. Keep them separate from normal campaign coverage.');
    if(a.skipMode)throw Error('Use compare-skips.cjs for intro skip transitions.');
    const key=[run,s,a.map,a.idx],map=a.map,goals=inputs[map],log=read(path.join(base,'step-'+a.idx+'.log'));
    if(!goals||a.side!==s||goals.some(q=>q.length!==8))throw Error('Inconsistent trigger plan '+key);
    const r=extract(localPlan,goals,a,log);
    for(const l of log.split(/\r?\n/)){
     if(l.startsWith('SPEED_CAST '))cast.push([...key,...l.split(' ').slice(2)]);
     if(l.startsWith('SPEED_ACTOR ')){
      const f=l.split(' ');
      actors.push([...key,...f.slice(2,11),f.slice(11).join(' ')]);
     }
    }
    const error=r.issues.join(', ');
    for(const l of new Set([...r.warnings,...(extra.get(a.idx)||[])]))messages.push([...key,'console',l]);
    for(const [stamp,actor,number] of r.invalid)messages.push([...key,'unknown site',[stamp,actor,number].join(' ')]);
    if(error)messages.push([...key,'validation',error]);
    if(!['exit-trigger','route-end'].includes(a.status))messages.push([...key,'stop',a.status]);
    const stop=a.status==='route-end'&&a.hp<=0?'death at route end':a.status;
    const rec={run,s,map,idx:a.idx,status:stop,profile:a.profile,fixed:a.fixed,scale:a.scale,elapsed:a.elapsed,exit:a.exit,error,starts:r.found.length,unknown:r.invalid.length,land:r.probes.filter(p=>p.phase&&p.phase!==3&&!p.snapped).length,planned:goals.length};
    rec.skill=a.skill;rec.requestedSkill=a.requestedSkill;
    attempts.push(rec);
    steps.push([...key,stop,a.exit,a.elapsed,a.profile,a.fixed,a.scale,r.found.length,r.invalid.length,rec.land,goals.length,error,a.requestedSkill,a.skill]);
    for(const goal of goals){
     const id=goal[0],info=plan.points[map].find(x=>x.id===id),p=r.probes.find(p=>p.id===id);
     const state=!p?'Unvisited':!p.phase?'No safe landing':p.snapped?'Displaced':p.phase===3?'Air drop':p.phase===2?'Inside':'Outside';
     if(p?.phase&&p.phase!==3&&!p.snapped)(landed[map+'#'+id]??=new Set()).add(s);
     approaches.push([...key,id,goal[1]===6?'encounter':info.kind,info.entity,info.name,info.support||Object.keys(info.links).join(' '),state,p?.time,...(p?.pos||['','','']),p?.inside,p?.use,p?.leave,p?.seen.join(' '),...(p?.check||['','',''])]);
    }
    const group=run+'/'+map;
    if(!sets.has(group))sets.set(group,{});
    const data=sets.get(group);
    if(data[s])throw Error('Duplicate map in '+run);
    data[s]={a,r};
    const counts=new Map();
    for(const clip of r.found){
     const k=clip.no,occ=(counts.get(k)||0)+1;counts.set(k,occ);
     clip.error=error;clip.occ=occ;clip.skill=a.skill;clip.skillError=r.issues.includes('difficulty');
     const h=[...key,k,occ,clip.trigger];
     observations.push([...h,clip.actor,clip.start,clip.end,clip.ms,clip.ev.camera.length,clip.ev.voice.length,clip.ev.anim.length,clip.view.samples.length,error]);
     for(const [channel,arr] of Object.entries(clip.ev))for(const e of arr)commands.push([...h,channel,e.relative,e.who,e.cmd]);
    }
   }
  }
 }
 const edges=[],fields=['FOV','X','Y','Z','pitch','yaw','roll'];
 const peaks=['Position','Pitch','Yaw','Roll','FOV'];
 for(const site of plan.sites){
  const tries=[],map=site.map;let requested=false;
  for(const [group,run] of sets){
   if(group.split('/')[1]!==map)continue;
   requested=true;
   const [sp,nic]=sides.map(s=>run[s]?.r.found.filter(c=>c.no===site.no)||[]);
   for(let j=0;j<Math.max(sp.length,nic.length);j++){
    const x=sp[j],y=nic[j],p=paired(x,y),tag=group.split('/')[0];
    const label=z=>z?(z.trigger??'auto')+' · '+z.end:'';
    const count=z=>z?[z.ev.camera.length,z.ev.voice.length,z.ev.anim.length].join('/'):'';
    const row={run:tag,n:j+1,sp:label(x),nic:label(y),a:count(x),b:count(y),ms:x?.ms,ms2:y?.ms,
     state:p.state,why:p.why||'',match:p.match,drift:p.drift,voiceDrift:p.voiceDrift,peak:p.lens?.peak,samples:p.lens?.ticks.length||0,inRange:p.inRange,details:p.details};
    if(x&&y&&!x.skillError&&!y.skillError&&x.skill===y.skill&&x.skill!==undefined)row.skill=x.skill;
    const h=[tag,map,site.no,j+1];
    pairs.push([...h,row.sp,row.nic,row.a,row.b,row.ms,row.ms2,p.state,p.match,p.why,p.first,p.drift,p.voice,p.voiceDrift,p.anim,row.samples,...(row.peak||Array(5).fill(null)),row.inRange,row.skill]);
    for(const f of p.lens?.ticks||[])frames.push([...h,...f]);
    for(const f of p.lens?.edge||[])edges.push([...h,...f]);
    for(const f of p.lens?.brackets||[])brackets.push([...h,...f]);
    tries.push(row);
   }
  }
  // An extra occurrence on either side keeps a site under review.
  const sp=tries.some(t=>t.sp),nic=tries.some(t=>t.nic),both=tries.some(t=>t.sp&&t.nic);
  const same=both&&tries.every(t=>t.match),matchedOnce=tries.some(t=>t.match);
  let state=!requested?'Outside run':!sp&&!nic?'Unseen':!nic?'SP only':!sp?'NicJK only':!both?'Separate runs':
    tries.some(t=>t.state==='Incomplete')?'Incomplete':tries.every(t=>t.state==='Within limits')?'Within limits':'Review';
  const reasons=unique(tries.map(t=>t.why||(!t.sp||!t.nic?t.state:'')).filter(Boolean));
  const links=plan.points[map].filter(p=>Object.hasOwn(p.links,site.script)).map(p=>p.id);
  const control=fixtures.find(v=>v.key===site.key&&v.map===map);
  const fixture=control?{status:control.status,ops:control.ops,peak:control.peak,samples:control.ticks.length}:undefined;
  const complete=tries.some(t=>t.sp&&t.nic&&t.state!=='Incomplete');
  reports.push({...site,state,same,matchedOnce,complete,sp,nic,both,links,tries,reasons,fixture});
 }
 const retry={},routes=[],pairIds=[],locations=[];
 for(const [map,pts] of Object.entries(plan.points)){
  const attempted=attempts.some(a=>a.map===map);
  for(const p of pts){
   const evidence=landed[map+'#'+p.id]||new Set();
   routes.push([map,p.id,p.kind,p.entity,p.name,...p.min,...p.max,Object.keys(p.links).join(' '),evidence.has('sp'),evidence.has('nic'),p.support||'']);
   const trials=approaches.filter(row=>row[2]===map&&row[4]===p.id).map(a=>({
    run:a[0],engine:a[1],landing:a[9],overlap:a[14],button:a[15],sites:a[17]||''
   }));
   locations.push({map,id:p.id,kind:p.kind,role:p.support||Object.keys(p.links).join(', '),pair:evidence.size===2,trials});
   if(evidence.size===2)pairIds.push([map,p.id]);
   else if(attempted)(retry[map]??=[]).push(p.id);
  }
 }
 Object.assign(totals,{maps:Object.keys(plan.points).length,sites:reports.length,points:routes.length,pairedLandings:pairIds.length,
  same:reports.filter(r=>r.same).length,both:reports.filter(r=>r.both).length,matchedOnce:reports.filter(r=>r.matchedOnce).length,
  complete:reports.filter(r=>r.complete).length,withinOnce:reports.filter(r=>r.tries.some(q=>q.state==='Within limits')).length,
  pairedMaps:unique(attempts.map(a=>a.map)).filter(m=>sides.every(s=>attempts.some(a=>a.map===m&&a.s===s&&a.status!=='load-timeout'))).length,
  unknown:attempts.reduce((n,r)=>n+r.unknown,0),samples:frames.length,
  states:Object.fromEntries(unique(reports.map(r=>r.state)).map(st=>[st,reports.filter(r=>r.state===st).length]))});
 for(const s of sides)totals[s]={maps:unique(attempts.filter(r=>r.s===s).map(r=>r.map)).length,
  starts:reports.filter(r=>r[s]).length,land:routes.filter(r=>r[s==='sp'?12:13]).length,
  profiles:attempts.filter(r=>r.s===s&&r.profile).length,attempts:attempts.filter(r=>r.s===s).length};
 totals.skillPairs=reports.filter(r=>r.tries.some(q=>q.match&&q.skill!==undefined)).length;
 totals.skillStrict=reports.filter(r=>r.tries.some(q=>q.state==='Within limits'&&q.skill!==undefined)).length;
 const data={totals,reports,attempts,retry,locations};
 save('sites',['ID','Map','Script#instruction','Mode','Approach IDs','SP','NicJK','Paired','Camera sequence matched','State','Reason','Separate controlled start','Controlled view samples','One completed pair','At least one matching pair'],reports.map(r=>[r.no,r.map,r.key,r.mode,r.links.join(' '),r.sp,r.nic,r.both,r.same,r.state,r.reasons.join(' | '),r.fixture?.status,r.fixture?.samples,r.complete,r.matchedOnce]));
 save('destinations',['Map','ID','Approach','Class','Name','Min X','Min Y','Min Z','Max X','Max Y','Max Z','Possible scripts','SP landed','NicJK landed','Prerequisite'],routes);
 save('attempts',[...keyHeader,'Stop','Exit','Elapsed s','Profile','Fixed time','Scale','Known starts','Unknown starts','Landings','Planned','Validation','Requested difficulty','Engine difficulty'],steps);
 save('messages',[...keyHeader,'Kind','Message'],messages);
 save('actors',[...keyHeader,'Map ms','Point','Trigger','Actor ID','Health','Weapon ID','X','Y','Z','Script name'],actors);
 save('cast',[...keyHeader,'Map ms','Point','Trigger','Named actors'],cast);
 save('approaches',[...keyHeader,'ID','Approach','Class','Name','Possible scripts or prerequisite','Landing','Map ms','X','Y','Z','Bounds overlap','Button','Left ms','Starts in window','Next X','Next Y','Next Z'],approaches);
 const h=[...keyHeader,'Site','Occurrence','Approach'];
 save('observations',[...h,'Owner','Script ms','End','Duration ms','Camera','Voice','Animation','View samples','Validation'],observations);
 save('commands',[...h,'Channel','Relative ms','Owner','Instruction'],commands);
 const pairHead=['Run','Map','Site','Occurrence'];
 save('pairs',[...pairHead,'SP','NicJK','SP C/V/A','NicJK C/V/A','SP ms','NicJK ms','State','Camera matched','Review','First camera diff','Max camera ms','First voice diff','Max voice ms','Animation differences','View samples',...peaks,'Within view tolerance','Verified difficulty'],pairs);
 save('camera-samples',[...pairHead,'Relative ms',...fields.map(k=>'SP '+k),...fields.map(k=>'NicJK '+k),...peaks],frames);
 save('camera-cuts',[...pairHead,'Client','Relative ms',...fields],edges);
 save('camera-brackets',[...pairHead,'Relative ms','SP cut','SP before','SP after','NicJK cut','NicJK before','NicJK after'],brackets);
 fs.writeFileSync(path.join(out,'audit.json'),JSON.stringify(data,null,2));
 fs.writeFileSync(path.join(out,'unreached.json'),JSON.stringify(retry,null,2));
 fs.writeFileSync(path.join(out,'index.html'),require('./trigger-page.cjs')(data));
 console.log(JSON.stringify(totals));return data;
}
module.exports={extract,paired,closed,report,viewDifferences};
if(require.main===module){
 const args=process.argv.slice(3),i=args.indexOf('--controlled');
 if(i>=0&&i!==args.length-2)throw Error('Use --controlled path/to/comparison.json last');
 report(process.argv[2],i<0?args:args.slice(0,i),i<0?undefined:args[i+1]);
}
