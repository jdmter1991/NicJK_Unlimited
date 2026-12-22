const assert=require('node:assert/strict');
const {darkOpening}=require('./route-branch.cjs');
const choice='DEBUG: player(0): use( "DSencounter" ); [2400]';
const light=choice.replace('DSencounter','LSencounter');
const start='DEBUG: DSencounter(556): camera( ENABLE ); [2400]';
assert(darkOpening([choice,start]));
assert(darkOpening([choice,start.replace('556','499')]));
for(const bad of [[],[light,start],[start,choice],[choice],[start],[choice,light,start],
 [choice,start.replace('DSencounter','LSencounter')],[choice.replace('player','NPC'),start]]){
 assert.equal(darkOpening(bad),false);
}
const {exitDoor}=require('./route-branch.cjs');
const door=[
 ...[1,2,3,4,5,6].map(n=>'DEBUG: endguy'+n+'('+(n+10)+'): set( "SET_BEHAVIOR_STATE", "BS_CINEMATIC" ); [1000]'),
 'DEBUG: exitdoor_scriptrunner(67): camera( ENABLE ); [1000]',
 'DEBUG: exitdoor_scriptrunner(67): signal( "open_door" ); [3050]',
 'DEBUG: exitdoor_door(66): move( <1456.000000 -32.000000 -3704.000000>, <0.000000 0.000000 0.000000>, 500.000000 ); [3050]',
 'DEBUG: exitdoor_door(66): signal( "fadecamera" ); [3550]',
 'DEBUG: exitdoor_scriptrunner(67): camera( DISABLE ); [3750]'
];
assert(exitDoor(door));
for(let i=0;i<door.length;i++)assert(!exitDoor(door.filter((_,j)=>i!==j)));
for(const [a,b] of [['3550','3650'],['endguy3','endguy1'],['-3704','-3004'],['(13)','(14)']]){
 assert(!exitDoor(door.map(line=>line.replace(a,b))));
}
console.log('Korriban opening, door and cast checks passed');
