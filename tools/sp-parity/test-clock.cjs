const assert=require('node:assert/strict');
const {mapTime}=require('./route-clock.cjs');
const lines=['INFO: 79000 Script scripts/test/camera executed by player player',
 'DEBUG: player(0): camera( ENABLE ); [79350]','CAMPCLOCK map=12025',
 'DEBUG: actor(44): set( "SET_ANIM_BOTH", "BOTH_CIN_1" ); [79425]',
 'CAMPFRAME 12131 44 BOTH_CIN_1 18.0 BOTH_CIN_1 18.0',
 'DEBUG: player(0): camera( DISABLE ); [80000]'];
const converted=mapTime(lines);
assert.equal(converted[0],'QA_SCRIPT_OFFSET 67325');
assert(converted[1].startsWith('INFO: 11675 Script'));
assert(converted[2].endsWith('[12025]'));
assert(converted[4].endsWith('[12100]'));
assert.equal(converted[5],lines[4]);
assert(converted[6].endsWith('[12675]'));
assert.equal(mapTime([...lines,...lines]).length,lines.length*2+1);
const old=lines.filter(x=>!x.startsWith('CAMPCLOCK'));
assert.deepEqual(mapTime(old),old);
assert.throws(()=>mapTime([...lines,...lines.map(x=>x.replace('map=12025','map=12200'))]));
const {sampleClock}=require('./route-clock.cjs');
assert.equal(sampleClock(old.join('\n')+'\nCAMPLENS 12067 fov=80').ok,false);
assert.equal(sampleClock(converted.join('\n')).offset,67325);
assert.equal(sampleClock(old.join('\n')+'\nCAMPLENS 79377 fov=80').ok,true);
console.log('Campaign clock checks passed');
