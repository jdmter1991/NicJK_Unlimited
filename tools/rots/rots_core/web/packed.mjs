// Sample a local JA clip in skeleton order. Each bone is seven original
// 16-bit words. Local rotations are interpolated before parent transforms.
export function unpackPlanes(bytes, frames, bones) {
  const width = bones * 14;
  if (!Number.isSafeInteger(frames) || frames < 1 || !Number.isSafeInteger(bones) ||
      bones < 1 || bytes.length !== frames * width) throw Error('Invalid pose array size');
  const words = new Uint16Array(frames * bones * 7);
  for (let i = 0; i < width / 2; i++) {
    const low = 2 * frames * i;
    for (let f = 0; f < frames; f++) {
      words[f * bones * 7 + i] = bytes[low + f] | (bytes[low + f + frames] << 8);
    }
  }
  return words;
}

function rotate(q) {
  const [w,x,y,z] = q;
  return [1-2*(y*y+z*z), 2*(x*y-w*z), 2*(x*z+w*y), 0,
          2*(x*y+w*z), 1-2*(x*x+z*z), 2*(y*z-w*x), 0,
          2*(x*z-w*y), 2*(y*z+w*x), 1-2*(x*x+y*y), 0];
}

function decode(words, at) {
  const v = rotate([words[at]/16383-2, words[at+1]/16383-2, words[at+2]/16383-2, words[at+3]/16383-2]);
  for (let i = 0; i < 3; i++) v[4*i+3] = words[at+4+i]/64 - 512;
  return v;
}

function normalized(values) {
  const n = Math.hypot(...values);
  if (!(n > 1e-12)) throw Error('Invalid local orientation');
  return values.map(x => x/n);
}

function quaternion(m) {
  // Choose the largest component to handle turns close to 180 degrees.
  const trace = m[0]+m[5]+m[10], s = [1+trace, 1+2*m[0]-trace, 1+2*m[5]-trace, 1+2*m[10]-trace];
  const a = m[9]-m[6], b = m[2]-m[8], c = m[4]-m[1], d = m[4]+m[1], e = m[2]+m[8], f = m[9]+m[6];
  const q = [[s[0],a,b,c], [a,s[1],d,e], [b,d,s[2],f], [c,e,f,s[3]]][s.indexOf(Math.max(...s))];
  return normalized(q[0] < 0 ? q.map(x => -x) : q);
}

function row(m, r, p) {
  return m[r]*p[0] + m[r+1]*p[1] + m[r+2]*p[2] + m[r+3];
}

function jointBlend(a, b, t, pivot) {
  const u = quaternion(a), v = quaternion(b);
  const dot = u[0]*v[0]+u[1]*v[1]+u[2]*v[2]+u[3]*v[3];
  let wa = 1-t, wb = t;
  if (Math.abs(dot) < .999) {
    const arc = Math.acos(Math.abs(dot)), scale = 1/Math.sin(arc);
    wa = scale * Math.sin((1-t)*arc);
    wb = scale * Math.sin(t*arc);
  }
  if (dot < 0) wb = -wb;
  const m = rotate(normalized(u.map((x,i) => x*wa+v[i]*wb)));
  for (let r = 0; r < 12; r += 4) {
    m[r+3] = (1-t)*row(a,r,pivot) + t*row(b,r,pivot) - row(m,r,pivot);
  }
  return m;
}

// JA sometimes stores the parent after its children. Sort the work, while
// writing the result in the original order expected by the mesh weights.
const skeletonOrder = new WeakMap();
function orderFor(links) {
  const prior = skeletonOrder.get(links);
  if (prior) return prior;
  const order = [], pending = new Set(links.keys());
  while (pending.size) {
    const n = pending.size;
    for (const i of pending) {
      const p = links[i];
      if (!Number.isInteger(p) || p < -1 || p >= links.length) throw Error('Invalid parent index');
      if (p === -1 || !pending.has(p)) { order.push(i); pending.delete(i); }
    }
    if (pending.size === n) throw Error('Cycle in skeleton');
  }
  skeletonOrder.set(links, order);
  return order;
}

function spanOf(bank, slot) {
  const {keys,words,links,joints} = bank;
  if (!Object.hasOwn(keys, slot)) throw Error('Unknown animation slot ' + slot);
  const [first, count, , reversed] = keys[slot], bones = links.length;
  if (!Number.isSafeInteger(count) || count < 1 || !Number.isSafeInteger(first) ||
      first < 0 || first + count > bank.frames || words.length !== bank.frames*bones*7 ||
      joints.length !== bones) throw Error('Invalid animation span');
  return {first, count, reversed, start: reversed ? first+count-1 : first, end: reversed ? first : first+count-1};
}

export function sameEndpoint(a, left, b, right) {
  const width = a.links.length * 7;
  if (b.links.length !== a.links.length) return false;
  const u = spanOf(a,left).end * width, v = spanOf(b,right).start * width;
  for (let i=0; i<width; ++i) if (a.words[u+i] !== b.words[v+i]) return false;
  return true;
}

// The input is a single homogeneous range. JA and the appended range can
// share one skeleton but use different interpolation rules. A supplied
// next slot means the boundary contains two consecutive source samples.
export function poseAt(bank, slot, frame, next = null) {
  const {words,links,joints,joint} = bank, bones = links.length;
  const {first,count,reversed,end} = spanOf(bank,slot);
  if (!Number.isFinite(frame)) throw Error('Invalid animation frame');
  let a, b, t;
  if (next != null && frame > count-1) {
    a=end; b=spanOf(bank,next).start;
    t=Math.min(1,frame-(count-1));
    if (t===1) { a=b; t=0; }
  } else {
    const position = Math.min(count-1, Math.max(frame,0));
    const f = reversed ? count-1-position : position, k = Math.floor(f);
    a=first+k; b=a+1; t=f-k;
  }
  const out = new Float64Array(bones*12);
  for (const i of orderFor(links)) {
    const p = links[i], off = (a*bones+i)*7;
    let m = decode(words,off);
    if (t) {
      const n = decode(words,(b*bones+i)*7);
      if (joint) m = jointBlend(m,n,t,joints[i]);
      else for (let j = 0; j < 12; j++) m[j] += (n[j]-m[j])*t;
    }
    if (p === -1) out.set(m,12*i);
    else for (let r = 0; r < 12; r += 4) {
      const x = p*12+r;
      for (let j = 0; j < 4; j++) out[i*12+r+j] =
        out[x]*m[j]+out[x+1]*m[j+4]+out[x+2]*m[j+8]+(j === 3 ? out[x+3] : 0);
    }
  }
  return out;
}

// Match only complete keys in playback order. Unrelated boundaries keep
// their full duration. Callers opt into interpolation across a verified
// source split. A split has no duplicate key to remove.
export function joinTracks(clips, consecutive = () => false) {
  let offset=0, trailStart=0;
  return clips.map((part,i) => {
    const cur={...part, ms:part.count * part.interval, trailStart, next:null};
    const after=clips[i+1];
    if (after && cur.count > 1 && sameEndpoint(cur.bank,cur.slot,after.bank,after.slot)) {
      cur.ms-=cur.interval;
    } else if (after && cur.bank===after.bank && consecutive(cur,after)) {
      cur.next=after.slot;
    } else {
      trailStart=offset+cur.ms;
    }
    offset+=cur.ms;
    return cur;
  });
}

// Posed tag triangle. Orthogonalize after the vertex transform, just as
// the game does for a weapon bolt on a JA hand.
export function surfaceAt(pose, hand) {
  const [bone, points] = hand, m = pose.subarray(bone*12, bone*12+12);
  const [a,b,c] = points.map(p => [row(m,0,p), row(m,4,p), row(m,8,p)]);
  const x = normalized(a.map((v,i) => v-c[i]));
  const long = b.map((v,i) => v-a[i]), dot = long.reduce((s,v,i) => s+v*x[i],0);
  const y = normalized(long.map((v,i) => v-dot*x[i]));
  const z = normalized([x[1]*y[2]-x[2]*y[1],x[2]*y[0]-x[0]*y[2],x[0]*y[1]-x[1]*y[0]]);
  return [x[0],y[0],z[0],c[0], x[1],y[1],z[1],c[1], x[2],y[2],z[2],c[2]];
}
