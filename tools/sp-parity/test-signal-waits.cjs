'use strict';
const assert=require('node:assert/strict');
const {collect,compare}=require('./compare-signal-waits.cjs');
function run(id,lag,op='wait( 100 )'){
 return collect([
  'DEBUG: camera(20): QA_SITE 1; [100]',
  'DEBUG: camera(20): waitsignal("ready"); [100]',
  'DEBUG: other(6): signal( "unrelated" ); [150]',
  'DEBUG: cast('+id+'): signal( "ready" ); [200]',
  'DEBUG: cast('+id+'): signal( "ready" ); [225]',
  'DEBUG: camera(20): '+op+'; ['+(200+lag)+']'
 ].join('\n'));
}
const sp=run(4,0),nic=run(30,50);
const [r]=compare(sp,nic);
assert.deepEqual([r.spSenderFirst,r.nicSenderFirst,r.spDelay,r.nicDelay,r.spLag,r.nicLag],[true,false,100,100,0,50]);
assert.deepEqual(compare(sp,run(30,50,'wait( 200 )')),[]);
assert.deepEqual(compare(sp,[...nic,...nic]),[]);
assert.deepEqual(collect('DEBUG: camera(20): waitsignal("ready"); [100]'),[]);
console.log('Passed signal order, duplicates and mismatched continuations');
