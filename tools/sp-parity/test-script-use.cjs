// Compare archived campaign runner logs. Pass an SP Taspir 2 directory,
// then one or more NicJK directories (Taspir 2 or the Rogue/Wedge pair).
const fs=require('node:fs'),path=require('node:path'),z=require('node:zlib'),assert=require('node:assert/strict');
function load(dir){
 const maps={};
 for(const file of fs.readdirSync(dir).filter(x=>/^raw-.*\.gz$/.test(x))){
  const log=z.gunzipSync(fs.readFileSync(path.join(dir,file))).toString('latin1').replace(/\^[0-9]/g,'').replace(/^\d{4}-\d\d-\d\d \d\d:\d\d:\d\d /gm,'');
  for(const s of log.split(/^SPEED_BEGIN_\d+\s*$/m)){
   const key=s.match(/^SPEED_FRAME (\w+)/m)?.[1];
   if(!key)continue;
   assert(!maps[key],'Duplicate capture '+key);
   maps[key]=s;
  }
 }
 assert(Object.keys(maps).length,'No capture in '+dir);
 return maps;
}
function intro(log,ref){
 const id=log.match(/npc_introPlayer1\((\d+)\): set\( "SET_ANIM_BOTH", "BOTH_CIN_1"/i)?.[1];
 assert(id,'Missing player double');
 const view=log.split(/: camera\( DISABLE \);/);
 assert(view.length>=2,'No camera exit');
 const frames=[...view[0].matchAll(/^CAMPFRAME (\d+) (\d+) (.*?) pos=([-\d.,]+)/gm)].filter(m=>m[2]===id);
 assert(frames.length>400&&frames.at(-1)[1]-frames[0][1]>63000,'Incomplete tracked intro');
 const xyz=frames.map(m=>m[4].split(',').map(Number)),target=ref||xyz[0];
 const err=Math.max(...xyz.map(v=>Math.hypot(...v.map((x,i)=>x-target[i]))));
 console.log('Samples',frames.length,'max deviation',err.toFixed(3));
 assert(err<0.25,'Displaced during the collapse');
 if(ref)assert(frames.at(-1)[3].includes('BOTH_CIN_3'),'Missing final animation');
 const blocks=[...view[0].matchAll(/DEBUG: (block_\w+)\(\d+\): use\( "(\w+)" \)/gi)].filter(m=>m[1]===m[2]).map(m=>m[1]).sort();
 assert.deepEqual(blocks,'a c e h k m n'.split(' ').map(n=>'block_'+n));
 return target;
}
const [sp,...tests]=process.argv.slice(2);
assert(sp&&tests.length,'Pass SP and NicJK capture directories');
const ref=intro(load(sp).taspir2);
for(const dir of tests)for(const [map,log] of Object.entries(load(dir))){
 console.log(dir,map);
 if(map==='taspir2')intro(log,ref);
 else if(map==='t1_sour'){
  const door=log.match(/DEBUG: baddyDoor\((\d+)\): use\( "self" \); \[(\d+)\]/i);
  assert(door,'No door activation');
  assert(log.includes('DBDOOR '+door[2]+' '+door[1]+' '),'No matching door movement callback');
 }else{
  const [name,count]=({t2_rogue:['explode1',4],t2_wedge:['fallingbomb1',6]})[map];
  const uses=[...log.matchAll(/DEBUG: (\w+)\(\d+\): use\( "(\w+)" \)/gi)].filter(m=>m[1]===name&&m[2]===name);
  console.log('Self activations',uses.length);
  assert.equal(uses.length,count);
  if(map==='t2_wedge'){
   const sites=log.split(/^DEBUG: .*?: QA_SITE (\d+);/m);
   assert.deepEqual(sites.filter((_,i)=>i%2===1),['59','60','61','62','63','64','65']);
   for(let j=4;j<sites.length;j+=2){
    const scene=sites[j].split(': camera( DISABLE );')[0];
    assert.equal((scene.match(/DEBUG: fallingbomb1\(\d+\): use\( "fallingbomb1" \)/gi)||[]).length,1);
    assert.equal((scene.match(/DEBUG: beacon\d+\(\d+\): use\( "fallingbomb1" \)/gi)||[]).length,1);
   }
  }
 }
 assert(!/Entity used itself|Purge failed:|SPEED_FAILURE|^ERROR:/mi.test(log),'Engine warning or script failure');
 if(map==='taspir2')assert(!/^DBPUSH /m.test(log),'Unexpected push during Taspir 2');
}
