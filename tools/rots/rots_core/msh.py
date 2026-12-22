"""Character meshes (.msh, magic 0xF8C203A1, versions 0x90012 to 0xA0042 on the disc).

A file holds models; a model holds meshes (Base, head, hair, cape ... and a shadow volume) and one skeleton. A mesh is
cut into groups (one material each) and a group into runs of vertices ("prims"), each with its own bone palette.

Left-handed, Y up, +Z forward, +X is the character's right. Row vectors: v' = v * M, translation in the last row.
"""
import numpy as np

from .common import FormatError, Reader, cstr

MAGIC = 0xF8C203A1
SHADOW = 'shadow_xbox'
# positions of the attribute offsets in the vertex format: 0 position, 1 normal, 2 colour without skin, 3 texture
# coordinates, 6 weights, 7 bone slots, 10 colour with skin; 0xFF = not there
_POSITION, _NORMAL, _COLOUR, _UV, _WEIGHTS, _BONES, _SKIN_COLOUR = 0, 1, 2, 3, 6, 7, 10


class Bone:
    __slots__ = ('name', 'parent', 'inverse_bind')

    def __init__(self, name, parent, inverse_bind):
        self.name, self.parent, self.inverse_bind = name, parent, inverse_bind


class Layer:
    """One texture of a material. texture is a name relative to the folder of the mesh, or None."""
    __slots__ = ('strength', 'numbers', 'texture')

    def __init__(self, strength, numbers, texture):
        self.strength, self.numbers, self.texture = strength, numbers, texture


class Prim:
    __slots__ = ('palette', 'indices', 'is_strip', 'vertex_count', 'triangle_count')

    def triangles(self):
        """Triangles as indices into the vertices of the group, stored winding kept."""
        index = self.indices
        if not self.is_strip:
            return index[:len(index) // 3 * 3].reshape(-1, 3).copy()
        if len(index) < 3:
            return np.zeros((0, 3), np.int64)
        tris = np.stack([index[:-2], index[1:-1], index[2:]], 1)
        tris[1::2] = tris[1::2][:, [0, 2, 1]]
        return tris[(tris[:, 0] != tris[:, 1]) & (tris[:, 1] != tris[:, 2]) & (tris[:, 0] != tris[:, 2])]


class Group:
    """One material of a mesh with its vertices."""

    def _floats(self, offset, count):
        return np.frombuffer(self.vertices[:, offset:offset + 4 * count].tobytes(), '<f4').reshape(-1, count).astype(float)

    def _offset(self, attribute):
        offset = self.offsets[attribute]
        return None if offset == 0xFF else offset

    @property
    def count(self):
        return len(self.vertices)

    @property
    def positions(self):
        return self._floats(self._offset(_POSITION), 3)

    @property
    def normals(self):
        offset = self._offset(_NORMAL)
        if offset is None:
            return None
        normals = self.vertices[:, offset:offset + 3] / 127.5 - 1
        return normals / np.maximum(np.linalg.norm(normals, axis=1, keepdims=True), 1e-9)

    @property
    def uvs(self):
        offset = self._offset(_UV)
        return None if offset is None else self._floats(offset, 2)

    @property
    def colours(self):
        """[n, 4] bytes as stored (blue, green, red, alpha), or None."""
        offset = self._offset(_SKIN_COLOUR)
        if offset is None:
            offset = self._offset(_COLOUR)
        return None if offset is None else self.vertices[:, offset:offset + 4].copy()

    @property
    def skin(self):
        """(bone numbers [n, 4], weights [n, 4] that add up to 1), or None for a part without a skin."""
        weights_at, bones_at = self._offset(_WEIGHTS), self._offset(_BONES)
        if weights_at is None or bones_at is None:
            return None
        weights = self.vertices[:, weights_at:weights_at + 4].astype(float)
        slots = self.vertices[:, bones_at:bones_at + 4].astype(np.int64)
        bones, start = np.zeros_like(slots), 0
        for prim in self.prims:                        # every prim owns its own run of vertices and its own palette
            run = slice(start, start + prim.vertex_count)
            slot = slots[run]
            if len(slot) and (slot % 3).any():         # a slot counts vertex shader registers, three for a matrix
                raise FormatError('a bone slot is not a multiple of 3')
            slot = slot // 3
            used = weights[run] > 0
            if len(slot) and (slot[used] >= len(prim.palette)).any():
                raise FormatError('a bone slot lies outside its palette')
            bones[run] = prim.palette[np.minimum(slot, max(len(prim.palette) - 1, 0))] if len(prim.palette) else 0
            start += prim.vertex_count
        return np.where(weights > 0, bones, 0), weights / np.maximum(weights.sum(1, keepdims=True), 1)

    def triangles(self):
        found = [prim.triangles() for prim in self.prims]
        return np.concatenate(found) if found else np.zeros((0, 3), np.int64)


class Mesh:
    @property
    def is_shadow(self):
        return self.name.lower() == SHADOW


class Model:
    pass


class MeshFile:
    def __init__(self, data, name='mesh'):
        r = Reader(data, 0, name)
        magic = r.value('I')
        if magic != MAGIC:
            r.fail('no character mesh (magic %08x)' % magic)
        self.name, self.version = name, r.value('I')
        self.header = r.array(lambda: (r.text(), r.array(r.text)))
        self.models = r.array(lambda: _model(r, self.version))
        for model in self.models:
            model.mesh_flags = [r.value('I') for _ in model.meshes] if self.version >= 0x5202F else []
        if r.left():
            r.fail('%d bytes too many' % r.left())


def is_mesh(data):
    """Some .msh names hold a small stub without a mesh."""
    return len(data) >= 8 and int.from_bytes(data[:4], 'little') == MAGIC


def _model(r, version):
    model = Model()
    model.name, model.word = r.text(), r.value('I')
    model.meshes = r.array(lambda: _mesh(r, version))

    def bone():
        name, matrix = cstr(r.raw(32)), np.array(r.values('12f')).reshape(4, 3)
        return Bone(name, r.value('h'), matrix)
    model.bones = r.array(bone, 256)
    for i, item in enumerate(model.bones):
        if not -1 <= item.parent < max(i, 1):
            r.fail('bone %s stands before its parent' % item.name)
    model.matrix = np.array(r.values('12f')).reshape(4, 3)
    model.matrix2 = np.array(r.values('12f')).reshape(4, 3) if version >= 0x9000F else None
    model.numbers = r.array(lambda: r.value('I')) if version >= 0x52030 else []
    return model


def _names(r):
    _, _, used = r.values('3I')
    offsets, text = r.array(lambda: r.value('I')), r.raw(used)
    return [cstr(text[o:]) for o in offsets]


def _mesh(r, version):
    mesh = Mesh()
    mesh.name, mesh.centre, mesh.radius = cstr(r.raw(32)), r.values('3f'), r.value('f')
    mesh.words, mesh.colour, mesh.triangle_count, _ = r.values('4I'), r.value('I'), r.value('i'), r.value('I')
    if not r.value('I'):
        r.fail('old mesh body, which no known file uses')
    if r.count():
        r.fail('unexpected data in an array that is always empty')
    raw = r.array(lambda: _group(r, version))
    mesh.textures, mesh.materials = _names(r), _names(r)
    if r.count():
        r.fail('embedded pictures, which no known file has')
    r.array(lambda: r.raw(56))                         # how the console draws it: nothing to import
    mesh.box = np.array(r.values('6f')).reshape(2, 3)
    if r.value('I') and version >= 0x52049:
        r.array(lambda: r.values('2I'))
        r.values('6f')
    r.value('I')
    if version >= 0x90007:
        r.value('I')
    mesh.groups = []
    for number, (group, layers) in enumerate(raw):
        group.number, group.layers = number, []
        for strength, numbers, texture in layers:
            if texture > len(mesh.textures):
                r.fail('texture %d of %d' % (texture, len(mesh.textures)))
            group.layers.append(Layer(strength, numbers, mesh.textures[texture - 1] if texture else None))
        mesh.groups.append(group)
    return mesh


def _group(r, version):
    group = Group()
    group.flags, group.colour, group.f1, group.f2, group.byte, group.shader = r.values('IIffBI')
    layers = []
    for _ in range(4):
        numbers = r.values('B4hI')
        layers.append((numbers[0], numbers[1:5], numbers[5]))
    group.offsets, group.vertices, group.prims = bytes([0xFF] * 11), np.zeros((0, 1), np.uint8), []
    if r.value('I'):
        fmt = r.raw(35)
        stride, count = fmt[0x22], r.value('i')
        if not 12 <= stride <= 128 or not 0 <= count <= 1 << 16:
            r.fail('%d vertices of %d bytes' % (count, stride))
        group.offsets = fmt[0x16:0x21]
        group.vertices = np.frombuffer(r.raw(count * stride), np.uint8).reshape(count, stride)
        group.prims = r.array(lambda: _prim(r, version, count))
        if sum(p.vertex_count for p in group.prims) != count:
            r.fail('the runs of vertices do not add up to %d' % count)
    return group, layers


def _prim(r, version, vertices):
    prim = Prim()
    prim.palette = np.array(r.array(lambda: r.value('H'), 256), np.int64)
    count = r.count()
    prim.indices = np.frombuffer(r.raw(2 * count), '<u2').astype(np.int64)
    if count and prim.indices.max() >= vertices:
        r.fail('a triangle uses vertex %d of %d' % (prim.indices.max(), vertices))
    prim.is_strip, _, prim.vertex_count = r.values('IIH')
    prim.triangle_count = r.value('h') if version >= 0x9001C else None
    if version > 0x90014:
        r.value('I')
    return prim
