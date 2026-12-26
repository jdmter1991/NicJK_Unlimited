"""Jedi Academy's model format Ghoul2: skeletons with animations (.gla) and meshes (.glm), read and written.

The layouts follow codemp/rd-common/mdx_format.h of this repository, the way of packing matcomp.cpp and tr_ghoul2.cpp.
Matrices here are 3x4 for COLUMN vectors as in the engine: v' = M[:, :3] @ v + M[:, 3].

  final[b] = final[parent] * anim[b]     moves a vertex from the base pose to its place   (anim is what a .gla stores)
  world[b] = final[b] * base[b]          the place of the bone itself (what a bolt on a bone returns)
"""
import struct

import numpy as np

from .common import FormatError, cstr

VERSION = 6
GLA, GLM = b'2LGA', b'2LGM'
MAX_NAME = 63
MAX_BONES = 32             # a surface may use so many bones
MAX_VERTICES = 999         # and has to stay below SHADER_MAX_VERTEXES and SHADER_MAX_INDEXES of the renderers
MAX_TRIANGLES = 1999
ALWAYS_TRANSFORM = 1       # bone flag
BOLT, OFF = 1, 2           # surface flags
TURN_AT_JOINT = 0x100      # bone flag of NicJK: between two frames the bone turns about its joint (g2_bonemix.h)
_GLM_HEAD = 164
_VERTEX = np.dtype([('normal', '<f4', 3), ('place', '<f4', 3), ('packed', '<u4'), ('weights', 'u1', 4)])


# ------------------------------------------------------------------------------------------------------------- matrices
def from_rows(matrices):
    """[..., 4, 4] matrices for row vectors -> [..., 3, 4] for column vectors."""
    return np.swapaxes(np.asarray(matrices, float), -1, -2)[..., :3, :]


def multiply(a, b):
    out = np.empty(np.broadcast_shapes(a.shape, b.shape))
    out[..., :3] = a[..., :3] @ b[..., :3]
    out[..., 3] = (a[..., :3] @ b[..., 3:])[..., 0] + a[..., 3]
    return out


def invert(m):
    out = np.empty_like(m)
    out[..., :3] = np.linalg.inv(m[..., :3])
    out[..., 3] = -(out[..., :3] @ m[..., 3:])[..., 0]
    return out


def quaternions(m):
    """[..., 3, 3] rotations for column vectors -> [..., 4] w x y z with w >= 0."""
    m = np.asarray(m, float)
    trace = m[..., 0, 0] + m[..., 1, 1] + m[..., 2, 2]
    # four ways to find a quaternion, one of them is always far from a division by zero
    squares = np.stack([1 + trace] + [1 + 2 * m[..., i, i] - trace for i in range(3)], -1)
    best = squares.argmax(-1)
    a, b, c = m[..., 2, 1] - m[..., 1, 2], m[..., 0, 2] - m[..., 2, 0], m[..., 1, 0] - m[..., 0, 1]
    d, e, f = m[..., 1, 0] + m[..., 0, 1], m[..., 0, 2] + m[..., 2, 0], m[..., 2, 1] + m[..., 1, 2]
    s = [squares[..., i] for i in range(4)]
    ways = np.stack([np.stack([s[0], a, b, c], -1), np.stack([a, s[1], d, e], -1),
                     np.stack([b, d, s[2], f], -1), np.stack([c, e, f, s[3]], -1)], -2)
    q = np.take_along_axis(ways, best[..., None, None], -2)[..., 0, :]
    q = q / np.linalg.norm(q, axis=-1, keepdims=True)
    return np.where(q[..., :1] < 0, -q, q)


def _rotations(q):
    """As the engine unpacks them, without making the length 1."""
    w, x, y, z = np.moveaxis(q, -1, 0)
    m = np.empty(q.shape[:-1] + (3, 3))
    m[..., 0, 0], m[..., 0, 1], m[..., 0, 2] = 1 - 2 * (y * y + z * z), 2 * (x * y - w * z), 2 * (x * z + w * y)
    m[..., 1, 0], m[..., 1, 1], m[..., 1, 2] = 2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x)
    m[..., 2, 0], m[..., 2, 1], m[..., 2, 2] = 2 * (x * z - w * y), 2 * (y * z + w * x), 1 - 2 * (x * x + y * y)
    return m


def pack(matrices):
    """[..., 3, 4] -> [..., 7] u16. Turns keep 1/16383, places 1/64 of a unit and stay within +-512."""
    place = np.rint((matrices[..., 3] + 512) * 64)
    if place.size and (place.min() < 0 or place.max() > 65535):
        raise FormatError('a bone moves %.0f units away; a .gla holds +-512' % abs(matrices[..., 3]).max())
    turn = np.rint((quaternions(matrices[..., :3]) + 2) * 16383)
    return np.concatenate([turn, place], -1).astype('<u2')


def unpack(values):
    values = np.asarray(values, float)
    out = np.empty(values.shape[:-1] + (3, 4))
    out[..., :3], out[..., 3] = _rotations(values[..., :4] / 16383 - 2), values[..., 4:] / 64 - 512
    return out


def steps(parents):
    """The bones in groups: first those without a parent, then their children and so on. The files of Jedi Academy do not
    always store a parent before its children."""
    out, done = [], {-1}
    left = list(range(len(parents)))
    while left:
        ready = [i for i in left if parents[i] in done]
        if not ready:
            raise FormatError('bones hang on each other in a circle')
        out.append(np.array(ready))
        done.update(ready)
        left = [i for i in left if i not in done]
    return out


def pack_frames(parents, final):
    """final [frames, bones, 3, 4]: what moves a vertex from the base pose to its place -> [frames, bones, 7] u16.

    Every bone is measured from its parent as the engine will unpack it, so the errors of packing do not add up."""
    final, parents = np.asarray(final, float), np.array(parents)
    packed, real = np.empty(final.shape[:2] + (7,), '<u2'), np.empty_like(final)
    for number, bones in enumerate(steps(parents)):
        above = real[:, parents[bones]] if number else None
        packed[:, bones] = pack(multiply(invert(above), final[:, bones]) if number else final[:, bones])
        real[:, bones] = unpack(packed[:, bones])
        if number:
            real[:, bones] = multiply(above, real[:, bones])
    return packed


def _pool(rows):
    """The different rows of [n, 7] u16 and the number of each row in them."""
    rows = np.ascontiguousarray(rows, '<u2')
    wide = np.zeros((len(rows), 8), '<u2')
    wide[:, :7] = rows
    wide = wide.view('<u8')
    # numbers are sorted far faster than rows; should two rows ever get the same number, the slow way is taken
    key = wide[:, 0] * np.uint64(0x9E3779B97F4A7C15) ^ wide[:, 1] * np.uint64(0xC2B2AE3D27D4EB4F)
    _, first, index = np.unique(key, return_index=True, return_inverse=True)
    if (rows[first][index] == rows).all():
        return rows[first], index
    pool, index = np.unique(rows.view('V14').ravel(), return_inverse=True)
    return pool.view('<u2').reshape(-1, 7), index


# ------------------------------------------------------------------------------------------------------------ skeletons
# G2BONEFLAG_TURNFROM. Older clients ignore this new bit and keep JA's
# matrix interpolation. The upper 16 bits are the first frame in the new set.
TURN_FROM = 0x200


def joint_suffix(flags, first):
    """Preserve stock flags and restrict joint interpolation to the appended range."""
    if not 0 < first < 65536 or flags & ~(TURN_AT_JOINT | 1):
        raise ValueError("Invalid joint interpolation range or existing flag")
    return (flags & ~TURN_AT_JOINT) | TURN_FROM | (first << 16)


def _joint_mix(a, b, weight, base):
    """Turn about each bone's bind joint, following G2_MixAtJoint."""
    w = weight[:, None, None]
    qa, qb = (quaternions(v[..., :3]) for v in (a, b))
    dot = np.sum(qa * qb, axis=-1, keepdims=True)
    qb = np.where(dot < 0, -qb, qb)
    ang = np.arccos(np.minimum(1, abs(dot)))
    den = np.maximum(1e-12, np.sin(ang))
    wa = np.where(abs(dot) < .999, np.sin((1 - w) * ang) / den, 1 - w)
    wb = np.where(abs(dot) < .999, np.sin(w * ang) / den, w)
    q = qa * wa + qb * wb
    turn = _rotations(q / np.linalg.norm(q, axis=-1, keepdims=True))
    place = (1 - w) * multiply(a, base)[..., 3] + w * multiply(b, base)[..., 3]
    return np.concatenate([turn, place[..., None] - turn @ base[..., 3:]], axis=-1)


def sampled_pose(model, frames, tracked=None):
    """Ghoul2 pose between consecutive keys in one clip, before cross-fading.

    Return the skin transforms of the requested bones in the requested order.
    Use the original local-matrix mix on JA spans. The full parent chain
    matters even when only a hand and a foot are requested.
    """
    if tracked is None:
        tracked = range(len(model.names))
    use = set(tracked)
    for i in tracked:
        while model.parents[i] != -1:
            i = model.parents[i]
            use.add(i)
    order = sorted(use)
    index = {n: i for i, n in enumerate(order)}
    parents = np.array([index.get(model.parents[i], -1) for i in order])
    rows = np.asarray(frames, dtype=float)
    if (rows.ndim != 1 or not np.isfinite(rows).all() or
            np.any(rows < 0) or np.any(rows > len(model.packed) - 1)):
        raise ValueError("Invalid fractional GLA frame")
    first = np.floor(rows).astype(int)
    a = unpack(model.packed[first[:, None], order])
    between = np.flatnonzero(rows != first)
    if len(between):
        key = first[between]
        part = rows[between] - key
        w = part[:, None, None, None]
        start, end = a[between], unpack(model.packed[key[:, None] + 1, order])
        flags = np.asarray(model.flags, dtype=np.uint32)[order]
        minimum = flags >> 16
        joint = ((flags & TURN_AT_JOINT) != 0) | (((flags & TURN_FROM) != 0) &
                 (minimum > 0) & (key[:, None] >= minimum))
        a[between] = (1 - w) * start + w * end
        if joint.any():
            rotated = _joint_mix(start, end, part, model.base[order])
            a[between] = np.where(joint[..., None, None], rotated, a[between])
    for bones in steps(parents)[1:]:
        a[:, bones] = multiply(a[:, parents[bones]], a[:, bones])
    return a[:, [index[i] for i in tracked]]


class SkeletonFile:
    """names, parents, flags, base [bones, 3, 4], packed [frames, bones, 7] u16, scale, name (path without .gla)"""

    def __init__(self, name, names, parents, base, packed, scale=1.0, flags=None):
        self.name, self.names, self.parents, self.scale = name, list(names), list(parents), scale
        self.base, self.packed = np.asarray(base, '<f4').astype(float), packed
        self.flags = list(flags) if flags is not None else [0] * len(self.names)

    @classmethod
    def from_final(cls, name, names, parents, base, final, scale=1.0, flags=None):
        """final [frames, bones, 3, 4]: what moves a vertex from the base pose to its place in each frame.

        Every bone is measured from its parent as the engine will unpack it, so the errors of packing do not add up."""
        return cls(name, names, parents, base, pack_frames(parents, final), scale, flags)

    def final(self, frames=slice(None)):
        """What the engine makes of the frames: [frames, bones, 3, 4]."""
        anim, parents = unpack(self.packed[frames]), np.array(self.parents)
        for bones in steps(self.parents)[1:]:
            anim[:, bones] = multiply(anim[:, parents[bones]], anim[:, bones])
        return anim

    def world(self, frames=slice(None)):
        return multiply(self.final(frames), self.base[None])

    def write(self):
        count = len(self.names)
        if not (len(self.parents) == len(self.flags) == len(self.base) == self.packed.shape[1] == count):
            raise FormatError('%s: the lists of bones have different lengths' % self.name)
        steps(self.parents)
        children = [[] for _ in range(count)]
        for i, parent in enumerate(self.parents):
            if parent >= 0:
                children[parent].append(i)
        bones, offsets, inverse = b'', [], invert(self.base)
        for i in range(count):
            offsets.append(4 * count + len(bones))
            bones += _name(self.names[i]) + struct.pack('<Ii', self.flags[i], self.parents[i]) + \
                self.base[i].astype('<f4').tobytes() + inverse[i].astype('<f4').tobytes() + \
                struct.pack('<i%di' % len(children[i]), len(children[i]), *children[i])
        pool, index = _pool(self.packed.reshape(-1, 7))
        if len(pool) >= 1 << 24:
            raise FormatError('%s: %d different bone matrices, a .gla holds 16 million' % (self.name, len(pool)))
        index = index.astype('<u4').view(np.uint8).reshape(-1, 4)[:, :3].tobytes()
        frames_at = 100 + 4 * count + len(bones)
        gap = -(frames_at + len(index)) % 4
        pool_at = frames_at + len(index) + gap
        head = GLA + struct.pack('<i', VERSION) + _name(self.name) + \
            struct.pack('<f6i', self.scale, len(self.packed), frames_at, count, pool_at, 100 + 4 * count, pool_at + 14 * len(pool))
        return b''.join([head, struct.pack('<%di' % count, *offsets), bones, index, bytes(gap), pool.tobytes()])

    @classmethod
    def read(cls, data):
        if data[:4] != GLA or struct.unpack_from('<i', data, 4)[0] != VERSION:
            raise FormatError('no .gla of version 6')
        scale, frames, frames_at, count, pool_at, _, end = struct.unpack_from('<f6i', data, 72)
        if end != len(data):
            raise FormatError('%d bytes, %d expected' % (len(data), end))
        names, parents, flags, base = [], [], [], []
        for at in struct.unpack_from('<%di' % count, data, 100):
            flag, parent = struct.unpack_from('<Ii', data, 100 + at + 64)
            names.append(cstr(data[100 + at:164 + at]))
            flags.append(flag)
            parents.append(parent)
            base.append(np.frombuffer(data, '<f4', 12, 172 + at).reshape(3, 4))
        raw = np.frombuffer(data, np.uint8, 3 * frames * count, frames_at).reshape(-1, 3).astype(np.uint32)
        index = raw[:, 0] | raw[:, 1] << 8 | raw[:, 2] << 16
        pool = np.frombuffer(data, '<u2', (end - pool_at) // 14 * 7, pool_at).reshape(-1, 7)
        return cls(cstr(data[8:72]), names, parents, np.array(base), pool[index].reshape(frames, count, 7), scale, flags)


def _name(text):
    raw = text.encode('latin1')
    if len(raw) > MAX_NAME:
        raise FormatError('%s: names may have %d characters' % (text, MAX_NAME))
    return raw.ljust(64, b'\0')


# --------------------------------------------------------------------------------------------------------------- meshes
class Part:
    """The vertices of one surface at one level of detail. bones are numbers of the skeleton, [n, 4] like weights."""

    def __init__(self, places, normals, uvs, bones, weights, triangles):
        self.places, self.normals = np.asarray(places, float), np.asarray(normals, float)
        self.uvs, self.bones = np.asarray(uvs, float), np.asarray(bones, np.int64)
        self.weights, self.triangles = np.asarray(weights, float), np.asarray(triangles, np.int64).reshape(-1, 3)

    def take(self, vertices, triangles):
        return Part(self.places[vertices], self.normals[vertices], self.uvs[vertices], self.bones[vertices],
                    self.weights[vertices], triangles)

    def used_bones(self):
        return np.unique(self.bones[self.weights > 0])


class Surface:
    """name, shader (path of the texture without its ending), flags, parent (number), lods (list of Part)"""

    def __init__(self, name, shader, lods, parent=0, flags=0):
        self.name, self.shader, self.lods, self.parent, self.flags = name, shader, lods, parent, flags


def tag(name, matrix, bone, levels, parent=0):
    """A bolt: a triangle from which the engine reads back the matrix [3, 4] (G2_ProcessSurfaceBolt2)."""
    x, y, origin = matrix[:, 0], matrix[:, 1], matrix[:, 3]
    places = [origin + 2 * x, origin + 2 * x + 4 * y, origin]
    part = Part(places, [matrix[:, 2]] * 3, np.zeros((3, 2)), [[bone, 0, 0, 0]] * 3, [[1, 0, 0, 0]] * 3, [[0, 1, 2]])
    return Surface(name, '[nomaterial]', [part] * levels, parent, BOLT)


def weld(part):
    """Joins vertices that are equal in everything, and drops unused ones and triangles without a surface."""
    key = np.concatenate([part.places.round(4), part.normals.round(3), part.uvs.round(5), part.bones, part.weights.round(3)], 1)
    _, first, index = np.unique(key + 0.0, axis=0, return_index=True, return_inverse=True)
    tris = first[index.reshape(-1)[part.triangles]]
    tris = tris[(tris[:, 0] != tris[:, 1]) & (tris[:, 1] != tris[:, 2]) & (tris[:, 0] != tris[:, 2])]
    used, tris = np.unique(tris, return_inverse=True)
    return part.take(used, tris.reshape(-1, 3))


def split(part):
    """Cuts a part into pieces that keep the limits of a surface. The order of the triangles is kept."""
    pieces, vertices, bones, tris = [], {}, set(), []

    def close():
        order = np.fromiter(vertices, np.int64, len(vertices))
        pieces.append(part.take(order, tris))
    needs = [frozenset(b[w > 0].tolist()) for b, w in zip(part.bones, part.weights)]
    for triangle in part.triangles.tolist():
        need = needs[triangle[0]] | needs[triangle[1]] | needs[triangle[2]]
        new = sum(v not in vertices for v in set(triangle))
        if tris and (len(vertices) + new > MAX_VERTICES or len(tris) >= MAX_TRIANGLES or len(bones | need) > MAX_BONES):
            close()
            vertices, bones, tris = {}, set(), []
        bones |= need
        tris.append([vertices.setdefault(v, len(vertices)) for v in triangle])
    if tris:
        close()
    return pieces


def _pack_weights(slots, weights):
    """The engine reads each weight but the last as 10 bits / 1023; the last one is the rest up to 1."""
    order = np.argsort(-weights, axis=1, kind='stable')
    slots, weights = np.take_along_axis(slots, order, 1), np.take_along_axis(weights, order, 1)
    whole = np.rint(weights / weights.sum(1, keepdims=True) * 1023).astype(np.int64)
    whole[:, 0] += 1023 - whole.sum(1)
    count = (whole > 0).sum(1)
    packed = (count - 1) << 30
    for i in range(4):
        used = i < count
        packed |= np.where(used, slots[:, i] << 5 * i | (whole[:, i] >> 8 & 3) << 20 + 2 * i, 0)
    return packed.astype('<u4'), (whole & 255).astype('u1')


def _surface_bytes(part, number, position):
    bones = part.used_bones()
    if len(part.places) > MAX_VERTICES or len(part.triangles) > MAX_TRIANGLES or len(bones) > MAX_BONES:
        raise FormatError('surface %d has %d vertices, %d triangles and %d bones' % (number, len(part.places), len(part.triangles), len(bones)))
    slots = np.where(part.weights > 0, np.searchsorted(bones, part.bones).clip(0, max(len(bones) - 1, 0)), 0)
    vertices = np.zeros(len(part.places), _VERTEX)
    vertices['normal'], vertices['place'] = part.normals, part.places
    vertices['packed'], vertices['weights'] = _pack_weights(slots, part.weights)
    body = part.triangles.astype('<i4').tobytes() + vertices.tobytes() + part.uvs.astype('<f4').tobytes()
    vertices_at, bones_at = 40 + 12 * len(part.triangles), 40 + len(body)
    head = struct.pack('<10i', 0, number, -position, len(part.places), vertices_at, len(part.triangles), 40, len(bones),
                       bones_at, bones_at + 4 * len(bones))
    return head + body + bones.astype('<i4').tobytes()


def write_glm(name, skeleton, bone_count, surfaces):
    """name and skeleton: paths, the first with .glm, the second without .gla."""
    count, levels = len(surfaces), len(surfaces[0].lods)
    lower = [s.name.lower() for s in surfaces]
    if len(set(lower)) != count:
        raise FormatError(name + ': two surfaces have the same name')
    if any(len(s.lods) != levels for s in surfaces):
        raise FormatError(name + ': a surface lacks a level of detail')
    if surfaces[0].parent != -1 or any(not 0 <= s.parent < i for i, s in enumerate(surfaces) if i):
        raise FormatError(name + ': the first surface has to be the root and parents have to come first')
    children = [[i for i, s in enumerate(surfaces) if s.parent == n] for n in range(count)]
    tree, offsets = b'', []
    for surface, below in zip(surfaces, children):
        offsets.append(4 * count + len(tree))
        tree += _name(surface.name) + struct.pack('<I', surface.flags) + _name(surface.shader) + \
            struct.pack('<iii%di' % len(below), 0, surface.parent, len(below), *below)
    levels_at, body = _GLM_HEAD + 4 * count + len(tree), b''
    for level in range(levels):
        table = levels_at + len(body) + 4
        parts, places = b'', []
        for number, surface in enumerate(surfaces):
            places.append(4 * count + len(parts))
            parts += _surface_bytes(surface.lods[level], number, table + places[-1])
        body += struct.pack('<i%di' % count, 4 + 4 * count + len(parts), *places) + parts
    head = GLM + struct.pack('<i', VERSION) + _name(name) + _name(skeleton) + \
        struct.pack('<7i', 0, bone_count, levels, levels_at, count, _GLM_HEAD + 4 * count, levels_at + len(body))
    return head + struct.pack('<%di' % count, *offsets) + tree + body


class ModelFile:
    """A .glm: name, skeleton (path without .gla), bone_count, surfaces."""

    def __init__(self, data):
        if data[:4] != GLM or struct.unpack_from('<i', data, 4)[0] != VERSION:
            raise FormatError('no .glm of version 6')
        self.name, self.skeleton = cstr(data[8:72]), cstr(data[72:136])
        _, self.bone_count, levels, at, count, _, end = struct.unpack_from('<7i', data, 136)
        if end != len(data):
            raise FormatError('%d bytes, %d expected' % (len(data), end))
        self.surfaces = []
        for offset in struct.unpack_from('<%di' % count, data, _GLM_HEAD):
            offset += _GLM_HEAD
            _, parent, _ = struct.unpack_from('<3i', data, offset + 132)
            self.surfaces.append(Surface(cstr(data[offset:offset + 64]), cstr(data[offset + 68:offset + 132]), [], parent,
                                         struct.unpack_from('<I', data, offset + 64)[0]))
        for _ in range(levels):
            size = struct.unpack_from('<i', data, at)[0]
            for surface, offset in zip(self.surfaces, struct.unpack_from('<%di' % count, data, at + 4)):
                surface.lods.append(_read_surface(data, at + 4 + offset))
            at += size


def _read_surface(data, at):
    _, _, _, count, vertices_at, triangles, triangles_at, bones, bones_at, _ = struct.unpack_from('<10i', data, at)
    vertices = np.frombuffer(data, _VERTEX, count, at + vertices_at)
    uvs = np.frombuffer(data, '<f4', 2 * count, at + vertices_at + 32 * count).reshape(-1, 2)
    names = np.frombuffer(data, '<i4', bones, at + bones_at)
    packed = vertices['packed'].astype(np.int64)
    used = np.arange(4) <= (packed >> 30)[:, None]
    slots = packed[:, None] >> 5 * np.arange(4) & 31
    weights = (vertices['weights'] | (packed[:, None] >> 12 + 2 * np.arange(4) & 0x300)) / 1023.0
    last = packed >> 30
    rows = np.arange(count)
    weights = np.where(used, weights, 0)
    weights[rows, last] = 0
    weights[rows, last] = 1 - weights.sum(1)
    if bones and used.any() and (slots[used] >= bones).any():
        raise FormatError('a vertex uses a bone that its surface does not list')
    indices = np.frombuffer(data, '<i4', 3 * triangles, at + triangles_at)
    return Part(vertices['place'], vertices['normal'], uvs, np.where(used, names[np.minimum(slots, max(bones - 1, 0))], 0) if bones else slots * 0,
                weights, indices)


def bolt_matrix(part, final):
    """What G2_ProcessSurfaceBolt2 makes of a tag: [3, 4]. final [bones, 3, 4] of one frame."""
    p = [sum(w * (final[b][:, :3] @ v + final[b][:, 3]) for b, w in zip(bones, weights) if w > 0)
         for v, bones, weights in zip(part.places, part.bones, part.weights)]
    unit = lambda v: v / np.linalg.norm(v)
    long, short = p[1] - p[0], p[0] - p[2]
    y, x = unit(long), unit(short)
    y = unit(y - (y @ x) * x)
    return np.stack([x, y, -unit(np.cross(long, short)), p[2]], 1)
