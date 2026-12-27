// Check the full Tanaab lure. Reaching the final switch alone does not
// prove that the beast arrived, that the final camera ran or that JA exited.
'use strict';
const fs=require('node:fs'),path=require('node:path');
function fullRoute(route){
 const ids=(route||[]).map(g=>g[0]);
 const switches=[242,241,538,240];
 return switches.every((id,i)=>ids.indexOf(id)>=0&&(!i||ids.indexOf(id)>ids.indexOf(switches[i-1])))&&
  route.some(g=>g[0]===538&&g[1]===13);
}
function crane(rec,content){
 const problems=[];
 const rows=content.replace(/\^[0-9]/g,'').split(/\r?\n/);
 const sites=rows.flatMap(s=>{const m=s.match(/^DEBUG: .*?: QA_SITE (\d+); \[(\d+)\]/);return m?[[+m[1],+m[2]]]:[]});
 if(sites.map(s=>s[0]).join(',')!=='85,87,88,89')problems.push('camera sequence '+(sites.map(s=>s[0]).join(',')||'missing'));
 const last=sites.find(s=>s[0]===89)?.[1];
 const signals=rows.flatMap(s=>{const m=s.match(/^DEBUG: beast\(\d+\): signal\(\s*"got_him"\s*\); \[(\d+)\]/i);return m?[+m[1]]:[]});
 const touches=rows.flatMap(s=>{const m=s.match(/^SPEED_CRANE (\d+) contact=([01]) /);return m?[[+m[1],+m[2]]]:[]});
 const landings=rows.flatMap(s=>{const m=s.match(/^SPEED_LAND t3_stamp (\d+) \d+ 240 [12] /);return m?[+m[1]]:[]});
 const times=rows.flatMap(s=>{const m=s.match(/^SPEED_EXIT \S+ (\d+) \+ingameMissionSelect$/i);return m?[+m[1]]:[]});
 const signal=signals.at(-1),arrival=landings.at(-1),exit=times.at(-1);
 if(!arrival)problems.push('missing player approach');
 if(touches.length&&!touches.some(([t,c])=>c&&t<=arrival))problems.push('beast outside conveyor');
 if(!signal||!arrival||!last||signal<arrival||signal>last)problems.push('missing or out-of-order got_him');
 if(!exit||!last||exit<=last||rec.status!=='exit-trigger'||rec.exit?.toLowerCase()!=='+ingamemissionselect')problems.push('mission selection not reached after camera 89');
 if(rec.death||rec.failure||!(rec.hp>0))problems.push('player or mission failed');
 return {map:rec.map,side:rec.side,sites,arrival,contact:touches.at(-1),signal,exit,elapsed:last&&exit?exit-last:undefined,problems};
}
function audit(dir,side){
 const parse=f=>JSON.parse(fs.readFileSync(f,'utf8').replace(/^\uFEFF/,''));
 if(!fullRoute(parse(path.join(dir,'inputs.json')).t3_stamp))return null;
 const base=path.join(dir,side),results=fs.readFileSync(path.join(base,'attempts.jsonl'),'utf8').trim().split(/\r?\n/).filter(Boolean).map(JSON.parse);
 return results.filter(r=>r.map==='t3_stamp').map(r=>crane(r,fs.readFileSync(path.join(base,'step-'+r.idx+'.log'),'utf8')));
}
module.exports={crane,fullRoute,audit};
if(require.main===module){
 const steps=audit(process.argv[2],process.argv[3]);
 if(!steps&&process.argv[4]==='--if-planned')process.exit(0);
 if(!steps?.length)throw Error('Missing a complete Tanaab route plan and attempt.');
 for(const s of steps)console.log(JSON.stringify(s));
 if(steps.some(s=>s.problems.length))process.exitCode=2;
}
