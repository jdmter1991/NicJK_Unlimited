// Pass one or more completed Taspir2 run directories with the raw archives.
const fs=require('node:fs'),path=require('node:path'),zlib=require('node:zlib'),assert=require('node:assert/strict');
for(const root of process.argv.slice(2)){
 const traces=['sp','nic'].map(side=>{
  const dir=path.join(root,side),read=f=>fs.readFileSync(path.join(dir,f),'utf8').trim();
  const a=JSON.parse(read('attempts.jsonl'));
  assert(a.profile&&a.map==='taspir2'&&a.skill===a.requestedSkill);
  const archives=fs.readdirSync(dir).filter(x=>x.endsWith('.gz'));
  assert.equal(archives.length,1);
  const log=zlib.gunzipSync(fs.readFileSync(path.join(dir,archives[0]))).toString('latin1').replace(/\^[0-9]/g,'');
  const hp=[...log.matchAll(/QA_SPAWN_HP \d+ \d+ alora_dual (\d+)/gi)].map(m=>Number(m[1]));
  assert(hp.length>0&&hp.every(h=>h===[375,500,625][a.skill]));
  const sites=[...log.matchAll(/QA_SITE (\d+);/g)].map(m=>Number(m[1]));
  const dark=/^1218 9 /m.test(read('inputs-0.txt'));
  if(a.mercyAt||dark){
   assert(log.includes('SP_INGAME_LSDS_CHOICE'));
   assert(!dark||log.includes('QA_CHOICE_ATTACK'));
   assert(sites.includes(dark?98:99)&&!sites.includes(dark?99:98));
  }
  console.log(path.basename(root),side,hp.length,hp[0],sites.join(','),a.status);
  return {skill:a.skill,dark,sites};
 });
 assert.deepEqual(traces[0],traces[1]);
}
