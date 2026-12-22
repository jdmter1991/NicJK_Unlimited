// Visible, local clients. One checkpoint per map and a single retry after a load failure.
const fs=require('fs'),p=require('path');
const [run,side,game,speed,mode,only,pid]=process.argv.slice(2);
const starts=require(p.join(run,'starts.json')),all=require(p.join(run,'route-plan.json')).maps.map(m=>m.map);
const maps=(only==='all'?all:only.split(',')).filter(q=>starts.some(s=>s.map===q));
const opening=mode==='opening';
if(!maps.length||maps.some(q=>!all.includes(q)||!/^[a-z0-9_]+$/.test(q))||!['nic','sp'].includes(side)||speed!=='1'||!['opening','audit'].includes(mode))throw Error('Arguments');
const out=p.join(run,side),file=n=>p.join(game,n),log=file('qconsole.log'),index=p.join(out,'index.json'),results=p.join(out,'steps.jsonl');
let {i,retry}=fs.existsSync(index)?require(index):{i:0,retry:0};
const save=()=>fs.writeFileSync(index,JSON.stringify({i,retry}));
const ready=new Int32Array(new SharedArrayBuffer(4));
function write(n,v){
 const a=file(n+'.tmp');fs.writeFileSync(a,v+'\n');
 for(let j=0;;j++)try{fs.renameSync(a,file(n));break}catch(e){if(j>30)throw e;Atomics.wait(ready,0,0,20)}
}
const hilt=side==='sp'?'set g_saber saber_sidious_hd\nset g_saber2 ""\nset g_saber_type single\nset g_saber_color red':'set saber1 saber_sidious_hd\nset saber2 none\nset color1 0';
const model=side==='sp'?'sex m;g_char_model nicsithsidious_vanilla':'sex male;model nicsithsidious_vanilla/default;headmodel nicsithsidious_vanilla/default;cg_debugAnim -2';
const pulse=i=>'pulse'+i+'.cfg';
function cfg(i){
 write(pulse(i),'// hold');
 if(opening){
  const trace=side==='sp'&&maps[i]==='t2_rancor'?'developer 0;g_ICARUSDebug 0':'developer 1;g_ICARUSDebug 5';
  return ['echo BEGIN_CAMQA_'+i,'timescale 1',trace,model,hilt,'devmap '+maps[i],'wait 20','developer 1;g_ICARUSDebug 5',model,'wait 20','mapname','sex','model',side==='sp'?'g_saber\ng_saber2':'saber1\nsaber2','which models/weapons2/saber_sidious_hd/saber_w.glm','echo READY_CAMQA_'+i,'set qaPulse "wait 12;exec '+pulse(i)+';vstr qaPulse"'].join('\n');
 }
 if(side==='nic')write('active'+i+'.cfg','// wait for client');
 return ['echo BEGIN_CAMQA_'+i,side==='sp'?'developer 0;g_ICARUSDebug 0;timescale 1':'developer 1;g_ICARUSDebug 0;timescale 1',model,hilt,'devmap '+maps[i],'wait 30','developer 1;g_ICARUSDebug 5',model,'wait 10','mapname','sex','model',side==='sp'?'g_saber\ng_saber2':'saber1\nsaber2','which models/weapons2/saber_sidious_hd/saber_w.glm','which scripts/qa_cam/'+maps[i]+'.ibi','echo READY_CAMQA_'+i,side==='sp'?'god\nrunscript qa_cam/'+maps[i]+'\nset qaPulse "wait 12;exec '+pulse(i)+';vstr qaPulse"':'set qaPulse "wait 12;exec active'+i+'.cfg;vstr qaPulse"'].join('\n');
}
if(pid==='prepare'){
 if(i>=maps.length){console.log(-1);process.exit(0)}
 if(fs.existsSync(log))fs.renameSync(log,p.join(out,'prev-'+i+'-'+Date.now()+'.log'));
 write('route.cfg',(side==='nic'?[1,2,3,4,5].map(j=>'set sv_master'+j+' ""').join('\n')+'\n':'')+cfg(i)+'\nvstr qaPulse');
 console.log(i);process.exit(0);
}
let cursor=0,tail='',lines=[],start=Date.now(),begun=false,done=false,loaded=0;
let primed=side==='sp',ack=false;
function consume(){
 if(!fs.existsSync(log))return;
 let n=fs.statSync(log).size;if(n<cursor)cursor=0;if(n===cursor)return;
 const f=fs.openSync(log,'r'),b=Buffer.alloc(Math.min(n-cursor,4*1024*1024));
 try{n=fs.readSync(f,b,0,b.length,cursor);cursor+=n}finally{fs.closeSync(f)}
 const rows=(tail+b.toString('latin1',0,n)).replace(/\^[0-9]/g,'').split(/\r?\n/);tail=rows.pop();
 for(let s of rows){
  s=s.replace(/^\d{4}-\d\d-\d\d \d\d:\d\d:\d\d /,'');
  if(s.trim()==='BEGIN_CAMQA_'+i)begun=true;
  if(!begun)continue;
  if(s.trim()==='READY_CAMQA_'+i)ack=true;
  if(s.includes('Going from CS_PRIMED to CS_ACTIVE'))primed=true;
  if(primed&&ack&&!loaded){
   loaded=Date.now();
   if(side==='nic'&&!opening)write('active'+i+'.cfg','wait 15\nmapname\nsex\nmodel\nsaber1\nsaber2\ngod\nrunscript qa_cam/'+maps[i]+'\nset qaPulse "wait 12;exec '+pulse(i)+';vstr qaPulse"');
  }
  if(s.includes('CAMQA_DONE_'+maps[i]))done=true;
  if(s.length<1024&&/CAMQA|CAMPLENS|CAMPMOVE|CAMPENTRY|CAMPCLOCK|SPCLOCK|SPTIMER|camera\(|ERROR:|warning.*(?:script|camera|tag)|failed|not found|saber1|saber2|g_saber|sidious|Cvar (?:sex|model)|mapname|qa_cam|model is set|ACTIVE/i.test(s))lines.push(s);
 }
}
function tick(){
 consume();
 let active=true;try{process.kill(Number(pid),0)}catch{active=false}
 const stop=fs.existsSync(p.join(run,'STOP')),map=maps[i],want=starts.filter(s=>s.map===map);
 if(opening&&loaded&&Date.now()-loaded>2600&&(lines.some(s=>/^CAMPLENS /.test(s))||Date.now()-loaded>6200))done=true;
 if(!done&&!stop&&active&&Date.now()-start<55000+want.length*2500&&(!loaded||Date.now()-loaded<9500+want.length*2500))return setTimeout(tick,120);
 const trace=lines.join('\n'),status=stop?'stop':done?'done':!active?'exit':'timeout',name=map+'-'+retry+'.log';
 fs.writeFileSync(p.join(out,name),trace+'\n');
 const row={map,status,name,count:want.length,markers:new Set(trace.match(/CAMQA_START_\d+/g)||[]).size,clocks:(trace.match(/(?:SPCLOCK|CAMPCLOCK) map=/g)||[]).length,frames:(trace.match(/CAMPLENS /g)||[]).length};
 console.log(side,map,status,row.markers,row.clocks,row.frames);
 fs.appendFileSync(results,JSON.stringify(row)+'\n');
 const old=i;
 if(!stop){if(!done&&!retry)retry=1;else{i++;retry=0}save()}
 if(stop||!active||!done||i>=maps.length){
  if(active)write(pulse(old),'set qaPulse ""\nquit');
  process.exit(stop||i>=maps.length?0:2);
 }
 write(pulse(old),cfg(i));start=Date.now();begun=done=ack=false;primed=side==='sp';lines=[];loaded=0;
 setTimeout(tick,150);
}
tick();
