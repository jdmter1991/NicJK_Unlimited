// Check root placement, animated markers and both tracks for the Vjun3 landing.
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const log=fs.readFileSync(process.argv[2]||path.join(__dirname,'foot.log'),'latin1').replace(/\^[0-9]/g,'');
const id=log.match(/DEBUG: npc_kyleend1\((\d+)\): set\( "SET_ANIM_BOTH", "BOTH_CIN_10" /i)?.[1];
assert.ok(id,'No first Kyle with BOTH_CIN_10');
const frames=[...log.matchAll(/CAMPFRAME (\d+) (\d+) BOTH_CIN_10 ([\d.]+) BOTH_CIN_10 ([\d.]+) pos=[-\d.]+,[-\d.]+,([-\d.]+)/g)].filter(m=>m[2]===id);
assert.ok(frames.length>8&&Number(frames.at(-1)[3])-Number(frames[0][3])>125,'Need moving track through landing');
const samples=[...log.matchAll(/CAMPFEET (\d+) actor=(\d+) side=([LR]) root=([-\d.]+) mark=([-\d.]+) hull=([-\d.]+) bolt=([-\d.]+) floor=([-\d.]+)/g)].filter(m=>m[2]===id).map(([,time,id,side,root,mark,hull,bolt,floor])=>({time:+time,side,root:+root,mark:+mark,hull:+hull,bolt:+bolt,floor:+floor}));
assert.ok(samples.length>=40,'Need floor traces from both boots');
assert.ok(samples.every(x=>Math.abs(x.root-x.hull)<.15),'Root moved away from its grounded hull');
assert.ok(samples.every(x=>x.mark-x.hull>5),'Not testing elevated mark case');
assert.ok(samples.every(x=>Math.abs(x.root-x.floor-24)<.25),'Unexpected hull-floor distance');
assert.ok(frames.every(m=>Math.abs(Number(m[5])-samples[0].hull)<.25),'Rendered frame disagrees with settled root');
const end=samples.at(-1).time,land=samples.filter(x=>x.time>=end-800);
for(const side of ['L','R']){
 const foot=land.filter(x=>x.side===side).map(x=>x.bolt-x.floor);
 assert.ok(foot.length>=3&&Math.min(...foot.map(Math.abs))<=.65&&Math.max(...foot.map(Math.abs))<=1.5,'Inspect landing on '+side);
 console.log(side,'last 800 ms, marker minus floor',Math.min(...foot).toFixed(2),Math.max(...foot).toFixed(2));
}
console.log(frames.length,'render samples',samples.length,'foot samples, root',samples[0].root,'spawn mark',samples[0].mark,'floor trace',samples[0].floor);
