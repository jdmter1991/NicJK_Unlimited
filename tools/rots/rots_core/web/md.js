const ui=id=>document.getElementById(id);
const set=(id,v)=>{ui(id).textContent=v};
const fail=e=>{set("problem",e.message||String(e));set("loading","")};
window.addEventListener("unhandledrejection",e=>fail(e.reason));
const db=JSON.parse(ui("data").textContent), pairs=db.catalog.pairs;
const views=[], subjects=[];
let prepared=false, playing=true, time=0, seconds=1, active=null, generation=0, last;
const columns=["ja","set"];
const fmt=x=>(+x).toFixed(1), ms=x=>Math.round(x*1000)+" ms";
const id=r=>r.set+"/"+r.set_id;
function changePlay(on){
  playing=on;set("play",playing?"Pause":"Play");
}
function arm(row){
  const name=row.set_id;
  if(row.style==="Dual" || /DUAL|SPINATTACK6/.test(name))return "dual";
  if(row.style==="Staff" || /STAFF/.test(name))return "staff";
  if(row.family==="Other" || /^(LEGS|TORSO)_/.test(name))return "none";
  if(row.family==="Locomotion" && !/SABER/.test(name))return "none";
  return "single";
}
function armViews(){
  if(!active)return;
  const value=ui("weapon").value;
  const mode=value==="auto"?arm(active):value;
  for(const s of subjects){
    const clip=s.segments[0].move;
    s.bounds=[];s.blades=[];
    function blade(bolt,reach){
      const path=Array.from({length:clip.header.frames},(_,i)=>centre(bolt,i,reach));
      s.blades.push({bolt,reach,path});s.bounds.push(...path);
      for(let f=0;f<path.length;f++)s.bounds.push(centre(bolt,f,0));
    }
    if(mode!=="none")blade(clip.weapon,40);
    if(mode==="staff")blade(clip.weapon,-40);
    if(mode==="dual")blade(clip.offhand,40);
    // Also cover the limb joints during flips and long, off-centre poses.
    const n=clip.header.arrays.matrices.shape[1], joints=views[0].figures[0].sticks.joints;
    for(let i=0;i<clip.header.frames;i++){
      for(let j=0;j<n;j+=2){
        const index=(i*n+j)*12, x=joints[j*3], y=joints[j*3+1], z=joints[j*3+2], a=clip.matrices;
        s.bounds.push([index,index+4,index+8].map(k=>a[k]*x+a[k+1]*y+a[k+2]*z+a[k+3]));
      }
    }
  }
  camera.manual=false;fitCamera();render();
}
function timing(){
  const fraction=time/seconds;
  const real=ui("sync").value==="real";
  seconds=0;
  subjects.forEach((s,i)=>{
    const end=+active[(real?columns[i]:"ja")+"_duration_ms"]/1000;
    seconds=Math.max(seconds,end);s.segments[0].end=end;
  });
  time=seconds*fraction;
}
function calibration(){
  document.title="NicJK • Arm calibration";
  document.querySelector("h1").textContent="Arm and grip calibration";
  set("intro","Compare "+pairs.length+" source motions on the same JA body. Look for a steady hilt, a supported shoulder and a free elbow. Each example uses the full source clip at its file rate.");
  for(const [id,title] of [["rig","Conversion set"],["family","Use"],["style","Loadout"],["search","Clip or JA slot"]]){
    ui(id).parentNode.firstChild.nodeValue=title;
  }
  ui("search").placeholder="Search sources and JA slots";
  ui("sync").hidden=true;
  const labels=["Previous arm solver","Calibrated arms"];
  [...document.querySelectorAll(".card")].forEach((card,i)=>{
    card.querySelector("b").textContent=labels[i];
    card.querySelector("canvas").setAttribute("aria-label",labels[i]);
  });
  const bar=document.createElement("div");bar.className="toolbar";bar.id="findGrip";
  const label=document.createElement("span");label.textContent="Pause at largest original gap";bar.append(label);
  for(const [name,col] of [["Collar",0],["Shoulder",1],["Grip",2],["Support",4]]){
    const button=document.createElement("button");button.textContent=name;button.dataset.column=col;
    button.addEventListener("click",()=>{
      if(!prepared)return;
      const poses=active.samples[0], index=poses.reduce((best,row,k)=>
          (row[col]??-1)>(poses[best][col]??-1)?k:best,0);
      changePlay(false);time=seconds*index/(poses.length-1);render();
    });
    bar.append(button);
  }
  ui("metrics").before(bar);
  const notes=document.querySelectorAll("p.note");
  notes[notes.length-2].textContent="Drag to orbit both views. The wheel zooms. Arrow keys step through source ticks. Space pauses playback. The values compare the nearest stored poses in JA units.";
  notes[notes.length-1].textContent="Both panes use the same Kyle model, the same source skeleton correction and the same 60 Hz input times. This isolates the arm solver. The full source motion is shown in place, before the trim, retiming, JA lower body and other adjustments in the decision preview. No game files are modified here.";
}
function gripStats(r){
  set("slot",r.set_id);
  set("name","Calibrated arms");
  set("type",[r.set,r.style,r.family].join("   ·   "));
  set("models",r.configured_models?"Used in studies for "+r.configured_models.split(" ").join(", ")+".":"Diagnostic example only.");
  set("explain","The collar and shoulder values measure separation between adjoining joints. Grip is lateral distance from the hilt axis. Reach is the shoulder to wrist distance as a fraction of the two arm segments. Support measures the second palm against the two-handed spacing. It is omitted during a release. Small residuals can remain after GLA compression.");
  for(const [i,prefix] of columns.entries()){
    set("k"+i,"Ticks 0–"+r[prefix+"_end_inclusive"]+" · 60 Hz");
    set("t"+i,fmt(r[prefix+"_duration_ms"])+" ms");
  }
  for(const b of ui("findGrip").querySelectorAll("button")){
    b.disabled=!r.samples[0].some(s=>s[+b.dataset.column]!=null);
  }
  const metrics=ui("metrics");metrics.replaceChildren();
  for(const name of ["Source tick","Collar","Shoulder","Grip","Reach","Support"]){
    const item=document.createElement("div"),value=document.createElement("b");
    item.append(value,name);metrics.append(item);
  }
}
function gripFrame(){
  const index=Math.max(0,Math.min(active.samples[0].length-1,Math.round(time/seconds*(active.samples[0].length-1))));
  const fields=ui("metrics").querySelectorAll("b");
  fields[0].textContent=String(index);
  for(let col=0;col<5;col++){
    const [x,y]=active.samples.map(a=>a[index][col]);
    const short=v=>col===3?(100*v).toFixed(1)+"%":v.toFixed(2);
    fields[col+1].textContent=x==null?"Free":short(x)+" → "+short(y);
  }
}
function render(){
  if(!prepared)return;
  subjects.forEach((s,i)=>views[i].preview(s));
  if(db.calibration)gripFrame();
  ui("slider").value=String(Math.round(1000*time/seconds));
  set("time",Math.round(1000*time)+" / "+ms(seconds));
}
function stats(r){
  if(db.calibration){gripStats(r);return;}
  set("slot",r.set_id);set("type",[r.style,r.family,r.status].join("   ·   "));set("name",r.set);
  set("models",r.configured_models?"Configured models include "+r.configured_models.split(" ").join(", ")+".":"The installed loose configuration assigns no model to this set.");
  set("explain","Distances use JA units and 21 samples at matching phases. Pose values average tracked body points. Tip error uses the right hand only. Here each key interval has "+r.density+" playback subdivision"+(r.density===1?"":"s")+".");
  for(const [i,prefix] of columns.entries()){
    const get=field=>r[prefix+"_"+field];
    set("k"+i,"Frames "+get("start")+"–"+get("end_inclusive")+" · "+get("fps")+" fps");
    set("t"+i,fmt(get("duration_ms"))+" ms");
  }
  const metrics=ui("metrics");metrics.replaceChildren();
  for(const [name,value] of [
    ["Starting pose",fmt(r.start_mean_units)],["Ending pose",fmt(r.end_mean_units)],
    ["Mean pose",fmt(r.motion_mean_units)],["Largest gap",fmt(r.worst_units)],
    ["Tip average",fmt(r.tip_mean_units)],["Event lines",r.event_lines]]){
    const d=document.createElement("div"), b=document.createElement("b");b.textContent=value;
    d.append(b,name);metrics.append(d);
  }
}
async function show(){
  const token=++generation, selector=ui("pick"), count=selector.options.length;
  prepared=false;set("problem","");
  ui("study").hidden=!count;
  ui("prev").disabled=ui("next").disabled=selector.disabled=count<=1;
  set("count",count?(1+selector.selectedIndex)+" / "+count:"No results");
  if(!count){set("loading","No matching animations. Try a different filter.");return}
  set("loading","Opening…");
  const pair=pairs[+selector.value], motions=await Promise.all([loadClip(pair.first),loadClip(pair.second)]);
  if(token!==generation)return;
  active=pair;stats(active);subjects.length=0;
  motions.forEach((move,i)=>{
    views[i].setClip(0,move);
    const count=move.header.frames, field=columns[i]+"_", keys=1+ +pair[field+"end_inclusive"]-pair[field+"start"];
    const segment={move,key:"Key",count,keys,density:keys===1?10:pair.density,start:0,end:1,offset:0};
    subjects.push({segments:[segment],phase:ui("p"+i)});
  });
  time=0;timing();prepared=true;
  set("loading","");armViews();
  if(!playing){time=seconds*.5;render()}
  try{history.replaceState(null,"","#"+id(active))}catch(e){}
}
function filter(target){
  const pick=ui("pick"), search=ui("search").value.toLowerCase().trim().split(/\s+/);
  pick.replaceChildren();
  let selected=0;
  for(const [i,r] of pairs.entries()){
    if([["rig","set"],["family","family"],["style","style"]].some(([name,field])=>ui(name).value&&ui(name).value!==r[field]))continue;
    const desc=[r.set,r.set_id,r.configured_models,r.family,r.style,r.status].join(" ").toLowerCase();
    if(!search.every(q=>desc.includes(q)))continue;
    if(id(r)===target)selected=pick.options.length;
    pick.add(new Option(r.set_id+"   /   "+r.set+"   ·   "+r.family,i));
  }
  pick.selectedIndex=selected;
  return show();
}
function tick(now){
  if(playing&&prepared){
    time+=Math.min(.15,(now-(last??now))/1000)* +ui("rate").value;
    if(time>=seconds){
      if(ui("loop").checked)time%=seconds;
      else{time=seconds;changePlay(false)}
    }
    render();
  }
  last=now;requestAnimationFrame(tick);
}
async function start(){
  const different=pairs.filter(r=>r.status==="Different poses").length;
  set("intro","Compare "+different+" changed motions and "+(pairs.length-different)+" close matches with timing or loop edits. Each pair uses the same model and synchronized camera.");
  if(db.calibration)calibration();
  if(!window.DecompressionStream)throw Error("Open this local page in a browser with DecompressionStream and WebGL 2.");
  const model=await unpack(db.body);
  for(const canvas of document.querySelectorAll("canvas")){
    const view=new SaberView(canvas);
    view.setModel(0,model,path=>db.pictures[path]);views.push(view);
  }
  for(const [name,field] of [["rig","set"],["family","family"],["style","style"]]){
    const select=ui(name);select.add(new Option("All",""));
    for(const choice of [...new Set(pairs.map(r=>r[field]))].sort())select.add(new Option(choice,choice));
    select.onchange=()=>filter(active&&id(active));
  }
  ui("search").oninput=()=>filter(active&&id(active));
  ui("pick").onchange=show;
  for(const [name,dir] of [["prev",-1],["next",1]])ui(name).onclick=()=>{
    const pick=ui("pick"), count=pick.options.length;
    pick.selectedIndex=(pick.selectedIndex+dir+count)%count;show();
  };
  ui("play").onclick=()=>{if(time>=seconds)time=0;changePlay(!playing)};
  function step(dir){
    if(!prepared)return;
    const steps=Math.max(1,subjects[0].segments[0].keys-1), duration=subjects[0].segments[0].end;
    changePlay(false);
    time=Math.max(0,Math.min(seconds,(Math.round(time/duration*steps)+dir)*duration/steps));render();
  }
  ui("stepBack").onclick=()=>step(-1);ui("step").onclick=()=>step(1);
  ui("slider").oninput=()=>{changePlay(false);time=seconds*(+ui("slider").value)/1000;render()};
  ui("sync").onchange=()=>{if(prepared){timing();render()}};
  ui("weapon").onchange=armViews;ui("trail").onchange=ui("bones").onchange=render;
  const angles=document.querySelectorAll("#angles button");
  for(const btn of angles)btn.onclick=()=>{
    const angle=btn.dataset.angle;
    for(const other of angles)other.dataset.on=String(other===btn);
    camera={turn:angle==="top"?0:+angle,lift:angle==="top"?1.46:.115,far:132,centre:[0,-8,34]};
    fitCamera();render();
  };
  window.addEventListener("resize",()=>{fitCamera();render()});
  document.addEventListener("keydown",e=>{
    if(e.altKey||e.ctrlKey||e.metaKey||e.target.matches("input,select,button"))return;
    if(e.key===" ")ui("play").click();
    else if(e.key==="ArrowLeft")step(-1);
    else if(e.key==="ArrowRight")step(1);
    else return;
    e.preventDefault();
  });
  await filter(location.hash.slice(1));requestAnimationFrame(tick);
}
start().catch(fail);
