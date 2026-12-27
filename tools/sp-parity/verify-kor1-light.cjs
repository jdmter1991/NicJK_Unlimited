// Check the observed light-side decision independently of the requested route.
// Run on one OpenJK and one NicJK step log after checking speed with route-compare.
const fs=require('node:fs'),assert=require('node:assert/strict');
function trace(text){
 const lines=text.split(/\r?\n/);
 assert(!lines.some(l=>/use\( "DSencounter" \)|DSencounter\(\d+\): camera\( ENABLE/i.test(l)),'Mixed or dark encounter');
 assert.equal(lines.filter(l=>/: camera\( ENABLE \)/.test(l)).length,1,'Expected one opening');
 const events=[],ids=new Map();
 let i=0;
 function need(label,pattern){
  for(;i<lines.length;){
   const line=lines[i++];
   const match=pattern.exec(line);
   if(!match)continue;
   const actor=/^DEBUG: (\w+)\((\d+)\): .+; \[(\d+)\]$/.exec(line);
   if(!actor)continue;
   const [,name,id,time]=actor;
   if(ids.has(name))assert.equal(ids.get(name),id,'Different entity for '+name);
   ids.set(name,id);
   assert(!events.length||events.at(-1)[1]<=+time,'Events out of order');
   events.push([label,+time]);
   return;
  }
  throw Error('Missing event '+label);
 }
 need('Select light side',/^DEBUG: player\(0\): use\( "LSencounter" \)/);
 need('Camera enable',/^DEBUG: LSencounter\(\d+\): camera\( ENABLE \)/);
 need('Wait for fade',/^DEBUG: LSencounter\(\d+\): waitsignal\("fade out"\)/);
 need('Wait for third line',/^DEBUG: npc_jedi1\(\d+\): waitsignal\("jedi1 line 3"\)/);
 need('Trigger third line',/^DEBUG: npc_fakePlayer1\(\d+\): signal\( "jedi1 line 3" \)/);
 need('Third voice cue',/^DEBUG: npc_jedi1\(\d+\): sound\(.*\/28je1003\.mp3"/);
 need('Wait for voice',/^DEBUG: npc_jedi1\(\d+\): wait\("jedi1 line 3"\)/);
 need('Start fade',/^DEBUG: npc_jedi1\(\d+\): signal\( "fade out" \)/);
 need('Remove double',/^DEBUG: LSencounter\(\d+\): remove\("npc_fakePlayer1"\)/);
 need('Camera disable',/^DEBUG: LSencounter\(\d+\): camera\( DISABLE \)/);
 return events.map(([name,time])=>[name,time-events[1][1]]);
}
if(require.main===module){
 const paths=process.argv.slice(2);
 assert.equal(paths.length,2,'Provide the two light-side step logs in OpenJK SP and NicJK order');
 const [sp,nic]=paths.map(p=>trace(fs.readFileSync(p,'latin1')));
 console.log('Event,SP relative ms,NicJK relative ms,NicJK minus SP ms');
 for(const [i,[name,t]] of sp.entries())console.log([name,t,nic[i][1],nic[i][1]-t].join(','));
}
module.exports={trace};
