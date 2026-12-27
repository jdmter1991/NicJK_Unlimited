// Check the stock Vjun II water room and the alternate camera separately.
// A static absence of literal links is not proof of runtime unreachability.
'use strict';
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const {parse}=require('./scene-parse.cjs'),{entities}=require('./speed-entities.cjs');
const norm=x=>String(x).trim().toLowerCase().replaceAll('\\','/').replace(/^scripts\//,'').replace(/\.ibi$/,'');
function check(raw,scripts){
 const ops=new Map(Object.entries(scripts).filter(([k])=>k.endsWith('.ibi')).map(([k,v])=>[norm(k),parse(v,[])]));
 const map=entities(raw,'vjun2');
 const byName=tag=>map.filter(e=>norm(e.targetname)===norm(tag));
 const only=tag=>{
  const targets=byName(tag);
  assert.equal(targets.length,1,'Expected one target for '+tag);
  return targets[0];
 };
 const entry=map.find(e=>e.id===666);
 assert.equal(entry?.classname,'trigger_once');
 const runner=only(entry.target);
 assert.equal(norm(runner.usescript),'vjun2/enterwaterroom');
 const uses=ops.get(norm(runner.usescript)).filter(a=>a[0]===30).map(a=>norm(a[1]));
 assert(uses.includes('tempkyle_unknown')&&uses.includes('pipeencounterrunner'));
 const kyle=only('tempkyle_unknown'),pipe=only('pipeencounterrunner');
 assert.equal(kyle.classname,'npc_kyle');
 assert.equal(norm(pipe.usescript),'vjun2/pipeencounter');
 const alternate='vjun2/tempkyle',target=only('t697');
 assert.equal(target.classname,'target_scriptrunner');
 assert.equal(norm(target.usescript),alternate);
 const sequence=ops.get(alternate);
 assert.deepEqual(sequence[102],[35,62]);
 const isLink=x=>typeof x==='string'&&[alternate,norm(target.targetname)].includes(norm(x));
 const refs=[];
 for(const e of map)for(const [k,v] of Object.entries(e)){
  if(e.id===target.id&&['targetname','usescript'].includes(k))continue;
  if(isLink(v))refs.push('entity '+e.id+' '+k);
 }
 for(const [name,opsList] of ops)for(const [i,args] of opsList.entries()){
  if(args.some(isLink))refs.push(name+'#'+i);
 }
 assert.deepEqual(refs,[],'Found a possible link. Review the alternate path.');
 return {map:'vjun2',entry:entry.id,runner:runner.id,kyle:kyle.id,continuation:pipe.id,
  alternate,target:target.id,targetname:target.targetname,scriptCount:ops.size,literalReferences:refs,
  hasDisableAfterEnable:sequence.slice(103).some(a=>a[0]===35&&a[1]===63)};
}
if(require.main===module){
 const read=name=>JSON.parse(fs.readFileSync(path.join(process.argv[2],name+'.json'),'utf8'));
 console.log(JSON.stringify(check(read('route-raw'),read('scene-raw'))));
}
module.exports={check};
