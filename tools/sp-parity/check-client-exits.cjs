// Client processes may die after reporting a map exit or a credits event.
// Prefer explicit process records, but also check pre-recording-era traces.
'use strict';
const fs=require('node:fs'),path=require('node:path');
function checkClients(dir){
 const read=name=>{
  const file=path.join(dir,name);
  return fs.existsSync(file)?fs.readFileSync(file,'utf8').replace(/^\uFEFF/,''):'';
 };
 const lines=name=>read(name).split(/\r?\n/).filter(Boolean);
 const issues=[];
 for(const a of lines('attempts.jsonl').map(JSON.parse)){
  if(['client-exit','input-timeout','load-timeout'].includes(a.status))
   issues.push(a.map+' '+a.status);
 }
 const clients=lines('clients.jsonl').map(JSON.parse);
 for(const c of clients){
  if(c.forced!==false||c.exitCode!==0)
   issues.push('checkpoint '+c.checkpoint+': '+(c.forced?'forced exit':'exit code '+c.exitCode));
 }
 for(const line of lines('process.log')){
  const m=/client exit code (-?\d+)\s*$/.exec(line);
  if(m&&Number(m[1])!==0&&!clients.some(c=>c.exitCode===Number(m[1])))issues.push(line);
 }
 if(issues.length)throw Error(path.basename(dir)+' '+issues.join(', '));
 return clients.length;
}
module.exports={checkClients};
if(require.main===module){
 try{checkClients(process.argv[2])}
 catch(e){console.error(e.message);process.exitCode=1}
}
