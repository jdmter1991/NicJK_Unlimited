// Separate the producer's delay from the waiter's next observed command.
// ICARUS may interrupt tasks. Treat the latter as evidence, not proof of wakeup.
'use strict';
const fs=require('node:fs'),path=require('node:path');
function collect(log){
 const waits=new Map(),rows=[];
 let site=0;
 for(const line of log.split(/\r?\n/)){
  const m=/^DEBUG: (.*?)\((\d+)\): (.*); \[(\d+)\]$/.exec(line);
  if(!m)continue;
  const [,actor,id,op,time]=m,t=Number(time);
  const mark=/^QA_SITE (\d+)/.exec(op);
  if(mark){site=+mark[1];continue}
  const signal=/^(waitsignal|signal)\(\s*"([^"]+)"\s*\)$/i.exec(op);
  const pending=waits.get(id);
  if(pending&&pending.actor===actor&&pending.sent!==undefined&&t>=pending.sent){
   rows.push({...pending,next:op,lag:t-pending.sent});
   waits.delete(id);
  }
  if(signal){
   const key=signal[2];
   if(signal[1].toLowerCase()==='waitsignal')waits.set(id,{actor,id,site,key,start:t});
   else for(const w of waits.values()){
    if(w.key===key&&w.sent===undefined&&t>=w.start)
     Object.assign(w,{sender:actor,from:id,sent:t,delay:t-w.start});
   }
  }
  if(/^camera\( DISABLE/.test(op))site=0;
 }
 return rows;
}
function compare(a,b){
 const group=rows=>{
  const result=new Map();
  for(const w of rows){
   const k=JSON.stringify([w.site,w.key,w.actor,w.sender,w.next]);
   if(!result.has(k))result.set(k,[]);
   result.get(k).push(w);
  }
  return result;
 };
 const sp=group(a),nic=group(b),pairs=[];
 for(const [k,x] of sp){
  const y=nic.get(k);
  if(!y||y.length!==x.length)continue;
  x.forEach((s,i)=>pairs.push({site:s.site,signal:s.key,actor:s.actor,sender:s.sender,next:s.next,
   spDelay:s.delay,nicDelay:y[i].delay,spLag:s.lag,nicLag:y[i].lag,
   spSenderFirst:+s.from<+s.id,nicSenderFirst:+y[i].from<+y[i].id}));
 }
 return pairs;
}
module.exports={collect,compare};
if(require.main===module){
 const [out,...dirs]=process.argv.slice(2),rows=[];
 for(const dir of dirs){
  const read=side=>fs.readFileSync(path.join(dir,side,'attempts.jsonl'),'utf8').trim().split(/\r?\n/).map(JSON.parse);
  const sp=read('sp'),nic=read('nic');
  for(const r of sp){
   if(!nic.some(q=>q.map===r.map&&q.idx===r.idx))continue;
   const events=side=>collect(fs.readFileSync(path.join(dir,side,'step-'+r.idx+'.log'),'utf8'));
   for(const pair of compare(events('sp'),events('nic')))rows.push({run:path.basename(dir),map:r.map,...pair});
  }
 }
 fs.writeFileSync(out,JSON.stringify(rows,null,2)+'\n');
 console.log(rows.length,'paired waits with matching next commands,',rows.filter(r=>r.spLag!==r.nicLag).length,'different delays after signal');
}
