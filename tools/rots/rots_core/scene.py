"""What a 3D view needs of a model and its animations, packed for the window (serve.py, web/view.js).

Everything comes in Jedi Academy's space with the floor at 0: +X left, -Y forward, +Z up. A model is a list of parts with
four bones for each vertex, a clip is a matrix [3, 4] for every bone in every frame that moves the vertices as they are
stored. So the original, its version on Jedi Academy's skeleton and a ported model are shown by the same code.
"""
import json
import re
import struct

import numpy as np

from . import ban, bnm, coords, ghoul2, ja, ja_body, ja_map, ja_root, native, port_bones, port_check, port_look, port_preview, stx
from .common import FormatError
from .skeleton import Pose, Skeleton

FLOOR = np.array([0, 0, native.FLOOR])
MOST_FRAMES = 1200                             # of one clip in one answer
MAPS = re.compile(r'^\s*(?:clamp)?map\s+([^$*\s]\S*)', re.I | re.M)


def blob(header, arrays):
    """One answer: length of the header, header as JSON with the places of the arrays, the arrays."""
    header, data, at = dict(header, arrays={}), [], 0
    for name, values in arrays.items():
        values = np.ascontiguousarray(values)
        raw = values.tobytes()
        header['arrays'][name] = dict(type=values.dtype.name, shape=values.shape, at=at)
        raw += bytes(-len(raw) % 4)
        data.append(raw)
        at += len(raw)
    text = json.dumps(header, separators=(',', ':')).encode()
    text += b' ' * (-len(text) % 4)
    return struct.pack('<I', len(text)) + text + b''.join(data)


def _parts(entries):
    """entries: [(name, texture or None, cut: its alpha has holes, ghoul2.Part)] -> header lines, arrays"""
    lines, arrays, first, start = [], dict(places=[], normals=[], uvs=[], bones=[], weights=[], triangles=[]), 0, 0
    for name, texture, cut, part in entries:
        lines.append(dict(name=name, texture=texture, cut=bool(cut), first=first, count=len(part.triangles) * 3))
        for key in ('places', 'normals', 'uvs', 'bones', 'weights'):
            arrays[key].append(getattr(part, key))
        arrays['triangles'].append(np.asarray(part.triangles) + start)
        first, start = first + len(part.triangles) * 3, start + len(part.places)
    types = dict(places='f4', normals='f4', uvs='f4', bones='u2', weights='f4', triangles='u4')
    return lines, {key: np.concatenate(values).astype(types[key]) for key, values in arrays.items()}


def _model(title, entries, names, parents, joints, tints=None, marks=None):
    """tints: a colour for every bone, None for one that is not shown. marks: (names, parents, joints, on, tints) of other bones to be
    drawn instead, each carried by the bone "on" of this skeleton."""
    lines, arrays = _parts(entries)
    arrays['joints'] = np.asarray(joints, 'f4')
    header = dict(title=title, parts=lines, bones=list(names), parents=[int(p) for p in parents])
    if tints:
        header['tints'] = tints
    if marks:
        header['marks'] = dict(bones=list(marks[0]), parents=[int(p) for p in marks[1]], on=[int(i) for i in marks[3]], tints=marks[4])
        arrays['marks'] = np.asarray(marks[2], 'f4')
    return blob(header, arrays)


def _clip(name, matrices, seconds, **more):
    """matrices [frames, bones, 3, 4] on the vertices. more: numbers and texts, or matrices [frames, 3, 4]"""
    if len(matrices) > MOST_FRAMES:
        raise FormatError('%s has %d frames' % (name, len(matrices)))
    arrays = {key: np.asarray(value, 'f4') for key, value in more.items() if isinstance(value, np.ndarray)}
    header = {key: value for key, value in more.items() if not isinstance(value, np.ndarray)}
    return blob(dict(header, name=name, frames=len(matrices), seconds=seconds), dict(arrays, matrices=np.asarray(matrices, 'f4')))


def _lift(matrices):
    out = np.array(matrices, float)
    out[..., 3] += FLOOR
    return out


# ------------------------------------------------------------------------------------------- the characters of the game
class Originals:
    """Bodies of the game with the clips they may play."""

    def __init__(self, game):
        self.game, self._bodies = game, {}
        self.names, self.keys = bnm.BoneNames(game.text(bnm.BoneNames.PATH)), ban.animation_keys(game)

    def _body(self, name):
        if name not in native.BODIES:
            raise FormatError('no character "%s"' % name)
        if name not in self._bodies:
            mesh = native.body_mesh(self.game, name)
            records = native.body_bindings(self.game, name, self.keys)
            paths = {native.short(path): path for path in records}
            self._bodies[name] = mesh, Skeleton(mesh.bones), records, paths
        return self._bodies[name]

    def summary(self):
        rigs = {body: rig.name for rig in native.RIGS for body in rig.bodies}
        return [dict(name=name, title=info.title, rules=info.rules, rig=rigs[name], hilts=[native.hilt_name(h) + '_' + c for h, c in info.hilts])
                for name, info in native.BODIES.items()]

    def model(self, name):
        mesh, skeleton, _, _ = self._body(name)
        entries, folder, materials = [], 'meshes\\chars\\' + name, native.Materials(self.game)
        for one in mesh.meshes:
            for group in one.groups:
                if one.is_shadow or not len(group.triangles()):
                    continue
                layers = [layer for layer in group.layers if layer.texture]
                texture = native._resource(folder, layers[0].texture) if layers else None
                entries.append((one.name, texture, texture and materials._has_holes(texture, group, layers),
                                native._group_part(group, range(len(skeleton)))))
        return _model(native.BODIES[name].title, entries, skeleton.names, skeleton.parents, coords.points(skeleton.bind[:, 3, :3]))

    def clips(self, name):
        """[dict(name, ticks, root, paired)] of everything this body may play."""
        _, _, _, paths = self._body(name)
        out = []
        for short, path in sorted(paths.items()):
            head = self.game.read(path)
            _, ticks, mode = struct.unpack_from('<IHB', head, 0x24)
            partner = struct.unpack_from('<i', head, 0x34)[0] != -1
            out.append(dict(name=short, ticks=ticks, root=bnm.ROOT_MODES[mode] if mode < len(bnm.ROOT_MODES) else '?', paired=partner))
        return out

    def texture(self, path):
        return stx.png(stx.Texture(self.game.read(path), path).rgba())

    def _pose(self, name, clip):
        _, skeleton, records, paths = self._body(name)
        if clip not in paths:
            raise FormatError('%s has no clip "%s"' % (name, clip))
        animation = bnm.Animation(self.game.read(paths[clip]), clip)
        return Pose(skeleton, animation, self.names, np.arange(0, animation.ticks), records[paths[clip]])

    def clip(self, name, clip):
        pose = self._pose(name, clip)
        back = np.linalg.inv(pose.origin)
        moves = ghoul2.from_rows(coords.matrices(pose.skeleton.inverse_bind[None] @ pose.world @ back[:, None]))
        blades = {}
        for slot in native.WEAPONS:
            weapon = pose.weapon(slot)
            if weapon is not None and np.abs(weapon[:, 3, :3] - pose.world[:, 0, 3, :3]).max() < native.TOO_FAR:
                blades['blade%d' % slot] = ghoul2.from_rows(coords.matrices(weapon @ back))
        partner = pose.partner()
        if partner is not None:
            blades['partner'] = ghoul2.from_rows(coords.matrices(partner @ back))
        return _clip(clip, moves, pose.animation.seconds, way=ghoul2.from_rows(coords.matrices(pose.origin @ back[0])), ticks=pose.animation.ticks,
                     root=bnm.ROOT_MODES[pose.animation.root_mode], **blades)


# --------------------------------------------------------------------------------------- the same on JA's own skeleton
class OnHumanoid:
    """The versions for normal Jedi Academy combat. One fighter at a time: the humanoid needs much memory."""

    def __init__(self, game, base_folder, maps=()):
        """maps: folders with a user's own mappings of the bones"""
        self.game, self.base = game, ja.JaBase(base_folder, maps=maps)
        self._humanoid = self._fighter = None
        self.textures, self.bones = {}, {}             # bones: {set: ja_map.Bones} that the user tries out

    def sets(self):
        return [dict(name=name, bodies=plan['bodies'], moves=[
            dict(name=move, **{k: v for k, v in entry.items() if isinstance(v, (str, int, float, bool))}) for move, entry in sorted(plan['moves'].items())])
            for name, plan in ja.MOVES['sets'].items() if plan['bodies']]

    @staticmethod
    def set_of(body):
        name = next((n for n, plan in ja.MOVES['sets'].items() if body in plan['bodies']), None)
        if name is None:
            raise FormatError('no character "%s" for Jedi Academy\'s skeleton' % body)
        return name

    def mapping(self, body):
        """The bones of a body and of the humanoid: what is used, what the tool would propose and how sure it is"""
        name, skeleton = self.set_of(body), Skeleton(native.body_mesh(self.game, body).bones)
        bones, table, (drives, follows) = self._of(body).bones, ja_map.Bones(), ja_map.propose(skeleton)

        def used(where, bone):
            of = where.of(bone, skeleton)
            return [skeleton.names[i] for i in (of if isinstance(of, tuple) else (of,))]
        line = lambda bone, guess, hand, to, usual: dict(bone=bone, to=to, table=usual, hand=hand, found=guess.to, confidence=guess.confidence, why=guess.why)
        return dict(name=body, set=name, file=bones.path, bones=skeleton.names, targets=list(ja_map.RULES) + self._of(body).humanoid.names,
                    drives=[line(bone, guess, bone in bones.drives, used(bones, bone), used(table, bone)) for bone, guess in drives.items()],
                    follows=[line(bone, guess, bone.lower() in bones.follows, bones.rule(bone)[0], table.rule(bone)[0]) for bone, guess in follows.items()])

    def keep_bones(self, body, folder):
        name = self.set_of(body)
        self.bones[name] = bones = self._of(body).bones
        bones.path = ja_map.save(folder, name, bones, ja_map.propose(self._of(body).skeleton))
        return bones.path

    def try_bones(self, body, drives, follows):
        """Another mapping for a set; nothing is written. A mapping that does not work leaves the old one."""
        name, bones = self.set_of(body), ja_map.Bones(None, drives, follows)
        old, fighter = self.bones.get(name), self._fighter
        self.bones[name], self._fighter = bones, None
        try:
            self._of(ja.MOVES['sets'][name]['bodies'][0])
        except Exception:
            self.bones.pop(name)
            self._fighter = fighter
            if old:
                self.bones[name] = old
            raise

    def _of(self, body):
        name = self.set_of(body)
        if self._fighter is None or self._fighter.name != name:
            self._humanoid = self._humanoid or self.base.humanoid()
            self._fighter = None
            self._fighter = ja.Fighter(self.game, self.base, name, self._humanoid, self.bones.get(name))
        return self._fighter

    def model(self, body):
        fighter, folder = self._of(body), '%srots_%s_ja' % (native.PLAYERS, body)
        rest = fighter.rest_of(Skeleton(native.body_mesh(self.game, body).bones))
        materials = native.Materials(self.game)
        data, skins = ja_body.build(self.game, body, rest, fighter.kyle, fighter.path(), materials, folder)
        self.textures.update(materials.files)
        shown = skin_of(ghoul2.ModelFile(data), skins['default'], materials.shaders)
        return _model(native.BODIES[body].title, shown, fighter.humanoid.names, fighter.humanoid.parents, fighter.base_pose[:, :, 3] + FLOOR)

    def clip(self, body, clip, low=False):
        made = self._of(body).convert(clip, low)
        final, fighter = np.array(made.final, float), self._of(body)
        blades = {'blade_' + side: _lift(ghoul2.multiply(final[:, fighter.humanoid.names.index(side + 'hand')], fighter.hilts[side]))
                  for side in made.hands}
        final[..., 3] += FLOOR - final[..., :3] @ FLOOR
        ground = made.ground * (0 if made.kind == 'bones' else 1)              # then the bones hold the way already
        return _clip(clip, final, (made.ticks - 1) / bnm.TICKS_PER_SECOND, root=made.kind, ticks=made.ticks,
                     way=ghoul2.from_rows(coords.matrices(ja_root.matrices(ground))), **blades)


def skin_of(model, skin, shaders):
    """The visible surfaces of a .glm for _model(): their texture is the last picture of their shader."""
    wanted, out = dict(line.lower().split(',', 1) for line in skin.replace('\r', '').split('\n') if ',' in line), []
    for surface in model.surfaces:
        if surface.flags or not surface.lods or not len(surface.lods[0].triangles):
            continue
        shader = wanted.get(surface.name.lower(), surface.shader)
        text = shaders.get(shader, '')
        pictures = [p for p in MAPS.findall(text) if not p.startswith('gfx/rots/')]
        part = surface.lods[0]
        lifted = ghoul2.Part(part.places + FLOOR, part.normals, part.uvs, part.bones, part.weights, part.triangles)
        out.append((surface.name, pictures[-1] if pictures else shader, 'alphafunc' in text.lower(), lifted))
    return out


# --------------------------------------------------------------------------------------------------------- ported models
def original_model(source, skin=None):
    """A model of Jedi Academy as it is, with its own bones. -> data, {name of a texture: picture}"""
    lift = np.array([0, 0, -min(part.places[:, 2].min() for part in (s.lods[0] for s in source.model.surfaces if not s.flags) if len(part.places))])
    entries, pictures = _dressed(port_preview.Wardrobe(source, source.skins.get(skin)), source.model.surfaces, lift)      # an author's pose stands at any height
    bones = source.bones
    lines = port_bones.assign(bones.names, bones.parents, bones.base)
    tints = [port_look.TINTS[port_look.region_of(line)] for line in lines]
    return _model(source.name, entries, bones.names, bones.parents, bones.base[:, :, 3] + lift, tints), pictures


def _dressed(clothes, surfaces, lift=FLOOR):
    entries, pictures = [], {}
    for surface in surfaces:
        worn = clothes.worn(surface)
        if worn:
            part, shader = surface.lods[0], clothes.lines.get(surface.name.lower(), surface.shader)
            if worn[0] is not None:
                pictures[shader] = worn[0]
            entries.append((surface.name, shader if worn[0] is not None else None, worn[1],
                            ghoul2.Part(part.places + lift, part.normals, part.uvs, part.bones, part.weights, part.triangles)))
    return entries, pictures


def ported_model(made, marks=False):
    """made: port.Port. -> its result in the pose of the original skeleton, {name of a texture: picture}. marks: with the bones that the
    model had, as the new skeleton carries them"""
    target, source, pairs = made.target, made.source, made.pairs()
    entries, pictures = _dressed(port_preview.Wardrobe(source), made.result.surfaces)
    own = (source.bones.names, source.bones.parents, pairs.rest + FLOOR, pairs.on, [port_look.TINTS[b['region']] for b in pairs.source]) if marks else None
    return _model(source.name, entries, target.names, target.parents, target.base[:, :, 3] + FLOOR, _tints(pairs), own), pictures


def _tints(pairs):
    return [None if b['region'] == 'other' else port_look.TINTS[b['region']] for b in pairs.target]


def target_model(made, rest=False):
    """The original character on its skeleton, the bones in the colours of the parts that the model has for them. rest: to be shown
    without a clip, so its feet stand on the floor as it is stored"""
    target = made.target
    lift = np.array([0, 0, -target.floor]) if rest else FLOOR
    entries = [('part %d' % n, None, False, ghoul2.Part(p.places + lift, p.normals, p.uvs, p.bones, p.weights, p.triangles)) for n, p in enumerate(target.native)]
    return _model(target.fighter.title, entries, target.names, target.parents, target.base[:, :, 3] + lift, _tints(made.pairs()))


def ported_clips(made):
    """The clips of the checks first, then all others of the class."""
    tried = [dict(name=clip.name, kind=kind, ticks=clip.ticks) for kind, clip, _, _ in made.trial.clips]
    return tried + [dict(name=name, kind='') for name in sorted(made.target.playable - {c['name'] for c in tried})]


def ported_clip(made, name):
    target, clip = made.target, next((c for _, c, _, _ in made.trial.clips if c.name == name), None)
    if clip is None and name not in target.playable:
        raise FormatError('no clip "%s"' % name)
    final = target.skeleton.final(np.arange(clip.first, clip.first + clip.count)) if clip else target.play(name)
    ticks = clip.ticks if clip else 2 * len(final) - 1
    final = np.array(port_check.on_top(target, name, final, made.trial.final[:1]), float)
    world = ghoul2.multiply(final, made.target.base[None])
    final[..., 3] += FLOOR - final[..., :3] @ FLOOR
    blades = {}
    for number, bone in enumerate(b for b in ('weapon_R', 'weapon_L', 'weapon_B_R', 'weapon_B_L') if b in made.target.names):
        blades['blade%d' % number] = _lift(world[:, made.target.names.index(bone)])
    return _clip(name, final, (ticks - 1) / bnm.TICKS_PER_SECOND, ticks=ticks, **blades)

