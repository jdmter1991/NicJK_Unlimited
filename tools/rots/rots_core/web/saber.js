// Shared camera, compressed scene loading and blade drawing for offline JA studies.
async function unpack(data){
  const bin=Uint8Array.from(atob(data),c=>c.charCodeAt(0));
  const decoded=new Blob([bin]).stream().pipeThrough(new DecompressionStream("deflate"));
  return parts(new Response(decoded));
}
const motions=new Map();
async function loadClip(key){
  if(!db.clips[key])throw Error("Missing segment "+key);
  if(!motions.has(key)){
    if(motions.size>=48)motions.delete(motions.keys().next().value);
    motions.set(key,unpack(db.clips[key]));
  }
  return motions.get(key);
}
let camera={turn:.76,lift:.115,far:132,centre:[0,-8,34]};
// Calculate one perspective camera for the entire sequence, including the
// installed set. The angle may change while orbiting. Never reframe mid-swing.
function fitCamera(){
  if(!prepared||camera.manual)return;
  const {turn,lift}=camera;
  const st=Math.sin(turn),ct=Math.cos(turn),sl=Math.sin(lift),cl=Math.cos(lift);
  const x=[ct,st,0],y=[-st*sl,ct*sl,cl],z=[st*cl,-ct*cl,sl];
  const aspect=Math.min(...subjects.map((s,i)=>{
    const c=views[i].canvas;return Math.max(1,c.clientWidth)/Math.max(1,c.clientHeight);
  }));
  const focus=1/Math.tan(.32), kx=focus/(aspect*.933), ky=focus/.86;
  let left=-Infinity,right=-Infinity,down=-Infinity,up=-Infinity;
  function include(p){
    const dot=v=>p[0]*v[0]+(p[1]+8)*v[1]+(p[2]-34)*v[2];
    const dz=dot(z),dx=kx*dot(x),dy=ky*dot(y);
    left=Math.max(left,dz-dx);right=Math.max(right,dz+dx);
    down=Math.max(down,dz-dy);up=Math.max(up,dz+dy);
  }
  for(const a of [-20,20])for(const b of [-23,23]){
    include([a,b,-1]);include([.48*a,.48*b,68]);
  }
  for(const s of subjects)for(const p of s.bounds)include(p);
  const clamp=a=>Math.max(-15,Math.min(15,a));
  const dx=clamp((right-left)/(2*kx)),dy=clamp((up-down)/(2*ky));
  camera.centre=[0,-8,34].map((v,i)=>v+dx*x[i]+dy*y[i]);
  camera.far=Math.max(101,(Math.max(left+kx*dx,right-kx*dx,down+ky*dy,up-ky*dy)+2)/1.6);
}
function synchronize(v,manual){
  camera.turn=v.turn;camera.lift=v.lift;camera.far=v.far;camera.centre=[...v.centre];
  if(manual)camera.manual=true;
  fitCamera();render();
  document.querySelectorAll("#angles button").forEach(b=>b.dataset.on="false");
}
const centre = (values, at, distance)=>{
  const left=Math.floor(at), right=Math.min(left+1, values.length/12-1), f=at-left;
  const get=(row,j)=>(values[row*12+j+2]*distance+values[row*12+j+3]);
  return [0,4,8].map(j=>(1-f)*get(left,j)+f*get(right,j));
};
class SaberView extends View {
  constructor(canvas){
    super(canvas); cancelAnimationFrame(this.request);this.playing=false;
    for(const ev of ["pointermove","wheel"])canvas.addEventListener(ev,()=>{
      if(ev==="wheel"||this.drag)synchronize(this,ev==="wheel"||this.drag[2]==="move");
    },{passive:true});
    this.canvas.addEventListener("webglcontextlost", e=>{e.preventDefault();fail(Error("Graphics context lost. Save and reopen the review."));});
  }
  _where(f){return [this.frame,this.frac];}
  preview(s){
    this.turn=camera.turn;this.lift=camera.lift;this.far=camera.far;
    this.centre=[...camera.centre];this.options.bones=ui("bones").checked;
    const a=s.segments.find(x=>time<x.end)||s.segments[s.segments.length-1];
    const f=Math.max(0,Math.min(1,(time-a.start)/(a.end-a.start)));
    const at=a.offset+f*(a.count-1);
    this.frame=Math.min(a.offset+a.count-2,Math.floor(at));this.frac=at-this.frame;
    s.ms=a===s.focus?(time-a.start)*1000:-1;
    const label=a.key+"   "+(Math.round((at-a.offset)/a.density)+1)+"/"+a.keys;
    if(s.phase.textContent!==label)s.phase.textContent=label;
    this.subject=s;
    this.draw();
  }
  _lines(f){
    const out=this.options.bones?super._lines(f):[];
    const add=(a,b,c)=>out.push(...a,...c,...b,...c);
    const at=this.frame+this.frac, subject=this.subject;
    const blades=subject.blades || [{bolt:f.clip.weapon,reach:40,path:subject.path}];
    const core=[.93,.99,1], tint=[.19,.67,1];
    for(const {bolt:w,reach,path} of blades){
      if(ui("trail").checked){
        for(let j=1;j<path.length;j++){
          const portion=j/(path.length-1), k=portion*.68+.27;
          add(path[j-1],path[j],[.36*k,.9*k,.98*k]);
        }
        for(const point of [path[0],path[path.length-1]]){
          for(const a of [0,1,2])add(point.map((x,i)=>x-(i===a?1:0)),point.map((x,i)=>x+(i===a?1:0)),[.96,.79,.43]);
        }
      }
      const a=centre(w,at,0),b=centre(w,at,reach),h=centre(w,at,-5*Math.sign(reach));
      // Several concentric screen-facing lines keep the hilt visible in all views.
      const u=[Math.cos(this.turn),Math.sin(this.turn),0], v=[-Math.sin(this.turn)*Math.sin(this.lift),Math.cos(this.turn)*Math.sin(this.lift),Math.cos(this.lift)];
      const along=(x,j,r)=>x.map((p,i)=>p+r*(u[i]*Math.cos(j)+v[i]*Math.sin(j)));
      for(let i=0;i<14;i++){
        const d=2*Math.PI*i/14;
        add(along(a,d,.74),along(b,d,.74),tint);
        if(!subject.hiltMesh)add(along(a,d,.62),along(h,d,.62),[.46,.53,.6]);
      }
      for(let i=0;i<9;i++)add(along(a,i,.28),along(b,i,.28),core);
      add(a,b,core);if(!subject.hiltMesh)add(h,a,[.82,.85,.86]);
    }
    if(subject.recorded){
      const pts=subject.recorded.points, amber=[1,.69,.19];
      let closest=null;
      for(let j=0;j<pts.length;j++){
        const d=pts[j], spot=d[2];
        if(j && d[0]-pts[j-1][0]<=50)add(pts[j-1][2],spot,[.82,.48,.07]);
        for(let i=0;i<3;i++){
          const p=spot.slice(),q=spot.slice();p[i]-=.45;q[i]+=.45;add(p,q,amber);
        }
        if(subject.ms>=0&&(!closest||Math.abs(d[0]-subject.ms)<Math.abs(closest[0]-subject.ms)))closest=d;
      }
      const matched=closest&&Math.abs(closest[0]-subject.ms)<=16;
      const reading=matched?(subject.recorded.fired+closest[0])+" ms · Tip "+(-closest[2][1]).toFixed(1)+" forward":
          subject.ms<0?"Outside the measured stroke":"No sample within 16 ms";
      if(subject.sample.textContent!==reading)subject.sample.textContent=reading;
      if(matched){
        for(const y of [-.24,0,.24])add(closest[1].map((x,i)=>x+(i===2?y:0)),
            closest[2].map((x,i)=>x+(i===2?y:0)),amber);
      }
    }
    // View normally overlays debug lines. Depth-test the hilt and the
    // blade against the skinned mesh unless inspecting internal joints.
    if(!this.options.bones)this.gl.enable(this.gl.DEPTH_TEST);
    return out;
  }
}
