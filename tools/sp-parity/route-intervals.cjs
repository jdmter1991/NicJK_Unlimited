// Measure observed wait intervals, without inferring an exact physical arrival.
// Only pair uninterrupted same-actor NAVGOAL > named wait > set sequences.
function intervals(log){
 const actors=new Map(),found=new Map(),counts=new Map();
 let take=0,active=false;
 for(const line of log.split(/\r?\n/)){
  const event=/^DEBUG: (.*?)\((\d+)\): (.*?)\s*;\s*\[(\d+)\]\s*$/i.exec(line);
  if(!event)continue;
  const [,who,id,cmd,stamp]=event,t=Number(stamp);
  if(/^camera\(\s*ENABLE\s*\)/i.test(cmd)){actors.clear();active=true;take++;continue}
  if(/^camera\(\s*DISABLE\s*\)/i.test(cmd)){active=false;continue}
  if(!active)continue;
  const key=who.toLowerCase()+'#'+id,prev=actors.get(key);
  const set=/^set\(\s*"(SET_\w+)"\s*,\s*"([^"]+)"\s*\)$/i.exec(cmd);
  const wait=/^wait\(\s*"([^"]+)"\s*\)$/i.exec(cmd);
  if(wait&&prev&&(!prev.task||prev.task===wait[1])){
   prev.task=wait[1];continue;
  }
  actors.delete(key);
  if(prev&&prev.task&&set&&t>=prev.t){
   const fields=[take,who.toLowerCase(),prev.goal,prev.task,set[1],set[2]];
   const sig=JSON.stringify(fields).toLowerCase(),n=(counts.get(sig)||0)+1;
   counts.set(sig,n);found.set(sig+'#'+n,{fields:[...fields,n],ms:t-prev.t});
  }
  if(set&&set[1].toUpperCase()==='SET_NAVGOAL'&&!/^null$/i.test(set[2])){
   actors.set(key,{t,goal:set[2]});
  }
 }
 return found;
}
function pairedIntervals(a,b){
 const left=intervals(a),right=intervals(b),rows=[];
 for(const [key,x] of left){
  const y=right.get(key);
  if(y)rows.push([...x.fields,x.ms,y.ms,y.ms-x.ms]);
 }
 return rows;
}
module.exports={pairedIntervals};
