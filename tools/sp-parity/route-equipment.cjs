// Sample the rendered equipment separately from script-command parity.
const header=['Map','Step','Actor','Entity','Script ms','Until ms','Requested','Samples after settling','Matching samples','Max sampled blade length','Review'];
function equipment(r,log){
 const rows=[],samples=new Map(),commands=[];
 let window=null;
 for(const line of log.split(/\r?\n/)){
  const event=/^DEBUG: (.*?)\((\d+)\): (.*?);\s*\[(\d+)\]/.exec(line);
  if(event){
   const [,actor,id,cmd,ms]=event;
   if(cmd==='camera( ENABLE )'){
    if(window)window.end=+ms;
    window={end:null,pending:new Map()};
   }
   if(cmd==='camera( DISABLE )'&&window){window.end=+ms;window=null}
   if(!window)continue;
   const set=/^set\( "(SET_WEAPON|SET_SABERACTIVE)", "([^"]+)" \)/i.exec(cmd);
   if(!set)continue;
   const kind=set[1].toUpperCase(),v=set[2].toLowerCase();
   if(kind==='SET_SABERACTIVE'&&!/^(true|false|1|0)$/.test(v))continue;
   const on=v==='true'||v==='1';
   if(kind==='SET_WEAPON'||on||window.pending.get(id)?.type==='blade'){
    const last=window.pending.get(id);
    if(last)last.end=+ms;
    window.pending.delete(id);
   }
   // Ignore redundant saber-off requests following a switch to WP_NONE.
   if(kind==='SET_SABERACTIVE'&&window.pending.get(id)?.type==='empty')continue;
   if(kind==='SET_WEAPON'&&v!=='wp_none')continue;
   const type=kind==='SET_WEAPON'?'empty':'blade';
   const c={actor,id,start:+ms,type,on,window};
   commands.push(c);window.pending.set(id,c);
   continue;
  }
  const blade=/^CAMPBLADE (\d+) actor=(\d+) state=(\d+) lengths=([\d.,-]+)/.exec(line);
  const frame=/^CAMPFRAME (\d+) (\d+) .* wp=(\d+) slots=([01]{2})/.exec(line);
  if(!blade&&!frame)continue;
  const [,ms,id,state,detail]=blade||frame;
  if(!samples.has(id))samples.set(id,[]);
  samples.get(id).push({ms:+ms,type:blade?'blade':'empty',state:+state,slots:frame?detail:'',
   length:blade?Math.max(...detail.split(',').map(Number)):0});
 }
 for(const c of commands){
  const until=c.end??c.window.end;
  // Keep the switching animation and interpolation out of the steady-state test.
  const reads=(samples.get(c.id)||[]).filter(s=>s.type===c.type&&s.ms>=c.start+400&&s.ms<until);
  const pass=reads.filter(s=>c.type==='empty'?s.state===0&&s.slots==='00':
   c.on?s.state!==2&&s.length>0:s.state===2&&s.length===0).length;
  rows.push([r.map,r.idx,c.actor,c.id,c.start,until??'',c.type==='empty'?'WP_NONE':c.on?'saber on':'saber off',
   reads.length,pass,c.type==='blade'&&reads.length?Math.max(...reads.map(s=>s.length)):'',
   until==null?'incomplete':!reads.length?'no settled sample':pass===reads.length?'observed':'inspect equipment']);
 }
 return rows;
}
module.exports={equipment,header};
