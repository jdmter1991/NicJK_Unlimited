'use strict';
const assert=require('node:assert/strict');
const {split,sites,recordings}=require('./replay-actors.cjs');
const {mapTime}=require('./route-clock.cjs');
const raw=[
 'SPEED_BEGIN_0','------- Game Initialization -------',
 'SPEED_LOAD yavin2 400 0','DEBUG: player: QA_SITE 1; [1500]','DEBUG: player: camera( ENABLE ); [1500]','CAMPCLOCK map=1500',
 'SPEED_EXIT yavin2','------ Server Initialization ------','------- Game Initialization -------',
 '2026-12-26 12:45:00 ^4DEBUG: next_actor: set( "SET_ANIM_BOTH", "BOTH_STAND2" ); [41300]',
 'CAMPENTRY map=academy2 tier=1','SPEED_LOAD academy2 400 2','DEBUG: player: QA_SITE 2; [41900]',
 'DEBUG: player: camera( ENABLE ); [41900]','CAMPCLOCK map=900','SPEED_BEGIN_2',
 'DEBUG: another_map: hide; [42000]','SPEED_LOAD academy3 500 1',
 '------- Game Initialization -------','DEBUG: ignored: set; [45000]'
].join('\r\n');
const steps=split(raw);
const {stoppedPrefix}=require('./replay-actors.cjs');
const done=[{map:'yavin2'},{map:'academy2'}];
assert.deepEqual(split(stoppedPrefix(raw,done,0)).map(s=>s.map),done.map(r=>r.map));
assert.equal(stoppedPrefix(raw,done,2),'');
assert.throws(()=>stoppedPrefix(raw,done,1),/Stopped log/);
assert.throws(()=>stoppedPrefix(raw.replace('SPEED_BEGIN_2',''),done,0),/Stopped log/);
assert(!stoppedPrefix(raw.replace('SPEED_BEGIN_2','2026-12-26 17:04:04 SPEED_BEGIN_2'),done,0).includes('another_map'));
assert.deepEqual(steps.map(s=>s.map),['yavin2','academy2','academy3']);
assert.deepEqual(sites(steps[0].lines.join('\n')),['1@1500']);
assert(!steps[0].lines.some(s=>s.includes('next_actor')));
assert(mapTime(steps[1].lines).some(s=>s.includes('next_actor')&&s.endsWith('[300]')));
assert.deepEqual(sites(steps[1].lines.join('\n')),['2@41900']);
assert(!steps[1].lines.some(s=>s.includes('another_map')));
assert(steps[2].lines[0].includes('another_map'));
assert(!steps[2].lines.some(s=>s.includes('ignored')));
const spClock='SPCLOCK map=0 server=1700';
assert(split('SPEED_LOAD yavin2 400 0\n'+spClock+'\nCAMPBASE 1700')[0].lines.includes(spClock));
// A retained archive can contain the shared prefix and additional maps.
// Validate the full archive roster before reading just the paired maps.
const fs=require('node:fs'),path=require('node:path'),os=require('node:os'),zlib=require('node:zlib');
const root=fs.mkdtempSync(path.join(os.tmpdir(),'qa-recordings-'));
try{
 const sub=path.join(root,'nic');
 fs.mkdirSync(sub);
 const attempts=steps.map(({map})=>({map,status:'route-end'}));
 const manifest={prefixOnly:true,included:['yavin2'],attempts:{nic:attempts}};
 fs.writeFileSync(path.join(sub,'attempts.jsonl'),JSON.stringify({...attempts[0],side:'nic',idx:0,starts:1}));
 fs.writeFileSync(path.join(sub,'step-0.log'),steps[0].lines.join('\n'));
 fs.writeFileSync(path.join(sub,'raw-3-7.gz'),zlib.gzipSync(raw));
 assert.throws(()=>recordings(root,'nic'),/Unrecognized map/);
 fs.writeFileSync(path.join(root,'comparison.json'),JSON.stringify(manifest));
 assert.deepEqual(recordings(root,'nic').map(p=>p.rec.map),['yavin2']);
 attempts[2].map='wrong';
 fs.writeFileSync(path.join(root,'comparison.json'),JSON.stringify(manifest));
 assert.throws(()=>recordings(root,'nic'),/Unrecognized map/);
}finally{
 for(const name of ['nic/raw-3-7.gz','nic/attempts.jsonl','nic/step-0.log','comparison.json']){
  fs.rmSync(path.join(root,name),{force:true});
 }
 fs.rmdirSync(path.join(root,'nic'));fs.rmdirSync(root);
}
console.log('PASS actor samples and clock offsets across automatic and manual map changes');
