const assert=require('node:assert/strict');
const {equipment}=require('./route-equipment.cjs');
const run=s=>equipment({map:'test',idx:1},s.join('\n'));
const scene=[
 'DEBUG: p(0): camera( ENABLE ); [0]',
 'DEBUG: j(2): set( "SET_WEAPON", "WP_NONE" ); [10]',
 'DEBUG: j(2): set( "SET_SABERACTIVE", "false" ); [10]',
 'CAMPFRAME 200 2 pose wp=3 slots=10',
 'CAMPFRAME 500 2 pose wp=0 slots=00',
 'DEBUG: j(2): set( "SET_WEAPON", "WP_SABER" ); [650]',
 'DEBUG: j(2): set( "SET_SABERACTIVE", "false" ); [650]',
 'CAMPBLADE 1100 actor=2 state=2 lengths=0.0,0.0,0.0 radius=2000',
 'DEBUG: j(2): set( "SET_SABERACTIVE", "true" ); [1200]',
 'CAMPBLADE 1700 actor=2 state=0 lengths=40.0,0.0,0.0 radius=2000',
 'DEBUG: p(0): camera( DISABLE ); [2000]',
 'CAMPBLADE 2100 actor=2 state=2 lengths=0.0,0.0,0.0 radius=2000'
];
assert.deepEqual(run(scene).map(a=>a.slice(6)),[
 ['WP_NONE',1,1,'','observed'],['saber off',1,1,0,'observed'],['saber on',1,1,40,'observed']]);
for(const [n,i,from,to,status] of [[4,0,'slots=00','slots=10'],[7,1,'0.0,0.0,0.0','0.0,2.0,0.0'],[9,2,'40.0','0.0'],[9,2,'actor=2','actor=3','no settled sample'],[10,2,'DISABLE','other','incomplete']]){
 const s=[...scene];s[n]=s[n].replace(from,to);assert.equal(run(s)[i].at(-1),status||'inspect equipment');
}
console.log('Equipment checks passed');
