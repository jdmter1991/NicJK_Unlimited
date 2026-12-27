// Pass one or more completed Taspir2 run directories with the raw archives.
const fs=require('node:fs'),path=require('node:path'),zlib=require('node:zlib'),assert=require('node:assert/strict');
const requireEnding=process.argv.includes('--require-ending');
const roots=process.argv.slice(2).filter(x=>x!=='--require-ending');
assert(roots.length,'Supply paired Taspir2 run directories');
for(const root of roots){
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
  if(requireEnding){
   const chosen=dark?98:99,ending=dark?97:96;
   assert(a.mercyAt||dark,'missing player choice');
   assert.equal(a.status,'exit-trigger');
   assert.match(a.exit,/^(?:maps\/)?kor1(?:\.bsp)?$/i);
   assert.deepEqual(sites.slice(-2),[chosen,ending]);
   assert(!sites.includes(dark?96:97));
   const fight=log.indexOf('SPEED_DUEL taspir2 ');
   assert(fight>log.indexOf('QA_SITE '+chosen+';')&&fight<log.indexOf('QA_SITE '+ending+';'),'fight out of order');
   assert(log.search(/SPEED_EXIT (?:maps\/)?taspir2(?:\.bsp)? /i)>log.indexOf('QA_SITE '+ending+';'),'missing scripted exit');
  }
  console.log(path.basename(root),side,hp.length,hp[0],sites.join(','),a.status);
  return {skill:a.skill,dark,sites};
 });
 assert.deepEqual(traces[0],traces[1]);
}
