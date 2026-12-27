'use strict';
const assert=require('node:assert/strict');
const {split}=require('./replay-actors.cjs'),{compare,include}=require('./compare-script-diagnostics.cjs');
const side=raw=>split(raw,include).map((s,idx)=>({rec:{map:s.map,idx},data:s.lines.join('\n')}));
const setup=[
 'SPEED_BEGIN_0',
 '------- Game Initialization -------',
 "Can't find scripts/Camp/unused.IBI",
 "Can't find scripts/camp/unused.IBI",
 'SPEED_LOAD one 1550 0',
 '^4DEBUG: hero(2): QA_SITE 47; [1550]',
 "WARNING: 'Fake_Player' : invalid affect() target",
 'DEBUG: hero(2): camera( DISABLE ); [8250]',
 '------- Game Initialization -------',
 'SPEED_LOAD two 1500 1',
 'WARNING: RunScript: Script was not found and could not be loaded!!! first_task',
 'ROFF camera playback failed: scripts/approach.rof',
 'ROFF camera playback failed: C:\\Users\\test\\secret'
];
const sp=side(setup.filter(s=>!s.includes('Fake_Player')).join('\n'));
const nic=side(setup.filter(s=>!s.includes('first_task')).join('\n'));
assert.deepEqual(compare(sp,nic).slice(1),[
 ['one',0,'affect','fake_player',0,1,'','47','NicJK'],
 ['one',0,'script','camp/unused.ibi',2,2,'outside','outside','both'],
 ['two',1,'camera path','scripts/approach.rof',1,1,'outside','outside','both'],
 ['two',1,'script','first_task.ibi',1,0,'outside','','SP']
]);
assert.throws(()=>compare(sp,nic.slice(0,1)),/Map order/);
nic[0].rec.darkChoice=true;assert.throws(()=>compare(sp,nic),/Different darkChoice/);
console.log('PASS paired script warning evidence across cameras and map boundaries');
