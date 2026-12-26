// The last camera has no DISABLE. Require the scripted command, a positive
// client confirmation and continuing game frames in the same live run.
'use strict';
const assert=require('node:assert/strict');
const {extract,closed}=require('./trigger-report.cjs');
const plan={sites:[{map:'kor2',no:113,key:'kor2/theclosingcredits#0'}]};
const rows=['SPEED_LOAD kor2 500 0','SPEED_FRAME kor2 800 1 0 0 0 0 0 0 90 3',
 'DEBUG: actor(300): QA_SITE 113; [9100]',
 'DEBUG: actor(300): camera( ENABLE ); [9100]',
 'DEBUG: actor(300): set( "SET_CLOSINGCREDITS", "DEFAULT" ); [9100]',
 'SPEED_CREDITS 1','SPEED_FRAME kor2 14800 1 0 0 0 0 0 0 90 3'];
const a={map:'kor2',profile:true,status:'credits',begun:true,ready:true,loaded:true,starts:1,
 speed:5,fixed:'50',scale:'1',creditsAt:800,creditsCommand:9100,last:14800};
function check(lines,attempt=a,p=plan){return extract(p,[],attempt,lines.join('\n')).found.find(c=>c.no===113);}
const ok=check(rows);
assert(closed(ok));assert.equal(ok.end,'credits');assert.equal(ok.ms,0);
for(const omit of [1,2,3,4,5,6])assert(!closed(check(rows.filter((_,i)=>i!==omit))));
for(const change of [{death:true},{failure:'retry'},{creditsAt:801},{last:13000},{creditsCommand:200},{status:'scene-stalled'}])
 assert(!closed(check(rows,{...a,...change})));
const bad=[...rows];bad[5]='SPEED_CREDITS 0';assert(!closed(check(bad)));
assert(!closed(check(rows,a,{sites:[{...plan.sites[0],key:'kor2/other#0'}]})));
console.log('Verified credits handoff and rejected missing or inconsistent evidence.');
