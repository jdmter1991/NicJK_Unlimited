"""What the user sees before and beside a conversion: the pieces of a model, the skeletons of the game, and which bone of the one
belongs to which of the other. Plain data for port_cli.py, port_preview.py, scene.py and the window."""
import os

import numpy as np

from . import ban, ghoul2, native, port_bones, port_convert, port_target

TINTS = {'trunk': (1.0, 0.85, 0.3), 'head': (1.0, 0.55, 0.9), 'left arm': (0.35, 0.75, 1.0), 'right arm': (1.0, 0.6, 0.2),
         'left leg': (0.3, 0.95, 0.65), 'right leg': (0.72, 0.55, 1.0), 'follows': (0.6, 0.6, 0.62), 'alone': (1.0, 0.22, 0.22), 'other': (0.35, 0.35, 0.37)}
MEANING = {'follows': 'moves with its parent', 'alone': 'without a partner'}
ARM = ('clavical', 'humerus', 'humerusX', 'radius', 'radiusX', 'hand')
LEG = ('femurYZ', 'femurX', 'tibia', 'talus', 'tarsal', 'tail')


def region(part):
    """'lhumerus' -> 'left arm'"""
    side = {'l': 'left ', 'r': 'right '}.get(part[0])
    if side and (part[1:] in ARM or part[1:2] == '_'):
        return side + 'arm'
    if side and part[1:] in LEG:
        return side + 'leg'
    return 'trunk' if part in ('pelvis',) + port_bones.TRUNK else 'head'


def region_of(line):
    return region(line.part) if line.part and line.confidence > port_bones.FOLLOWS else 'follows'


def tree(parents):
    """[(number, depth)]: everybody after his parent, the children in their order."""
    below = {}
    for i, parent in enumerate(parents):
        below.setdefault(parent, []).append(i)
    out, waiting = [], [(i, 0) for i in reversed(below.get(-1, []))]
    while waiting:
        i, depth = waiting.pop()
        out.append((i, depth))
        waiting += [(child, depth + 1) for child in reversed(below.get(i, []))]
    return out


def bones(names, parents):
    return [dict(name=names[i], parent=names[parents[i]] if parents[i] >= 0 else '', depth=depth) for i, depth in tree(parents)]


# ---------------------------------------------------------------------------------------------------- a model as it is
def _kind(surface):
    if port_convert.is_tag(surface):
        return 'bolt'
    return 'hidden' if surface.flags & ghoul2.OFF else 'lid' if port_convert.is_lid(surface) else 'drawn' if len(surface.lods[0].places) else 'empty'


def model_facts(source):
    """All that belongs to a model: bones, surfaces, skins, shaders with their pictures, other files."""
    files, model, shown = source.files, source.model, dict(source.default_skin())
    pack = lambda path: os.path.basename(files.pack(path))
    lines = port_bones.assign(source.bones.names, source.bones.parents, source.bones.base)
    return dict(
        name=source.name, pack=pack(source.path), stock=files.stock(source.path), skeleton=source.bones.name,
        skeleton_pack=pack(source.bones.name + '.gla'), bones_id=source.bones.identity(), clips_in_skeleton=source.bones.frames,
        bones=bones(source.bones.names, source.bones.parents), size=source.scale(),
        mapping=[dict(bone=line.name, part=line.part, to=line.part or '', confidence=line.confidence, why=line.why) for line in lines],
        regions={line.name: region_of(line) for line in lines},
        surfaces=[dict(name=s.name, parent=model.surfaces[s.parent].name if s.parent >= 0 else '', kind=_kind(s), shader=shown.get(s.name.lower(), s.shader),
                       triangles=[len(part.triangles) for part in s.lods], bones=len(s.lods[0].used_bones()) if len(s.lods[0].places) else 0) for s in model.surfaces],
        skins=sorted(source.skins), pictures=source.icons,
        shaders=[dict(name=name, script=look.script is not None, textures=[dict(path=p, pack=pack(p)) for p in look.pictures], missing=list(look.missing))
                 for name, look in source.looks().items()],
        others=[n for n in source.others if n not in source.skins and n not in source.icons])


# --------------------------------------------------------------------------------------------- the skeletons of the game
def lacks(target):
    """Parts of a body that Jedi Academy's skeleton has and this one does not."""
    names = {'clavical': 'collar bones', 'tarsal': 'toes', 'jaw': 'jaw', 'eye': 'eyes', 'blip2': 'lips', 'tlip2': 'lips', 'radiusX': 'turning bones in the forearms'}
    out = []
    for part, to in target.table.to.items():
        name = names.get(part) or names.get(part[1:]) or ('finger ' + {'1': '1 (thumb)', '2': '2', '4': '3 to 5'}[part[3]] if part[1:3] == '_d' else None)
        if name and name not in out and to[0] not in target.number:
            out.append(name)
    return out


def skeletons(game, say=lambda text: None):
    """Every skeleton found in the game: bones, characters, classes, and what a model on it cannot do."""
    keys, out = ban.animation_keys(game), []
    for rig in native.RIGS:
        classes = [f for f in port_target.fighters().values() if f.rig is rig]
        say('skeleton of ' + ', '.join(f.title for f in classes))
        target = port_target.Target(game, classes[0].name)
        out.append(dict(
            rig=rig.name, file=target.path + '.gla', bones=bones(target.names, target.parents), root=target.names[0], own_root=target.names[1],
            characters=[native.BODIES[body].title for body in rig.bodies], height=round(float(target.height), 1),
            classes=[dict(name=f.name, title=f.title, hilts=[native.hilt_name(h) + '_' + c for h, c in native.BODIES[f.body].hilts],
                          clips=len({native.short(p) for p in native.body_bindings(game, f.body, keys)}), cape=_has(game, f, 'ec_cape'),
                          face=_has(game, f, 'f_')) for f in classes],
            lacks=lacks(target)))
    return out


def _has(game, fighter, begin):
    return any(bone.name.lower().startswith(begin) for bone in native.body_mesh(game, fighter.body).bones)


def match(source, rig, table=None, profiles=()):
    """How well a model goes with a skeleton, from the bones alone: state "ready", "look" or "no", and what is to be done by hand."""
    table = table or port_bones.Table()
    lines = port_bones.assign(source.bones.names, source.bones.parents, source.bones.base, table)
    profile = port_bones.find_profile(profiles, source.bones.identity(), rig)
    kept = port_bones.read_profile(profile)['bones'] if profile else {}
    if profile:
        for line in lines:
            if line.name in kept:
                line.part, line.confidence = table.known.get(kept[line.name].lower(), line.part), port_bones.BY_HAND
    lacking = [port_bones.name_of(part) for part in port_bones.missing(lines, table)]
    unsure = [line.name for line in lines if port_bones.FOLLOWS < line.confidence < port_bones.WORD]
    if lacking:
        return dict(state='no', text='no bone for %s: name them by hand' % ', '.join(lacking), profile=profile)
    if unsure:
        return dict(state='look', text='works; look at ' + ', '.join(unsure[:6]) + (' and %d more' % (len(unsure) - 6) if len(unsure) > 6 else ''), profile=profile)
    return dict(state='ready', text='all bones are known' + (', with a kept mapping' if profile else ''), profile=profile)


# ----------------------------------------------------------------------------------------------- both skeletons together
class Pairs:
    """Which bones of a model and of its new skeleton belong together.

    source [dict(name, parent, region, partner)], target [dict(name, parent, region, partners, why, vertices)] in the order of the files;
    rest [n, 3]: the joints of the model on the new skeleton as its frames move them, on [n]: the bone that does;
    gaps {head or part of a limb: units between its joint in the fitted model and that of the skeleton}"""

    def __init__(self, ported):
        source, target = ported.source, ported.target
        names, lines = target.names, ported.lines
        self.on = np.array([target.of_line(line) for line in lines])
        sure = [bool(line.part) and line.confidence > port_bones.FOLLOWS for line in lines]
        parents = source.bones.parents
        self.source = [dict(name=line.name, parent=parents[i], region=region(line.part) if sure[i] else 'follows',
                            partner=names[self.on[i]] if sure[i] else None) for i, line in enumerate(lines)]
        held = np.zeros(len(names), int)
        for surface in ported.surfaces:
            part = surface.lods[0]
            if not port_convert.is_tag(surface) and len(part.places):
                used = np.unique(np.stack([part.bones[part.weights > 0].astype(int), np.nonzero(part.weights > 0)[0]], 1), axis=0)
                held += np.bincount(used[:, 0], minlength=len(names))
        self.target = [self._target(i, names, ported, sure, int(held[i])) for i in range(len(names))]
        places = source.bones.base[:, :, 3]
        fitted = ported.shape.move(places, [line.part or 'pelvis' for line in lines], np.arange(len(lines))[:, None], np.ones((len(lines), 1)))
        back = ghoul2.invert(ported.posed.moves[self.on])
        self.rest = (back[:, :, :3] @ fitted[:, :, None])[:, :, 0] + back[:, :, 3]
        self.gaps = {}
        for part, place in port_bones.joints(lines, source.bones.base).items():
            i = next(i for i, line in enumerate(lines) if line.part == part and np.array_equal(places[i], place))
            if part in ported.posed.joint and part in target.table.needed + ['cranium', 'lhand']:
                self.gaps[part] = round(float(np.linalg.norm(fitted[i] - ported.posed.joint[part])), 2)

    def _target(self, i, names, ported, sure, held):
        target, name, own = ported.target, names[i], ported.target.called.get(i)
        partners = [line.name for line, on, s in zip(ported.lines, self.on, sure) if s and on == i]
        parts = [line.part for line, on, s in zip(ported.lines, self.on, sure) if s and on == i]
        out = dict(name=name, parent=target.parents[i], partners=partners, vertices=held, region=region(parts[0]) if parts else 'alone', why='')
        if partners:
            return out
        used = {line.part for line, s in zip(ported.lines, sure) if s}
        shared = next((part for part, more in target.table.also.items() if part in used and own in more), None)
        if i == 0:
            out.update(region='follows', why='the root of the file')
        elif shared:
            out.update(region='follows', why='shares the work of ' + target.of_name(shared))
        elif name.startswith('weapon_'):
            out.update(region='follows', why='carries the hilt')
        elif own is None:
            out.update(region='other', why='belongs to another character with this skeleton')
        elif name.startswith('ec_cape'):
            out['why'] = 'the cape of the original' + (': moves %s' % ', '.join(ported.facts['capes']) if ported.facts['capes'] else ', the model has none')
        else:
            out['why'] = 'takes part of the weights beside it' if held else 'nothing of the model hangs on it'
        if held and out['region'] == 'alone':
            out['region'] = 'follows'
        return out

    def loose(self):
        """(bones of the model that only follow another one, bones of the skeleton to which nothing of the model belongs)"""
        return [b['name'] for b in self.source if not b['partner']], [b for b in self.target if b['region'] == 'alone']
