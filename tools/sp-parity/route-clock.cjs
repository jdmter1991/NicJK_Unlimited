// Q3_GetTime uses svs.time. Client animation and shader samples use map time.
// Preserve the anchors and raw qconsole, converting only script times in the step.
function mapTime(lines){
 let stamp=null,offset=null;
 for(const line of lines){
  const enable=/^DEBUG: .*?: camera\( ENABLE \); \[(\d+)\]/.exec(line);
  if(enable)stamp=+enable[1];
  const anchor=/^CAMPCLOCK map=(\d+)$/.exec(line);
  if(anchor&&stamp!==null){
   const delta=stamp-Number(anchor[1]);
   if(delta<0||offset!==null&&offset!==delta)throw Error('Inconsistent ICARUS time anchors');
   offset=delta;stamp=null;
  }
 }
 if(offset===null)return lines;
 const result=['QA_SCRIPT_OFFSET '+offset];
 for(const line of lines){
  if(line.startsWith('DEBUG: '))result.push(line.replace(/\[(\d+)\]$/,(_,ms)=>'['+(Number(ms)-offset)+']'));
  else if(line.startsWith('INFO: '))result.push(line.replace(/^INFO: (\d+) Script /,(_,ms)=>'INFO: '+(Number(ms)-offset)+' Script '));
  else result.push(line);
 }
 return result;
}
function sampleClock(log){
 const offset=/^QA_SCRIPT_OFFSET (\d+)$/m.exec(log);
 if(offset)return {ok:true,offset:+offset[1],status:'camera anchor'};
 const enable=/^DEBUG: .*?: camera\( ENABLE \); \[(\d+)\]/m.exec(log);
 const lens=enable&&/^CAMPLENS (\d+) /m.exec(log.slice(enable.index));
 // Older QA builds had no anchor. Refuse an obvious cross-map mismatch.
 if(lens&&+lens[1]+1000<+enable[1])return {ok:false,offset:'',status:'different clocks, repeat with updated build'};
 return {ok:true,offset:'',status:'legacy log without anchor'};
}
module.exports={mapTime,sampleClock};
