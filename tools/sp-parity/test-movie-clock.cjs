'use strict';
const assert=require('node:assert/strict');
const {inspect,validate}=require('./check-movie-clock.cjs');
function run(side,dark=false){
 return [['taspir1','ja09'],['kor1','ja10'],['kor2',dark?'ja12':'ja11']].map(([map,name])=>[
  'SPEED_LOAD '+map+' 900 1',
  '^4DEBUG: test(123): set( "SET_VIDEO_PLAY", "'+name+'" ); [1050]',
  'CIN_PlayCinematic( video/'+name+'.roq )',
  side==='sp'?'trFMV::play(), playing video/'+name+'.roq':'CAMPVIDEO hold 1075 100',
  'finished cinematic',
  side==='sp'?'In-game Cinematic Stopped':'CAMPVIDEO resume 1100 17500',
  'SPEED_FRAME '+map+' 1150 1',
  'SPEED_EXIT '+map+' 1200 next'
 ].join('\r\n')).join('\r\n');
}
for(const side of ['sp','nic']){
 const text=run(side),check=s=>validate(inspect(s,side),side,'light');
 check(text);
 validate(inspect(run(side,true),side),side,'dark');
 assert.throws(()=>check(run(side,true)));
 for(const bad of ['SPEED_FRAME taspir1 1500','SPEED_EXIT taspir1 1500 kor1','SPEED_CREDITS 1','DEBUG: actor(4): wait(5)'])
  assert.throws(()=>check(text.replace('finished cinematic',bad+'\nfinished cinematic')));
 assert.throws(()=>check(text.replace('CIN_PlayCinematic( video/ja09.roq )','CIN_PlayCinematic( video/ja10.roq )')));
 assert.throws(()=>check(text.replaceAll(side==='sp'?'finished cinematic':'CAMPVIDEO resume 1100 17500','')));
 if(side==='nic')assert.throws(()=>check(text.replace('resume 1100','resume 1126')));
}
console.log('Native movie order, clock and overlap tests passed.');
