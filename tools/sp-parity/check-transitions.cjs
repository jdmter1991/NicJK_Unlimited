// Check every requested map handoff. A matching exit alone does not count.
// A later death is reported separately from a verified arrival.
'use strict';
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const {menuLinks,menuConfirmed}=require('./mission-route.cjs');
function check(attempts,side,maps){
 assert(maps.length>=2&&new Set(maps).size===maps.length);
 const rows=[];
 for(let i=1;i<maps.length;i++){
  const a=attempts[i-1],b=attempts[i],from=maps[i-1],to=maps[i];
  const issues=[];
  for(const [x,expected,n] of [[a,from,i-1],[b,to,i]]){
   if(!x){issues.push('missing '+expected);continue;}
   if(x.map!==expected||x.idx!==n||x.side!==side)issues.push('wrong attempt '+expected);
   if(!x.chain||x.protectedRun||x.skipMode)issues.push('wrong mode '+expected);
   if(!x.loaded||!x.frames)issues.push('no gameplay frames '+expected);
   if(!x.profile||!Number.isInteger(x.skill)||x.skill!==x.requestedSkill)issues.push('profile or difficulty unverified '+expected);
  }
  if(a&&(a.status!=='exit-trigger'||a.exit?.toLowerCase()!==to||a.death||a.failure))issues.push('unexpected exit '+(a.exit||a.status));
  if((a?.menu||Object.hasOwn(menuLinks,from))&&!menuConfirmed(a))issues.push('missing menu confirmation');
  if(b&&(!b.arrived||b.from!==from))issues.push('unconfirmed arrival');
  if(a&&b&&(a.speed!==b.speed||a.skill!==b.skill||a.fixed!==b.fixed||a.scale!==b.scale))issues.push('settings changed');
  if(i===maps.length-1&&attempts.length>maps.length)issues.push('extra attempt');
  rows.push({side,from,to,requestedExit:a?.exit||'',arrived:!!b?.arrived,
   verified:!issues.length,arrivalOutcome:b?.status||'',issues});
 }
 return rows;
}
module.exports={check};
if(require.main===module){
 const [dir,which,spec]=process.argv.slice(2),maps=spec.split(',');
 assert(['sp','nic','both'].includes(which));
 const sides=which==='both'?['sp','nic']:[which];
 const rows=sides.flatMap(side=>{
  const file=path.join(dir,side,'attempts.jsonl');
  const attempts=fs.existsSync(file)?fs.readFileSync(file,'utf8').split(/\r?\n/).filter(Boolean).map(JSON.parse):[];
  return check(attempts,side,maps);
 });
 const dest=path.join(dir,'report');fs.mkdirSync(dest,{recursive:true});
 fs.writeFileSync(path.join(dest,'transitions.json'),JSON.stringify(rows,null,2)+'\n');
 for(const r of rows)console.log(r.side,r.from,'->',r.to,r.verified?'verified':r.issues.join(', '),r.arrivalOutcome);
 if(rows.some(r=>!r.verified))process.exitCode=1;
}
