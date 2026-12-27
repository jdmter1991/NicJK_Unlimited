const assert=require('node:assert/strict');
const {pairedIntervals}=require('./route-intervals.cjs');
const actor=(n,cmd,t)=>'DEBUG: mover('+n+'): '+cmd+'; ['+t+']';
const seq=(n,dt)=>[actor(0,'camera( ENABLE )',5),actor(n,'set( "SET_NAVGOAL", "pos" )',50),
 actor(n,'wait("move")',50),actor(n,'wait("move")',50),actor(3,'wait( 20 )',60),
 actor(n,'set( "SET_LOOK_TARGET", "focus" )',dt+50),actor(0,'camera( DISABLE )',1500)].join('\n');
const a=seq(5,400),b=seq(6,250);
assert.deepEqual(pairedIntervals(a,b),[[1,'mover','pos','move','SET_LOOK_TARGET','focus',1,400,250,-150]]);
for(const bad of [b.replace('focus','other'),b.replace('pos','pos2'),b.replace('ENABLE','DISABLE'),
 b.replaceAll('wait("move")','wait( 100 )'),b.replace('mover(3)','mover(6)'),b.replace('mover(3): wait( 20 )','mover(3): camera( DISABLE )')]){
 assert.deepEqual(pairedIntervals(a,bad),[]);
}
assert.equal(pairedIntervals(a+'\n'+a,b+'\n'+b).length,2);
console.log('Movement interval checks passed');
