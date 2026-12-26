'use strict';
const assert=require('node:assert/strict');
const {gather,compare,pair}=require('./compare-actor-cues.cjs');
function sample(id,t,body){
 return 'CAMPFRAME '+t+' '+id+' '+body+' 2 BOTH_STAND2 2 pos=1,2,3';
}
function data(id,offset,good){
 const d=(s,dt=0)=>'DEBUG: npc_fakePlayer1('+id+'): '+s+'; ['+(offset+dt)+']';
 return [d('QA_SITE 93'),d('camera( ENABLE )'),d('set( "SET_ANIM_BOTH", "BOTH_STAND2" )',100),
  sample(id,offset+99,'BOTH_STAND2'),sample(id,offset+120,good?'id0':'BOTH_STAND1'),
  sample(id,offset+430,good?'id0':'BOTH_STAND1'),d('set( "SET_SABERACTIVE", "false" )',440),
  'CAMPBLADE '+(offset+490)+' actor='+id+' state=2 lengths='+(good?36:20)+',0.0,0.0',
  d('camera( DISABLE )',550),sample(id,offset+600,'BOTH_STAND2')].join('\n');
}
const sp=gather(data(8,1500,true),['BOTH_STAND2']),nic=gather(data(93,200,false));
const rows=compare('taspir2',sp,nic);
assert.equal(rows.length,2);
assert.deepEqual(rows[0].slice(10,17),['same','observed','other pose',20,'',2,2]);
assert.deepEqual(rows[1].slice(26,28),[1,'16.00']);
assert.equal(compare('taspir2',sp,new Map())[0][10],'SP only');
assert.throws(()=>gather(data(93,200,false).replace('QA_SITE','missing')),/identity/);
assert.throws(()=>gather(data(93,200,true)),/Unknown animation/);
assert.equal(pair({time:10,pose:[{t:30}]},{time:0,pose:[{t:101}]},'pose').length,0);
const empty=slots=>gather([
 'DEBUG: player(5): QA_SITE 27; [100]',
 'DEBUG: player(5): camera( ENABLE ); [100]',
 'DEBUG: player(5): set( "SET_WEAPON", "WP_NONE" ); [100]',
 'DEBUG: player(5): set( "SET_SABERACTIVE", "false" ); [100]',
 sample(5,600,'BOTH_STAND2')+' wp=0 slots='+slots,
 'DEBUG: player(5): set( "SET_SABERACTIVE", "true" ); [800]',
 sample(5,1100,'BOTH_STAND2')+' wp=1 slots=10'
].join('\n'));
assert.deepEqual(compare('test',empty('00'),empty('10'))[0].slice(30),[1,1,'0 / 00',1,0,'0 / 10']);
const eq=require('./route-equipment.cjs').equipment({map:'test',idx:0},[
 'DEBUG: p(5): camera( ENABLE ); [100]',
 'DEBUG: p(5): set( "SET_WEAPON", "WP_NONE" ); [100]',
 'DEBUG: p(5): set( "SET_SABERACTIVE", "false" ); [110]',
 sample(5,600,'BOTH_STAND2')+' wp=0 slots=00',
 'DEBUG: p(5): set( "SET_SABERACTIVE", "true" ); [800]',
 sample(5,1400,'BOTH_STAND2')+' wp=3 slots=10',
 'CAMPBLADE 1400 actor=5 state=0 lengths=25.0,0.0,0.0',
 'DEBUG: p(5): camera( DISABLE ); [2000]'
].join('\n'));
assert.deepEqual(eq.map(r=>[r[6],r[7],r.at(-1)]),[['WP_NONE',1,'observed'],['saber on',1,'observed']]);
console.log('PASS paired actor cues, frame ownership, alternate slots, clocks and incomplete recordings');
