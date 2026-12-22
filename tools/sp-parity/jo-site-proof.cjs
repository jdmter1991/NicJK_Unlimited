// JO only. Use logs from probes built against this trigger-plan.json.
const fs=require('node:fs'),path=require('node:path'),zlib=require('node:zlib'),assert=require('node:assert/strict');
const [plan,csv,...runs]=process.argv.slice(2);
const {sites}=JSON.parse(fs.readFileSync(plan)),evidence=new Map();
assert.equal(new Set(sites.map(s=>s.key)).size,sites.length);
for(const run of runs){
 const dir=path.join(run,'nic'),tag=path.basename(run);
 const archives=fs.readdirSync(dir).filter(x=>x.endsWith('.gz'));
 const logs=archives.map(x=>zlib.gunzipSync(fs.readFileSync(path.join(dir,x))).toString('latin1'));
 if(!archives.length)logs.push(fs.readFileSync(path.join(dir,'nicjk/qconsole.log'),'latin1'));
 for(const log of logs)for(const part of log.replace(/^\d{4}-\d\d-\d\d \d\d:\d\d:\d\d /gm,'').replace(/\^[0-9]/g,'').split(/^SPEED_BEGIN_\d+\s*$/m)){
  const map=part.match(/^SPEED_FRAME (\w+)/m)?.[1];
  if(!map)continue;
  const marks=new Set();
  for(const [,actor,no,stamp] of part.matchAll(/^DEBUG: (.+?\(\d+\)): QA_SITE (\d+); \[(\d+)\]/gm)){
   const site=sites.find(x=>x.map===map&&x.no===Number(no));
   assert(site,tag+' unexpected site '+map+'/'+no);
   assert(part.includes('DEBUG: '+actor+': camera( ENABLE ); ['+stamp+']'));
   if(!evidence.has(site.no))evidence.set(site.no,new Set());
   evidence.get(site.no).add(tag);marks.add(no);
  }
  console.log(tag,map,[...marks].join(' ')||'-',part.includes('ROFF System Error')?'ROFF error':'');
 }
}
fs.writeFileSync(csv,['Site,Map,Script,Instruction,Trigger entities,Observed camera start in runs',...sites.map(x=>[x.no,x.map,x.script,x.pc,x.entities.join(' '),[...(evidence.get(x.no)||[])].join(' ')].join(','))].join('\r\n')+'\r\n');
console.log(evidence.size,'of',sites.length,'distinct camera starts observed');
