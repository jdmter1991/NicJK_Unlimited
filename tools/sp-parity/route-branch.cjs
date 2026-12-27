// Require the introductory script's decision before the encounter's own camera.
function darkOpening(lines){
 const decision=lines.findIndex(line=>/^DEBUG: player\(0\): use\( "DSencounter" \)/i.test(line));
 return decision>=0 && !lines.some(line=>/^DEBUG: player\(0\): use\( "LSencounter" \)/i.test(line)) &&
  lines.findIndex(line=>/^DEBUG: DSencounter\(\d+\): camera\( ENABLE \)/i.test(line))>decision;
}
function exitDoor(lines){
 const cast=new Set(),ids=new Set();
 let runner,door,start,move,phase=0;
 for(const line of lines){
  const m=/^DEBUG: (\w+)\((\d+)\): (.*?);\s*\[(\d+)\]$/i.exec(line.trim());
  if(!m)continue;
  const [,name,id,cmd,ms]=m;
  if(phase<=1&&/^endguy[1-6]$/i.test(name)&&cmd==='set( "SET_BEHAVIOR_STATE", "BS_CINEMATIC" )'){
   cast.add(name.toLowerCase());ids.add(id);
  }
  if(name==='exitdoor_scriptrunner'){
   if(cmd==='camera( ENABLE )'&&phase===0){runner=id;start=+ms;phase=1}
   else if(id===runner&&phase===1&&cmd==='signal( "open_door" )'&&+ms>=start)phase=2;
   else if(id===runner&&phase===4&&cmd==='camera( DISABLE )'&&+ms>=move+500)return cast.size===6&&ids.size===6;
  }
  if(name!=='exitdoor_door')continue;
  if(phase===2&&/^move\( <1456(?:\.0+)? -32(?:\.0+)? -3704(?:\.0+)?>, <0(?:\.0+)? 0(?:\.0+)? 0(?:\.0+)?>, 500(?:\.0+)? \)$/.test(cmd)){
   door=id;move=+ms;phase=3;
  }else if(phase===3&&id===door&&cmd==='signal( "fadecamera" )'&&+ms-move===500)phase=4;
 }
 return false;
}
module.exports={darkOpening,exitDoor};
