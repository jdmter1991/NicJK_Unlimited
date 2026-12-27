const fs=require('node:fs'),os=require('node:os'),path=require('node:path'),assert=require('node:assert/strict');
const {checkClients}=require('./check-client-exits.cjs');
const dir=fs.mkdtempSync(path.join(os.tmpdir(),'qa-client-exit-'));
const write=(k,s)=>fs.writeFileSync(path.join(dir,k),s);
try{
 write('attempts.jsonl','{"map":"kor2","status":"credits"}\n');
 assert.equal(checkClients(dir),0);
 write('process.log','nic client exit code -1073741819\r\n');
 assert.throws(()=>checkClients(dir),/exit code -1073741819/);
 write('process.log','nic client exit code 0\r\n');
 write('clients.jsonl','\ufeff{"checkpoint":0,"forced":false,"exitCode":0}\r\n');
 assert.equal(checkClients(dir),1);
 fs.appendFileSync(path.join(dir,'clients.jsonl'),'{"checkpoint":1,"forced":false,"exitCode":-1073741819}\n');
 assert.throws(()=>checkClients(dir),/checkpoint 1: exit code -1073741819/);
 write('clients.jsonl','{"checkpoint":0,"forced":true,"exitCode":0}');
 assert.throws(()=>checkClients(dir),/forced exit/);
 write('clients.jsonl','{"checkpoint":0,"forced":false,"exitCode":0}');
 for(const reason of ['client-exit','load-timeout','input-timeout']){
  write('attempts.jsonl',JSON.stringify({map:'kor2',status:reason}));
  assert.throws(()=>checkClients(dir),new RegExp('kor2 '+reason));
 }
 console.log('Client exit, timeout and shutdown checks passed.');
}finally{
 for(const f of ['attempts.jsonl','process.log','clients.jsonl'])fs.rmSync(path.join(dir,f),{force:true});
 fs.rmdirSync(dir);
}
