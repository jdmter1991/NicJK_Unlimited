"""The player models that a Jedi Academy installation holds, as the engine finds them. Nothing here writes into it.

  Files   all files of the game folder: loose ones, and those of the .pk3 files in it and in its ja_* folders
  Source  one player model with its skeleton, skins, shaders and textures
"""
import fnmatch
import json
import os
import re
import struct
import tempfile
import zipfile
import zlib

import numpy as np

from . import ghoul2
from .common import FormatError, cstr

PLAYERS = 'models/players/'
PICTURES = ('.jpg', '.png', '.tga')
STOCK = re.compile(r'^assets\d+\.pk3$', re.I)
SKIN_NAMES = re.compile(r'^(model|head|torso|lower)_(.+)\.skin$')
LIST_VERSION = 5

# A model with 72 bones on a "_humanoid" skeleton was made for Jedi Outcast. The engine gives its bones the numbers of Jedi
# Academy's 53 (OldToNewRemapTable in tr_ghoul2.cpp); the same is done here.
JEDI_OUTCAST_BONES = (0, 1, 2, 3, 4, 5, 6, 6, 7, 8, 9, 10, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28,
                      29, 29, 34, 35, 35, 30, 31, 31, 32, 33, 33, 32, 33, 33, 34, 35, 35, 36, 37, 38, 39, 40, 41, 42, 42, 43, 44, 44,
                      43, 44, 44, 45, 46, 46, 45, 46, 46, 47, 48, 48, 52)


# --------------------------------------------------------------------------------------------------------------- files
def _pack_order(path):
    """Packs load by their own name, wherever they lie; the later one wins (paksort and FS_PathCmp in files.cpp)."""
    return os.path.basename(path).upper(), path.upper().replace('\\', '/')


class Files:
    """Files(folder, more): the game folder ("base") and, over it, further .pk3 files or folders in the given order.

    Where a file lies in several places: a later folder wins over an earlier one, inside a folder a pack over a loose file,
    and the pack with the later name over the other. problems: packs that cannot be read; skipped: packs the engine leaves out."""

    def __init__(self, folder, more=()):
        self.problems, self.skipped, self._entries, self._packs = [], [], {}, {}
        self._ranks, self._place, self._count = {}, 0, 0           # of the shader files: (strength of the place, number)
        self.folder, self.more = self._base(folder), [os.path.abspath(p) for p in more]
        for place in [self.folder] + self.more:
            if os.path.isfile(place):
                self._add_pack(place)
            elif os.path.isdir(place):
                self._add_folder(place)
            else:
                raise FormatError(place + ': no such file or folder')
        self._shaders = None

    @staticmethod
    def _base(folder):
        """The game folder itself, also when the folder above it is named."""
        folder = os.path.abspath(folder)
        for below in ('', 'base', os.path.join('GameData', 'base')):
            place = os.path.join(folder, below) if below else folder
            if os.path.isdir(place) and (any(n.lower().endswith('.pk3') for n in os.listdir(place))
                                         or os.path.isdir(os.path.join(place, 'models'))):
                return place
        raise FormatError(folder + ': neither .pk3 files nor a folder "models" here')

    def _put(self, path, pack, place):
        """pack None: place is the path of a loose file."""
        key = self.key(path)
        self._entries[key] = pack, place
        if key.startswith('shaders/'):
            self._count += 1
            self._ranks[key] = self._place, self._count

    def _add_folder(self, folder):
        self._place += 1
        for name in ('models', 'shaders', 'ext_data', 'gfx', 'textures', 'scripts'):
            for root, _, files in os.walk(os.path.join(folder, name)):
                for file in files:
                    path = os.path.join(root, file)
                    self._put(os.path.relpath(path, folder), None, path)
        packs = [os.path.join(folder, n) for n in os.listdir(folder)]
        for place in list(packs):
            if os.path.isdir(place) and os.path.basename(place).lower().startswith('ja_'):
                packs += [os.path.join(place, n) for n in os.listdir(place)]
        for path in sorted((p for p in packs if p.lower().endswith('.pk3') and os.path.isfile(p)), key=_pack_order):
            if os.path.basename(path).lower().startswith('dl_'):
                self.skipped.append(path)              # the engine opens these only for a server that names them
            else:
                self._add_pack(path)

    def _add_pack(self, path):
        try:
            pack = zipfile.ZipFile(path)
        except (OSError, ValueError, RuntimeError, struct.error, zipfile.BadZipFile) as error:       # whatever is wrong with it: the others count
            self.problems.append('%s: %s' % (path, error))
            return
        self._packs[path] = pack
        self._place += 1
        for info in pack.infolist():
            if not info.is_dir():
                self._put(info.filename, path, info)

    @staticmethod
    def key(path):
        return path.replace('\\', '/').lstrip('/').lower()

    def has(self, path):
        return self.key(path) in self._entries

    def read(self, path, most=None):
        """The bytes of a file, or its first ones."""
        if not self.has(path):
            raise KeyError('no such file in %s: %s' % (self.folder, path))
        pack, place = self._entries[self.key(path)]
        try:
            with (self._packs[pack].open(place) if pack else open(place, 'rb')) as handle:
                return handle.read() if most is None else handle.read(most)
        except (zipfile.BadZipFile, zlib.error, EOFError, RuntimeError) as error:                   # RuntimeError: it needs a password
            raise FormatError('%s in %s: %s' % (path, pack, error)) from None

    def text(self, path):
        return self.read(path).decode('latin1').replace('\r', '')

    def texts(self, paths):
        """The texts of all these files. One that cannot be read is named in problems and left out."""
        for path in paths:
            try:
                yield self.text(path)
            except (FormatError, OSError) as error:
                if str(error) not in self.problems:
                    self.problems.append(str(error))

    def pack(self, path):
        """The .pk3 a file comes from, or the path of the loose file."""
        pack, place = self._entries[self.key(path)]
        return pack or place

    def packs_called(self, name):
        """The packs of this file name, whether the engine takes them or not."""
        return [p for p in list(self._packs) + self.skipped if os.path.basename(p).lower() == name.lower()]

    def spelled(self, path):
        """A path in the bytes that the engine sees, as Latin 1 text: a pack may hold names in any code page."""
        pack, place = self._entries[self.key(path)]
        if pack:
            return place.filename.encode('utf8' if place.flag_bits & 0x800 else 'cp437').decode('latin1')
        name = os.path.relpath(place, self.folder).replace(os.sep, '/')
        return name.encode('mbcs' if os.name == 'nt' else 'utf8', 'replace').decode('latin1')

    def stock(self, path):
        """True for a file of the game itself, which everybody has."""
        return bool(STOCK.match(os.path.basename(self.pack(path))))

    def stamp(self, path):
        """A short text that changes with the content of a file."""
        pack, place = self._entries[self.key(path)]
        if pack:
            return '%08x-%d' % (place.CRC, place.file_size)
        info = os.stat(place)
        return '%d-%d' % (info.st_mtime_ns, info.st_size)

    def names(self, start):
        """All files whose path begins so."""
        start = self.key(start)
        return sorted(n for n in self._entries if n.startswith(start))

    def players(self):
        """The folders below models/players that hold a model."""
        return [n[len(PLAYERS):-len('/model.glm')] for n in self.names(PLAYERS)
                if n.endswith('/model.glm') and n.count('/') == 3]

    # ----------------------------------------------------------------------------------------- shaders and pictures
    def picture(self, path):
        """The file of a picture as the engine looks for it (the ending does not count), or None."""
        stem, ending = os.path.splitext(self.key(path))
        for candidate in ([stem + ending] if ending in PICTURES else [self.key(path) + e for e in PICTURES]) + [stem + e for e in PICTURES]:
            if candidate in self._entries:
                return candidate
        return None

    def shader(self, name):
        """The text of a shader script, or None. The name goes without its ending.

        As in ScanAndLoadShaderFiles the first entry of a name counts, and the files follow each other from the weakest pack to
        the strongest, the last file of a pack first; before them those called .oshader the other way round."""
        if self._shaders is None:
            self._shaders = {}
            files = lambda ending: sorted((p for p in self._ranks if p.endswith(ending) and p.count('/') <= (2 if self._entries[p][0] else 1)),
                                          key=lambda p: (self._ranks[p][0], -self._ranks[p][1]))
            for text in self.texts(files('.oshader')[::-1] + files('.shader')):
                for title, body in shader_texts(text):
                    self._shaders.setdefault(title, body)
        return self._shaders.get(os.path.splitext(self.key(name))[0] if self.key(name).endswith(PICTURES) else self.key(name))

    def close(self):
        for pack in self._packs.values():
            pack.close()

    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.close()


_SHADER_WORDS = re.compile(r'//[^\n]*|/\*.*?(?:\*/|\Z)|"([^"]*)"?|[^\x00-\x20]+', re.S)


def shader_texts(text):
    """[(name, text between its outer brackets)] of a .shader file. One broken entry, and the engine leaves out the whole file."""
    out, at = [], 0

    def word():
        """(text, where it begins); words end at blanks only, as with COM_ParseExt"""
        nonlocal at
        while True:
            found = _SHADER_WORDS.search(text, at)
            if found is None:
                return '', len(text)
            at = found.end()
            if not found.group().startswith(('//', '/*')):
                return found.group() if found.group(1) is None else found.group(1), found.start()
    while True:
        name, start = word()
        if not name:
            return out
        if name[0] == '#':
            at = (text + '\n').index('\n', start)
            continue
        if word()[0] != '{':
            return []
        first, depth = at, 1
        while depth:
            bracket, last = word()
            if not bracket and last == len(text):
                return []
            depth += {'{': 1, '}': -1}.get(bracket, 0)
        out.append((name.lower(), text[first:last]))


class Look:
    """What a shader name shows. pictures: files; missing: names nobody has; cut: its alpha has holes; two_sided."""

    def __init__(self, files, name):
        self.name, self.pictures, self.missing = name, [], []
        script = files.shader(name)
        self.script, wanted = script, []
        if script is None:
            wanted = [name]
        else:
            for line in script.splitlines():
                words = line.split('//')[0].split()
                key = words[0].lower() if words else ''
                if key in ('map', 'clampmap', 'normalmap', 'specularmap', 'rmomap', 'glowmap'):
                    wanted += words[1:2]
                elif key in ('animmap', 'clampanimmap', 'oneshotanimmap'):
                    wanted += words[2:]
        for path in wanted:
            if path.startswith(('$', '*')) or path.lower().startswith('gfx/fx/$'):
                continue
            found = files.picture(path)
            (self.missing if found is None else self.pictures).append(found or path)
        low = (script or '').lower()
        first = (re.findall(r'\{([^{}]*)\}', re.sub(r'//[^\n]*', '', low)) or [''])[0]       # later layers lie on what this one draws
        self.cut = 'alphafunc' in first
        self.blend = bool(re.search(r'blendfunc\s+(blend|gl_src_alpha)', first)) and not self.cut
        self.two_sided = bool(re.search(r'cull\s+(none|twosided|disable)', low))
        self.nothing = bool(re.search(r'surfaceparm\s+nodraw', low))


# -------------------------------------------------------------------------------------------------------------- models
def read_skin(text):
    """[(surface, shader)] of a .skin file, in its order."""
    out = []
    for line in text.replace('\r', '').split('\n'):
        name, comma, shader = line.partition(',')
        if comma and name.strip():
            out.append((name.strip(), shader.strip()))
    return out


def model_head(data):
    """(skeleton, bones, levels, surfaces) from the first 164 bytes of a .glm."""
    if len(data) < 164 or data[:4] != ghoul2.GLM or struct.unpack_from('<i', data, 4)[0] != ghoul2.VERSION:
        raise FormatError('no .glm of version 6')
    bones, levels, _, surfaces = struct.unpack_from('<4i', data, 140)
    return cstr(data[72:136]), bones, levels, surfaces


def sound(model):
    """Refuses a model that the engine could not draw: numbers that are none, triangles and weights that point nowhere."""
    if not model.surfaces or not model.surfaces[0].lods:
        raise FormatError('it is damaged: no surface, or no level of detail')
    for surface in model.surfaces:
        wrong = None
        if not -1 <= surface.parent < len(model.surfaces):
            wrong = 'a parent that is not there'
        for part in surface.lods:
            if not all(np.isfinite(v).all() for v in (part.places, part.normals, part.uvs, part.weights)):
                wrong = 'a vertex with a value that is no number'
            elif len(part.triangles) and not 0 <= part.triangles.min() <= part.triangles.max() < len(part.places):
                wrong = 'a triangle whose corner is not there'
            elif len(part.bones) and not 0 <= part.bones.min() <= part.bones.max() < model.bone_count:
                wrong = 'weights on a bone that is not there'
        if wrong:
            raise FormatError('it is damaged: surface %s has %s' % (surface.name, wrong))


class Bones:
    """The bones of a .gla without its frames: name (path), names, parents, base [n, 3, 4], frames (their number)."""

    def __init__(self, name, names, parents, base, frames=0):
        self.name, self.names, self.parents, self.base, self.frames = name, list(names), list(parents), base, frames

    @classmethod
    def read(cls, files, path):
        data = files.read(path + '.gla', 100)
        if data[:4] != ghoul2.GLA:
            raise FormatError(path + '.gla: no .gla')
        frames, _, count = struct.unpack_from('<3i', data, 76)
        if not 0 < count <= 1024:
            raise FormatError('%s.gla: %d bones' % (path, count))
        data = files.read(path + '.gla', 100 + count * 400)
        names, parents, base = [], [], []
        try:
            for at in struct.unpack_from('<%di' % count, data, 100):
                names.append(cstr(data[100 + at:164 + at]))
                parents.append(struct.unpack_from('<i', data, 168 + at)[0])
                base.append(struct.unpack_from('<12f', data, 172 + at))
            ghoul2.steps(parents)
        except (struct.error, FormatError) as error:
            raise FormatError('its skeleton %s.gla is damaged: %s' % (path, error)) from None
        base = np.array(base, float).reshape(count, 3, 4)
        if not np.isfinite(base).all():
            raise FormatError('its skeleton %s.gla is damaged: a place that is no number' % path)
        return cls(path, names, parents, base, frames)

    def identity(self):
        """A short name for these bones: the same for all skeletons with the same names, parents and resting places."""
        text = json.dumps([[n.lower(), p] + [round(float(v), 1) + 0.0 for v in b[:, 3]]
                           for n, p, b in zip(self.names, self.parents, self.base)])
        return '%d_%08x' % (len(self.names), zlib.crc32(text.encode()))


class Source:
    """A player model of the installation.

    model (ghoul2.ModelFile), bones (Bones), skins {file name: [(surface, shader)]}, gender, icons and other files of its folder"""

    def __init__(self, files, name):
        self.files, self.name = files, name.lower()
        self.folder = PLAYERS + self.name + '/'
        self.path = self.folder + 'model.glm'
        if not files.has(self.path):
            raise FormatError('no player model "%s" in %s' % (name, files.folder))
        self.data = files.read(self.path)
        try:
            self.model = ghoul2.ModelFile(self.data)
            sound(self.model)
        except (FormatError, struct.error, ValueError, IndexError) as error:
            raise FormatError('%s: %s' % (name, error)) from None
        skeleton = Files.key(self.model.skeleton)
        if not files.has(skeleton + '.gla'):
            raise FormatError('%s: its skeleton %s.gla is missing' % (name, skeleton))
        self.bones = Bones.read(files, skeleton)
        if self.model.bone_count != len(self.bones.names):
            if self.model.bone_count != 72 or '_humanoid' not in skeleton or len(self.bones.names) != 53:
                raise FormatError('%s has %d bones, its skeleton %s has %d; the engine refuses such a model' % (
                    name, self.model.bone_count, skeleton, len(self.bones.names)))
            self._renumber()
        self.others = [n[len(self.folder):] for n in files.names(self.folder) if n != self.path]
        self.skins = {n: read_skin(files.text(self.folder + n)) for n in self.others if SKIN_NAMES.match(n)}
        self.icons = [n for n in self.others if n.startswith('icon_') and n.endswith(PICTURES)]
        sounds = files.text(self.folder + 'sounds.cfg').split() if 'sounds.cfg' in self.others else []
        self.gender = sounds[1][:1].lower() if len(sounds) > 1 and sounds[1][:1].lower() in 'fmn' else 'm'

    def _renumber(self):
        table = np.array(JEDI_OUTCAST_BONES)
        for surface in self.model.surfaces:
            for part in surface.lods:
                part.bones = table[part.bones]

    def looks(self):
        """{shader name: Look} for everything that the skins and the model name."""
        names = {shader for lines in self.skins.values() for _, shader in lines}
        if not self.skins:
            names |= {s.shader for s in self.model.surfaces if not s.flags}
        return {name: Look(self.files, name) for name in sorted(names)
                if name and name != '*off' and not name.startswith('[')}

    def first_skins(self):
        """The skin files of what the model wears first: one for all of it, or one each for head, torso and legs."""
        for name in ('model_default.skin', 'model_siege.skin'):
            if self.skins.get(name):
                return [name]
        first = {}
        for name in sorted(self.skins):
            first.setdefault(SKIN_NAMES.match(name).group(1), name)
        return [first['model']] if 'model' in first else [first[part] for part in ('head', 'torso', 'lower') if part in first]

    def default_skin(self):
        """[(surface, shader)] of what the model wears first."""
        return [line for name in self.first_skins() for line in self.skins[name]]

    def scale(self):
        """The size at which the game shows the model: the smallest or largest that an NPC of it has, else 1."""
        return npc_scales(self.files).get(self.name, 1.0)


def _npc_texts(files):
    paths = (path for path in files.names('ext_data/npcs/') if path.endswith('.npc'))
    return (re.sub(r'//[^\n]*', '', text) for text in files.texts(paths))


def npc_names(files):
    """What "npc spawn" knows, in small letters."""
    if not hasattr(files, 'npc_names'):
        files.npc_names = {name.lower() for text in _npc_texts(files) for name in re.findall(r'([^\s{}]+)\s*\{', text)}
    return files.npc_names


def npc_scales(files):
    """{model: size} from ext_data/npcs/*.npc. A person of 64 units has 1."""
    if not hasattr(files, 'npc_scales'):
        files.npc_scales = out = {}
        for text in _npc_texts(files):
            for body in re.findall(r'\{(.*?)\}', text, re.S):
                model = re.search(r'(?im)^\s*playermodel\s+"?([^\s"/]+)', body)
                scale = re.search(r'(?im)^\s*scale\s+"?(\d+)', body)
                if model and scale and int(scale.group(1)) > 0:
                    out.setdefault(model.group(1).lower(), int(scale.group(1)) / 100.0)
    return files.npc_scales


# ---------------------------------------------------------------------------------------------------------------- list
def _store(cache, name):
    return os.path.join(cache, name) if cache else None


def _load(path):
    try:
        with open(path, encoding='utf8') as handle:
            stored = json.load(handle)
        return stored['models'] if stored.get('version') == LIST_VERSION else {}
    except (OSError, ValueError, KeyError, TypeError):
        return {}


def _save(path, models):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    handle, temporary = tempfile.mkstemp(dir=os.path.dirname(path), suffix='.tmp')
    with os.fdopen(handle, 'w', encoding='utf8') as out:
        json.dump({'version': LIST_VERSION, 'models': models}, out)
    try:
        os.replace(temporary, path)
    except OSError:                                    # another process has it open: the next run stores it
        os.remove(temporary)


def survey(files, judge, pattern=None, cache=None, progress=None):
    """What there is to choose from: a list of dicts, one for each player model.

    judge(bones, height) -> (can be ported, why). cache: a folder in which the measured heights are kept."""
    store, out = _store(cache, 'port_models.json'), []
    known = _load(store) if store else {}
    fresh, skeletons = {}, {}
    names = [n for n in files.players() if pattern is None or fnmatch.fnmatchcase(n, pattern.lower())]
    for number, name in enumerate(names):
        if progress:
            progress(number, len(names), name)
        path = PLAYERS + name + '/model.glm'
        stamp = files.stamp(path)
        try:
            files.read(path, 4)                        # the same model may lie in a good pack and in one that needs a password
            facts = fresh[stamp] = known.get(stamp) or fresh.get(stamp) or _measure(files, path)
        except (FormatError, OSError) as error:
            facts = _unreadable(error)
        entry = dict(facts, name=name, pack=files.pack(path), stock=files.stock(path),
                     skins=[n for n in (f.rsplit('/', 1)[1] for f in files.names(PLAYERS + name + '/')) if SKIN_NAMES.match(n)],
                     ours=files.has(PLAYERS + name + '/port.json'))
        out.append(entry)
        if 'problem' in facts:
            entry.update(portable=False, reason=facts['problem'])
            continue
        skeleton = Files.key(facts['skeleton'])
        if skeleton not in skeletons:
            try:
                bones = Bones.read(files, skeleton)
                skeletons[skeleton] = bones, bones.identity()
            except KeyError:
                skeletons[skeleton] = 'its skeleton %s.gla is missing' % skeleton, ''
            except (FormatError, struct.error, ValueError) as error:
                skeletons[skeleton] = str(error), ''
        bones, entry['bones_id'] = skeletons[skeleton]
        if entry['ours'] or 'rots_rig_' in skeleton:
            entry.update(portable=False, reason='stands on a skeleton of Revenge of the Sith already')
        elif isinstance(bones, str):
            entry.update(portable=False, reason=bones)
        else:
            entry['portable'], entry['reason'] = judge(bones, facts['height'])
    if store and any(stamp not in known for stamp in fresh):
        _save(store, dict(known, **fresh))
    return out


def _measure(files, path):
    data = files.read(path)
    try:
        skeleton, bones, levels, surfaces = model_head(data)
        model = ghoul2.ModelFile(data)
        sound(model)
        shown = [s.lods[0] for s in model.surfaces if not s.flags and len(s.lods[0].places)]
        low, high = min(p.places[:, 2].min() for p in shown), max(p.places[:, 2].max() for p in shown)
        return dict(skeleton=skeleton, bones=bones, levels=levels, surfaces=surfaces, height=round(float(high - low), 1),
                    triangles=int(sum(len(p.triangles) for p in shown)))
    except (FormatError, struct.error, ValueError, IndexError) as error:
        return _unreadable(error)


def _unreadable(error):
    return dict(problem='cannot be read: %s' % error, skeleton='', bones=0, levels=0, surfaces=0, height=0.0, triangles=0)
