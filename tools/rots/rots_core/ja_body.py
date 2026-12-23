"""The meshes of the game as ordinary player models of Jedi Academy.

Surfaces are named and hung on each other as on Jedi Academy's own models (hips, torso, head, r_arm, r_hand, r_leg ...),
because the game reads from the name of a surface where a blow landed and cuts limbs off by it. Every cut gets a lid.
The points for hilts, holsters and effects are those of Kyle, taken from the user's own copy when the model is made.
"""
import numpy as np

from . import coords, ghoul2, native
from .ja_rest import unit

PARENTS = {'hips': None, 'torso': 'hips', 'head': 'torso', 'r_arm': 'torso', 'l_arm': 'torso', 'r_hand': 'r_arm', 'l_hand': 'l_arm',
           'r_leg': 'hips', 'l_leg': 'hips'}
LEFT_OUT = ('grievousgunh',)       # Grievous's pistol in his hand: Jedi Academy puts its own weapons there
LID = 'models/players/stormtrooper/caps'       # Jedi Academy's own picture of a cut


class Piece:
    """The triangles of one material in one region, as a Part, with the shaders of the skins."""

    def __init__(self, where, part, shaders):
        self.where, self.part, self.shaders = where, part, shaders


def _regions(rest, bones, weights, triangles, names):
    """Number of the region (in names) of every triangle: the one that moves it most."""
    of_bone = np.array([names.index(rest.bones.region(name)) for name in rest.skeleton.names])
    share = np.zeros((len(bones), len(names)))
    for slot in range(4):
        np.add.at(share, (np.arange(len(bones)), of_bone[bones[:, slot]]), weights[:, slot])
    return share[triangles].sum(1).argmax(1)


def pieces(game, body, rest, materials, folder):
    source, out, names = 'meshes\\chars\\' + body, [], list(PARENTS)
    for mesh in native.body_mesh(game, body).meshes:
        if mesh.is_shadow or mesh.name.lower() in LEFT_OUT:
            continue
        for group in mesh.groups:
            triangles = coords.triangles(group.triangles())
            if not len(triangles):
                continue
            shaders = [materials.shader(folder, source, group, variant) for variant in ('', '_duel')]
            old_bones, old_weights = group.skin
            places, normals = coords.points(group.positions), coords.directions(group.normals)
            places, normals = rest.draped(places, normals, old_bones, old_weights)
            bones, weights = rest.skin(places, old_bones, old_weights)
            places, normals = rest.move(places, normals, bones, weights)
            whole = ghoul2.Part(places, normals, group.uvs, bones, weights, triangles)
            where = _regions(rest, old_bones, old_weights, triangles, names)
            for number in np.unique(where):
                part = ghoul2.Part(whole.places, whole.normals, whole.uvs, whole.bones, whole.weights, triangles[where == number])
                out.append(Piece(names[number], ghoul2.weld(part), shaders))
    return out


def lid(all_pieces, inner, outer):
    """The lid of the cut between two regions, seen from the outer one: a fan over the edges that both share. Or None."""
    edges, corners = {}, {}
    for where in (inner, outer):
        found = edges[where] = {}
        for piece in all_pieces:
            if piece.where != where:
                continue
            keys = [tuple(k) for k in piece.part.places.round(2) + 0.0]
            for triangle in piece.part.triangles.tolist():
                for a, b in zip(triangle, triangle[1:] + triangle[:1]):
                    found[keys[a], keys[b]] = True
                    corners.setdefault(keys[a], (piece.part, a))
                    corners.setdefault(keys[b], (piece.part, b))
    shared = [(a, b) for a, b in edges[outer] if (b, a) in edges[inner] or (a, b) in edges[inner]]
    if len(shared) < 3:
        return None
    order = {}
    for edge in shared:
        for corner in edge:
            order.setdefault(corner, len(order))
    picked = [corners[key] for key in order]
    places = np.array([part.places[i] for part, i in picked])
    full = np.zeros((len(picked) + 1, 256))
    for row, (part, i) in enumerate(picked):
        np.add.at(full[row], part.bones[i], part.weights[i])
    full[-1] = full[:-1].mean(0)
    bones = np.argsort(-full, 1, kind='stable')[:, :4]
    weights = np.take_along_axis(full, bones, 1)
    weights /= weights.sum(1, keepdims=True)
    centre = places.mean(0)
    triangles = np.array([(order[b], order[a], len(order)) for a, b in shared])
    places = np.concatenate([places, centre[None]])
    corner = places[triangles]
    normal = np.cross(corner[:, 1] - corner[:, 0], corner[:, 2] - corner[:, 0]).sum(0)
    normal = unit(normal) if np.linalg.norm(normal) > 1e-6 else np.array([0, 0, 1.0])
    flat = np.stack([(places - centre) @ unit(np.cross(normal, [0.3, 0.5, 0.8])), (places - centre) @ normal], 1)
    uvs = 0.5 + 0.1 * np.stack([flat[:, 0], (places - centre) @ unit(np.cross(normal, np.cross(normal, [0.3, 0.5, 0.8])))], 1)
    return ghoul2.Part(places, np.repeat(normal[None], len(places), 0), uvs, np.where(weights > 0, bones, 0), weights, triangles)


def turned_over(part):
    return ghoul2.Part(part.places, -part.normals, part.uvs, part.bones, part.weights, part.triangles[:, [0, 2, 1]])


def tags(kyle, rest):
    """Kyle's points on the joints of this body: [(name, Part)]"""
    out, old = [], rest.humanoid.joints
    for surface in kyle.surfaces:
        if not surface.flags & ghoul2.BOLT:
            continue
        part = surface.lods[0]
        shares, bones = part.weights[:, :, None], part.bones
        places = (shares * (rest.joints[bones] + rest.scales[bones][..., None] * (part.places[:, None] - old[bones]))).sum(1)
        if not np.allclose(places, part.places):       # a tag is a triangle of known shape, so it is moved as a whole
            places = part.places - part.places[2] + places[2]
        out.append((surface.name, ghoul2.Part(places, part.normals, part.uvs, part.bones, part.weights, part.triangles)))
    return out


def build(game, body, rest, kyle, skeleton_path, materials, folder):
    """The .glm of a body, still with one level of detail, and its skins {name: text}."""
    parts = pieces(game, body, rest, materials, folder)
    surfaces, numbers = [native._root_surface()], {}
    skins = {'default': [], 'p2': []}

    def add(name, shaders, part, parent, flags=0):
        surfaces.append(ghoul2.Surface(name, shaders[0], [part], parent, flags))
        for skin, shader in zip(skins, shaders):
            skins[skin].append('%s,%s' % (name, shader))
        return len(surfaces) - 1
    for where, parent in PARENTS.items():
        count = 0
        for piece in sorted((p for p in parts if p.where == where), key=lambda p: -len(p.part.triangles)):
            for part in ghoul2.split(piece.part):
                count += 1
                above = numbers[where] if count > 1 else numbers[parent] if parent else 0
                number = add(where if count == 1 else '%s_%02d' % (where, count), piece.shaders, part, above)
                numbers.setdefault(where, number)
        if where not in numbers:
            raise ghoul2.FormatError('%s has no %s' % (body, where))
    for where, parent in PARENTS.items():
        if parent is None:
            continue
        cut = lid(parts, parent, where)
        if cut is not None:
            add('%s_cap_%s_off' % (where, parent), [LID] * 2, cut, numbers[where], ghoul2.OFF)
            add('%s_cap_%s_off' % (parent, where), [LID] * 2, turned_over(cut), numbers[parent], ghoul2.OFF)
    for name, part in tags(kyle, rest):
        surfaces.append(ghoul2.Surface(name, '[nomaterial]', [part], 0, ghoul2.BOLT))
    if skins['p2'] == skins['default']:
        del skins['p2']
    data = ghoul2.write_glm(folder + '/model.glm', skeleton_path, len(rest.joints), surfaces)
    return data, {name: '\n'.join(lines) + '\n' for name, lines in skins.items()}


# ---------------------------------------------------------------------------------------------------- how much it stretches
def edges_of(model):
    """The visible mesh of a ModelFile: places, bones, weights and its different edges [e, 2]"""
    places, bones, weights, edges, count = [], [], [], [], 0
    for surface in model.surfaces:
        if surface.flags or '_cap_' in surface.name:
            continue
        part = surface.lods[0]
        t = part.triangles + count
        edges.append(np.concatenate([t[:, [0, 1]], t[:, [1, 2]], t[:, [2, 0]]]))
        places.append(part.places), bones.append(part.bones), weights.append(part.weights)
        count += len(part.places)
    return np.concatenate(places), np.concatenate(bones), np.concatenate(weights), np.unique(np.sort(np.concatenate(edges), 1), axis=0)


def skinned(places, bones, weights, final):
    """[frames, vertices, 3] for final [frames, bones, 3, 4]"""
    out = np.zeros((len(final), len(places), 3))
    for slot in range(4):
        m = final[:, bones[:, slot]]
        out += weights[:, slot, None] * ((m[..., :3] @ places[None, :, :, None])[..., 0] + m[..., 3])
    return out


def stretch(model, final, shortest=0.25):
    """Growth of the edges over some frames: {share of edges: units} plus the longest growth and its place.
    Edges are measured in units, not in percent: a crease of short edges at an elbow is no tear."""
    places, bones, weights, edges = edges_of(model)
    rest = np.linalg.norm(places[edges[:, 0]] - places[edges[:, 1]], axis=1)
    edges, rest = edges[rest > shortest], rest[rest > shortest]
    most = np.zeros(len(edges))
    for start in range(0, len(final), 32):
        at = skinned(places, bones, weights, final[start:start + 32])
        most = np.maximum(most, (np.linalg.norm(at[:, edges[:, 0]] - at[:, edges[:, 1]], axis=2) - rest).max(0))
    worst = most.argmax()
    return most, rest, places[edges[worst]], edges
