// A single-figure view sampled from a bank of original packed Ghoul2 words.
// Reuse the Forge mesh, camera controls, lighting, texture and marker paths.
import {View} from './view.js';
import {poseAt, surfaceAt} from './packed.mjs';

export function track(bank, slot, kind = '') {
  const [, count, interval] = bank.keys[slot];
  if (!(interval > 0) || !(count > 0)) throw Error('Empty clip ' + slot);
  return {bank, slot, count, interval, ms: count * interval, kind};
}

export function clipAt(clips, ms) {
  let offset = 0;
  for (const clip of clips) {
    if (ms < offset + clip.ms || clip === clips.at(-1)) {
      const frame = Math.min(clip.next ? clip.count : clip.count-1, Math.max(0, (ms-offset)/clip.interval));
      return {clip, frame, offset};
    }
    offset += clip.ms;
  }
  throw Error('No motion in this track');
}

function reach(m, e, length, scale) {
  const base = [], tip = [];
  for (let i=0; i<3; i++) {
    const k=4*i;
    const dir = -(m[k]*e[0][0] + m[k+1]*e[1][0] + m[k+2]*e[2][0]);
    const v = (m[k]*e[0][3]+m[k+1]*e[1][3]+m[k+2]*e[2][3]+m[k+3]+(i===2?24:0))*scale;
    base.push(v);
    tip.push(v+length*dir);
  }
  return {base,tip};
}

export function bladePositions(m, model, style, scale=1) {
  const result = [];
  for (const side of style === 6 ? ['r','l'] : ['r']) {
    const tag=surfaceAt(m,model.hands[side]);
    for (const e of style === 7 ? model.staff : model.single) {
      const shaft = reach(tag,e,style===7?32:40,scale);
      shaft.end = [0,1,2].map(i=>(tag[i*4+3]+(i===2?24:0)-5.9*tag[i*4+2])*scale);
      result.push(shaft);
    }
  }
  if (style === 7) result[0].end = result[1].base;
  return result;
}

function rod(out, a, b, radius, inside, outside) {
  const v=b.map((n,i)=>n-a[i]), length=Math.hypot(...v);
  if (!(length>1e-6)) return;
  const u=v.map(n=>n/length);
  let right=Math.abs(u[2])>.925?[0,-u[2],u[1]]:[-u[1],u[0],0];
  const d=Math.hypot(...right);
  right=right.map(n=>n/d);
  const up=[u[1]*right[2]-u[2]*right[1],u[2]*right[0]-u[0]*right[2],u[0]*right[1]-u[1]*right[0]];
  let last;
  for (let i=0;i<=12;i++) {
    const t=i*Math.PI/6, c=Math.cos(t), s=Math.sin(t);
    const w=right.map((n,j)=>radius*(n*c+up[j]*s));
    const col=inside.map((n,j)=>outside[j]+(n-outside[j])*(.5+.45*c));
    const p=a.map((n,j)=>n+w[j]), q=b.map((n,j)=>n+w[j]);
    if (last) {
      out.push(...p,...col,...q,...col,...last[0],...last[2], ...last[0],...last[2],...q,...col,...last[1],...last[2]);
      out.push(...a,...inside,...p,...col,...last[0],...last[2], ...b,...inside,...last[1],...last[2],...q,...col);
    }
    last=[p,q,col];
  }
}

export class PackedView extends View {
  constructor(canvas) {
    super(canvas,{manual:true});
    this.sequence = [];
    this.style = 1;
    this.baseScale = 1;
    this.trace = true;
    this.lastSample = NaN;
    this.highlight = false;
    this.ink = [[.2,.65,1],[.2,1,.6]];
    this.gl.enable(this.gl.DEPTH_TEST);
  }
  modelBank(source) {
    if (this.source===source) return;
    this.clear();
    this.source=source;
    this.setModel(0,source.geometry,key=>source.pictures[key]);
    const bones=source.geometry.header.bones.length;
    this.poseTexture = new Float32Array(bones*12*2);
    this.setClip(0,{header:{frames:2, seconds:1, arrays:{matrices:{shape:[2,bones,3,4]}}},matrices:this.poseTexture});
    this.lastSample=NaN;
  }
  bind(source,sequence,style,scale=1) {
    this.modelBank(source);
    this.style=style;
    this.baseScale=scale;
    this.sequence=sequence;
    this.span=sequence.reduce((n,a)=>n+a.ms,0);
    this.marks = [];
    this.lastSample=NaN;
    this.trailCache=new Map();
  }
  sample(ms) {
    const {clip,frame}=clipAt(this.sequence,ms);
    const m=poseAt(clip.bank,clip.slot,frame,clip.next);
    const lines=bladePositions(m,this.source,this.style,this.baseScale);
    return {m,clip,frame,lines};
  }
  at(ms) {
    if (this.lastSample===ms) return this.current;
    const item=this.sample(ms), m=item.m;
    const buf=this.poseTexture, scale=this.baseScale;
    // The Forge body vertices have already been lifted 24 units onto the grid.
    for (let r=0;r<m.length;r+=4) {
      buf[r]=scale*m[r];buf[r+1]=scale*m[r+1];buf[r+2]=scale*m[r+2];
      buf[r+3]=scale*(m[r+3]-24*m[r+2]+(r%12===8?24:0));
    }
    buf.copyWithin(m.length,0,m.length);
    const gl=this.gl, f=this.figures[0];
    gl.activeTexture(gl.TEXTURE1);
    gl.bindTexture(gl.TEXTURE_2D,f.poses);
    gl.texSubImage2D(gl.TEXTURE_2D,0,0,0,3*f.header.bones.length,2,gl.RGBA,gl.FLOAT,buf);
    gl.activeTexture(gl.TEXTURE0);
    this.lastSample=ms;
    this.current=item;
    return item;
  }
  _drawModel(f,camera) {
    super._drawModel(f,camera);
    if (!this.current) return;
    const solids=[],wire=[], {lines}=this.current, gl=this.gl;
    for (const [i,line] of lines.entries()) {
      if (!(this.style===7 && i===1)) {
        rod(solids,line.end,line.base,.83*this.baseScale,[.82,.84,.83],[.11,.13,.16]);
      }
      const ink=this.ink[i%2];
      rod(solids,line.base,line.tip,.48,[1,1,1],ink);
      const core=[.86,.97,1];
      wire.push(...line.base,...core,...line.tip,...core);
      if (this.trace) {
        let last=line.tip;
        const cur=clipAt(this.sequence,this.lastSample);
        const stop=cur.clip.trailStart ?? cur.offset;
        for (let h=1;h<=14;h++) {
          const key=Math.floor(this.lastSample/12)-h;
          if (key*12<stop) break;
          if (!this.trailCache.has(key)) this.trailCache.set(key,this.sample(key*12).lines);
          const t=this.trailCache.get(key)[i].tip;
          const tint=ink.map(c=>.12+(c-.12)*(1-h/16));
          wire.push(...last,...tint,...t,...tint);last=t;
        }
      }
    }
    gl.useProgram(this.line.it);
    gl.uniformMatrix4fv(this.line.at.camera,false,camera);
    gl.bindVertexArray(this.lineArray);gl.bindBuffer(gl.ARRAY_BUFFER,this.lineBuffer);
    gl.bufferData(gl.ARRAY_BUFFER,new Float32Array(solids),gl.DYNAMIC_DRAW);
    gl.drawArrays(gl.TRIANGLES,0,solids.length/6);
    gl.bindVertexArray(null);this._drawLines(wire,camera);
  }
}
