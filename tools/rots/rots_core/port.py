"""Jedi Academy to "Revenge of the Sith": puts a player model of Jedi Academy onto an original skeleton, so that it fights
with the original moves. These are the steps for a command line or a window; they print nothing and return plain data.

  find     the models of an installation          targets   the classes of fighters
  suggest  a class for a model                    Port      one model: mapping, preview, checks, files

The work is done in port_source (reading), port_look (what a model and the skeletons consist of), port_bones (mapping), port_fit
and port_skin (pose, shape, weights), port_convert (all of that for one model), port_build (files), port_check, port_preview and
port_report (judging)."""
import os

from . import port_bones, port_build, port_check, port_convert, port_look, port_preview, port_report, port_target, port_view
from .common import FormatError
from .port_source import Files, Source, npc_scales, survey

SMALL = 45                         # a model shown below this height (units) fits Yoda better than a human


def _judge(table):
    def judge(bones, height):
        lines = port_bones.assign(bones.names, bones.parents, bones.base, table)
        lacking = port_bones.missing(lines, table)
        wrong = {part: why for part, why in port_bones.doubts(port_bones.joints(lines, bones.base)).items() if part in table.needed}
        if wrong:
            part, why = next(iter(wrong.items()))
            return False, 'no upright body: %s %s' % (port_bones.name_of(part), why)
        if lacking:
            return False, 'no bone for ' + ', '.join(port_bones.name_of(part) for part in lacking[:4]) + (' and %d more' % (len(lacking) - 4) if len(lacking) > 4 else '')
        return True, ''
    return judge


def find(files, pattern=None, cache=None, progress=None):
    """All player models as dicts, see port_source.survey: name, pack, skins, height, triangles, portable, reason ..."""
    out = survey(files, _judge(port_bones.Table()), pattern, cache, progress)
    for entry in out:
        entry['shown_height'] = round(entry['height'] * npc_scales(files).get(entry['name'], 1.0), 1)
    return out


def neighbours(files):
    """Folders beside "base" that hold packs or models too (other mods). They count only when the user adds them."""
    above, out = os.path.dirname(files.folder.rstrip('\\/')), []
    taken = {os.path.normcase(os.path.abspath(p)) for p in [files.folder] + list(files.more)}
    for name in sorted(os.listdir(above)) if os.path.isdir(above) else []:
        folder = os.path.join(above, name)
        if os.path.isdir(folder) and os.path.normcase(folder) not in taken:
            try:
                if any(n.lower().endswith('.pk3') for n in os.listdir(folder)) or os.path.isdir(os.path.join(folder, 'models', 'players')):
                    out.append(folder)
            except OSError:
                pass
    return out


def targets():
    """The classes: name, title, rig, hilts."""
    return port_target.summary()


def suggest(source):
    """(class, why). Only a proposal: size and build of the body decide, the user has the last word."""
    height = _height(source) * source.scale()
    if height < SMALL:
        return 'Yoda', 'the game shows it %.0f units high' % height
    if source.gender == 'f':
        return 'Serra', 'a female voice; %.0f units high' % height
    return 'Anakin', '%.0f units high' % height


def original(source, skin=None):
    """The model before anything is converted, with its bones, as bytes of a .png. skin: name of one of its skin files, or a part of it"""
    chosen = None
    if skin:
        fits = [n for n in sorted(source.skins) if skin.lower() in (n, n[:-len('.skin')], n[:-len('.skin')].split('_', 1)[-1])]
        if not fits:
            raise FormatError('%s has no skin "%s"; there are %s' % (source.name, skin, ', '.join(sorted(source.skins)) or 'none'))
        chosen = source.skins[fits[0]]
    return port_view.png(port_preview.original(source, chosen))


def _height(source):
    shown = [s.lods[0].places for s in source.model.surfaces if not s.flags and len(s.lods[0].places)]
    return max(p[:, 2].max() for p in shown) - min(p[:, 2].min() for p in shown)


class Workshop:
    """Skeletons with the clips for the checks, kept from one model to the next."""

    def __init__(self, game):
        self.game, self._ready, self._skeletons, self._all = game, {}, None, {}

    def skeletons(self, progress=None):
        """port_look.skeletons, read once"""
        if self._skeletons is None:
            self._skeletons = port_look.skeletons(self.game, progress or (lambda text: None))
        return self._skeletons

    def all_clips(self, name, progress=None):
        """A port_check.Trial with every clip of the class."""
        target, _ = self.target(name, progress)
        if target.fighter.name not in self._all:
            if progress:
                progress('all %d clips of %s' % (len(target.playable), target.fighter.title))
            self._all = {target.fighter.name: port_check.Trial(target, every=True)}
        return self._all[target.fighter.name]

    def target(self, name, progress=None):
        """(port_target.Target, port_check.Trial)"""
        fighter = port_target.fighter(name)
        if fighter.name not in self._ready:
            if progress:
                progress('skeleton and clips of %s' % fighter.title)
            target = port_target.Target(self.game, fighter.name, port_check.wanted(fighter))
            self._ready = {fighter.name: (target, port_check.Trial(target))}               # one at a time: the clips need memory
        return self._ready[fighter.name]


class Port:
    """One model on its way. settings: port_convert.settings(); profiles: folders with mappings set by hand."""

    def __init__(self, workshop, files, name, fighter=None, settings=None, profiles=(), progress=None):
        self.source = Source(files, name)
        self.progress = progress or (lambda text: None)
        self.originals = port_report.Originals(self.source)
        self.suggestion, self.chosen, self.workshop = suggest(self.source), bool(fighter), workshop
        self.target, self.trial = workshop.target(fighter or self.suggestion[0], progress)
        settings = settings or port_convert.settings()
        self.profile = port_bones.find_profile(profiles, self.source.bones.identity(), self.target.fighter.rig.name)
        if self.profile:
            stored, own = port_bones.read_profile(self.profile), {name.lower() for name in self.target.own_names()}
            known = {bone: to for bone, to in stored['bones'].items() if to.lower() in self.target.table.known or to.lower() in own}
            self.progress('with the mapping kept in ' + self.profile)
            if len(known) < len(stored['bones']):                # kept for another fighter with this skeleton
                self.progress('%s has no bone %s: left as found' % (self.target.fighter.title, ', '.join(sorted(set(stored['bones'].values()) - set(known.values())))))
            try:
                kept = port_convert.settings(bones=known, turns=stored['settings'].get('turns'), fit=stored['settings'].get('fit'))
            except FormatError as error:
                raise FormatError('profile %s: %s' % (self.profile, error)) from None
            settings = dict(settings, **{part: dict(kept[part], **settings[part]) for part in ('bones', 'turns', 'fit')})
        self.asked = settings                                    # with what a kept mapping adds, without what the skeleton starts with
        self.progress('pose, shape and weights of ' + name)
        self.result = port_convert.Ported(self.source, self.target, settings)
        self._verdict = self._pairs = None

    def mapping(self):
        """[dict(bone, part, to, confidence, why)] in the order of the skeleton."""
        return [dict(bone=line.name, part=line.part, to=self.target.names[self.target.of_line(line)], confidence=line.confidence, why=line.why)
                for line in self.result.lines]

    def save_profile(self, folder):
        """Keeps what was set by hand for all models on the same skeleton. -> the path"""
        rig, bones = self.target.fighter.rig.name, self.source.bones.identity()
        path = os.path.join(folder, port_bones.profile_name(bones, rig))
        os.makedirs(folder, exist_ok=True)
        chosen = {k: self.result.settings[k] for k in ('turns', 'fit') if self.result.settings[k]}
        port_bones.write_profile(path, bones, rig, self.result.lines, chosen)
        return path

    def checks(self, every=False):
        """port_check.Verdict. every: in all clips of the class; the later answers are then those as well"""
        if self._verdict is None or every and not self._verdict.every:
            trial = self.workshop.all_clips(self.target.fighter.name, self.progress) if every else self.trial
            self.progress('trying %s in %d clips' % (self.source.name, trial.count))
            self._verdict = port_check.check(self.result, trial)
            self._verdict.every = every
        return self._verdict

    def pairs(self):
        """port_look.Pairs"""
        self._pairs = self._pairs or port_look.Pairs(self.result)
        return self._pairs

    def skeletons(self):
        """Both skeletons side by side, as bytes of a .png"""
        self.progress('drawing the skeletons of ' + self.source.name)
        return port_view.png(port_preview.skeletons(self.result, self.trial, self.pairs()))

    def report(self, package=None, path=None):
        """The acceptance list as text; package and path: what export() gave back"""
        return port_report.text(self, port_report.lines(self, package, path, self.originals))

    def preview(self):
        """The picture as bytes of a .png"""
        self.progress('drawing ' + self.source.name)
        return port_view.png(port_preview.preview(self.result, self.trial))

    def package(self, name=None, title=None):
        """port_build.Package. A model that the menu of Jedi Academy could not show gets a picture of its own."""
        self.progress('files of ' + self.source.name)
        return port_build.build(self.result, name, title, self.checks().data(), drawn={} if self.source.icons else self._icons())

    def _icons(self):
        """{name of a skin: .png}"""
        whole = [n for n in self.source.skins if n.startswith('model_')]
        if not whole:
            return {} if self.source.skins else {'default': port_preview.icon(self.result, None)}
        return {n[len('model_'):-len('.skin')]: port_preview.icon(self.result, self.source.skins[n]) for n in whole}

    def export(self, folder, name=None, title=None, loose=False, accept=False):
        """(path, port_build.Package). accept: the user has looked at a result that the checks do not pass."""
        name = port_build.checked_name(self.source, name)
        verdict = self.checks()
        if verdict.level == port_check.BAD and not accept:
            raise FormatError('%s does not fit: %s' % (self.source.name, '; '.join(l['text'] for l in verdict.lines if l['level'] == port_check.BAD)))
        package = self.package(name, title)
        return port_build.save(package, folder, loose), package


def _whole_game(folder):
    """Who names the folder "base" of Jedi Academy means the game around it, too."""
    folder = os.path.abspath(folder)
    above = os.path.dirname(folder)
    return above if os.path.basename(folder).lower() == 'base' and above != os.path.dirname(above) else folder


def allowed_folder(folder, *read_only):
    """The whole path of a folder for results: neither in the folders that are only read, nor between source files. Nothing is made."""
    folder = os.path.abspath(folder)
    inside = lambda place: (os.path.normcase(os.path.realpath(folder)) + os.sep).startswith(os.path.normcase(os.path.realpath(place)) + os.sep)
    for place in map(_whole_game, read_only):
        if inside(place):
            raise FormatError('%s lies inside %s, which is only read. Write to another folder and copy the finished pack yourself' % (folder, place))
    above = os.path.realpath(folder)
    while above != os.path.dirname(above):
        if os.path.exists(os.path.join(above, '.git')):
            raise FormatError('%s lies inside the source code of %s; files made from a game do not belong there' % (folder, above))
        above = os.path.dirname(above)
    return folder


def output_folder(folder, *read_only):
    """allowed_folder(), and it is there afterwards."""
    folder = allowed_folder(folder, *read_only)
    os.makedirs(folder, exist_ok=True)
    return folder


__all__ = ['Files', 'Source', 'Workshop', 'Port', 'find', 'neighbours', 'original', 'targets', 'suggest', 'allowed_folder', 'output_folder']
