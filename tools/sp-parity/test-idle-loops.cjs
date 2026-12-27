// Deliberately vary random waits and repeat counts without editing map data.
'use strict';
const assert=require('node:assert/strict');
const {program,audit}=require('./check-idle-loops.cjs');
const commands=[[41,'wave'],[26,'SET_ANIM_BOTH','WAVE'],[25],
 [41,'chat'],[26,'SET_ANIM_BOTH','CHAT'],[25],
 [27,-1],[27,1266679808,1,2],[42,'wave'],[23,'wave'],[25],
 [26,'SET_ANIM_BOTH','IDLE'],[26,'SET_ANIM_HOLDTIME_BOTH',-1],[23,1266679808,500,700],
 [42,'chat'],[23,'chat'],[25]];
const role={name:'speaker',...program(commands)};
const tag=(s,t)=>'DEBUG: speaker(8): '+s+'; ['+t+']';
const anim=(s,t)=>tag('set( "SET_ANIM_BOTH", "'+s+'" )',t);
const task=(s,t)=>tag('wait("'+s+'")',t);
const delay=(s,t)=>tag('wait( '+s+' )',t);
const move=(s,t)=>[anim(s.toUpperCase(),t),task(s,t)];
const camera=[tag('camera( ENABLE )',0),tag('camera( DISABLE )',9000)];
const play=(actions,who=role)=>audit([camera[0],...actions,camera[1]].join('\n'),who);
const line=[...move('wave',50),...move('wave',250),anim('IDLE',450),delay(600,450),...move('chat',1100),...move('wave',1300)];
assert.deepEqual(play(line),{id:'8',assignments:5,random:1,turns:1});
assert.equal(play(line.slice(2)).assignments,4);
assert.throws(()=>play(line.slice(4)),/Too few/);
assert.throws(()=>play([...move('wave',0),...line]),/Unexpected pose/);
assert.throws(()=>play(line.map(s=>s.replace(' 600 ',' 701 '))),/range/);
assert.throws(()=>play(line.map(s=>s.replace('wait("chat")','wait("wave")'))),/task/);
const inserted={...role,inserted:{delay:2000,anim:'TURN'}};
const visit=[...move('wave',50),delay(2000,100),anim('TURN',2150),task('wave',2150)];
assert.equal(play(visit,inserted).assignments,2);
assert.throws(()=>play(visit.slice(0,-1),inserted),/return/);
assert.throws(()=>play([...visit.slice(0,-1),task('chat',2150)],inserted),/original wait/);
assert.throws(()=>play(visit.map(s=>s.replace('[2150]','[2100]')),inserted),/inserted wait/);
console.log('PASS variable student loops, resumed task order and rejected invalid waits');
