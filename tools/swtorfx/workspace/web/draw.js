// Draws the moments that the server has computed, by the rules of the game's client (codemp/client/cl_swtorfx.cpp). Units are SWTOR's: 1 = 10 m, y up.
// A frame comes as the lists of swfx_tool: sprites, strips, ribbons, meshes, lamps, shines; the last thing in each row is the number of the part.

export const FACTORS = { ZERO: 0, ONE: 1, SRCCOLOR: 0x300, INVSRCCOLOR: 0x301, SRCALPHA: 0x302, INVSRCALPHA: 0x303, DESTALPHA: 0x304, INVDESTALPHA: 0x305, DESTCOLOR: 0x306, INVDESTCOLOR: 0x307,
  GL_ZERO: 0, GL_ONE: 1, GL_SRC_COLOR: 0x300, GL_ONE_MINUS_SRC_COLOR: 0x301, GL_SRC_ALPHA: 0x302, GL_ONE_MINUS_SRC_ALPHA: 0x303, GL_DST_ALPHA: 0x304, GL_ONE_MINUS_DST_ALPHA: 0x305,
  GL_DST_COLOR: 0x306, GL_ONE_MINUS_DST_COLOR: 0x307 };
const MOST = 14000;                         // quads and triangles, as in the game
const RAMP = 33, GRID = 32;
const LIMBS = [["vfx_head", "vfx_neck", .010], ["vfx_neck", "pelvis", .013], ["vfx_neck", "vfx_shoulder_left", .006], ["vfx_neck", "vfx_shoulder_right", .006],
  ...["left", "right"].flatMap(s => [[`vfx_shoulder_${s}`, `vfx_elbow_${s}`, .0055], [`vfx_elbow_${s}`, `vfx_hand_${s}`, .0045], ["pelvis", `vfx_hip_${s}`, .008], [`vfx_hip_${s}`, `vfx_knee_${s}`, .0075], [`vfx_knee_${s}`, `vfx_foot_${s}`, .0055]])];

const add = (a, b, k = 1) => [a[0] + b[0] * k, a[1] + b[1] * k, a[2] + b[2] * k];
const sub = (a, b) => [a[0] - b[0], a[1] - b[1], a[2] - b[2]];
const dot = (a, b) => a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
const cross = (a, b) => [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]];
const unit = a => { const l = Math.hypot(...a); return l > 1e-9 ? [a[0] / l, a[1] / l, a[2] / l] : null; };
const clamp = x => x < 0 ? 0 : x > 1 ? 1 : x;

export class Camera {
  constructor() { this.yaw = 90; this.pitch = 12; this.far = 1.2; this.at = [0, .1, .5]; }
  axes() {
    const y = this.yaw * Math.PI / 180, p = this.pitch * Math.PI / 180;
    const back = [Math.sin(y) * Math.cos(p), Math.sin(p), Math.cos(y) * Math.cos(p)], right = [Math.cos(y), 0, -Math.sin(y)];
    return { back, right, up: cross(back, right), eye: add(this.at, back, this.far) };
  }
  matrix(wide) {
    const { back, right, up, eye } = this.axes(), f = 1 / Math.tan(Math.PI * 25 / 180), near = Math.max(this.far / 200, .002), far = 200, d = near - far;
    const v = [right, up, back].map(a => [...a, -dot(a, eye)]);
    const row = (a, k) => a.map(x => x * k);
    const rows = [row(v[0], f / wide), row(v[1], f), row(v[2], (near + far) / d), row(v[2], -1)];
    rows[2][3] += 2 * near * far / d;
    return new Float32Array([0, 1, 2, 3].flatMap(c => rows.map(r => r[c])));
  }
}

const PLAIN = [`#version 300 es
in vec3 p; in vec2 t; in vec4 c; uniform mat4 m; out vec2 u; out vec4 k; void main() { u = t; k = c; gl_Position = m * vec4(p, 1.0); }`,
`#version 300 es
precision highp float; in vec2 u; in vec4 k; uniform sampler2D s; uniform float cut; out vec4 o; void main() { o = texture(s, u) * k; if (o.a < cut) discard; }`];
const FLOOR = [`#version 300 es
in vec2 q; uniform mat4 m; uniform vec4 box; out vec3 w; void main() { w = vec3(mix(box.x, box.z, q.x), 0.0, mix(box.y, box.w, q.y)); gl_Position = m * vec4(w, 1.0); }`,
`#version 300 es
precision highp float; in vec3 w; uniform vec3 base, lamps[16]; uniform vec4 where[16]; uniform int count; uniform float grid; out vec4 o;
float line(float size) { vec2 a = w.xz / size, d = abs(fract(a - 0.5) - 0.5) / max(fwidth(a), 1e-5); return 1.0 - min(min(d.x, d.y), 1.0); }
void main() { vec3 c = base + vec3(0.05) * line(0.1) * grid + vec3(0.09) * line(1.0) * grid;
  for (int i = 0; i < count; i++) c += base * 4.0 * lamps[i] * max(0.0, 1.0 - distance(w, where[i].xyz) / where[i].w);
  o = vec4(c, 1.0 - smoothstep(2.0, 6.0, length(w.xz))); }`];
// the pictures of a projector on level ground: swfx::Shine::Layer::At for each pixel
const SHINE = [FLOOR[0], `#version 300 es
precision highp float; in vec3 w; uniform vec3 eye; uniform sampler2D s0, s1; uniform int layers, join, two;
uniform vec3 pos[2], ax[2], ay[2], az[2], reach[2]; uniform vec4 color[2], tile[2], fall[2]; uniform int cube[2]; out vec4 o;
vec4 part(int i, sampler2D s) {
  vec3 n = vec3(0.0, 1.0, 0.0), d = w - pos[i], q = vec3(dot(d, ax[i]), dot(d, ay[i]), dot(d, az[i])) / max(reach[i], vec3(1e-6));
  vec3 f = clamp(4.0 - 4.0 * abs(q), 0.0, 1.0), m = vec3(dot(n, ax[i]), dot(n, ay[i]), dot(n, az[i]));
  float k = f.x * f.y * f.z, slope = cube[i] == 1 ? dot(m, q) / max(length(q), 1e-6) : m.z; vec4 g; vec2 t = tile[i].xy, u = tile[i].zw;
  if (two == 1) slope = abs(slope);
  k *= fall[i].x - fall[i].y > 1e-4 ? clamp((slope - fall[i].y) / (fall[i].x - fall[i].y), 0.0, 1.0) : slope > fall[i].y ? 1.0 : 0.0;
  k *= clamp(dot(n, normalize(eye - w)) * (fall[i].z - fall[i].w) + fall[i].w, 0.0, 1.0);
  if (cube[i] == 1) { vec3 h = m * m / max(dot(m, m), 1e-6);
    g = h.x * texture(s, vec2((t.x * q.y + 1.0) * 0.5 + u.x, (t.y * q.z + 1.0) * 0.5 + u.y)) + h.y * texture(s, vec2((t.x * q.x + 1.0) * 0.5 + u.x, (t.y * q.z + 1.0) * 0.5 + u.y))
      + h.z * texture(s, vec2((t.x * q.x + 1.0) * 0.5 + u.x, (t.x * q.y + 1.0) * 0.5 + u.x));
  } else g = texture(s, (t * q.xy + 1.0) * 0.5 + u);
  return vec4(g.rgb * color[i].rgb, g.a * color[i].a * k); }
void main() { vec4 a = part(0, s0); o = vec4(a.rgb * a.a, a.a);
  if (layers == 2) { vec4 b = part(1, s1); vec3 p = b.rgb * b.a;
    if (join == 0) o = vec4(o.rgb + p, min(o.a + b.a, 1.0)); else if (join == 1) o = vec4(a.rgb * b.rgb * a.a * b.a, a.a * b.a); else o = vec4(p + o.rgb * (1.0 - b.a), b.a + a.a * (1.0 - b.a)); } }`];

function readModel(text) {
  const raw = atob(text), d = new DataView(new ArrayBuffer(raw.length));
  for (let i = 0; i < raw.length; i++) d.setUint8(i, raw.charCodeAt(i));
  let at = 4;
  const u32 = () => (at += 4, d.getUint32(at - 4, true));
  const floats = n => { const a = new Float32Array(n); for (let i = 0; i < n; i++, at += 4) a[i] = d.getFloat32(at, true); return a; };
  const surfaces = [];
  for (let n = u32(); n > 0; n--) {
    const flags = u32(), ramp = floats(RAMP), vertices = u32(), triangles = u32(), sets = u32(), layers = u32(), pos = floats(vertices * 3), normal = floats(vertices * 3), uv = [];
    for (let i = 0; i < sets; i++) uv.push(floats(vertices * 2));
    const tris = new Uint16Array(triangles * 3);
    for (let i = 0; i < tris.length; i++, at += 2) tris[i] = d.getUint16(at, true);
    const s = { lit: flags & 1, two: flags & 2, light: flags & 4, ramp, vertices, pos, normal, uv, tris, layers: [] };
    for (let i = 0; i < layers; i++) {
      let name = "";
      for (let k = 0; k < 16; k++) { const c = d.getUint8(at++); if (c) name += String.fromCharCode(c); }
      const l = { name, uv: u32(), move: floats(10), hue: floats(8), masks: [], grid: null };
      for (let k = u32(); k > 0; k--) l.masks.push([u32(), u32()]);
      if (u32() & 1) { l.grid = new Uint8Array(d.buffer, at, GRID * GRID * 4); at += GRID * GRID * 4; }
      s.layers.push(l);
    }
    surfaces.push(s);
  }
  return surfaces;
}

// uv' = turn( uv - pivot ) * tile + pivot + offset + seconds * scroll
function motion([tx, ty, ox, oy, px, py, angle, turn, sx, sy], t) {
  const a = angle + turn * t, c = Math.cos(a), s = Math.sin(a);
  return [c * tx, -s * tx, (s * py - c * px) * tx + px + ox + sx * t % 1, s * ty, c * ty, -(s * px + c * py) * ty + py + oy + sy * t % 1];
}

function small(grid, u, v, k) {             // bilinear and repeated
  const x = (u - Math.floor(u)) * GRID - .5, y = (v - Math.floor(v)) * GRID - .5, x0 = Math.floor(x), y0 = Math.floor(y), a = x - x0, b = y - y0, W = i => (i + GRID) % GRID;
  const g = (i, j) => grid[(W(j) * GRID + W(i)) * 4 + k] / 255;
  return (g(x0, y0) * (1 - a) + g(x0 + 1, y0) * a) * (1 - b) + (g(x0, y0 + 1) * (1 - a) + g(x0 + 1, y0 + 1) * a) * b;
}

export class Drawing {
  // changed: called when a picture or model has arrived
  constructor(canvas, changed) {
    const gl = this.gl = canvas.getContext("webgl2", { alpha: false, antialias: true, preserveDrawingBuffer: true });
    if (!gl) throw new Error("This browser gives the page no WebGL 2, so nothing can be drawn. Everything else works.");
    Object.assign(this, { canvas, changed, camera: new Camera(), pictures: new Map(), models: new Map(), failed: new Set(), counts: {}, back: [.07, .08, .1], floor: true, bones: false, people: true });
    const make = ([v, f]) => {
      const p = gl.createProgram();
      for (const [kind, text] of [[gl.VERTEX_SHADER, v], [gl.FRAGMENT_SHADER, f]]) {
        const s = gl.createShader(kind);
        gl.shaderSource(s, text); gl.compileShader(s);
        if (!gl.getShaderParameter(s, gl.COMPILE_STATUS) && !gl.isContextLost()) throw new Error(gl.getShaderInfoLog(s));
        gl.attachShader(p, s);
      }
      ["p", "t", "c"].forEach((n, i) => gl.bindAttribLocation(p, i, n));
      gl.bindAttribLocation(p, 3, "q");
      gl.linkProgram(p);
      if (!gl.getProgramParameter(p, gl.LINK_STATUS) && !gl.isContextLost()) throw new Error(gl.getProgramInfoLog(p));
      const u = {};
      for (let i = gl.getProgramParameter(p, gl.ACTIVE_UNIFORMS); i-- > 0;) { const n = gl.getActiveUniform(p, i).name; u[n.replace("[0]", "")] = gl.getUniformLocation(p, n); }
      return { p, u };
    };
    this.plain = make(PLAIN); this.ground = make(FLOOR); this.shine = make(SHINE);
    this.points = gl.createVertexArray(); this.buffer = gl.createBuffer();
    gl.bindVertexArray(this.points); gl.bindBuffer(gl.ARRAY_BUFFER, this.buffer);
    [[3, 0], [2, 12], [4, 20]].forEach(([n, at], i) => { gl.enableVertexAttribArray(i); gl.vertexAttribPointer(i, n, gl.FLOAT, false, 36, at); });
    this.square = gl.createVertexArray();
    gl.bindVertexArray(this.square); gl.bindBuffer(gl.ARRAY_BUFFER, gl.createBuffer());
    gl.bufferData(gl.ARRAY_BUFFER, new Float32Array([0, 0, 1, 0, 0, 1, 1, 1]), gl.STATIC_DRAW);
    gl.enableVertexAttribArray(3); gl.vertexAttribPointer(3, 2, gl.FLOAT, false, 0, 0);
    this.white = this.texture(new Uint8Array([255, 255, 255, 255]));
    this.none = this.texture(new Uint8Array([0, 0, 0, 0]));
    this.data = new Float32Array(9 * 6 * 1024);
  }

  texture(pixels) {
    const gl = this.gl, t = gl.createTexture();
    gl.bindTexture(gl.TEXTURE_2D, t);
    gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, 1, 1, 0, gl.RGBA, gl.UNSIGNED_BYTE, pixels);
    return t;
  }

  waiting() { return [...this.pictures.values(), ...this.models.values()].filter(x => x.wait).length; }

  picture(name) {
    const known = this.pictures.get(name);
    if (known) return known.t;
    const entry = { t: this.none, wait: true };
    this.pictures.set(name, entry);
    this.load("/api/picture/" + name).then(r => r.blob()).then(b => createImageBitmap(b, { premultiplyAlpha: "none", colorSpaceConversion: "none" })).then(im => {
      const gl = this.gl;
      if (!gl) return;
      entry.t = gl.createTexture();
      gl.bindTexture(gl.TEXTURE_2D, entry.t);
      gl.pixelStorei(gl.UNPACK_PREMULTIPLY_ALPHA_WEBGL, false);
      gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, gl.RGBA, gl.UNSIGNED_BYTE, im);
      gl.generateMipmap(gl.TEXTURE_2D);
      gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.LINEAR_MIPMAP_LINEAR);
      im.close();
    }).catch(e => this.failed.add(e.message)).finally(() => { entry.wait = false; this.changed(); });
    return entry.t;
  }

  async load(path) {
    const r = await fetch(path);
    if (!r.ok) throw new Error((await r.json().catch(() => ({}))).error || `${path}: ${r.status}`);
    return r;
  }

  model(key) {
    const known = this.models.get(key);
    if (known) return known;
    const entry = { surfaces: [], looks: {}, wait: true };
    this.models.set(key, entry);
    this.load("/api/model/" + key).then(r => r.json()).then(o => { entry.looks = o.looks; if (o.data) entry.surfaces = readModel(o.data); else this.failed.add(`${o.path}: ${o.notes.join("; ") || "nothing to draw"}`); })
      .catch(e => this.failed.add(e.message)).finally(() => { entry.wait = false; this.changed(); });
    return entry;
  }

  end() { this.gl?.getExtension("WEBGL_lose_context")?.loseContext(); this.gl = null; }

  // ---- triangles of one material after another ----
  flush() {
    const gl = this.gl, n = this.n / 9;
    if (!n) return;
    gl.bindVertexArray(this.points);
    gl.bindBuffer(gl.ARRAY_BUFFER, this.buffer);
    gl.bufferData(gl.ARRAY_BUFFER, this.data.subarray(0, this.n), gl.STREAM_DRAW);
    gl.drawArrays(gl.TRIANGLES, 0, n);
    this.n = 0;
  }
  use(texture, src, dst, depth = false, cut = 0) {
    const key = [src, dst, depth, cut].join();
    if (texture === this.bound && key === this.how) return;
    this.flush();
    const gl = this.gl;
    gl.bindTexture(gl.TEXTURE_2D, texture);
    gl.blendFunc(FACTORS[src] ?? 1, FACTORS[dst] ?? 1);
    gl.depthMask(depth);
    gl.uniform1f(this.plain.u.cut, cut);
    this.bound = texture; this.how = key;
  }
  vertex(p, u, v, r, g, b, a) {
    if (this.n + 9 > this.data.length) { const d = new Float32Array(this.data.length * 2); d.set(this.data); this.data = d; }
    const d = this.data; let n = this.n;
    d[n++] = p[0]; d[n++] = p[1]; d[n++] = p[2]; d[n++] = u; d[n++] = v; d[n++] = clamp(r); d[n++] = clamp(g); d[n++] = clamp(b); d[n++] = clamp(a);
    this.n = n;
  }
  quad(q) { for (const i of [0, 1, 2, 0, 2, 3]) { const [p, u, v, c] = q[i]; this.vertex(p, u, v, c[0], c[1], c[2], c[3]); } }

  limb(a, b, r, color, light) {
    const along = unit(sub(b, a)) || [0, 1, 0], x = unit(cross(along, Math.abs(along[1]) > .9 ? [1, 0, 0] : [0, 1, 0])), y = cross(along, x), N = 8, sun = [.4, .8, .45];
    const ring = Array.from({ length: N + 1 }, (_, i) => { const w = i * 2 * Math.PI / N, n = add([x[0] * Math.cos(w), x[1] * Math.cos(w), x[2] * Math.cos(w)], y, Math.sin(w)); return n; });
    const shade = (p, n) => {
      const k = .45 + .55 * Math.max(0, dot(n, sun)), c = color.map(v => v * k);
      for (const [lx, ly, lz, range, lr, lg, lb] of light) { const f = Math.max(0, 1 - Math.hypot(lx - p[0], ly - p[1], lz - p[2]) / range) * .5; c[0] += lr * f; c[1] += lg * f; c[2] += lb * f; }
      return [...c, 1];
    };
    for (let i = 0; i < N; i++) {
      const [m, n] = [ring[i], ring[i + 1]], q = [add(a, m, r), add(b, m, r), add(b, n, r), add(a, n, r)];
      this.quad(q.map((p, k) => [p, 0, 0, shade(p, k === 0 || k === 1 ? m : n)]));
      this.vertex(add(a, along, -r * .7), 0, 0, ...shade(a, m)); this.vertex(q[0], 0, 0, ...shade(a, m)); this.vertex(q[3], 0, 0, ...shade(a, n));
      this.vertex(add(b, along, r * .7), 0, 0, ...shade(b, m)); this.vertex(q[1], 0, 0, ...shade(b, m)); this.vertex(q[2], 0, 0, ...shade(b, n));
    }
  }

  // layers: [{head, frame, t, shown(node)}]; stage: {distance, height, figure, target, asked}
  draw(layers, stage) {
    const gl = this.gl;
    if (!gl || gl.isContextLost()) return;
    const { canvas } = this, k = Math.min(devicePixelRatio || 1, 2), w = Math.max(1, Math.round(canvas.clientWidth * k)), h = Math.max(1, Math.round(canvas.clientHeight * k));
    if (canvas.width !== w || canvas.height !== h) { canvas.width = w; canvas.height = h; }
    const view = this.camera.axes(), into = view.back.map(x => -x), m = this.camera.matrix(w / h);
    const count = this.counts = { sprites: 0, arcs: 0, ribbons: 0, models: 0, lights: 0, projectors: 0, quads: 0 };
    const on = layers.flatMap(l => l.frame ? [l] : []);
    const lamps = on.flatMap(l => l.frame.lamps.filter(x => l.shown(x[7])));
    count.lights = lamps.length;
    gl.viewport(0, 0, w, h);
    gl.depthMask(true); gl.disable(gl.CULL_FACE); gl.enable(gl.DEPTH_TEST); gl.enable(gl.BLEND);
    gl.clearColor(...this.back, 1);
    gl.clear(gl.COLOR_BUFFER_BIT | gl.DEPTH_BUFFER_BIT);

    if (this.floor) {
      gl.useProgram(this.ground.p);
      const u = this.ground.u, some = lamps.slice(0, 16);
      gl.uniformMatrix4fv(u.m, false, m); gl.uniform4f(u.box, -6, -6, 6, 6);
      gl.uniform3fv(u.base, this.back.map(x => x * .8 + .035)); gl.uniform1f(u.grid, 1); gl.uniform1i(u.count, some.length);
      if (some.length) { gl.uniform4fv(u.where, some.flatMap(l => l.slice(0, 4))); gl.uniform3fv(u.lamps, some.flatMap(l => l.slice(4, 7))); }
      gl.blendFunc(FACTORS.SRCALPHA, FACTORS.INVSRCALPHA);
      gl.bindVertexArray(this.square);
      gl.drawArrays(gl.TRIANGLE_STRIP, 0, 4);
    }
    this.n = 0; this.bound = this.how = null;
    const begin = () => { gl.useProgram(this.plain.p); gl.uniformMatrix4fv(this.plain.u.m, false, m); this.bound = this.how = null; };
    begin();
    const place = (p, target) => target ? [-p[0], p[1] + stage.height, stage.distance - p[2]] : p;
    const sides = stage.target ? [false, true] : [false];
    if (this.people && stage.figure.pelvis) {
      this.use(this.white, "ONE", "ZERO", true);
      for (const t of sides) for (const [a, b, r] of LIMBS) this.limb(place(stage.figure[a], t), place(stage.figure[b], t), r, t ? [.42, .34, .32] : [.32, .37, .44], lamps);
      this.flush();
    }
    if (this.floor) this.shines(on, m, view.eye, count);
    begin();

    const quads = [];
    for (const l of on) this.collect(l, quads, view, into, count);
    quads.sort((a, b) => a.order - b.order || b.far - a.far);
    count.quads = quads.length;
    for (const l of on) for (const x of l.frame.meshes) if (l.shown(x[9]) && x[1] <= 0) this.mesh(x, l.t, view, count);
    for (const q of quads.slice(0, MOST)) { this.use(this.picture(q.m[0]), q.m[1], q.m[2]); this.quad(q.q); }
    for (const l of on) for (const x of l.frame.meshes) if (l.shown(x[9]) && x[1] > 0) this.mesh(x, l.t, view, count);
    if (this.bones) {
      this.flush();
      gl.disable(gl.DEPTH_TEST);
      this.use(this.white, "ONE", "ZERO");
      for (const t of sides) for (const [name, p] of Object.entries(stage.figure)) {
        const asked = stage.asked.has((t ? "target " : "caster ") + name), c = asked ? [1, .85, .2] : [.3, .8, .9], r = (asked ? .006 : .0025) * Math.max(this.camera.far, .3), at = place(p, t);
        this.quad([[-1, -1], [-1, 1], [1, 1], [1, -1]].map(([x, y]) => [add(add(at, view.right, x * r), view.up, y * r), 0, 0, [...c, 1]]));
      }
    }
    this.flush();
    gl.depthMask(true);
  }

  collect({ head, frame, shown }, quads, view, into, count) {
    const eye = view.eye, far = p => dot(sub(p, eye), into);
    for (const [m, facing, order, across, down, pos, right0, up0, axis, w, h, roll, pu, pv, col, c0, c1, blend, node] of frame.sprites) {
      const how = head.materials[m];
      if (!how || !shown(node)) continue;
      count.sprites++;
      let right = right0, up = up0;
      if (facing === 0) { right = view.right; up = view.up; } else if (facing > 2) { up = axis; right = unit(cross(sub(pos, eye), axis)); if (!right) continue; }
      const c = Math.cos(roll), s = Math.sin(roll), x = add(right.map(v => v * c), up, s), y = add(up.map(v => v * c), right, -s), l = -w * (.5 + pu), b = -h * (.5 + pv);
      const byAlpha = how[1] === "SRCALPHA", byColor = how[1] === "ONE" && how[2] !== "ZERO", fades = blend > 0 && c0 !== c1 && (byAlpha || byColor);
      for (let pass = 0; pass < (fades ? 2 : 1); pass++) {
        const cell = pass ? c1 : c0, cx = cell % across, cy = Math.floor(cell / across), k = !fades ? 1 : pass ? blend : 1 - blend, rgb = byColor ? k : 1, color = [col[0] * rgb, col[1] * rgb, col[2] * rgb, col[3] * k];
        const corner = (dx, dy, u, v) => [add(add(pos, x, dx), y, dy), u / across, v / down, color];
        quads.push({ m: how, order, far: far(pos), q: [corner(l, b, cx, cy + 1), corner(l, b + h, cx, cy), corner(l + w, b + h, cx + 1, cy), corner(l + w, b, cx + 1, cy + 1)] });
      }
    }
    for (const [m, cell, cells, points, node] of frame.strips) {
      const how = head.materials[m];
      if (!how || !shown(node) || points.length < 2) continue;
      count.arcs++;
      const edge = points.map((p, i) => {
        const next = points[i + 1] || points[i - 1], along = sub(next, p).map(v => points[i + 1] ? v : -v), side = unit(cross(along, sub(p, eye))) || [0, 0, 0], c = p.slice(5, 9);
        return [[add(p, side, -p[3] / 2), cell / cells, p[4], c], [add(p, side, p[3] / 2), (cell + 1) / cells, p[4], c]];
      });
      for (let i = 1; i < edge.length; i++) quads.push({ m: how, order: 0, far: far(points[i]), q: [edge[i - 1][0], edge[i][0], edge[i][1], edge[i - 1][1]] });
    }
    for (const [m, order, points, node] of frame.ribbons) {
      const how = head.materials[m];
      if (!how || !shown(node)) continue;
      count.ribbons++;
      for (let i = 1; i < points.length; i++) {
        const a = points[i - 1], b = points[i];
        quads.push({ m: how, order, far: far(b), q: [[a.slice(0, 3), a[6], 0, a.slice(7, 11)], [b.slice(0, 3), b[6], 0, b.slice(7, 11)], [b.slice(3, 6), b[6], 1, b.slice(11)], [a.slice(3, 6), a[6], 1, a.slice(11)]] });
      }
    }
  }

  mesh([key, , pos, ax, ay, az, scale, color, adds], t, view, count) {
    const shape = this.model(key), sun = [.4, .8, .45];
    if (color[3] <= 0 || !shape.surfaces.length) return;
    count.models++;
    for (const s of shape.surfaces) {
      const at = [], facing = [], slope = [], shade = [];
      for (let v = 0; v < s.vertices; v++) {
        const p = add(add(add(pos, ax, s.pos[v * 3] * scale[0]), ay, s.pos[v * 3 + 1] * scale[1]), az, s.pos[v * 3 + 2] * scale[2]);
        const n = unit(add(add(ax.map(x => x * s.normal[v * 3]), ay, s.normal[v * 3 + 1]), az, s.normal[v * 3 + 2])), e = unit(sub(view.eye, p)), f = n && e ? dot(n, e) : 1;
        const x = Math.min(Math.abs(f), 1) * (RAMP - 1), i = Math.min(Math.floor(x), RAMP - 2);
        at.push(p); facing.push(f); slope.push(s.ramp[i] + (s.ramp[i + 1] - s.ramp[i]) * (x - i));
        shade.push(s.lit && !adds ? Math.min(1, .5 + .5 * Math.max(0, n ? dot(n, sun) : 0)) : 1);
      }
      for (const l of s.layers) {
        const look = shape.looks[adds && shape.looks[l.name + "_a"] ? l.name + "_a" : l.name];
        if (!look) continue;
        const [image, src, dst, depth, cut] = look, own = motion(l.move, t), others = l.masks.map(([i, how]) => [s.layers[i], how, motion(s.layers[i].move, t)]);
        this.use(this.picture(image), src, dst, depth && !adds, cut ? .5 : 0);
        const out = at.map((p, v) => {
          const c = [0, 1, 2, 3].map(a => (l.hue[a] + (l.hue[4 + a] - l.hue[a]) * slope[v]) * color[a] * (a < 3 ? shade[v] : 1)), uv = (set, q) => { const x = s.uv[set][v * 2], y = s.uv[set][v * 2 + 1]; return [x * q[0] + y * q[1] + q[2], x * q[3] + y * q[4] + q[5]]; };
          for (const [o, how, q] of others) {
            const [x, y] = uv(o.uv, q), g = o.grid ? [0, 1, 2, 3].map(a => small(o.grid, x, y, a)) : [1, 1, 1, 1];
            for (let a = 0; a < 3; a++) c[a] *= (how & 1 ? 1 - g[3] : 1) * (how & 2 ? g[3] : 1) * (how & 4 ? g[a] : 1);
            if (how & 8) c[3] *= g[3];
          }
          const dim = s.light ? c[3] : 1;
          return [p, ...uv(l.uv, own), c[0] * dim, c[1] * dim, c[2] * dim, c[3]];
        });
        for (let i = 0; i < s.tris.length; i += 3) {
          const [a, b, c] = [s.tris[i], s.tris[i + 1], s.tris[i + 2]];
          if (!s.two && facing[a] < 0 && facing[b] < 0 && facing[c] < 0) continue;
          for (const v of [a, b, c]) this.vertex(...out[v]);
        }
      }
    }
  }

  shines(on, m, eye, count) {
    const gl = this.gl, { p, u } = this.shine;
    let first = true;
    for (const { head, frame, shown } of on) for (const s of frame.shines) {
      if (!shown(s.node)) continue;
      count.projectors++;
      if (!(s.onto & 1) || !s.layers.length) continue;
      if (first) {
        first = false;
        gl.useProgram(p); gl.uniformMatrix4fv(u.m, false, m); gl.uniform3fv(u.eye, eye); gl.uniform1i(u.s0, 0); gl.uniform1i(u.s1, 1);
        gl.depthMask(false); gl.disable(gl.DEPTH_TEST); gl.bindVertexArray(this.square);
      }
      const L = s.layers.map((l, i) => ({ ...l, full: s.full[i] })), pad = a => a.length === 1 ? [a[0], a[0]] : a, all = f => pad(L.map(f)).flat();
      const y = cross(s.z, s.x), wide = a => Math.abs(s.x[a]) * s.reach[0] + Math.abs(y[a]) * s.reach[1] + Math.abs(s.z[a]) * s.reach[2];
      gl.uniform4f(u.box, s.pos[0] - wide(0), s.pos[2] - wide(2), s.pos[0] + wide(0), s.pos[2] + wide(2));
      gl.uniform1i(u.layers, L.length); gl.uniform1i(u.join, "amb".indexOf(s.join)); gl.uniform1i(u.two, s.two ? 1 : 0);
      gl.uniform3fv(u.pos, all(l => l.full[1])); gl.uniform3fv(u.ax, all(l => l.x)); gl.uniform3fv(u.ay, all(l => l.full[2])); gl.uniform3fv(u.az, all(l => l.full[3]));
      gl.uniform3fv(u.reach, all(l => l.half)); gl.uniform4fv(u.color, all(l => l.color)); gl.uniform4fv(u.tile, all(l => [...l.full[4], ...l.full[5]])); gl.uniform4fv(u.fall, all(l => l.full.slice(6, 10)));
      gl.uniform1iv(u.cube, all(l => [l.shape === "c" ? 1 : 0]));
      L.forEach((l, i) => { const t = this.picture(head.materials[l.full[0]]?.[0] || l.image); gl.activeTexture(gl.TEXTURE0 + i); gl.bindTexture(gl.TEXTURE_2D, t); });
      gl.activeTexture(gl.TEXTURE0);
      gl.blendFunc(1, s.additive ? 1 : FACTORS.INVSRCALPHA);
      gl.drawArrays(gl.TRIANGLE_STRIP, 0, 4);
    }
    gl.enable(gl.DEPTH_TEST);
  }
}
