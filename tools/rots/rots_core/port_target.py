"""Where a ported model goes: a skeleton of the game together with one class of fighter.

A class plays its own clips, and they exist only on the skeleton of its characters. So the class decides the skeleton."""
import re

import numpy as np

from . import ban, bnm, ghoul2, native, port_bones
from .common import FormatError
from .port_fit import Body
from .skeleton import Pose
from .xbe.variants import VARIANTS


class Fighter:
    """A class of fighter. name (in rots.cfg), title, rig (native.Rig), body: its character whose bones are used. hilts: as in native.Body."""

    def __init__(self, name, title, rig, body, hilts=None):
        self.name, self.title, self.rig, self.body = name, title, rig, body
        self.hilts = hilts or native.BODIES[body].hilts


def fighters():
    """{class in small letters: Fighter}. The first character of a class stands for it; those with a cloak come later."""
    out = {}
    for body, info in native.BODIES.items():
        rig = next(r for r in native.RIGS if body in r.bodies)
        if info.rules not in VARIANTS:
            out.setdefault(info.rules.lower(), Fighter(info.rules, info.title.split(' (')[0], rig, body))
    for name, (source, title) in VARIANTS.items():
        known = out[source.lower()]
        out[name.lower()] = Fighter(name, title, known.rig, known.body, [('lsaberanakin', 'red')])
    return out


def fighter(name):
    known = fighters()
    if name.lower() not in known:
        raise FormatError('no class "%s"; there are %s' % (name, ', '.join(f.name for f in known.values())))
    return known[name.lower()]


class Target:
    """names, parents, base: the bones of the .gla. number {bone of the game: number in the .gla} as this class uses them.

    parts {number: part of the body}; rest: its joints (port_fit.Body); native: the meshes of the original character;
    clips: those that were asked for, skeleton: a ghoul2.SkeletonFile with their frames; playable: names of all that the class has"""

    def __init__(self, game, name, only=lambda clip: False, table=None):
        self.game, self.fighter = game, fighter(name)
        self.table = table or port_bones.Table()
        rig, body = self.fighter.rig, self.fighter.body
        self.skeleton, self.clips, self.made = native.build_rig(game, rig, 2, only)
        self.path = self.skeleton.name
        self.names, self.parents, self.base = self.made.names, self.made.parents, self.made.base()
        self.number = dict(zip(self.made.skeletons[body].names, self.made.numbers[body]))
        self.number.update({n: i for i, n in enumerate(self.names) if n.startswith('weapon_')})
        self.native = [native._group_part(group, self.made.numbers[body]) for mesh in native.body_mesh(game, body).meshes
                       if not mesh.is_shadow for group in mesh.groups if len(group.triangles())]
        self._records = native.body_bindings(game, body, ban.animation_keys(game))
        self._clips = {native.short(path): path for path in self._records}
        self.playable = set(self._clips)
        self.floor = min(p.places[:, 2].min() for p in self.native)
        self.height = max(p.places[:, 2].max() for p in self.native) - self.floor
        self._name_parts()

    def _name_parts(self):
        self.parts, joint, tip = {}, {}, {}
        for part, bones in self.table.to.items():
            if bones[0] in self.number:
                i = self.number[bones[0]]
                self.parts.setdefault(i, part)
                joint[part] = self.base[i][:, 3]
                if part.endswith('_j2'):                  # the bones of the left hand point to the tips, those of the right away
                    tip[part] = self.base[i][:, 0] * (1 if part[0] == 'l' else -1)
        for part, bones in self.table.to.items():
            for bone in bones[1:] + self.table.also[part]:
                if bone in self.number and part not in joint:
                    self.parts.setdefault(self.number[bone], part)
        self.rest = Body(joint, tip)

    def bone(self, *names):
        """The number of the first of these bones that this skeleton has, or None."""
        return next((self.number[n] for n in names if n in self.number), None)

    def of_part(self, part):
        """The bone of the game for a part of the body."""
        found = self.bone(*self.table.to[part])
        while found is None:                              # Grievous has no collar bones, Yoda no lips ...
            part = {'clavical': 'thoracic'}.get(part[1:], 'cranium')
            found = self.bone(*self.table.to[part])
        return found

    def of_name(self, part):
        return self.names[self.of_part(part)]

    def of_line(self, line):
        """The bone of the game to which a line of the mapping goes."""
        return self.number[line.to] if line.to else self.of_part(line.part or 'pelvis')

    @property
    def called(self):
        """{number in the .gla: the name that this character gives the bone}. Dooku's "head_g" is "head_g_dooku" in the file: the
        "head_g" there belongs to others."""
        return {i: name for name, i in self.number.items()}

    def own_names(self):
        """{name: the name that this character gives the bone}, for his own names and for those in the .gla"""
        return dict({self.names[i]: name for i, name in self.called.items()}, **{name: name for name in self.number})

    def frames(self, clip):
        return range(clip.first, clip.first + clip.count)

    def play(self, clip, frames=None):
        """final [frames, bones, 3, 4] of any clip that the class has; frames: so many of it, otherwise one for two ticks"""
        path, names = self._clips[clip], bnm.BoneNames(self.game.text(bnm.BoneNames.PATH))
        animation = bnm.Animation(self.game.read(path), path)
        ticks = np.arange(0, animation.ticks, 2)
        if frames:
            ticks = ticks[np.unique(np.linspace(0, len(ticks) - 1, min(frames, len(ticks))).round().astype(int))]
        pose, face = Pose(self.made.bones, animation, names, ticks, self._records[path]), None
        if any(names[track.bone].lower().startswith('f_') for track in animation.tracks):
            body = self.fighter.body
            face = body, Pose(self.made.skeletons[body], animation, names, ticks, self._records[path])
        return ghoul2.SkeletonFile(self.path, self.names, self.parents, self.base, self.made.frames(pose, face)).final()

    def tags(self):
        """[(name, matrix, bone)] as the original characters have them."""
        return native._tags(self.made, self.fighter.body)

    def text_files(self):
        files, hilts = native.body_files(self.fighter.body, self.made), [native.hilt_name(h) + '_' + c for h, c in self.fighter.hilts]
        for word, value in ('class', self.fighter.name), ('hilts', ' '.join(hilts)):
            files['rots.cfg'] = re.sub(r'(?m)^%s .*$' % word, '%s %s' % (word, value), files['rots.cfg'])
        return files

    def has_cape(self):
        return self.bone('ec_cape_01_g', 'ec_cape_01') is not None


def summary():
    """What can be chosen: a list of dicts."""
    return [dict(name=f.name, title=f.title, rig=f.rig.name, hilts=[native.hilt_name(h) + '_' + c for h, c in f.hilts])
            for f in fighters().values()]
