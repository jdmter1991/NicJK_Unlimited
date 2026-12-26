
const id=x=>document.getElementById(x),data=JSON.parse(id("body").textContent);
async function unpack(input){
 const bin=Uint8Array.from(atob(input),c=>c.charCodeAt(0));
 return parts(new Response(new Blob([bin]).stream().pipeThrough(new DecompressionStream("deflate"))));
}
(async()=>{
 const views=[0,1].map(i=>new View(id("v"+i),{manual:true,markFloor:true}));
 const model=await unpack(data.body);
 for(let i=0;i<2;++i){
  const v=views[i];v.setModel(0,model,p=>data.images[p]);v.setClip(0,await unpack(data.ways[i].data));v.playing=false;
 }
 let frame=18,last=0,play=false,side="L",master=views[0],root=data.track[frame],userShift=[0,0,0],dirty=true;
 function pause(){play=false;id("go").textContent="Play";}
 function jump(t){pause();frame=Math.max(0,Math.min(40,t));dirty=true;}
 function camera(dir,elev,distance,height,which,t){
   side=which;master.turn=dir;master.lift=elev;master.far=distance;
   master.centre=[root[0],root[1],height];jump(t);
 }
 id("left").onclick=()=>camera(Math.PI*.5,.085,51,13,"L",18);
 id("right").onclick=()=>camera(-Math.PI*.5,.085,51,13,"R",34);
 id("full").onclick=()=>camera(1.15,.095,94,34,side,frame);
 id("front").onclick=()=>camera(.14,.08,52,15,side,frame);
 id("tick").oninput=()=>jump(Number(id("tick").value));
 id("prev").onclick=()=>jump(Math.round(frame)-1);id("next").onclick=()=>jump(Math.round(frame)+1);
 id("bones").onchange=()=>{dirty=true;};
 id("go").onclick=()=>{if(play)return pause();play=true;last=performance.now();id("go").textContent="Pause";};
 for(const v of views)for(const e of ["wheel","pointerdown","pointermove"]){
   v.canvas.addEventListener(e,ev=>{if(e==="pointermove"&&!v.drag)return;master=v;dirty=true;},{passive:true});
 }
 function row(t){
   const head=t===0;const line=id("sensitivity").insertRow();
   const cells=head?["Cutoff","Original travel","Trial travel","Original peak","Trial peak"]:[t.toFixed(2)+" u"];
   if(!head){
    const measured=data.ways.map(w=>["L","R"].flatMap(s=>w.marks[s].movement.filter((x,i)=>w.marks[s].floor[i]<t)));
    for(const a of measured)cells.push(a.reduce((s,x)=>s+x,0).toFixed(2)+" u");
    for(const a of measured)cells.push(Math.max(0,...a).toFixed(2)+" u/tick");
   }
   for(const txt of cells){const el=document.createElement(head?"th":"td");el.textContent=txt;line.appendChild(el);}
 }
 [0,.25,.5,.75,1,1.5,2].forEach(row);
 id("left").click();
 function redraw(t){
   if(play){frame=(frame+Math.min(150,t-last)*Number(id("speed").value)*.06)%40;dirty=true;}
   last=t;
   if(dirty){
    dirty=false;
    const tick=Math.round(frame),now=data.track[tick],label=side==="L"?"Left":"Right";
    id("tick").value=tick;
    for(let i=0;i<2;i++)userShift[i]=master.centre[i]-root[i];
    userShift[2]=master.centre[2];root=now;
    id("state").textContent="Tick "+tick+" / 40 · "+Math.round(tick/60*1000)+" ms";
    views.forEach((v,i)=>{
      v.centre=[now[0]+userShift[0],now[1]+userShift[1],userShift[2]];v.turn=master.turn;v.lift=master.lift;v.far=master.far;
      v.options.bones=id("bones").checked;v.time=tick/60;v.draw();
      const f=data.ways[i].marks[side],h=f.point[tick][2],e=Math.min(tick,39);
      id("height"+i).textContent=label+" foot "+(h>=0?"+":"")+h.toFixed(2)+" u";
      id("d"+i).textContent="Travel "+f.movement[e].toFixed(2)+" u · ticks "+e+"–"+(e+1);
      const label2=id("s"+i);label2.textContent=f.floor[e]<.5?"Near floor":"Clear at 0.5 u";
      label2.className=f.floor[e]<.5?"rub":"free";
    });
   }
   requestAnimationFrame(redraw);
 }
 window.addEventListener("resize",()=>{dirty=true});
 requestAnimationFrame(redraw);
})().catch(err=>{id("state").textContent=err.message;console.error(err);});
