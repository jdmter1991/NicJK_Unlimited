"""The picture by which the user judges a ported model before anything is written.

  1st row  the original as its author built it: front, side, back
  2nd row  the result, standing ready with its hilt: front, side, back
  3rd row  the result in three fighting frames
  4th row  the original character of the class in the same frames"""
import numpy as np

from . import ghoul2, native, port_bones, port_convert, port_look, port_view
from .port_check import FLOOR
from .port_fit import carry
from .port_source import Look

SIZE = 300, 380
BLADES = {'blue': (0.45, 0.6, 1.3), 'green': (0.45, 1.3, 0.5), 'red': (1.35, 0.4, 0.35), 'purple': (1.0, 0.5, 1.3)}
VIEWS = ((0, 'front'), (90, 'side'), (180, 'back'))


class Wardrobe:
    """Textures of a source model for one skin, read once."""

    def __init__(self, source, skin=None):
        self.source, self.textures = source, {}
        self.lines = {name.lower(): shader for name, shader in (skin or source.default_skin())}

    def worn(self, surface):
        """(texture, cut, two_sided) or None for a surface that is not drawn."""
        if port_convert.is_tag(surface) or surface.flags & ghoul2.OFF or not len(surface.lods[0].triangles):
            return None
        shader = self.lines.get(surface.name.lower(), surface.shader)
        if shader == '*off' or surface.name.lower().endswith('_off'):
            return None
        if shader not in self.textures:
            look = Look(self.source.files, shader)
            texture = port_view.picture(self.source.files.read(look.pictures[0])) if look.pictures else None
            self.textures[shader] = None if look.nothing else (texture, look.cut or look.blend, look.two_sided)
        return self.textures[shader]

    def pieces(self, surfaces, final=None):
        """What is drawn. final [bones, 3, 4]: a frame, or None for the mesh as it is."""
        out = []
        for surface in surfaces:
            worn = self.worn(surface)
            if worn:
                part = surface.lods[0]
                places, normals = (part.places, part.normals) if final is None else carry(part.places, part.normals, final, part.bones, part.weights)
                out.append(port_view.Piece(places, normals, part.uvs, part.triangles, *worn))
        return out


class Hilts:
    """The hilts of a class, drawn in its hands."""

    def __init__(self, target):
        self.items, body = [], native.BODIES[target.fighter.body]
        hands = [n for n in ('weapon_R', 'weapon_L', 'weapon_B_R', 'weapon_B_L') if n in target.number]
        made = {}
        for bone, (hilt, colour) in zip(hands, body.hilts):
            if hilt not in made:
                materials = native.Materials(target.game)
                data, lengths = native.build_hilt(target.game, hilt, materials)
                made[hilt] = self._pieces(ghoul2.ModelFile(data), materials), lengths
            pieces, lengths = made[hilt]
            self.items.append((target.number[bone], pieces[0], pieces[1], lengths, BLADES.get(colour, (1, 1, 1))))

    @staticmethod
    def _pieces(model, materials):
        solid, blades = [], []
        for surface in model.surfaces:
            part = surface.lods[0]
            if surface.name.startswith('*blade'):
                blades.append(ghoul2.bolt_matrix(part, np.eye(4)[None, :3]))
            elif not surface.flags:
                script = materials.shaders.get(surface.shader, '')
                path = next((w for w in script.split() if w + '.png' in materials.files and w.startswith('models/')), None)
                texture = port_view.picture(materials.files[path + '.png']) if path else None
                solid.append(port_view.Piece(part.places, part.normals, part.uvs, part.triangles, texture))
        return solid, blades

    def drawn(self, world):
        """(pieces, lines) for the renderer. world [bones, 3, 4] of a frame."""
        pieces, lines = [], []
        for bone, solid, blades, lengths, colour in self.items:
            m = world[bone]
            pieces += [p.moved(p.places @ m[:, :3].T + m[:, 3], p.normals @ m[:, :3].T) for p in solid]
            for blade, length in zip(blades, lengths):
                start = m[:, :3] @ blade[:, 3] + m[:, 3]
                lines.append((start, start - m[:, :3] @ blade[:, 0] * length, colour, 0.55))         # a blade runs along -X of its tag
        return pieces, lines


def _grey(parts, final):
    return [port_view.Piece(*carry(p.places, p.normals, final, p.bones, p.weights), p.uvs, p.triangles) for p in parts]


def _camera(turn, places, size=SIZE):
    """Shows all places, at the scale of the standing model at least."""
    low, high = places.min(0), places.max(0)
    axes = port_view.Camera(turn, size=size).axes
    seen = (places - (low + high) / 2) @ axes.T
    height = 1.08 * max(np.ptp(seen[:, 2]), np.ptp(seen[:, 0]) * size[1] / size[0])
    centre = (low + high) / 2 + axes[0] * (seen[:, 0].max() + seen[:, 0].min()) / 2 + axes[2] * (seen[:, 2].max() + seen[:, 2].min()) / 2
    return port_view.Camera(turn, centre=centre, height=height, size=size)


def preview(ported, trial, title=None):
    """-> [h, w, 3] u8"""
    source, target = ported.source, ported.target
    clothes, hilts = Wardrobe(source), Hilts(target)
    rows = []
    pieces = clothes.pieces(source.model.surfaces)
    places = np.concatenate([p.places for p in pieces])
    rows.append(_views(pieces, places, ported.sole, (), title or source.name, 'original'))
    ready = trial.clips[0][1].first if trial.clips else None
    final = target.skeleton.final([ready])[0]
    pieces, (held, lines) = clothes.pieces(ported.surfaces, final), hilts.drawn(ghoul2.multiply(final, target.base))
    rows.append(_views(pieces + held, np.concatenate([p.places for p in pieces]), FLOOR, lines, '%s as %s' % (source.name, target.fighter.name), 'result'))
    mine, other = [], []
    for kind, number in trial.picture_frames():
        final = target.skeleton.final([number])[0]
        pieces, (held, lines) = clothes.pieces(ported.surfaces, final), hilts.drawn(ghoul2.multiply(final, target.base))
        camera = _camera(30, np.concatenate([p.places for p in pieces]))
        mine.append(port_view.draw(pieces + held, camera, FLOOR, lines))
        other.append(port_view.draw(_grey(target.native, final) + held, camera, FLOOR, lines))
        port_view.label(mine[-1], kind)
        port_view.label(other[-1], target.fighter.title)
    return port_view.sheet(rows + [row for row in (mine, other) if row])


def _views(pieces, places, floor, lines, title, what):
    row = []
    for turn, name in VIEWS:
        row.append(port_view.draw(pieces, _camera(turn, places), floor, lines))
        port_view.label(row[-1], '%s, %s' % (what, name) if turn else '%s - %s, %s' % (title, what, name))
    return row


# ----------------------------------------------------------------------------------------------------- skeletons
def _sticks(joints, parents, regions):
    """The bones as lines, each in the colour of its part of the body; a joint is a knot."""
    out = []
    size = 0.0045 * max(np.ptp(joints[:, 2]), 1)
    for i, (joint, parent) in enumerate(zip(joints, parents)):
        colour = port_look.TINTS[regions[i]]
        if parent > 0 or parent == 0 and regions[0] != 'follows':          # the root of most files lies on the floor, apart from the body
            out.append((joints[parent], joint, colour, size))
        out.append((joint - [0, 0, 1.6 * size], joint + [0, 0, 1.6 * size], colour, 1.6 * size))
    return out


def _legend(row, regions):
    y = SIZE[1] - 18 * len(regions) - 4
    for number, name in enumerate(regions):
        colour = tuple(int(255 * c) for c in port_look.TINTS[name])
        port_view.label(row, port_look.MEANING.get(name, name), 6, y + 18 * number, colour)


def original(source, skin=None, title=None):
    """The model as it is, before anything is converted: front, side, back; below the same with its bones."""
    pieces, bones = Wardrobe(source, skin).pieces(source.model.surfaces), source.bones
    places, joints = np.concatenate([p.places for p in pieces]), bones.base[:, :, 3]
    lines = port_bones.assign(bones.names, bones.parents, bones.base)
    regions = [port_look.region_of(line) for line in lines]
    rows = [[], []]
    for turn, name in VIEWS:
        camera = _camera(turn, np.concatenate([places, joints]))
        rows[0].append(port_view.draw(pieces, camera))
        rows[1].append(port_view.draw([_faded(p) for p in pieces], camera, over=_sticks(joints, bones.parents, regions)))
        port_view.label(rows[0][-1], '%s, %s' % (title or source.name, name) if turn == 0 else name)
    port_view.label(rows[1][0], '%d bones of %s' % (len(joints), bones.name.rsplit('/', 1)[-1]))
    _legend(rows[1][0], [r for r in port_look.TINTS if r in regions])
    return port_view.sheet(rows)


def _faded(piece):
    return port_view.Piece(piece.places, piece.normals, piece.uvs, piece.triangles, None, False, piece.two_sided, (0.55, 0.55, 0.6))


def skeletons(ported, trial, pairs):
    """Both skeletons side by side, bones that belong together in one colour. Above: each as it was made. Below: the result and the
    original character in one frame; the joints of the model have to follow those of the skeleton."""
    source, target = ported.source, ported.target
    mine, other = [b['region'] for b in pairs.source], [b['region'] for b in pairs.target]
    above, below, clothes = [], [], Wardrobe(source)
    pieces, joints = [_faded(p) for p in clothes.pieces(source.model.surfaces)], source.bones.base[:, :, 3]
    still = np.repeat(np.eye(3, 4)[None], len(target.names), 0)
    native_pieces, native_joints = [_faded(p) for p in _grey(target.native, still)], target.base[:, :, 3]
    shown = [i for i in sorted(target.called) if i]
    stand = lambda final, points, on: (final[on][:, :, :3] @ points[:, :, None])[:, :, 0] + final[on][:, :, 3]
    pick = lambda values: _only(values, target.parents, other, shown)
    for turn in (0, 90):
        above.append(port_view.draw(pieces, _camera(turn, np.concatenate([p.places for p in pieces])), over=_sticks(joints, source.bones.parents, mine)))
    for turn in (0, 90):
        above.append(port_view.draw(native_pieces, _camera(turn, np.concatenate([p.places for p in native_pieces])), over=_sticks(*pick(native_joints))))
    number = dict(trial.picture_frames()).get('attack', trial.clips[0][1].first if trial.clips else 0)
    final = target.skeleton.final([number])[0]
    result = [_faded(p) for p in clothes.pieces(ported.surfaces, final)]
    camera = {turn: _camera(turn, np.concatenate([p.places for p in result])) for turn in (0, 90)}
    for turn in (0, 90):
        below.append(port_view.draw(result, camera[turn], FLOOR, over=_sticks(stand(final, pairs.rest, pairs.on), source.bones.parents, mine)))
    for turn in (0, 90):
        below.append(port_view.draw([_faded(p) for p in _grey(target.native, final)], camera[turn], FLOOR,
                                    over=_sticks(*pick(stand(final, native_joints, np.arange(len(native_joints)))))))
    port_view.label(above[0], 'before: %s, its own bones' % source.name)
    port_view.label(above[2], 'before: skeleton of %s' % target.fighter.title)
    port_view.label(below[0], 'after: %s in a clip of the original' % source.name)
    port_view.label(below[2], 'after: %s in the same frame' % target.fighter.title)
    _legend(above[0], [r for r in port_look.TINTS if r in mine + other])
    return port_view.sheet([above, below])


def _only(joints, parents, regions, shown):
    """The bones of one character from a skeleton that several share."""
    place = {old: new for new, old in enumerate(shown)}
    return joints[shown], [place.get(parents[i], -1) for i in shown], [regions[i] for i in shown]


def icon(ported, skin=None, size=128):
    """The head of the original as a picture for the menu -> bytes of a .png"""
    source = ported.source
    pieces = Wardrobe(source, skin).pieces(source.model.surfaces)
    head = ported.model.joint.get('cranium', ported.model.neck())
    top = max(p.places[:, 2].max() for p in pieces)
    reach = max(top - head[2], 6 / ported.size)
    camera = port_view.Camera(-20, centre=head + [0, 0, reach * 0.35], height=reach * 2.1, size=(size, size))
    return port_view.png(port_view.draw(pieces, camera))
