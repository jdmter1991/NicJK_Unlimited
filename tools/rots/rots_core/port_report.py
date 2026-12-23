"""The acceptance list for one ported model: what was shown, by which number, and what only a look into the game can show.

"yes" stands only for what was tested for this very model in this run; "open" is what the tool cannot test itself."""
import io
import os
import re
import zipfile

from . import ghoul2, port_build, port_check
from .common import FormatError
from .port_source import Bones, Files, shader_texts, sound

YES, LOOK, NO, OPEN = 'yes', 'look', 'NO', 'open'
STATE = {port_check.OK: YES, port_check.LOOK: LOOK, port_check.BAD: NO}


class Originals:
    """The files that a conversion reads, looked at before and after. Only their length, their time and the model itself: some packs have gigabytes."""

    def __init__(self, source):
        self.source, files = source, source.files
        self.paths = sorted({files.pack(source.path), files.pack(source.bones.name + '.gla')})
        self.before = self._look()

    def _look(self):
        return [(os.path.getsize(p), os.stat(p).st_mtime_ns) if os.path.isfile(p) else None for p in self.paths]

    def _model_again(self):
        pack = self.source.files.pack(self.source.path)
        if not pack.lower().endswith('.pk3'):
            return port_build._load(pack)
        with zipfile.ZipFile(pack) as again:
            return again.read(next(n for n in reversed(again.namelist()) if Files.key(n) == self.source.path))

    def unchanged(self):
        """(bool, text)"""
        names = ', '.join(os.path.basename(p) for p in self.paths)
        if self._look() != self.before:
            return False, 'length or time of %s has changed since the start' % names
        same = self._model_again() == self.source.data
        return same, ('%s: the same length and time as before, and model.glm in it the same bytes' if same else '%s: model.glm has other bytes than before') % names


def read_back(path, package):
    """Opens what was written and compares it with what was meant. -> (bool, text)"""
    home = port_build.PLAYERS + package.record['name'] + '/'
    try:
        if os.path.isdir(path):
            top = path[:-len(home)] if path.replace(os.sep, '/').endswith(home) else os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(path))))
            load = lambda name: port_build._load(os.path.join(top, *name.split('/')))
            names = [n for n in package.files if os.path.isfile(os.path.join(top, *n.split('/')))]
        else:
            with open(path, 'rb') as handle:
                pack = zipfile.ZipFile(io.BytesIO(handle.read()))
            load, names = pack.read, pack.namelist()
        other = [n for n in package.files if n not in names or load(n) != package.files[n]]
        model = ghoul2.ModelFile(load(home + 'model.glm'))
        sound(model)
    except (OSError, KeyError, ValueError, zipfile.BadZipFile, FormatError) as error:
        return False, '%s cannot be read again: %s' % (path, error)
    if other:
        return False, '%s: %s is not what was made' % (path, other[0])
    return True, '%s, %d files, read again and compared; model.glm: %d surfaces, %d levels of detail' % (
        os.path.basename(path.rstrip('\\/')), len(names), len(model.surfaces), len(model.surfaces[0].lods))


def _skeleton(made, package):
    """The skeleton of the game is only named by the model, never written."""
    target, files = made.target, made.source.files
    written = [n for n in package.files if n.endswith('.gla')] if package else []
    if written:
        return NO, 'the pack holds a skeleton: ' + written[0]
    text = '%s.gla, %d bones; the pack holds no skeleton and no animation' % (target.path, len(target.names))
    if package and (package.model.skeleton != target.path or package.model.bone_count != len(target.names)):
        return NO, 'model.glm names another skeleton: %s, %d bones' % (package.model.skeleton, package.model.bone_count)
    if not files.has(target.path + '.gla'):
        return LOOK, text + '. This installation does not have it yet: make it with "rots.py native" and install what that writes; until then the game shows an ordinary model instead'
    there = Bones.read(files, target.path)
    if there.names != list(target.names) or list(there.parents) != list(target.parents):
        return NO, 'the installed %s.gla has other bones; make the characters anew with "rots.py native"' % target.path
    return YES, text + '; the installed one has the same bones'


def _hilts(made, package):
    """The hilts lie with the original characters, not in the pack of the model."""
    text = package.files[port_build.PLAYERS + package.record['name'] + '/rots.cfg'].decode('latin1')
    wanted = sorted({name for line in text.splitlines() if line.startswith('hilts ') for name in line.split()[1:]})
    files = made.source.files
    there = {name for text in files.texts(p for p in files.names('ext_data/sabers/') if p.endswith('.sab')) for name, _ in shader_texts(text)}
    lost = [name for name in wanted if name.lower() not in there]
    if lost:
        return LOOK, '%s: not in this installation. They come with the characters of "rots.py native"; install all of them, or a hilt of Jedi Academy is shown' % ', '.join(lost)
    return YES, ', '.join(wanted) + ': installed'


def _computer(package):
    """The entries of an NPC and of a bot, and what to type for them."""
    name, load = package.record['name'], lambda place: package.files.get(place % package.record['name'], b'').decode('latin1')
    npc, bot = load(port_build.NPC), re.search(r'(?m)^name\s+"(.+)"$', load(port_build.BOT))
    if npc.count('playerModel\t%s\n' % name) != 2 or not bot:
        return NO, 'the pack has no entries for them'
    return YES, 'npc spawn %s (an enemy), npc spawn %s_ally (a friend), addbot "%s"' % (name, name, bot.group(1))


def _textures(source):
    looks = source.looks()
    missing = sorted({name for look in looks.values() for name in look.missing})
    if missing:
        return LOOK, '%d of %d shaders lack a picture, as in the original: %s' % (sum(bool(l.missing) for l in looks.values()), len(looks), ', '.join(missing[:6]))
    return YES, 'all %d shaders and their pictures are there' % len(looks)


def lines(made, package=None, path=None, originals=None):
    """[(state, what, text)]"""
    source, target, facts, verdict, pairs = made.source, made.target, made.result.facts, made.checks(), made.pairs()
    follows, alone = pairs.loose()
    files, record = source.files, port_build.digest(source.data)
    of = {line['what']: line for line in verdict.lines}                # for the lines that are there once
    out = [(YES, 'original model', '%s from %s, sha256 %s' % (source.path, os.path.basename(files.pack(source.path)), record)),
           (YES if made.chosen else LOOK, 'skeleton and class', '%s with the class %s, %s' % (target.path.rsplit('/', 1)[-1], target.fighter.name,
                                                                                    'chosen by you' if made.chosen else 'only proposed (%s)' % made.suggestion[1]))]
    by_hand = sum(line.why == 'set by hand' for line in made.result.lines)
    unsure = [line.name for line in made.result.lines if 0.3 < line.confidence < 0.9]
    out.append((LOOK if unsure else YES, 'bones', '%d of %d have a partner (%d set by hand), %d move with their parent%s%s' % (
        len(pairs.source) - len(follows), len(pairs.source), by_hand, len(follows), ': ' + ', '.join(follows[:8]) if follows else '',
        '; look at ' + ', '.join(unsure[:8]) if unsure else '')))
    if alone:
        out.append((YES, 'bones of the skeleton', '%d have no partner in the model and move nothing or little of it: %s' % (len(alone), ', '.join(b['name'] for b in alone[:6]) + (' ...' if len(alone) > 6 else ''))))
    worst = max(pairs.gaps.items(), key=lambda gap: gap[1]) if pairs.gaps else ('', 0)
    out.append((YES, 'places of the joints', 'the largest distance between a joint of the fitted model and that of the skeleton is %.1f units (%s); sliders below 1 leave one on purpose' % (worst[1], worst[0])))
    out.append((STATE[of['numbers']['level']] if 'numbers' in of else YES, 'skinning', '%d vertices and %d triangles; all places and normals are numbers, all weights add up to one; %d vertices lost a small weight' % (
        facts['vertices'], facts['triangles'], facts['weights_cut'])))
    out += [(STATE[line['level']], line['what'], line['text']) for line in verdict.lines if line['what'] not in ('numbers', 'not tried', 'tried')]
    seen = [line['level'] for line in verdict.lines if line['what'] in ('stretch', 'spikes', 'turned over', 'floor', 'arms inside') or line['what'].startswith('hand ')]
    out.append((STATE[max(seen, key=[port_check.OK, port_check.LOOK, port_check.BAD].index)] if 'tried' in of and seen else NO, 'original animations',
                of['tried']['text'] if 'tried' in of else 'none could be tried'))
    if 'not tried' in of:
        out.append((LOOK, 'not tried', of['not tried']['text']))
    state, about = _textures(source)
    out.append((state, 'textures', about))
    tags = [name for name, _, _ in target.tags()]
    if package:
        there = {s.name.lower() for s in package.model.surfaces if s.flags & ghoul2.BOLT}
        lost = [name for name in tags if name.lower() not in there]
        out.append((NO if lost else YES, 'attachments', 'missing: ' + ', '.join(lost) if lost else 'all %d points for hilts, effects and cuts lie on the bones of the skeleton (%s ...)' % (len(tags), ', '.join(tags[:4]))))
    state, about = _skeleton(made, package)
    out.append((state, 'original skeleton', about))
    if package:
        state, about = _hilts(made, package)
        out.append((state, 'hilts', about))
        state, about = _computer(package)
        out.append((state, 'NPC and bot', about))
    out.append((OPEN, 'parts that cross', 'only the forearms and hands are measured against the trunk ("arms inside"), not robes, hair and legs; look at the pictures and at some clips'))
    if originals:
        same, text = originals.unchanged()
        out.append((YES if same else NO, 'original pack', text))
    if path:
        good, text = read_back(path, package)
        out.append((YES if good else NO, 'export', text))
    else:
        out.append((OPEN, 'export', 'nothing was exported yet'))
    out.append((OPEN, 'in the game', 'this tool does not start the game. Install the pack beside the characters of "rots.py native", then "model %s" and "kill" in the console (a new model waits for the next life), and look at a run, an attack and a fall'
                % (package.record['name'] if package else port_build.name_for(source))))
    return out


def verdict(entries):
    states = {state for state, _, _ in entries}
    return 'not ready: see NO below' if NO in states else 'ready to be tried in the game; look at the lines marked "look" first' if LOOK in states else 'ready to be tried in the game'


def text(made, entries):
    """The list as a file. Its first line holds port_build.MARK."""
    head = 'Report of rots.py port: %s as %s' % (made.source.name, made.target.fighter.name)
    out = [head, '=' * len(head), '', verdict(entries), '']
    return '\n'.join(out + ['[%-4s] %-22s %s' % entry for entry in entries]) + '\n'
