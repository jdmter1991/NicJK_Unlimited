'use strict';
const assert=require('node:assert/strict');
const {crane,fullRoute}=require('./check-crane.cjs');
const route=[[242,1],[241,1],[538,13],[240,1]];
assert(fullRoute(route));
assert(!fullRoute(route.slice(1)));
assert(!fullRoute([route[0],route[2],route[1],route[3]]));
assert(!fullRoute([[242,1],[241,1],[240,1]]));
const rec={map:'t3_stamp',side:'nic',status:'exit-trigger',exit:'+ingameMissionSelect',hp:100};
const log=[
 'DEBUG: player(0): QA_SITE 85; [100]',
 'DEBUG: switch1(1): QA_SITE 87; [2100]',
 'DEBUG: switch2(2): QA_SITE 88; [12100]',
 'SPEED_CRANE 22100 contact=1 distance=503.1 elapsed=6100',
 'SPEED_LAND t3_stamp 22300 23 240 1 -8082.0 -3152.0 475.1',
 'DEBUG: beast(320): signal( "got_him" ); [22700]',
 'DEBUG: switch3(3): QA_SITE 89; [22700]',
 'SPEED_EXIT maps/t3_stamp.bsp 45550 +ingameMissionSelect'
];
const run=(a=log,r=rec)=>crane(r,a.join('\n'));
assert.equal(run().elapsed,22850);
assert.deepEqual(run().problems,[]);
assert.deepEqual(run(log.filter(s=>!s.startsWith('SPEED_CRANE'))).problems,[]);
for(const i of [0,1,2,4,5,6,7])assert(run(log.filter((_,k)=>k!==i)).problems.length);
for(const [row,a,b] of [[3,'contact=1','contact=0'],[5,'[22700]','[22299]'],[6,'[22700]','[22600]']]){
 const bad=log.slice();
 bad[row]=bad[row].replace(a,b);
 assert(run(bad).problems.length);
}
for(const patch of [{failure:'mission restart'},{death:40120},{hp:0},{status:'route-end'},{exit:'bad_map'}])
 assert(run(log,{...rec,...patch}).problems.length);
console.log('PASS Tanaab lure, authentic crane signal and return to mission selection');
