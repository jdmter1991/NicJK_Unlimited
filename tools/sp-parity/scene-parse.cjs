const fs=require('fs'),p=require('path');
function parse(data,blocks){
 const b=Buffer.from(data,'base64');
 if(b.toString('latin1',0,4)!=='IBI\0' || Math.abs(b.readFloatLE(4)-1.57)>.01)throw Error('IBI version');
 let at=8, list=[];
 function val(){let v=b.readInt32LE(at);at+=4;return v;}
 while(at<b.length){
  const start=at,cmd=val(),count=val(),flags=b[at++],args=[];
  if(count<0||count>99999||cmd<1||cmd>100)throw Error('IBI count/index '+[at,count,cmd]);
  for(let i=0;i<count;i++){
   let type=val(),len=val();if(len<0||at+len>b.length)throw Error('IBI length');
   let v=type===4||type===7?b.toString('latin1',at,at+len).replace(/\0+$/,''):len===4?type===6?b.readFloatLE(at):b.readInt32LE(at):null;
   args.push(v);at+=len;
  }
  list.push([cmd,...args]);
  if(blocks)blocks.push(b.subarray(start,at));
 }
 return list;
}
module.exports={parse};
if(require.main===module){
 const input=JSON.parse(fs.readFileSync(p.join(__dirname,'scene-raw.json')));let count=0,all=0;
 const dirs=new Set(),ids={};
 for(let [k,d] of Object.entries(input))if(k.endsWith('.ibi')){
  all++;
  try{const rows=parse(d);count++;dirs.add(k.split('/')[1]); for(let row of rows)ids[row[0]]=(ids[row[0]]||0)+1;
    if(k==='scripts/academy5/intro.ibi')console.log(rows.slice(0,6),rows.filter(x=>x[0]===35).slice(-1),rows.find(x=>x[0]===20));
  }catch(e){if(all-count<5)console.log(k,e.message)}
 }
 console.log(count,all,[...dirs].sort().join(','),ids)
}
