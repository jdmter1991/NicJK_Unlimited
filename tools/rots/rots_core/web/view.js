// A small 3D view for models with bones. It draws what scene.py sends: a model once, then a matrix for every bone in every
// frame of a clip. Plain WebGL 2, nothing else is loaded.
'use strict';

export async function parts(answer) {              // -> {header, arrays by name}
  const data = await answer.arrayBuffer();
  const length = new DataView(data).getUint32(0, true);
  const header = JSON.parse(new TextDecoder().decode(new Uint8Array(data, 4, length)));
  const kinds = {float32: Float32Array, uint16: Uint16Array, uint32: Uint32Array};
  const out = {header};
  for (const [name, a] of Object.entries(header.arrays)) {
    const count = a.shape.reduce((x, y) => x * y, 1);
    out[name] = new kinds[a.type](data, 4 + length + a.at, count);
  }
  return out;
}

const MODEL_VS = `#version 300 es
precision highp float; precision highp sampler2D;
layout(location=0) in vec3 place; layout(location=1) in vec3 normal; layout(location=2) in vec2 uv;
layout(location=3) in uvec4 bones; layout(location=4) in vec4 weights;
uniform sampler2D poses; uniform float frame, part, posed; uniform mat4 camera;
out vec3 n; out vec2 t; out float height;
mat4x3 bone(uint b, float f) {
  int x = int(b) * 3, y = int(f);
  vec4 r0 = texelFetch(poses, ivec2(x, y), 0), r1 = texelFetch(poses, ivec2(x + 1, y), 0), r2 = texelFetch(poses, ivec2(x + 2, y), 0);
  return mat4x3(r0.x, r1.x, r2.x, r0.y, r1.y, r2.y, r0.z, r1.z, r2.z, r0.w, r1.w, r2.w);
}
void main() {
  vec3 p = place; n = normal;
  if (posed > 0.5) {
    mat4x3 m = mat4x3(0.0);
    for (int i = 0; i < 4; i++) m += weights[i] * (bone(bones[i], frame) * (1.0 - part) + bone(bones[i], frame + 1.0) * part);
    p = m * vec4(place, 1.0); n = m * vec4(normal, 0.0);
  }
  height = p.z; t = uv; gl_Position = camera * vec4(p, 1.0);
}`;
const MODEL_FS = `#version 300 es
precision highp float;
in vec3 n; in vec2 t; in float height; uniform float markFloor; uniform sampler2D picture; uniform float plain, cut; uniform vec3 sun; out vec4 colour;
void main() {
  vec4 c = plain > 0.5 ? vec4(0.72, 0.73, 0.76, 1.0) : texture(picture, t);
  if (cut > 0.5 && c.a < 0.5) discard;
  float light = 0.42 + 0.68 * max(dot(normalize(gl_FrontFacing ? -n : n), sun), 0.0);
  colour = vec4(c.rgb * light, 1.0);
  if (markFloor > 0.5 && height < 0.0) colour.rgb = mix(colour.rgb, vec3(1., .28, .32), .76);
}`;
const LINE_VS = `#version 300 es
layout(location=0) in vec3 place; layout(location=1) in vec3 tint; uniform mat4 camera; out vec3 c;
void main() { c = tint; gl_Position = camera * vec4(place, 1.0); }`;
const LINE_FS = `#version 300 es
precision highp float; in vec3 c; out vec4 colour; void main() { colour = vec4(c, 1.0); }`;

function program(gl, vertex, fragment) {
  const out = gl.createProgram();
  for (const [kind, text] of [[gl.VERTEX_SHADER, vertex], [gl.FRAGMENT_SHADER, fragment]]) {
    const shader = gl.createShader(kind);
    gl.shaderSource(shader, text); gl.compileShader(shader);
    if (!gl.getShaderParameter(shader, gl.COMPILE_STATUS)) throw new Error(gl.getShaderInfoLog(shader));
    gl.attachShader(out, shader);
  }
  gl.linkProgram(out);
  if (!gl.getProgramParameter(out, gl.LINK_STATUS)) throw new Error(gl.getProgramInfoLog(out));
  const places = {};
  for (let i = gl.getProgramParameter(out, gl.ACTIVE_UNIFORMS) - 1; i >= 0; i--) {
    const name = gl.getActiveUniform(out, i).name;
    places[name] = gl.getUniformLocation(out, name);
  }
  return {it: out, at: places};
}

function product(a, b) {                             // columns first, a * b
  const out = new Float32Array(16);
  for (let c = 0; c < 4; c++) for (let r = 0; r < 4; r++) {
    for (let k = 0; k < 4; k++) out[c * 4 + r] += a[k * 4 + r] * b[c * 4 + k];
  }
  return out;
}

function moved(m, at, back) {                        // rows [3, 4] at a place in an array -> columns first; back: the other way round
  const v = i => m[at + i], t = [v(3), v(7), v(11)];
  if (!back) return new Float32Array([v(0), v(4), v(8), 0, v(1), v(5), v(9), 0, v(2), v(6), v(10), 0, ...t, 1]);
  const far = i => -(v(i) * t[0] + v(4 + i) * t[1] + v(8 + i) * t[2]);
  return new Float32Array([v(0), v(1), v(2), 0, v(4), v(5), v(6), 0, v(8), v(9), v(10), 0, far(0), far(1), far(2), 1]);
}

export class View {
  // one canvas with one or two figures side by side
  constructor(canvas, {manual = false, markFloor = false} = {}) {
    this.canvas = canvas; this.markFloor = markFloor;
    const gl = this.gl = canvas.getContext('webgl2', {antialias: true});
    if (!gl) throw new Error('This browser has no WebGL 2, so nothing can be shown here.');
    this.model = program(gl, MODEL_VS, MODEL_FS);
    this.line = program(gl, LINE_VS, LINE_FS);
    this.lineArray = gl.createVertexArray(); this.lineBuffer = gl.createBuffer();
    gl.bindVertexArray(this.lineArray); gl.bindBuffer(gl.ARRAY_BUFFER, this.lineBuffer);
    for (const i of [0, 1]) { gl.enableVertexAttribArray(i); gl.vertexAttribPointer(i, 3, gl.FLOAT, false, 24, i * 12); }
    this.figures = []; this.turn = 0.5; this.lift = 0.12; this.far = 130; this.centre = [0, 0, 32];
    this.options = {skin: true, bones: false, way: false, travel: false, pictures: true};
    this.pick = [];                                    // names of bones that are marked with a cross
    this.time = 0; this.speed = 1; this.playing = true; this.loop = true; this.last = 0; this.onTime = null;
    this._mouse();
    const step = now => { this._tick(now); this.request = requestAnimationFrame(step); };
    this.request = manual ? null : requestAnimationFrame(step);
  }

  _mouse() {
    const c = this.canvas;
    c.addEventListener('pointerdown', e => { c.setPointerCapture(e.pointerId); this.drag = [e.clientX, e.clientY, e.button || e.shiftKey ? 'move' : 'turn']; });
    c.addEventListener('pointerup', () => { this.drag = null; });
    c.addEventListener('pointermove', e => {
      if (!this.drag) return;
      const [x, y, what] = this.drag, dx = e.clientX - x, dy = e.clientY - y;
      this.drag = [e.clientX, e.clientY, what];
      if (what === 'turn') {
        this.turn -= dx * 0.01; this.lift = Math.max(-1.4, Math.min(1.5, this.lift + dy * 0.01));
      } else {
        const s = this.far / c.clientHeight;
        this.centre[0] += Math.cos(this.turn) * dx * s; this.centre[1] += Math.sin(this.turn) * dx * s; this.centre[2] += dy * s;
      }
    });
    c.addEventListener('contextmenu', e => e.preventDefault());
    c.addEventListener('wheel', e => { e.preventDefault(); this.far = Math.max(15, Math.min(900, this.far * Math.exp(e.deltaY * 0.001))); }, {passive: false});
  }

  clear() { for (const f of this.figures) this._drop(f); this.figures = []; }

  _drop(f) {
    const gl = this.gl;
    f.buffers.forEach(b => gl.deleteBuffer(b)); gl.deleteVertexArray(f.array);
    f.parts.forEach(p => p.picture && gl.deleteTexture(p.picture));
    if (f.poses) gl.deleteTexture(f.poses);
  }

  // slot 0 or 1; data from parts(); picture(path) -> address of a texture
  setModel(slot, data, picture) {
    const own = {bones: data.header.bones, parents: data.header.parents, tints: data.header.tints, joints: data.joints};
    const gl = this.gl, f = {header: data.header, sticks: data.header.marks ? {...data.header.marks, joints: data.marks} : own, buffers: [], parts: [], clip: null, poses: null};
    if (this.figures[slot]) this._drop(this.figures[slot]);
    f.array = gl.createVertexArray(); gl.bindVertexArray(f.array);
    const put = (at, values, size, whole) => {
      const b = gl.createBuffer(); f.buffers.push(b);
      gl.bindBuffer(gl.ARRAY_BUFFER, b); gl.bufferData(gl.ARRAY_BUFFER, values, gl.STATIC_DRAW); gl.enableVertexAttribArray(at);
      whole ? gl.vertexAttribIPointer(at, size, gl.UNSIGNED_SHORT, 0, 0) : gl.vertexAttribPointer(at, size, gl.FLOAT, false, 0, 0);
    };
    put(0, data.places, 3); put(1, data.normals, 3); put(2, data.uvs, 2); put(3, data.bones, 4, true); put(4, data.weights, 4);
    const b = gl.createBuffer(); f.buffers.push(b);
    gl.bindBuffer(gl.ELEMENT_ARRAY_BUFFER, b); gl.bufferData(gl.ELEMENT_ARRAY_BUFFER, data.triangles, gl.STATIC_DRAW);
    gl.bindVertexArray(null);
    for (const p of data.header.parts) {
      const part = {...p, picture: null}; f.parts.push(part);
      if (!p.texture) continue;
      const image = new Image();
      image.onload = () => {
        if (!this.figures.includes(f)) return;
        const t = part.picture = gl.createTexture();
        gl.bindTexture(gl.TEXTURE_2D, t); gl.pixelStorei(gl.UNPACK_FLIP_Y_WEBGL, false);
        gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, gl.RGBA, gl.UNSIGNED_BYTE, image); gl.generateMipmap(gl.TEXTURE_2D);
        gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.LINEAR_MIPMAP_LINEAR);
        if (this.request === null) this.draw();
      };
      image.src = picture(p.texture);
    }
    this.figures[slot] = f;
    let low = Infinity, high = -Infinity;
    f.wide = 0;                                       // twice the way from the middle to the point that is farthest from it
    for (let i = 2; i < data.places.length; i += 3) {
      low = Math.min(low, data.places[i]); high = Math.max(high, data.places[i]);
      f.wide = Math.max(f.wide, 2 * Math.hypot(data.places[i - 2], data.places[i - 1]));
    }
    f.height = high - low;
  }

  setClip(slot, data) {
    const gl = this.gl, f = this.figures[slot];
    if (!f) return;
    if (f.poses) gl.deleteTexture(f.poses);
    f.clip = data; f.poses = gl.createTexture();
    gl.bindTexture(gl.TEXTURE_2D, f.poses);
    gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA32F, data.header.arrays.matrices.shape[1] * 3, data.header.frames, 0, gl.RGBA, gl.FLOAT, data.matrices);
    for (const k of [gl.TEXTURE_MIN_FILTER, gl.TEXTURE_MAG_FILTER]) gl.texParameteri(gl.TEXTURE_2D, k, gl.NEAREST);
    for (const k of [gl.TEXTURE_WRAP_S, gl.TEXTURE_WRAP_T]) gl.texParameteri(gl.TEXTURE_2D, k, gl.CLAMP_TO_EDGE);
    this.time = 0;
  }

  removeSecond() { if (this.figures[1]) { this._drop(this.figures[1]); this.figures.length = 1; } }

  get seconds() { return Math.max(0.001, ...this.figures.filter(f => f && f.clip).map(f => f.clip.header.seconds)); }

  _tick(now) {
    const passed = Math.min(0.1, (now - this.last) / 1000); this.last = now;
    if (this.playing && this.figures.some(f => f && f.clip)) {
      this.time += passed * this.speed;
      if (this.time > this.seconds) this.time = this.loop ? this.time % this.seconds : this.seconds;
      if (this.onTime) this.onTime(this.time);
    }
    this.draw();
  }

  _camera(width, height) {
    const [st, ct, sl, cl] = [Math.sin(this.turn), Math.cos(this.turn), Math.sin(this.lift), Math.cos(this.lift)];
    // looks at the centre from the front (-Y) when turn is 0
    const right = [ct, st, 0], back = [st * cl, -ct * cl, sl], up = [-st * sl, ct * sl, cl];
    const eye = this.centre.map((v, i) => v + back[i] * this.far * 1.6), dot = a => -(a[0] * eye[0] + a[1] * eye[1] + a[2] * eye[2]);
    const look = new Float32Array([right[0], up[0], back[0], 0, right[1], up[1], back[1], 0, right[2], up[2], back[2], 0, dot(right), dot(up), dot(back), 1]);
    const focus = 1 / Math.tan(0.32), near = 1, far = 5000;
    const lens = new Float32Array([focus * height / width, 0, 0, 0, 0, focus, 0, 0, 0, 0, (far + near) / (near - far), -1, 0, 0, 2 * far * near / (near - far), 0]);
    this.sun = [back[0] * 0.75 + right[0] * 0.3, back[1] * 0.75 + right[1] * 0.3, back[2] * 0.75 + 0.55];
    return product(lens, look);
  }

  _where(f) {                                          // frame and part of the way to the next one
    const frames = f.clip.header.frames, at = Math.min(this.time / Math.max(f.clip.header.seconds, 0.001), 1) * (frames - 1);
    const frame = Math.min(Math.floor(at), Math.max(frames - 2, 0));
    return [frame, frames > 1 ? at - frame : 0];
  }

  _row(values, at) { return (i, x, y, z) => values[at + i * 4] * x + values[at + i * 4 + 1] * y + values[at + i * 4 + 2] * z + values[at + i * 4 + 3]; }

  _lines(f) {
    const out = [], add = (a, b, c) => out.push(...a, ...c, ...b, ...c);
    let frame = 0;
    if (f.clip) frame = Math.round(this._where(f).reduce((a, b) => a + b));
    const s = f.sticks;
    if (this.options.bones && s.joints) {
      const count = f.header.bones.length, places = [];
      for (let i = 0; i < s.bones.length; i++) {
        const j = s.joints.subarray(i * 3, i * 3 + 3);
        if (f.clip) { const m = this._row(f.clip.matrices, (frame * count + (s.on ? s.on[i] : i)) * 12); places.push([m(0, ...j), m(1, ...j), m(2, ...j)]); }
        else places.push([...j]);
      }
      const size = f.height / 90;
      s.parents.forEach((p, i) => {
        const tint = s.tints ? s.tints[i] : [1, 0.8, 0.2];
        if (!tint) return;
        if (p > 0 || (p === 0 && s.bones[0] !== 'model_root')) add(places[p], places[i], tint);
        const picked = this.pick.includes(s.bones[i]), wide = picked ? size * 4 : size / 2;
        for (const d of [[wide, 0, 0], [0, wide, 0], [0, 0, wide]]) add(places[i].map((v, k) => v - d[k]), places[i].map((v, k) => v + d[k]), picked ? [1, 1, 1] : tint);
      });
    }
    if (f.clip) {
      for (const [name, values] of Object.entries(f.clip)) {
        if (!name.startsWith('blade')) continue;
        const m = this._row(values, frame * 12);
        add([m(0, 0, 0, 5), m(1, 0, 0, 5), m(2, 0, 0, 5)], [m(0, 0, 0, 45), m(1, 0, 0, 45), m(2, 0, 0, 45)], [0.45, 0.7, 1]);
      }
      if (f.clip.partner) {
        const m = this._row(f.clip.partner, frame * 12), o = [m(0, 0, 0, 0), m(1, 0, 0, 0), m(2, 0, 0, 0)];
        for (const d of [[6, 0, 0], [0, 6, 0], [0, 0, 6]]) add(o, [m(0, ...d), m(1, ...d), m(2, ...d)], [1, 0.35, 0.35]);
      }
    }
    return out;
  }

  _way(f) {                                            // where the character goes, in the space of its first frame
    const out = [], w = f.clip.way;
    for (let i = 0; i + 1 < f.clip.header.frames; i++) out.push(w[i * 12 + 3], w[i * 12 + 7], 0.3, 0.4, 0.9, 0.5, w[i * 12 + 15], w[i * 12 + 19], 0.3, 0.4, 0.9, 0.5);
    return out;
  }

  draw() {
    const gl = this.gl, c = this.canvas, dpr = window.devicePixelRatio || 1;
    const width = Math.max(1, Math.round(c.clientWidth * dpr)), height = Math.max(1, Math.round(c.clientHeight * dpr));
    if (c.width !== width || c.height !== height) { c.width = width; c.height = height; }
    gl.viewport(0, 0, width, height); gl.clearColor(0.13, 0.14, 0.16, 1); gl.clear(gl.COLOR_BUFFER_BIT | gl.DEPTH_BUFFER_BIT); gl.enable(gl.DEPTH_TEST);
    const camera = this._camera(width, height), two = this.figures.length > 1 && this.figures[1];
    const side = [Math.cos(this.turn) * 32, Math.sin(this.turn) * 32];
    const grid = [];
    const step = this.markFloor ? 5 : 16, count = this.markFloor ? 24 : 6, edge = count * step;
    for (let i = -count; i <= count; i++) {
      const p = i * step;
      for (const [a, b] of [[[p, -edge, 0], [p, edge, 0]], [[-edge, p, 0], [edge, p, 0]]])
        grid.push(...a, 0.24, 0.26, 0.3, ...b, 0.24, 0.26, 0.3);
    }
    this._drawLines(grid, camera);
    this.figures.forEach((f, slot) => {
      if (!f) return;
      const turned = f.clip && f.clip.way ? Math.round(this._where(f).reduce((a, b) => a + b)) * 12 : -1;
      const place = two ? product(camera, new Float32Array([1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, side[0] * (slot ? 1 : -1), side[1] * (slot ? 1 : -1), 0, 1])) : camera;
      const mine = turned >= 0 && this.options.travel ? product(place, moved(f.clip.way, turned)) : place;
      if (this.options.skin) this._drawModel(f, mine);
      gl.disable(gl.DEPTH_TEST);
      this._drawLines(this._lines(f), mine);
      if (this.options.way && turned >= 0) this._drawLines(this._way(f), this.options.travel ? place : product(place, moved(f.clip.way, turned, true)));
      gl.enable(gl.DEPTH_TEST);
    });
  }

  _drawModel(f, camera) {
    const gl = this.gl, at = this.model.at, [frame, part] = f.clip ? this._where(f) : [0, 0];
    gl.useProgram(this.model.it); gl.bindVertexArray(f.array);
    gl.uniformMatrix4fv(at.camera, false, camera); gl.uniform3fv(at.sun, this.sun);
    gl.uniform1f(at.markFloor, this.markFloor ? 1 : 0);
    gl.uniform1f(at.posed, f.clip ? 1 : 0); gl.uniform1f(at.frame, frame); gl.uniform1f(at.part, part);
    gl.uniform1i(at.poses, 1); gl.uniform1i(at.picture, 0);
    gl.activeTexture(gl.TEXTURE1); gl.bindTexture(gl.TEXTURE_2D, f.poses);
    gl.activeTexture(gl.TEXTURE0);
    for (const p of f.parts) {
      gl.bindTexture(gl.TEXTURE_2D, p.picture); gl.uniform1f(at.plain, p.picture && this.options.pictures ? 0 : 1); gl.uniform1f(at.cut, p.cut && p.picture ? 1 : 0);
      gl.drawElements(gl.TRIANGLES, p.count, gl.UNSIGNED_INT, p.first * 4);
    }
    gl.bindVertexArray(null);
  }

  _drawLines(values, camera) {
    if (!values.length) return;
    const gl = this.gl;
    gl.useProgram(this.line.it); gl.uniformMatrix4fv(this.line.at.camera, false, camera);
    gl.bindVertexArray(this.lineArray); gl.bindBuffer(gl.ARRAY_BUFFER, this.lineBuffer);
    gl.bufferData(gl.ARRAY_BUFFER, new Float32Array(values), gl.DYNAMIC_DRAW); gl.drawArrays(gl.LINES, 0, values.length / 6);
    gl.bindVertexArray(null);
  }
}
