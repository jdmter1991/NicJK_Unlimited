"""The files of a ported model, and the pack they go into.

  models/players/<name>_rots/  model.glm, all skins and icons of the original, sounds.cfg, behavior.beh, rots.cfg, port.json
  ext_data/npcs/<name>_rots.npc, scripts/<name>_rots.bot      the fighter as an NPC and as a bot

The name of the original stays the name of the stand-in: a player without the skeletons of the game sees the original model."""
import copy
import hashlib
import io
import json
import os
import re
import struct
import sys
import tempfile
import zipfile
import zlib

from . import VERSION, ghoul2, native, port_convert
from .common import FormatError
from .port_source import PICTURES, PLAYERS, SKIN_NAMES, Look, npc_names

SUFFIX = '_rots'
RECORD = 'port.json'
RECORD_VERSION = 1
MAX_PATH = 63                      # MAX_QPATH less the zero at the end
HUMANOID = 53                      # bones of the skeleton with which Jedi Academy accepts a player model
CARRIED = ('playerchoice.txt', 'sounds.cfg')
SHADERS, NPC, BOT = 'shaders/%s.shader', 'ext_data/npcs/%s.npc', 'scripts/%s.bot'
MOST_BOT_NAME = 30                 # MAX_NETNAME less "ROTS " and the zero at the end
RESERVED = re.compile(r'rots_|_humanoid|assets\d|(con|prn|aux|nul|com\d|lpt\d)$')         # the originals, the skeletons, the game, Windows
MARK = b'rots.py port'             # in every picture and report that is written beside a pack
NOT_OURS = '%s was not made by this tool and stays as it is; "%s" needs another name (--name) or another folder'


def result_name(source_name, most=MAX_PATH):
    """'joruus_c'baoth' -> 'joruus_c_baoth_rots'"""
    return re.sub(r'[^a-z0-9_\-]+', '_', source_name.lower())[:max(most - len(SUFFIX), 1)].rstrip('_-') + SUFFIX


def name_for(source):
    """result_name, so short that the longest name of a skin or picture of the model still fits behind it."""
    longest = max(len(n) for n in list(source.skins) + source.icons + ['model_default.skin'])
    return result_name(source.name, MAX_PATH - len(PLAYERS) - 1 - longest)


def short_note(source, name):
    """A line for the user if the name had to be cut."""
    if name == name_for(source) != result_name(source.name):
        return '"%s" is called %s: with a longer name the files of the model would exceed %d characters' % (source.name, name, MAX_PATH)


def checked_name(source, name=None):
    """The name of the result. It belongs to no model, skeleton, pack or other file that is there already, except an earlier result of
    the same model."""
    name, files = (name or name_for(source)).lower(), source.files
    if not re.fullmatch(r'[a-z0-9_\-]+', name):
        raise FormatError('"%s": a name has letters, digits, - and _ only' % name)
    if RESERVED.match(name):
        raise FormatError('"%s" is kept for the original characters, the skeletons, the game or Windows; choose another name (--name)' % name)
    home, earlier = PLAYERS + name + '/', None
    if files.names(home):
        earlier = record_of(lambda: files.read(home + RECORD))
        if earlier is None:
            raise FormatError('the installation has another model "%s"; choose another name (--name)' % name)
        _same_model(earlier, source.name, name)
    elif name in npc_names(files) or name + '_ally' in npc_names(files):
        raise FormatError('the installation has an NPC "%s"; choose another name (--name)' % name)
    for place in (SHADERS % name, NPC % name, BOT % name):
        if files.has(place) and place not in ((earlier or {}).get('files') or []):
            raise FormatError('"%s" would replace %s of the installation; choose another name (--name)' % (name, place))
    for pack in files.packs_called(name + '.pk3'):
        _same_model(_earlier(pack, name), source.name, name)
    return name


def digest(data):
    return hashlib.sha256(data).hexdigest()


# ----------------------------------------------------------------------------------------------------------- surfaces
def _parents_first(surfaces):
    """Numbers of the surfaces so that the root is the first and everybody comes after its parent."""
    children, out = {}, []
    for number, surface in enumerate(surfaces):
        children.setdefault(surface.parent, []).append(number)
    ready = children.pop(-1, [0])
    while ready:
        number = ready.pop(0)
        out.append(number)
        ready = sorted(ready + children.pop(number, []))
    return out + sorted(n for numbers in children.values() for n in numbers)


def finish_surfaces(ported):
    """Puts the bolts of the game's skeleton in and cuts surfaces that need too many bones. -> surfaces, {name: names of its pieces}"""
    levels = len(ported.surfaces[0].lods)
    wanted = {name.lower(): (name, matrix, bone) for name, matrix, bone in ported.target.tags()}
    out, cut, moved = [], {}, {}
    for number in _parents_first(ported.surfaces):
        surface = copy.copy(ported.surfaces[number])                  # the ported model stays as it is, for another export
        low = surface.name.lower()
        parent = moved.get(surface.parent, 0 if out else -1)
        own = wanted.pop(low, None)
        if own and low in port_convert.FROM_RIG:
            made = ghoul2.tag(surface.name, own[1], own[2], levels, parent)
            made.flags = surface.flags | ghoul2.BOLT
            pieces = [made]
        else:
            surface.parent = parent
            pieces = [surface] if port_convert.is_tag(surface) else _cut(surface)
        moved[number] = len(out)
        out += pieces
        if len(pieces) > 1:
            cut[low] = [p.name for p in pieces]
    for name, matrix, bone in wanted.values():
        out.append(ghoul2.tag(name, matrix, bone, levels, 0))
    return out, cut


def fits(surface):
    """Is it within what the engine takes in one surface?"""
    return all(len(part.used_bones()) <= ghoul2.MAX_BONES and len(part.places) <= ghoul2.MAX_VERTICES and
               len(part.triangles) <= ghoul2.MAX_TRIANGLES for part in surface.lods)


def _size_note(model):
    most = lambda count: max(count(part) for surface in model.surfaces for part in surface.lods)
    return '%d surfaces; the largest have %d vertices (limit %d), %d triangles (%d), %d bones (%d)' % (
        len(model.surfaces), most(lambda p: len(p.places)), ghoul2.MAX_VERTICES, most(lambda p: len(p.triangles)), ghoul2.MAX_TRIANGLES,
        most(lambda p: len(p.used_bones())), ghoul2.MAX_BONES)


def _cut(surface):
    """[surface] or its pieces. The lower levels of a cut surface become empty: they are made anew from the first."""
    if fits(surface):
        return [surface]
    out = []
    for number, piece in enumerate(ghoul2.split(surface.lods[0])):
        name = surface.name if number == 0 else '%s_part%d' % (surface.name[:ghoul2.MAX_NAME - 8], number + 1)
        out.append(ghoul2.Surface(name, surface.shader, [piece], surface.parent, surface.flags))
    return out


def model_bytes(ported, name, surfaces, with_levels=True):
    """The .glm with its levels of detail. Good levels of the original stay, others are made by tools/glm_lod.py."""
    count = len(ported.surfaces[0].lods)
    if any(len(s.lods) != count for s in surfaces):
        for surface in surfaces:
            surface.lods = surface.lods[:1]
    data = ghoul2.write_glm('%s%s/model.glm' % (PLAYERS, name), ported.target.path, len(ported.target.names), surfaces)
    if not with_levels:
        return data
    tools = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    if tools not in sys.path:
        sys.path.append(tools)
    import glm_lod
    model = glm_lod.parse(data)
    return glm_lod.write(model, glm_lod.build(model)[0])


# ---------------------------------------------------------------------------------------------------- skins and shaders
class Textures:
    """With copy=True everything the model shows moves to its new folder, except files of Jedi Academy itself."""

    def __init__(self, source, name, copy):
        self.source, self.files, self.name, self.copy = source, source.files, name, copy
        self.result, self.texts, self.names, self._taken = {}, [], {}, {}

    def shader(self, shader):
        """The name of a shader in the new model."""
        if not self.copy or not shader or shader == '*off' or shader.startswith('['):
            return shader
        if shader not in self.names:
            self.names[shader] = self._move(shader)
        return self.names[shader]

    def _move(self, shader):
        look = Look(self.files, shader)
        if look.script is None:
            return self._picture(look.pictures[0]) if look.pictures else shader
        if all(self.files.stock(p) for p in look.pictures):
            return shader
        text, name = look.script, self._path(shader, '')
        for word in sorted(set(re.findall(r'[^\s{}"]+/[^\s{}"]+', text)), key=len, reverse=True):
            found = self.files.picture(word)
            if found and not self.files.stock(found):
                text = re.sub(r'(?<![^\s"])%s(?![^\s"])' % re.escape(word), lambda _: self._picture(found), text)
        self.texts.append('%s\n{%s}\n' % (name, text))
        return name

    def _picture(self, path):
        if self.files.stock(path):
            return os.path.splitext(path)[0]
        name = self._path(path, os.path.splitext(path)[1])
        self.result[name + os.path.splitext(path)[1]] = self.files.read(path)
        return name

    def _path(self, path, ending):
        """A free name in the new folder; the same one each time for the same file."""
        stem = os.path.splitext(path)[0] if path.lower().endswith(PICTURES) else path
        stem = (PLAYERS + self.name + '/' + re.sub(r'[^!-~]', '_', stem.rsplit('/', 1)[-1].lower()))[:MAX_PATH - len(ending) - 3]
        name, number = stem, 1
        while self._taken.setdefault((name, bool(ending)), path) != path:
            number += 1
            name = '%s_%d' % (stem, number)
        return name


def skin_text(lines, cut, textures):
    out = []
    for surface, shader in lines:
        for name in cut.get(surface.lower(), [surface]):
            out.append('%s,%s' % (name, textures.shader(shader)))
    return '\n'.join(out) + '\n'


# -------------------------------------------------------------------------------------------------------------- files
class Package:
    """files {path: bytes}, record (what port.json holds), model (ghoul2.ModelFile), notes: lines for the report"""

    def __init__(self, files, record, model, notes):
        self.files, self.record, self.model, self.notes = files, record, model, notes


def build(ported, name=None, title=None, checks=None, with_levels=True, drawn=None):
    """Everything the ported model consists of. drawn: {skin: .png} for a model that has no pictures for the menu."""
    source, target = ported.source, ported.target
    name, title = checked_name(source, name), _title(title or '') or _title(source.name)
    folder, notes = PLAYERS + name + '/', [note for note in [short_note(source, name)] if note]
    surfaces, cut = finish_surfaces(ported)
    textures = Textures(source, name, ported.settings['textures'] == 'copy')
    for surface in surfaces:
        surface.shader = textures.shader(surface.shader)
    data = model_bytes(ported, name, surfaces, with_levels)
    files = {folder + 'model.glm': data}
    for skin, lines in source.skins.items():
        files[folder + skin] = skin_text(lines, cut, textures).encode('latin1')
    if not source.skins:
        files[folder + 'model_default.skin'] = skin_text([(s.name, s.shader) for s in surfaces if not s.flags], {}, textures).encode('latin1')
        notes.append('the original has no skin file; one was made from the names in its model')
    for icon in source.icons + [n for n in CARRIED if n in source.others]:
        files[folder + icon] = source.files.read(source.folder + icon)
    for skin, picture in (drawn or {}).items():
        files['%sicon_%s.png' % (folder, skin)] = picture
    if drawn:
        notes.append('the original has no picture for the menu; %d were drawn' % len(drawn))
    texts = target.text_files()
    files.setdefault(folder + 'sounds.cfg', texts['sounds.cfg'].encode())
    files[folder + 'behavior.beh'] = texts['behavior.beh'].encode()
    cape = native.CAPE_LINE if ported.facts['capes'] else ''
    files[folder + 'rots.cfg'] = (_fighter_text(texts['rots.cfg'], title, _stand_in(source, texts['rots.cfg'])) + cape).encode('latin1')
    files.update(computer_files(source, target, name, title, files[folder + 'sounds.cfg'].decode('latin1')))
    if ported.settings['sabers']:
        _own_sabers(files, target.fighter.hilts, ported.settings['sabers'])
    if ported.settings['blade']:
        _own_blade(files, ported.settings['blade'])
    files.update(textures.result)
    if textures.texts:
        files[SHADERS % name] = '\n'.join(textures.texts).encode('latin1')
    model = ghoul2.ModelFile(data)
    record = _record(ported, name, title, model, checks)
    record['files'] = sorted(list(files) + [folder + RECORD])
    files[folder + RECORD] = (json.dumps(record, indent=1) + '\n').encode()
    notes += [_size_note(model)] + _notes(source, files, folder, cut, textures)
    long = [p for p in files if len(p) > MAX_PATH]
    if long:
        raise FormatError('%s: longer than %d characters; give the result a shorter name (--name)' % (long[0], MAX_PATH))
    return Package(files, record, model, notes)


def _stand_in(source, text):
    """The original itself, if the game takes it as a player model; otherwise the one of the class."""
    if len(source.bones.names) == HUMANOID and '_humanoid' in source.bones.name:
        return source.files.spelled(source.path).split('/')[-2]
    return re.search(r'(?m)^standin (.+)$', text).group(1)


def _own_sabers(files, hilts, sabers):
    """Other lightsabers in the hands of the fighter, in the order of the different hilts of his class; the last one stands for the rest."""
    usual = list(dict.fromkeys(native.hilt_name(hilt) + '_' + colour for hilt, colour in hilts))
    for i, name in enumerate(usual):
        word = re.compile(rb'(?<![\w])%s(?![\w])' % name.encode())
        for path in files:
            if path.endswith(('/rots.cfg', '.npc', '.bot')):
                files[path] = word.sub(sabers[min(i, len(sabers) - 1)].encode('latin1'), files[path])


def _own_blade(files, colour):
    """Blades of another colour for bot and NPC. The hilts of the original keep theirs: it is a part of them."""
    number = str(port_convert.BLADES.index(colour)).encode()
    for path in files:
        if path.endswith('.bot'):
            files[path] = re.sub(rb'(?m)^(color\d\t+)\d', rb'\g<1>' + number, files[path])
        elif path.endswith('.npc'):
            files[path] = re.sub(rb'(?m)^(\tsaber\t.*)$', rb'\g<1>\n\tsaberColor\t' + colour.encode(), files[path])


def computer_files(source, target, name, title, sounds):
    """The model as an NPC and as a bot. Both hold the hilts of the class and wear what a player does who names no skin."""
    hilts, voice = target.fighter.hilts, (sounds.split() or ['kyle'])[0]
    skin = '|'.join(re.sub(r'^model_|\.skin$', '', n) for n in source.first_skins())
    skin = '' if skin == 'default' else skin
    called = re.sub(r'[\\;%]', ' ', title)[:MOST_BOT_NAME].strip() or name          # these letters mean something in the game's lists
    return {NPC % name: native.npc_text(name, title, hilts, voice, skin).encode('latin1'),
            BOT % name: native.bot_text(name + '/' * bool(skin) + skin, called, hilts).encode('latin1')}


def _title(text):
    text = ' '.join(text.replace('"', "'").split())[:60]
    try:
        text.encode('latin1')
    except UnicodeEncodeError:
        raise FormatError('"%s": the game shows Western European letters only; give the fighter a name with --title' % text) from None
    return text


def _fighter_text(text, title, stand_in):
    """rots.cfg of the class with the name and the stand-in of this model."""
    text = re.sub(r'(?m)^name .*$', lambda _: 'name "%s"' % _title(title), text)
    if re.search(r'[^!-~]', stand_in):                    # COM_ParseExt ends a word there unless it stands in quotes
        stand_in = '"%s"' % stand_in
    return re.sub(r'(?m)^standin .*$', lambda _: 'standin ' + stand_in, text)


def _record(ported, name, title, model, checks):
    source, shown = ported.source, [s for s in model.surfaces if not s.flags]
    return {
        'version': RECORD_VERSION, 'tool': 'rots ' + VERSION, 'name': name, 'title': title,
        'source': {'model': source.name, 'pack': os.path.basename(source.files.pack(source.path)), 'sha256': digest(source.data),
                   'skeleton': source.bones.name, 'bones': source.bones.identity(), 'files_from_the_game_itself': source.files.stock(source.path),
                   'skeleton_pack': os.path.basename(source.files.pack(source.bones.name + '.gla'))},
        'class': ported.target.fighter.name, 'skeleton': ported.target.path,
        'settings': ported.settings,
        'mapping': {line.name: {'part': line.part, 'to': ported.target.names[ported.target.of_line(line)],
                                'confidence': line.confidence, 'why': line.why} for line in ported.lines},
        'facts': dict(ported.facts, surfaces=len(model.surfaces),
                      triangles_by_level=[sum(len(s.lods[k].triangles) for s in shown) for k in range(len(model.surfaces[0].lods))]),
        'checks': checks,
    }


def _notes(source, files, folder, cut, textures):
    notes = []
    if cut:
        notes.append('cut into pieces because of the limits: %s; the lower levels of detail were made anew' % ', '.join(sorted(cut)))
    names = {n for lines in source.skins.values() for _, n in lines}
    looks = [Look(source.files, n) for n in sorted(names) if n and n != '*off' and not n.startswith('[')]
    packs = {os.path.basename(source.files.pack(p)) for look in looks for p in look.pictures if not source.files.stock(p)}
    if textures.copy:
        notes.append('%d textures copied' % len(textures.result))
    elif packs:
        notes.append('textures and shaders stay in %s; the model needs that pack' % ', '.join(sorted(packs)))
    else:
        notes.append("all textures belong to Jedi Academy itself")
    icons = {n[len(folder) + len('icon_'):].rsplit('.', 1)[0] for n in files if n.startswith(folder + 'icon_')}
    bare = sorted(SKIN_NAMES.match(s).group(2) for s in source.skins if s.startswith('model_') and SKIN_NAMES.match(s).group(2) not in icons)
    if bare:
        notes.append('skins without a picture (the menu does not list them, as with the original): ' + ', '.join(bare))
    used = {folder + n for n in list(source.skins) + source.icons + list(CARRIED)}
    left = [n for n in source.others if folder + n not in used and not n.endswith(PICTURES)]
    if left:
        notes.append('not carried over: ' + ', '.join(left[:8]) + (' and %d more' % (len(left) - 8) if len(left) > 8 else ''))
    return notes


# ----------------------------------------------------------------------------------------------------------- writing
def record_of(read):
    """port.json as a dict if it is ours. read() -> bytes, or raises."""
    try:
        record = json.loads(read().decode('utf8'))
        return record if isinstance(record, dict) and record.get('version') and str(record.get('tool', '')).startswith('rots ') else None
    except (KeyError, OSError, ValueError, FormatError):
        return None


def _earlier(path, name):
    """The record of an earlier result in the pack <name>.pk3. A pack with anything else in it is refused."""
    try:
        with zipfile.ZipFile(path) as pack:
            inside = [n for n in pack.namelist() if not n.endswith('/')]
            record = record_of(lambda: pack.read(PLAYERS + name + '/' + RECORD))
    except (OSError, ValueError, RuntimeError, zipfile.BadZipFile):
        record = None
    if record is None:
        raise FormatError(NOT_OURS % (path, name))
    more = sorted(set(inside) - set(record.get('files') or []))
    if more:
        raise FormatError('%s has files that this tool did not put there (%s); it stays as it is. Move them to a pack of their own, '
                          'or choose another name (--name) or folder' % (path, ', '.join(more[:4]) + (' ...' if len(more) > 4 else '')))
    return record


def _same_model(earlier, model, name):
    other = str((earlier.get('source') or {}).get('model', ''))
    if other.lower() != model.lower():
        raise FormatError('"%s" is there already, made from the model "%s"; "%s" needs another name (--name)' % (name, other, model))


def write_beside(folder, name, data):
    """A picture or a report beside the pack. A file of somebody else with this name stays, ours gets the next one. -> the path"""
    if data[:4] == b'\x89PNG':
        chunk = b'tEXtSoftware\0' + MARK
        data = data[:33] + struct.pack('>I', len(chunk) - 4) + chunk + struct.pack('>I', zlib.crc32(chunk)) + data[33:]          # behind the head
    stem, ending = os.path.splitext(name)
    path, number = os.path.join(folder, name), 1
    while os.path.exists(path) and not (os.path.isfile(path) and MARK in _load(path)[:200]):
        number += 1
        path = os.path.join(folder, '%s_%d%s' % (stem, number, ending))
    _replace(path, data)
    return path


def _load(path):
    with open(path, 'rb') as handle:
        return handle.read()


def save(package, folder, loose=False):
    """Writes the pack <name>.pk3, or the files themselves. Nothing that this tool did not make is replaced. -> the path"""
    name = package.record['name']
    if loose:
        return _save_loose(package, folder)
    path = os.path.join(folder, name + '.pk3')
    if os.path.exists(path):
        _same_model(_earlier(path, name), package.record['source']['model'], name)
    out = io.BytesIO()
    with zipfile.ZipFile(out, 'w', zipfile.ZIP_DEFLATED) as pack:
        for place, data in sorted(package.files.items()):
            pack.writestr(zipfile.ZipInfo(place, (2026, 1, 1, 0, 0, 0)), data, zipfile.ZIP_DEFLATED)
    _replace(path, out.getvalue())
    return path


def _save_loose(package, folder):
    """An earlier result is replaced file by file; what somebody else put beside it stays."""
    name, place = package.record['name'], lambda file: os.path.join(folder, *file.split('/'))
    home = PLAYERS + name + '/'
    earlier = record_of(lambda: _load(place(home + RECORD)))
    ours = {f for f in (earlier or {}).get('files', []) if f.startswith(home) or f in [place % name for place in (SHADERS, NPC, BOT)]}
    if earlier is None and os.path.isdir(place(home)) and os.listdir(place(home)):
        raise FormatError(NOT_OURS % (place(home), name))
    if earlier:
        _same_model(earlier, package.record['source']['model'], name)
    foreign = [f for f in package.files if f not in ours and os.path.exists(place(f))]
    if foreign:
        raise FormatError(NOT_OURS % (place(foreign[0]), name))
    for file in ours - set(package.files):
        if '..' not in file.split('/') and os.path.isfile(place(file)):
            os.remove(place(file))
    for file, data in package.files.items():
        _replace(place(file), data)
    return place(home)


def _replace(path, data):
    """A file is either the old one or complete."""
    os.makedirs(os.path.dirname(path), exist_ok=True)
    handle, temporary = tempfile.mkstemp(dir=os.path.dirname(path), suffix='.tmp')
    with os.fdopen(handle, 'wb') as out:
        out.write(data)
    os.replace(temporary, path)
