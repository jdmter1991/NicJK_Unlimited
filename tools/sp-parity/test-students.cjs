// Synthetic traces use distinct entity numbers and interleaved identical names.
const assert=require('node:assert/strict');
const {audit}=require('./check-students.cjs');
const loop=[{anim:'POSE',wait:{min:500,max:1500}},{anim:'GESTURE',wait:{task:'wave',duration:950}}];
const cast=[{name:'(null)',id:3,loop},{name:'(null)',id:4,loop}];
const event=(id,cmd,t)=>'DEBUG: (null)('+id+'): '+cmd+'; ['+t+']';
const anim=(id,s,t)=>event(id,'set( "SET_ANIM_BOTH", "'+s+'" )',t);
const wait=(id,value,t)=>event(id,typeof value==='number'?'wait( '+value+' )':'wait("'+value+'")',t);
const trace=[anim(17,'POSE',0),wait(17,1000,0),anim(41,'POSE',0),wait(41,550,0),
 event(3,'camera( ENABLE )',200),anim(41,'GESTURE',600),wait(41,'wave',600),
 wait(41,'wave',600),anim(17,'GESTURE',1050),wait(17,'wave',1050),
 anim(41,'POSE',1550),wait(41,1000,1550),event(3,'camera( DISABLE )',1800)].join('\n');
const check=s=>audit(s,cast);
const result=check(trace);
assert.deepEqual(result.map(q=>[q.runtime,q.steps,q.random,q.completed,q.maxDelta]),
 [['17',2,1,1,50],['41',3,2,2,50]]);
assert.throws(()=>check(trace.replace('550 );','450 );')),/out of range/);
assert.throws(()=>check(trace.replace('1000 );','1700 );')),/out of range/);
assert.throws(()=>check(trace.replaceAll('[600]','[650]')),/completion offset/);
assert.throws(()=>check(trace.replaceAll('[600]','[500]')),/completion offset/);
assert.throws(()=>check(trace.replaceAll('[1550]','[1650]')),/completion offset/);
assert.throws(()=>check(trace.replace('GESTURE','IDLE')),/wrong animation/);
assert.throws(()=>check(trace.replace('wait("wave")','wait("wrong")')),/wrong task/);
assert.throws(()=>check(trace.replace(wait(17,1000,0),'')),/missing wait/);
assert.throws(()=>check(trace.replaceAll('(41)','(17)')),/Missing or extra unnamed student/);
assert.throws(()=>check(trace.replace('[1800]','[2200]')),/stopped before/);
assert.throws(()=>check(trace.replace('DISABLE','INVALID')),/Missing complete/);
assert.throws(()=>check(trace.replace('wait( 550 )','wait( 550 ); [0]\nDEBUG: (null)(41): wait( 600 )')),/unexplained wait/);
assert.throws(()=>check(anim(123,'POSE',0)+'\n'+trace),/Missing or extra unnamed student/);
console.log('Per-student animation and wait tests passed.');
