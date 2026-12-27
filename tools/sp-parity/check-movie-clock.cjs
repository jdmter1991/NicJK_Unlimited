// Read the actual engine log. The route controller may time out or die while
// playing a movie, so never use the controller's summary as proof of a hold.
'use strict';
const fs=require('node:fs'),path=require('node:path'),zlib=require('node:zlib');
const assert=require('node:assert/strict');
function inspect(raw,side){
 assert(['sp','nic'].includes(side),'Specify sp or nic');
 const clips=[];
 let cur,map;
 for(const line of raw.split(/\r?\n/)){
  const s=line.replace(/\^[0-9]/g,'').replace(/^\d{4}-\d\d-\d\d \d\d:\d\d:\d\d /,'').trim();
  if(s.startsWith('SPEED_LOAD '))map=s.split(' ')[1];
  const request=/^DEBUG: .*?: set\( "SET_VIDEO_PLAY", "(?:video[\\/])?([\w.-]+?)(?:\.roq)?" \); \[(\d+)\]$/i.exec(s);
  if(request){
   if(cur)cur.overlap++;
   clips.push(cur={map,name:request[1].toLowerCase(),script:+request[2],play:false,start:false,finish:false,
    frames:0,commands:0,overlap:0});
   continue;
  }
  if(!cur)continue;
  const play=/^CIN_PlayCinematic\( (?:video[\\/])?([\w.-]+)\.roq \)$/i.exec(s);
  if(play){
   if(play[1].toLowerCase()===cur.name)cur.play=true;
   else cur.overlap++;
  }
  if(!cur.play)continue;
  const decode=/^trFMV::play\(\), playing (?:video[\\/])?([\w.-]+)\.roq$/i.exec(s);
  const event=/^CAMPVIDEO (hold|resume) (-?\d+) (-?\d+)$/.exec(s);
  if(side==='sp'&&decode&&decode[1].toLowerCase()===cur.name)cur.start=true;
  if(side==='nic'&&event&&event[1]==='hold'){
   if(cur.start)cur.overlap++;
   cur.start=true;
   cur.holdGame=+event[2];
   cur.holdReal=+event[3];
  }
  if(/^SPEED_(?:EXIT|CREDITS|LOAD|MENU_GO) |^DEBUG: .*SET_CLOSINGCREDITS/.test(s))cur.overlap++;
  if(!cur.start)continue;
  if(s.startsWith('SPEED_FRAME '))cur.frames++;
  if(s.startsWith('DEBUG: '))cur.commands++;
  if(side==='nic'&&event&&event[1]==='resume'){
   cur.gameMs=(+event[2]-cur.holdGame)|0;
   cur.realMs=(+event[3]-cur.holdReal)|0;
   cur.finish=true;
  }
  if(side==='sp'&&s==='finished cinematic')cur.finish=true;
  if(cur.finish)cur=null;
 }
 return clips;
}
function validate(clips,side,branch){
 const expected=[['taspir1','ja09'],['kor1','ja10'],['kor2',branch==='light'?'ja11':'ja12']];
 assert(['light','dark'].includes(branch));
 assert.deepEqual(clips.map(c=>[c.map,c.name]),expected);
 for(const c of clips){
  assert(c.play&&c.start&&c.finish,side+' incomplete playback '+JSON.stringify(c));
  assert.equal(c.frames+c.commands+c.overlap,0,side+' simulation or transition during '+JSON.stringify(c));
  if(side==='nic'){
   assert(c.realMs>0,JSON.stringify(c));
   assert(c.gameMs>=0&&c.gameMs<=50,'More than one snapshot elapsed '+JSON.stringify(c));
  }
 }
}
module.exports={inspect,validate};
if(require.main===module){
 const [out,...args]=process.argv.slice(2);
 assert(args.length&&args.length%3===0,'Use output.csv folder side branch [folder side branch ...]');
 const rows=[['Run','Side','Choice','Map','Movie','Script ms','Decoder requested','Start','Finish','Game delta ms','Real elapsed ms','Gameplay frames','Script commands','Overlap']];
 const issues=[];
 for(let i=0;i<args.length;i+=3){
  const [dir,side,branch]=args.slice(i,i+3),d=path.join(dir,side);
  const files=fs.readdirSync(d).filter(f=>/^raw-5-\d+\.gz$/.test(f));
  assert.equal(files.length,1,'Expected one five-map log in '+d);
  const clips=inspect(zlib.gunzipSync(fs.readFileSync(path.join(d,files[0]))).toString('latin1'),side);
  for(const c of clips)rows.push([path.basename(dir),side,branch,c.map,c.name,c.script,c.play,c.start,c.finish,c.gameMs,c.realMs,c.frames,c.commands,c.overlap]);
  try{validate(clips,side,branch)}catch(e){issues.push(e.message)}
 }
 fs.writeFileSync(out,require('./speed-report.cjs').csv(rows));
 for(const issue of issues)console.error(issue);
 if(issues.length)process.exitCode=1;
}
