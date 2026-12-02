// Sky and bounce light per vertex and per placement of the cooked world -> maps/<name>.tgi
//   bake_vertex_gi <in.tworld> <gi_inputs.txt> <out.tgi> [rays 64] [tsky file] [debug raw out]
// What a surface receives apart from direct sun, in the source scene's own units (Cycles: irradiance / pi,
// scene-linear), from the source's own sky, sun and surface colours (tools/bake_gi_inputs.py):
//   S  sky light: cosine-weighted rays that leave the scene pick up the sky's radiance in their direction
//   B  bounce:    rays that hit a surface pick up what it reflects: its colour x (sun, if the sun reaches the hit
//                 point, + the sky light S at the hit point + the first bounce there, for a second bounce)
// Receivers:
//   per vertex    meshes placed exactly once (terrain, buildings: 59 % of all vertices), static opaque materials;
//                 each vertex samples a little way into its adjacent triangles, so that a corner vertex does not
//                 take the darkness of the corner for the whole wall
//   per placement every placement (props, foliage, repeated building parts): the mean over sample vertices,
//                 stored per unit of the renderer's facing factor h(n) = mix(0.5, 1.15, n.z / 2 + 0.5)
// Placements the sky-occlusion file marks as interior (>= 0.8) or that lie in a declared interior box are left to
// the interior lighting.
// Scene: one bounding volume hierarchy per mesh (detail level 0, light-blocking materials), one over the
// placements. Cut-out materials block a ray with the probability of their opaque share.
// File: "TGI1", version 1, vertex count, placement count, sun light RGB (3 floats); 4 bytes per vertex, 4 per placement:
//   r, g, b = 255 * sqrt(light / 2), a = 255 where baked. Light = S + B.
#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <cstring>
#include <cmath>
#include <vector>
#include <algorithm>
#include <chrono>
#include <thread>
#include <atomic>
#include <unordered_map>

#pragma pack(push, 1)
struct Header { char magic[4]; uint32_t version, numMaterials, numMeshes, numSubmeshes, numInstances, numVerts, numIndexes; float f[16]; uint32_t reserved[4]; };
struct Material { char shader[64]; float tint[3]; uint32_t flags; };
struct Mesh { uint32_t firstVert, numVerts, firstIndex, numIndexes, numLods, lodFirstSub[3], lodNumSubs[3]; float center[3], radius; };
struct Submesh { uint32_t material, firstIndex, numIndexes, reserved; };
struct Instance { uint32_t mesh; float m[12], center[3], radius; };
struct Vertex { float xyz[3], normal[3], st[2]; };
#pragma pack(pop)

struct V3 { float x, y, z; };
static inline V3 operator-(V3 a, V3 b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
static inline V3 operator+(V3 a, V3 b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
static inline V3 operator*(V3 a, float s) { return { a.x * s, a.y * s, a.z * s }; }
static inline V3 operator*(V3 a, V3 b) { return { a.x * b.x, a.y * b.y, a.z * b.z }; }
static inline float dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static inline V3 cross(V3 a, V3 b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
static inline V3 norm(V3 a) { const float l = std::sqrt(dot(a, a)); return l > 1e-20f ? a * (1.0f / l) : V3{ 0, 0, 1 }; }
static inline float comp(const V3 &a, int k) { return k == 0 ? a.x : k == 1 ? a.y : a.z; }

struct Tri { V3 a, e1, e2, n; uint32_t mat, v[3]; };			// mesh space; v: global vertex indices
struct Node { float lo[3], hi[3]; int left, right, first, count, axis; };

static std::vector<Tri> tris;				// all meshes
static std::vector<Node> nodes;				// all mesh hierarchies
static std::vector<int> order;
static std::vector<int> meshRoot;			// -1: nothing to hit
struct MatIn { V3 alb; float cov; int casts; };
static std::vector<MatIn> matIn;

static int build(int first, int count)
{
	Node n; n.left = n.right = -1; n.first = first; n.count = count; n.axis = 0;
	float clo[3] = { 1e30f, 1e30f, 1e30f }, chi[3] = { -1e30f, -1e30f, -1e30f };
	for (int k = 0; k < 3; k++) { n.lo[k] = 1e30f; n.hi[k] = -1e30f; }
	for (int i = first; i < first + count; i++) {
		const Tri &t = tris[order[i]];
		const V3 p[3] = { t.a, t.a + t.e1, t.a + t.e2 };
		float c[3] = { 0, 0, 0 };
		for (int j = 0; j < 3; j++)
			for (int k = 0; k < 3; k++) { const float v = comp(p[j], k); n.lo[k] = std::min(n.lo[k], v); n.hi[k] = std::max(n.hi[k], v); c[k] += v / 3.0f; }
		for (int k = 0; k < 3; k++) { clo[k] = std::min(clo[k], c[k]); chi[k] = std::max(chi[k], c[k]); }
	}
	const int idx = (int)nodes.size();
	nodes.push_back(n);
	if (count <= 4)
		return idx;
	int axis = 0;
	if (chi[1] - clo[1] > chi[axis] - clo[axis]) axis = 1;
	if (chi[2] - clo[2] > chi[axis] - clo[axis]) axis = 2;
	if (chi[axis] - clo[axis] < 1e-6f)
		return idx;
	const int mid = first + count / 2;
	std::nth_element(order.begin() + first, order.begin() + mid, order.begin() + first + count, [axis](int x, int y) {
		const Tri &tx = tris[x], &ty = tris[y];
		return comp(tx.a, axis) * 3 + comp(tx.e1, axis) + comp(tx.e2, axis) < comp(ty.a, axis) * 3 + comp(ty.e1, axis) + comp(ty.e2, axis); });
	const int l = build(first, mid - first);
	const int r = build(mid, first + count - mid);
	nodes[idx].left = l; nodes[idx].right = r; nodes[idx].count = 0; nodes[idx].axis = axis;
	return idx;
}

static inline uint32_t hash32(uint32_t x) { x ^= x >> 16; x *= 0x7feb352dU; x ^= x >> 15; x *= 0x846ca68bU; x ^= x >> 16; return x; }

static inline bool boxHit(const float *lo, const float *hi, const float *o, const float *inv, float tmax)
{
	float t0 = 0.0f, t1 = tmax;
	for (int k = 0; k < 3; k++) {
		float a = (lo[k] - o[k]) * inv[k], b = (hi[k] - o[k]) * inv[k];
		if (a > b) std::swap(a, b);
		t0 = std::max(t0, a); t1 = std::min(t1, b);
		if (t0 > t1) return false;
	}
	return true;
}

// closest hit inside one mesh; returns the triangle index or -1 and shortens tmax
static int meshTrace(int root, V3 o, V3 d, float tmin, float &tmax, float &bu, float &bv, uint32_t seed, bool any)
{
	const float oo[3] = { o.x, o.y, o.z };
	const float dd[3] = { d.x, d.y, d.z };
	float inv[3];
	for (int k = 0; k < 3; k++) inv[k] = 1.0f / (std::fabs(dd[k]) > 1e-12f ? dd[k] : 1e-12f);
	int stack[96], sp = 0, best = -1;
	stack[sp++] = root;
	while (sp) {
		const Node &n = nodes[stack[--sp]];
		if (!boxHit(n.lo, n.hi, oo, inv, tmax))
			continue;
		if (n.count > 0) {
			for (int i = n.first; i < n.first + n.count; i++) {
				const int ti = order[i];
				const Tri &t = tris[ti];
				const V3 p = cross(d, t.e2);
				const float det = dot(t.e1, p);
				if (std::fabs(det) < 1e-14f) continue;
				const float id = 1.0f / det;
				const V3 s = o - t.a;
				const float u = dot(s, p) * id;
				if (u < 0.0f || u > 1.0f) continue;
				const V3 q = cross(s, t.e1);
				const float v = dot(d, q) * id;
				if (v < 0.0f || u + v > 1.0f) continue;
				const float tt = dot(t.e2, q) * id;
				if (tt <= tmin || tt >= tmax) continue;
				const float cov = matIn[t.mat].cov;
				if (cov < 0.999f && (hash32(seed ^ (uint32_t)ti * 0x9e3779b9U) & 0xffff) * (1.0f / 65536.0f) >= cov)
					continue;				// through a gap between leaves
				tmax = tt; best = ti; bu = u; bv = v;
				if (any) return best;
			}
		} else if (sp < 94) {
			if (dd[n.axis] > 0.0f) { stack[sp++] = n.right; stack[sp++] = n.left; }
			else { stack[sp++] = n.left; stack[sp++] = n.right; }
		}
	}
	return best;
}

struct Inst { int mesh; float R[9], t[3], Ri[9]; float lo[3], hi[3]; };
static std::vector<Inst> insts;				// all placements (index = placement index)
struct TNode { float lo[3], hi[3]; int left, right, inst, axis; };
static std::vector<TNode> tnodes;
static std::vector<int> torder;

static int tbuild(int first, int count)
{
	TNode n; n.left = n.right = -1; n.inst = -1; n.axis = 0;
	float clo[3] = { 1e30f, 1e30f, 1e30f }, chi[3] = { -1e30f, -1e30f, -1e30f };
	for (int k = 0; k < 3; k++) { n.lo[k] = 1e30f; n.hi[k] = -1e30f; }
	for (int i = first; i < first + count; i++) {
		const Inst &in = insts[torder[i]];
		for (int k = 0; k < 3; k++) {
			n.lo[k] = std::min(n.lo[k], in.lo[k]); n.hi[k] = std::max(n.hi[k], in.hi[k]);
			const float c = (in.lo[k] + in.hi[k]) * 0.5f; clo[k] = std::min(clo[k], c); chi[k] = std::max(chi[k], c);
		}
	}
	const int idx = (int)tnodes.size();
	tnodes.push_back(n);
	if (count == 1) { tnodes[idx].inst = torder[first]; return idx; }
	int axis = 0;
	if (chi[1] - clo[1] > chi[axis] - clo[axis]) axis = 1;
	if (chi[2] - clo[2] > chi[axis] - clo[axis]) axis = 2;
	const int mid = first + count / 2;
	std::nth_element(torder.begin() + first, torder.begin() + mid, torder.begin() + first + count, [axis](int x, int y) {
		return insts[x].lo[axis] + insts[x].hi[axis] < insts[y].lo[axis] + insts[y].hi[axis]; });
	const int l = tbuild(first, mid - first);
	const int r = tbuild(mid, first + count - mid);
	tnodes[idx].left = l; tnodes[idx].right = r; tnodes[idx].axis = axis;
	return idx;
}

static inline V3 mulR(const float *R, V3 v) { return { R[0] * v.x + R[1] * v.y + R[2] * v.z, R[3] * v.x + R[4] * v.y + R[5] * v.z, R[6] * v.x + R[7] * v.y + R[8] * v.z }; }
static inline V3 mulRT(const float *R, V3 v) { return { R[0] * v.x + R[3] * v.y + R[6] * v.z, R[1] * v.x + R[4] * v.y + R[7] * v.z, R[2] * v.x + R[5] * v.y + R[8] * v.z }; }

struct Hit { int inst, tri; float t, u, v; };

static bool sceneTrace(V3 o, V3 d, float tmax, Hit &h, uint32_t seed, bool any)
{
	const float oo[3] = { o.x, o.y, o.z };
	const float dd[3] = { d.x, d.y, d.z };
	float inv[3];
	for (int k = 0; k < 3; k++) inv[k] = 1.0f / (std::fabs(dd[k]) > 1e-12f ? dd[k] : 1e-12f);
	int stack[96], sp = 0;
	h.inst = -1; h.t = tmax;
	stack[sp++] = 0;
	while (sp) {
		const TNode &n = tnodes[stack[--sp]];
		if (!boxHit(n.lo, n.hi, oo, inv, h.t))
			continue;
		if (n.inst >= 0) {
			const Inst &in = insts[n.inst];
			const V3 ol = mulR(in.Ri, V3{ o.x - in.t[0], o.y - in.t[1], o.z - in.t[2] });
			const V3 dl = mulR(in.Ri, d);
			float t = h.t, u = 0, v = 0;
			const int ti = meshTrace(meshRoot[in.mesh], ol, dl, 0.02f, t, u, v, seed, any);
			if (ti >= 0) {
				h.inst = n.inst; h.tri = ti; h.t = t; h.u = u; h.v = v;
				if (any) return true;
			}
		} else if (sp < 94) {
			if (dd[n.axis] > 0.0f) { stack[sp++] = n.right; stack[sp++] = n.left; }
			else { stack[sp++] = n.left; stack[sp++] = n.right; }
		}
	}
	return h.inst >= 0;
}

static V3 sunDir, sunE;
static std::vector<float> interiorBoxes;	// 6 floats each: placements with their centre inside keep the interior lighting
static float bounceGain = 1.0f;		// see tools/bake_gi_inputs.py
static float skySH[9][3];
static std::vector<float> skyMap; static int skyW = 0, skyH = 0;		// radiance by direction (rows: elevation -90 .. 90)
static inline V3 skyRadiance(V3 w)
{
	if (skyW) {
		// the source world as its light rays see it, the part below the horizon included: a ray that leaves the map
		// downwards meets it in the source render too
		const float az = std::atan2(w.y, w.x), el = std::asin(std::max(-1.0f, std::min(1.0f, w.z)));
		float fx = (az + 3.14159265f) / 6.2831853f * skyW - 0.5f, fy = (el + 1.5707963f) / 3.14159265f * skyH - 0.5f;
		fy = std::max(0.0f, std::min((float)skyH - 1.001f, fy));
		const int y0 = (int)fy, x0 = (int)std::floor(fx); const float ty = fy - y0, tx = fx - x0;
		V3 r = { 0, 0, 0 };
		for (int j = 0; j < 2; j++) for (int i = 0; i < 2; i++) {
			const int xx = ((x0 + i) % skyW + skyW) % skyW, yy = y0 + j;
			const float wgt = (i ? tx : 1.0f - tx) * (j ? ty : 1.0f - ty);
			const float *p = &skyMap[((size_t)yy * skyW + xx) * 3];
			r.x += p[0] * wgt; r.y += p[1] * wgt; r.z += p[2] * wgt;
		}
		return r;
	}
	float k = 1.0f;
	if (w.z < 0.0f) { w.z = 0.0f; w = norm(w); k = 0.3f; }		// below the horizon and nothing hit: the map's edge
	const float Y[9] = { 0.282095f, 0.488603f * w.y, 0.488603f * w.z, 0.488603f * w.x, 1.092548f * w.x * w.y, 1.092548f * w.y * w.z,
		0.315392f * (3.0f * w.z * w.z - 1.0f), 1.092548f * w.x * w.z, 0.546274f * (w.x * w.x - w.y * w.y) };
	V3 r = { 0, 0, 0 };
	for (int i = 0; i < 9; i++) { r.x += skySH[i][0] * Y[i]; r.y += skySH[i][1] * Y[i]; r.z += skySH[i][2] * Y[i]; }
	return V3{ std::max(r.x, 0.0f), std::max(r.y, 0.0f), std::max(r.z, 0.0f) } * k;
}
static inline float facing(V3 n) { return 0.5f + 0.65f * (n.z * 0.5f + 0.5f); }		// the renderer's hemisphere factor

static Header H;
static std::vector<Material> mats; static std::vector<Mesh> meshes; static std::vector<Submesh> subs;
static std::vector<Instance> finst; static std::vector<Vertex> verts; static std::vector<uint32_t> idx;
static std::vector<int> placements;				// per mesh
static std::vector<uint8_t> instValid;			// placement lit by this bake (not interior)
static std::vector<uint8_t> vertBaked;			// vertex has its own value
static std::vector<V3> vS, vB, vB2;				// per vertex
static std::vector<V3> iS, iB, iB2;				// per placement, per unit of facing()
static std::vector<V3> dirs;
static int NR = 64;
static const float FAR_T = 60000.0f;

static inline bool staticOpaque(uint32_t fl) { return !(fl & 1) && ((fl >> 1) & 7) == 0; }

// light at a hit point: pass 2 uses the sky light there (and the sun), pass 3 the first bounce there
static V3 hitLight(const Hit &h, V3 o, V3 d, int pass, uint32_t seed)
{
	const Inst &in = insts[h.inst];
	const Tri &t = tris[h.tri];
	V3 nq = norm(mulRT(in.Ri, t.n));
	if (dot(nq, d) > 0.0f) nq = nq * -1.0f;
	const V3 alb = matIn[t.mat].alb;
	const std::vector<V3> &pv = pass == 2 ? vS : vB, &pi = pass == 2 ? iS : iB;
	V3 e = { 0, 0, 0 };
	if (instValid[h.inst]) {
		if (vertBaked[t.v[0]] && vertBaked[t.v[1]] && vertBaked[t.v[2]])
			e = pv[t.v[0]] * (1.0f - h.u - h.v) + pv[t.v[1]] * h.u + pv[t.v[2]] * h.v;
		else
			e = pi[h.inst] * facing(nq);
	}
	if (pass == 2) {
		const float c = dot(nq, sunDir);
		if (c > 0.0f) {
			const V3 q = o + d * h.t + nq * 1.5f;
			Hit sh;
			if (!sceneTrace(q, sunDir, FAR_T, sh, seed * 31u + 7u, true))
				e = e + sunE * c;
		}
	}
	return alb * e;
}

// one sample point: rays i0 .. i1 of the direction set; adds to s (sky) or b (bounce) depending on the pass
static void gather(V3 o, V3 n, uint32_t seed, int i0, int i1, int pass, V3 &acc)
{
	const V3 up = std::fabs(n.z) < 0.9f ? V3{ 0, 0, 1 } : V3{ 1, 0, 0 };
	const V3 t = norm(cross(up, n));
	const V3 b = cross(n, t);
	const float ang = 6.2831853f * (hash32(seed) & 0xffff) * (1.0f / 65536.0f);
	const float ca = std::cos(ang), sa = std::sin(ang);
	for (int i = i0; i < i1; i++) {
		const V3 &dr = dirs[i % NR];
		const float dx = dr.x * ca - dr.y * sa, dy = dr.x * sa + dr.y * ca;
		const V3 d = t * dx + b * dy + n * dr.z;
		Hit h;
		const uint32_t rs = hash32(seed + (uint32_t)i * 7919u);
		if (sceneTrace(o, d, FAR_T, h, rs, false)) {
			if (pass >= 2)
				acc = acc + hitLight(h, o, d, pass, rs);
		} else if (pass == 1) {
			acc = acc + skyRadiance(d);
		}
	}
}

static std::atomic<int> nextInst;
static std::atomic<long long> rayCount;

static void worker(int pass)
{
	std::vector<V3> cen; std::vector<uint8_t> cnt;
	for (;;) {
		const int ii = nextInst.fetch_add(1);
		if (ii >= (int)H.numInstances) break;
		if (!instValid[ii]) continue;
		const Inst &in = insts[ii];
		const Mesh &m = meshes[in.mesh];
		long long rays = 0;
		// ---- the placement's own value: sample vertices of detail level 0
		{
			V3 acc = { 0, 0, 0 }; float hsum = 0.0f;
			std::vector<uint32_t> cand;
			for (uint32_t s = m.lodFirstSub[0]; s < m.lodFirstSub[0] + m.lodNumSubs[0]; s++) {
				const Submesh &sb = subs[s];
				if (mats[sb.material].flags & 1) continue;
				const uint32_t step = std::max(1u, sb.numIndexes / 12u);
				for (uint32_t k = 0; k < sb.numIndexes; k += step) cand.push_back(idx[m.firstIndex + sb.firstIndex + k]);
			}
			const int ns = (int)std::min<size_t>(cand.size(), 36);
			const int per = std::max(8, NR / 2);
			for (int c = 0; c < ns; c++) {
				const uint32_t vi = m.firstVert + cand[(size_t)c * cand.size() / ns];
				const Vertex &v = verts[vi];
				V3 n = { v.normal[0], v.normal[1], v.normal[2] };
				if (dot(n, n) < 1e-8f) continue;
				n = norm(mulRT(in.Ri, n));
				const V3 pl = { v.xyz[0], v.xyz[1], v.xyz[2] };
				const V3 p = mulR(in.R, pl) + V3{ in.t[0], in.t[1], in.t[2] };
				V3 a = { 0, 0, 0 };
				gather(p + n * 2.0f, n, vi * 2654435761u + (uint32_t)ii, 0, per, pass, a);
				acc = acc + a * (1.0f / per); hsum += facing(n); rays += per;
			}
			if (hsum > 0.0f) {
				const V3 r = acc * (1.0f / hsum);
				(pass == 1 ? iS : pass == 2 ? iB : iB2)[ii] = r;
			}
		}
		// ---- per vertex, meshes placed once
		if (placements[in.mesh] == 1) {
			cen.assign((size_t)m.numVerts * 4, V3{ 0, 0, 0 }); cnt.assign(m.numVerts, 0);
			for (uint32_t l = 0; l < m.numLods && l < 3; l++)
				for (uint32_t s = m.lodFirstSub[l]; s < m.lodFirstSub[l] + m.lodNumSubs[l]; s++) {
					const Submesh &sb = subs[s];
					if (!staticOpaque(mats[sb.material].flags)) continue;
					for (uint32_t k = 0; k + 2 < sb.numIndexes; k += 3) {
						uint32_t i3[3];
						for (int j = 0; j < 3; j++) i3[j] = idx[m.firstIndex + sb.firstIndex + k + j];
						if (i3[0] >= m.numVerts || i3[1] >= m.numVerts || i3[2] >= m.numVerts) continue;
						V3 c = { 0, 0, 0 };
						for (int j = 0; j < 3; j++) { const Vertex &v = verts[m.firstVert + i3[j]]; c = c + V3{ v.xyz[0], v.xyz[1], v.xyz[2] } * (1.0f / 3.0f); }
						for (int j = 0; j < 3; j++)
							if (cnt[i3[j]] < 4) { cen[(size_t)i3[j] * 4 + cnt[i3[j]]] = c; cnt[i3[j]]++; }
					}
				}
			std::vector<V3> &out = pass == 1 ? vS : pass == 2 ? vB : vB2;
			const int nr = pass == 3 ? std::max(8, NR / 4) : NR;
			for (uint32_t j = 0; j < m.numVerts; j++) {
				if (!cnt[j]) continue;
				const uint32_t vi = m.firstVert + j;
				const Vertex &v = verts[vi];
				V3 n = { v.normal[0], v.normal[1], v.normal[2] };
				if (dot(n, n) < 1e-8f) continue;
				n = norm(mulRT(in.Ri, n));
				const V3 pl = { v.xyz[0], v.xyz[1], v.xyz[2] };
				V3 acc = { 0, 0, 0 };
				for (int c = 0; c < cnt[j]; c++) {
					const V3 sl = pl + (cen[(size_t)j * 4 + c] - pl) * 0.2f;
					const V3 p = mulR(in.R, sl) + V3{ in.t[0], in.t[1], in.t[2] } + n * 1.5f;
					gather(p, n, vi * 2654435761u + (uint32_t)c * 97u, nr * c / cnt[j], nr * (c + 1) / cnt[j], pass, acc);
				}
				out[vi] = acc * (1.0f / nr);
				if (pass == 1) vertBaked[vi] = 1;
				rays += nr;
			}
		}
		rayCount += rays;
	}
}

static void runPass(int pass, int threads)
{
	nextInst = 0;
	std::vector<std::thread> th;
	for (int i = 0; i < threads; i++) th.emplace_back(worker, pass);
	for (auto &t : th) t.join();
}

int main(int argc, char **argv)
{
	if (argc < 4) { std::printf("usage: bake_vertex_gi <in.tworld> <gi_inputs.txt> <out.tgi> [rays] [tsky] [debug raw]\n"); return 1; }
	NR = argc > 4 ? std::atoi(argv[4]) : 64;
	const auto t0 = std::chrono::steady_clock::now();
	auto secs = [&]() { return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(); };
	FILE *f = std::fopen(argv[1], "rb");
	if (!f) { std::printf("cannot open %s\n", argv[1]); return 1; }
	if (std::fread(&H, sizeof(H), 1, f) != 1 || std::memcmp(H.magic, "TWLD", 4)) { std::printf("not a cooked world\n"); return 1; }
	mats.resize(H.numMaterials); meshes.resize(H.numMeshes); subs.resize(H.numSubmeshes); finst.resize(H.numInstances); verts.resize(H.numVerts); idx.resize(H.numIndexes);
	bool ok = std::fread(mats.data(), sizeof(Material), mats.size(), f) == mats.size()
		&& std::fread(meshes.data(), sizeof(Mesh), meshes.size(), f) == meshes.size()
		&& std::fread(subs.data(), sizeof(Submesh), subs.size(), f) == subs.size()
		&& std::fread(finst.data(), sizeof(Instance), finst.size(), f) == finst.size()
		&& std::fread(verts.data(), sizeof(Vertex), verts.size(), f) == verts.size()
		&& std::fread(idx.data(), 4, idx.size(), f) == idx.size();
	std::fclose(f);
	if (!ok) { std::printf("short read\n"); return 1; }

	// inputs
	matIn.assign(H.numMaterials, MatIn{ V3{ 0.3f, 0.3f, 0.3f }, 1.0f, 1 });
	{
		FILE *g = std::fopen(argv[2], "r");
		if (!g) { std::printf("cannot open %s\n", argv[2]); return 1; }
		char tag[16]; size_t mi = 0;
		while (std::fscanf(g, "%15s", tag) == 1) {
			if (!std::strcmp(tag, "sun")) { if (std::fscanf(g, "%f %f %f %f %f %f", &sunDir.x, &sunDir.y, &sunDir.z, &sunE.x, &sunE.y, &sunE.z) != 6) return 1; }
			else if (!std::strcmp(tag, "sky")) { for (int i = 0; i < 9; i++) for (int c = 0; c < 3; c++) if (std::fscanf(g, "%f", &skySH[i][c]) != 1) return 1; }
			else if (!std::strcmp(tag, "bouncegain")) { if (std::fscanf(g, "%f", &bounceGain) != 1) return 1; }
			else if (!std::strcmp(tag, "interior")) { float b6[6]; for (float &v : b6) if (std::fscanf(g, "%f", &v) != 1) return 1; for (float v : b6) interiorBoxes.push_back(v); }
			else if (!std::strcmp(tag, "skymap")) {
				if (std::fscanf(g, "%d %d", &skyW, &skyH) != 2) return 1;
				skyMap.resize((size_t)skyW * skyH * 3);
				for (float &v : skyMap) if (std::fscanf(g, "%f", &v) != 1) return 1;
			}
			else if (!std::strcmp(tag, "m")) {
				MatIn m; if (std::fscanf(g, "%f %f %f %f %d", &m.alb.x, &m.alb.y, &m.alb.z, &m.cov, &m.casts) != 5) return 1;
				if (mi < matIn.size()) matIn[mi++] = m;
			}
		}
		std::fclose(g);
		if (mi != matIn.size()) { std::printf("inputs list %zu materials, the world has %zu\n", mi, matIn.size()); return 1; }
		sunDir = norm(sunDir);
	}
	std::vector<uint8_t> tsky(H.numInstances, 0);
	if (argc > 5 && argv[5][0] && std::strcmp(argv[5], "-")) {
		FILE *g = std::fopen(argv[5], "rb");
		if (g) { std::fseek(g, 12, SEEK_SET); if (std::fread(tsky.data(), 1, tsky.size(), g) != tsky.size()) std::printf("short .tsky\n"); std::fclose(g); }
	}

	placements.assign(H.numMeshes, 0);
	for (const Instance &i : finst) if (i.mesh < H.numMeshes) placements[i.mesh]++;

	// one hierarchy per mesh: detail level 0, light-blocking materials. Small swaying things (grass, flowers, fallen
	// leaves) are left out: they block next to nothing and there are tens of thousands of them.
	meshRoot.assign(H.numMeshes, -1);
	std::vector<float> mlo(H.numMeshes * 3, 1e30f), mhi(H.numMeshes * 3, -1e30f);
	for (uint32_t mi = 0; mi < H.numMeshes; mi++) {
		const Mesh &m = meshes[mi];
		if (!placements[mi] || !m.numLods) continue;
		const size_t first = tris.size();
		for (uint32_t s = m.lodFirstSub[0]; s < m.lodFirstSub[0] + m.lodNumSubs[0]; s++) {
			const Submesh &sb = subs[s];
			if (!matIn[sb.material].casts) continue;
			if (((mats[sb.material].flags >> 1) & 7) == 2 && m.radius < 80.0f) continue;
			for (uint32_t k = 0; k + 2 < sb.numIndexes; k += 3) {
				const uint32_t i0 = idx[m.firstIndex + sb.firstIndex + k], i1 = idx[m.firstIndex + sb.firstIndex + k + 1], i2 = idx[m.firstIndex + sb.firstIndex + k + 2];
				if (i0 >= m.numVerts || i1 >= m.numVerts || i2 >= m.numVerts) continue;
				const Vertex &a = verts[m.firstVert + i0], &b = verts[m.firstVert + i1], &c = verts[m.firstVert + i2];
				const V3 pa = { a.xyz[0], a.xyz[1], a.xyz[2] }, pb = { b.xyz[0], b.xyz[1], b.xyz[2] }, pc = { c.xyz[0], c.xyz[1], c.xyz[2] };
				const V3 tn = cross(pb - pa, pc - pa); const float tl = std::sqrt(dot(tn, tn));
				if (tl < 1e-9f) continue;
				tris.push_back({ pa, pb - pa, pc - pa, tn * (1.0f / tl), sb.material, { m.firstVert + i0, m.firstVert + i1, m.firstVert + i2 } });
			}
		}
		if (tris.size() == first) continue;
		const size_t ofirst = order.size();
		for (size_t i = first; i < tris.size(); i++) order.push_back((int)i);
		meshRoot[mi] = build((int)ofirst, (int)(tris.size() - first));
		const Node &r = nodes[meshRoot[mi]];
		for (int k = 0; k < 3; k++) { mlo[mi * 3 + k] = r.lo[k]; mhi[mi * 3 + k] = r.hi[k]; }
	}
	// placements
	insts.resize(H.numInstances); instValid.assign(H.numInstances, 0);
	for (uint32_t i = 0; i < H.numInstances; i++) {
		const Instance &fi = finst[i]; Inst &in = insts[i];
		in.mesh = (int)fi.mesh;
		for (int r = 0; r < 3; r++) { for (int c = 0; c < 3; c++) in.R[r * 3 + c] = fi.m[r * 4 + c]; in.t[r] = fi.m[r * 4 + 3]; }
		const float *R = in.R;
		const float det = R[0] * (R[4] * R[8] - R[5] * R[7]) - R[1] * (R[3] * R[8] - R[5] * R[6]) + R[2] * (R[3] * R[7] - R[4] * R[6]);
		const float id = std::fabs(det) > 1e-20f ? 1.0f / det : 0.0f;
		in.Ri[0] = (R[4] * R[8] - R[5] * R[7]) * id; in.Ri[1] = (R[2] * R[7] - R[1] * R[8]) * id; in.Ri[2] = (R[1] * R[5] - R[2] * R[4]) * id;
		in.Ri[3] = (R[5] * R[6] - R[3] * R[8]) * id; in.Ri[4] = (R[0] * R[8] - R[2] * R[6]) * id; in.Ri[5] = (R[2] * R[3] - R[0] * R[5]) * id;
		in.Ri[6] = (R[3] * R[7] - R[4] * R[6]) * id; in.Ri[7] = (R[1] * R[6] - R[0] * R[7]) * id; in.Ri[8] = (R[0] * R[4] - R[1] * R[3]) * id;
		instValid[i] = tsky[i] < 204 && id != 0.0f;
		for (size_t bx = 0; bx + 5 < interiorBoxes.size(); bx += 6) {
			const float *q = &interiorBoxes[bx];
			if (fi.center[0] > q[0] && fi.center[1] > q[1] && fi.center[2] > q[2] && fi.center[0] < q[3] && fi.center[1] < q[4] && fi.center[2] < q[5])
				instValid[i] = 0;
		}
		if (meshRoot[in.mesh] < 0 || id == 0.0f) continue;
		for (int k = 0; k < 3; k++) { in.lo[k] = 1e30f; in.hi[k] = -1e30f; }
		for (int c = 0; c < 8; c++) {
			const V3 p = mulR(R, V3{ (c & 1) ? mhi[in.mesh * 3] : mlo[in.mesh * 3], (c & 2) ? mhi[in.mesh * 3 + 1] : mlo[in.mesh * 3 + 1], (c & 4) ? mhi[in.mesh * 3 + 2] : mlo[in.mesh * 3 + 2] });
			const float w[3] = { p.x + in.t[0], p.y + in.t[1], p.z + in.t[2] };
			for (int k = 0; k < 3; k++) { in.lo[k] = std::min(in.lo[k], w[k]); in.hi[k] = std::max(in.hi[k], w[k]); }
		}
		torder.push_back((int)i);
	}
	const int casters = (int)torder.size();
	tnodes.reserve(torder.size() * 2);
	tbuild(0, (int)torder.size());
	std::printf("scene: %zu triangles in %d placements, %.0f s\n", tris.size(), casters, secs()); std::fflush(stdout);

	for (int i = 0; i < NR; i++) {
		const float u = (i + 0.5f) / NR, v = std::fmod(i * 0.61803399f, 1.0f);
		const float r = std::sqrt(u), ph = 6.2831853f * v;
		dirs.push_back({ r * std::cos(ph), r * std::sin(ph), std::sqrt(1.0f - u) });
	}
	const V3 zero = { 0, 0, 0 };
	vS.assign(H.numVerts, zero); vB.assign(H.numVerts, zero); vB2.assign(H.numVerts, zero); vertBaked.assign(H.numVerts, 0);
	iS.assign(H.numInstances, zero); iB.assign(H.numInstances, zero); iB2.assign(H.numInstances, zero);
	const int threads = std::max(1u, std::thread::hardware_concurrency());
	for (int pass = 1; pass <= 3; pass++) {
		runPass(pass, threads);
		std::printf("pass %d: %lld rays so far, %.0f s\n", pass, (long long)rayCount, secs()); std::fflush(stdout);
	}

	// vertices that share a position and normal (UV seams) get the same value; then one smoothing step along edges
	std::vector<V3> light(H.numVerts, zero);
	for (uint32_t i = 0; i < H.numVerts; i++) light[i] = vS[i] + (vB[i] + vB2[i]) * bounceGain;
	for (uint32_t mi = 0; mi < H.numMeshes; mi++) {
		const Mesh &m = meshes[mi];
		if (placements[mi] != 1) continue;
		std::unordered_map<uint64_t, std::pair<V3, int>> weld;
		auto key = [&](uint32_t vi) {
			const Vertex &v = verts[vi];
			uint64_t k = 1469598103934665603ULL;
			const int q[6] = { (int)std::lround(v.xyz[0] * 8), (int)std::lround(v.xyz[1] * 8), (int)std::lround(v.xyz[2] * 8), (int)std::lround(v.normal[0] * 8), (int)std::lround(v.normal[1] * 8), (int)std::lround(v.normal[2] * 8) };
			for (int j = 0; j < 6; j++) { k ^= (uint32_t)q[j]; k *= 1099511628211ULL; }
			return k; };
		for (uint32_t vi = m.firstVert; vi < m.firstVert + m.numVerts; vi++)
			if (vertBaked[vi]) { auto &e = weld[key(vi)]; e.first = e.second ? e.first + light[vi] : light[vi]; e.second++; }
		for (uint32_t vi = m.firstVert; vi < m.firstVert + m.numVerts; vi++)
			if (vertBaked[vi]) { const auto &e = weld[key(vi)]; light[vi] = e.first * (1.0f / e.second); }
		std::vector<V3> sum(m.numVerts, zero); std::vector<float> wsum(m.numVerts, 0.0f);
		for (uint32_t l = 0; l < m.numLods && l < 3; l++)
			for (uint32_t s = m.lodFirstSub[l]; s < m.lodFirstSub[l] + m.lodNumSubs[l]; s++) {
				const Submesh &sb = subs[s];
				if (!staticOpaque(mats[sb.material].flags)) continue;
				for (uint32_t k = 0; k + 2 < sb.numIndexes; k += 3) {
					uint32_t i3[3];
					for (int j = 0; j < 3; j++) i3[j] = idx[m.firstIndex + sb.firstIndex + k + j];
					if (i3[0] >= m.numVerts || i3[1] >= m.numVerts || i3[2] >= m.numVerts) continue;
					for (int j = 0; j < 3; j++) {
						const uint32_t a = i3[j], b = i3[(j + 1) % 3];
						const Vertex &va = verts[m.firstVert + a], &vb = verts[m.firstVert + b];
						const float nd = va.normal[0] * vb.normal[0] + va.normal[1] * vb.normal[1] + va.normal[2] * vb.normal[2];
						if (nd < 0.9f || !vertBaked[m.firstVert + a] || !vertBaked[m.firstVert + b]) continue;
						sum[a] = sum[a] + light[m.firstVert + b]; wsum[a] += 1.0f;
						sum[b] = sum[b] + light[m.firstVert + a]; wsum[b] += 1.0f;
					}
				}
			}
		for (uint32_t j = 0; j < m.numVerts; j++)
			if (wsum[j] > 0.0f) light[m.firstVert + j] = light[m.firstVert + j] * 0.6f + sum[j] * (0.4f / wsum[j]);
	}

	auto enc = [](float v) { return (uint8_t)std::min(255.0f, 255.0f * std::sqrt(std::max(v, 0.0f) * 0.5f) + 0.5f); };
	FILE *o = std::fopen(argv[3], "wb");
	if (!o) { std::printf("cannot write %s\n", argv[3]); return 1; }
	const uint32_t head[3] = { 1, H.numVerts, H.numInstances };
	std::fwrite("TGI1", 1, 4, o); std::fwrite(head, 4, 3, o);
	std::fwrite(&sunE, sizeof(float), 3, o);			// the sun's light on a surface facing it, same units
	std::vector<uint8_t> out((size_t)H.numVerts * 4);
	long long nb = 0; double sv[3] = { 0, 0, 0 }, bv[3] = { 0, 0, 0 };
	for (uint32_t i = 0; i < H.numVerts; i++) {
		out[i * 4] = enc(light[i].x); out[i * 4 + 1] = enc(light[i].y); out[i * 4 + 2] = enc(light[i].z); out[i * 4 + 3] = vertBaked[i] ? 255 : 0;
		if (vertBaked[i]) { nb++; sv[0] += vS[i].x; sv[1] += vS[i].y; sv[2] += vS[i].z; bv[0] += vB[i].x + vB2[i].x; bv[1] += vB[i].y + vB2[i].y; bv[2] += vB[i].z + vB2[i].z; }
	}
	std::fwrite(out.data(), 1, out.size(), o);
	out.assign((size_t)H.numInstances * 4, 0);
	long long ni = 0;
	for (uint32_t i = 0; i < H.numInstances; i++) {
		const V3 l = iS[i] + (iB[i] + iB2[i]) * bounceGain;
		out[i * 4] = enc(l.x); out[i * 4 + 1] = enc(l.y); out[i * 4 + 2] = enc(l.z); out[i * 4 + 3] = instValid[i] ? 255 : 0;
		ni += instValid[i];
	}
	std::fwrite(out.data(), 1, out.size(), o); std::fclose(o);
	if (argc > 6) {
		FILE *d = std::fopen(argv[6], "wb");
		if (d) {
			std::fwrite(vS.data(), sizeof(V3), vS.size(), d); std::fwrite(vB.data(), sizeof(V3), vB.size(), d); std::fwrite(vB2.data(), sizeof(V3), vB2.size(), d);
			std::fwrite(vertBaked.data(), 1, vertBaked.size(), d);
			std::fwrite(iS.data(), sizeof(V3), iS.size(), d); std::fwrite(iB.data(), sizeof(V3), iB.size(), d); std::fwrite(iB2.data(), sizeof(V3), iB2.size(), d);
			std::fclose(d);
		}
	}
	const double n = (double)std::max(nb, 1LL);
	std::printf("{\"seconds\": %.0f, \"threads\": %d, \"rays_per_vertex\": %d, \"rays\": %lld, \"scene_triangles\": %zu, \"vertices\": %u, \"vertices_baked\": %lld, \"placements_baked\": %lld,\n"
		" \"mean_sky_rgb\": [%.4f, %.4f, %.4f], \"mean_bounce_rgb\": [%.4f, %.4f, %.4f]}\n",
		secs(), threads, NR, (long long)rayCount, tris.size(), H.numVerts, nb, ni, sv[0] / n, sv[1] / n, sv[2] / n, bv[0] / n, bv[1] / n, bv[2] / n);
	return 0;
}
