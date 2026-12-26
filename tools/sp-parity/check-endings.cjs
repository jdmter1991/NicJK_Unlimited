// Verify a complete Academy mission chain on one engine, independently of
// any camera comparison. Never pair opposite choices or infer a credit roll.
'use strict';
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const {check}=require('./check-transitions.cjs');
const {extract,closed}=require('./trigger-report.cjs');
const {csv}=require('./speed-report.cjs');
const maps=['academy6','taspir1','taspir2','kor1','kor2'];
function ending(dir,side){
 assert(['sp','nic'].includes(side));
 require('./check-client-exits.cjs').checkClients(path.join(dir,side));
 const read=f=>fs.readFileSync(path.join(dir,f),'utf8');
 const plan=JSON.parse(read('trigger-plan.json')),inputs=JSON.parse(read('inputs.json'));
 const runs=read(side+'/attempts.jsonl').trim().split(/\r?\n/).map(JSON.parse);
 assert.deepEqual(runs.map(a=>a.map),maps);
 const links=check(runs,side,maps);
 assert(links.length===4&&links.every(x=>x.verified),JSON.stringify(links));
 const clips=runs.map(a=>{
  assert(a.profile&&!a.protectedRun&&!a.skipMode&&!a.death&&!a.failure);
  const parsed=extract(plan,inputs[a.map],a,read(side+'/step-'+a.idx+'.log'));
  assert.deepEqual(parsed.issues,[]);
  assert.deepEqual(parsed.invalid,[]);
  return parsed.found;
 });
 const last=runs.at(-1),finale=clips.at(-1);
 assert.equal(last.status,'credits');
 const branch=clips[2].filter(c=>c.no===96||c.no===97);
 assert.equal(branch.length,1);
 assert(closed(branch[0]));
 const dark=branch[0].no===97;
 const expected=dark?[112,109,115,113]:[111,110,114,113];
 assert.deepEqual(finale.map(c=>c.no),expected);
 assert.deepEqual(finale.map(c=>c.end),['disable','disable','handoff:113','credits']);
 assert(finale.every(closed));
 return [path.basename(dir),side,dark?'dark':'light',last.skill,links.length,branch[0].no,
  expected.join(' '),last.creditsCommand,last.creditsAt,last.last-last.creditsAt,last.hp];
}
module.exports={ending};
if(require.main===module){
 const [out,...args]=process.argv.slice(2);
 assert(args.length&&args.length%2===0,'Use output.csv folder side [folder side ...]');
 const rows=[];
 for(let i=0;i<args.length;i+=2)rows.push(ending(args[i],args[i+1]));
 fs.writeFileSync(out,csv([['Run','Engine','Choice','Skill','Verified arrivals','Taspir ending','Korriban sites','Credits script ms','Client confirmation ms','Observed after confirmation ms','HP'],...rows]));
}
