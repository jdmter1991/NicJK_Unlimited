// Keep full script inventory and valid geometry. Subset only the driver inputs.
const fs=require('node:fs'),path=require('node:path');
function select(input,map,ids,inside=false,drop=false){
 if(!Object.hasOwn(input,map)||!Array.isArray(input[map]))throw Error('Unknown map '+map);
 if(!/^\d+(,\d+)*$/.test(ids))throw Error('Expected comma-separated BSP entity IDs');
 const order=ids.split(',').map(Number);
 if(new Set(order).size!==order.length)throw Error('Duplicate trigger ID');
 const found=order.map(id=>{
  const rows=input[map].filter(r=>r.length===8&&r[0]===id);
  if(rows.length!==1)throw Error('No unique approach for '+map+' entity '+id);
  const row=rows[0];
  return drop&&row[1]===0?[row[0],7,...row.slice(2)]:inside&&row[1]===0?[row[0],5,...row.slice(2)]:row;
 });
 return {...input,[map]:found};
}
if(require.main===module){
 const [dir,map,ids,mode]=process.argv.slice(2),file=path.join(dir,'inputs.json');
 if(mode&&!['--inside','--drop'].includes(mode))throw Error('Use --inside or --drop for special approaches');
 const filtered=select(JSON.parse(fs.readFileSync(file,'utf8')),map,ids,mode==='--inside',mode==='--drop');
 fs.writeFileSync(file,JSON.stringify(filtered));
 console.log('Selected',map,filtered[map].map(r=>r[0]).join(' '));
}
module.exports={select};
