"""rots.py port: player models of Jedi Academy on the original skeletons, from the command line.

  port list    JA [PATTERN]              the player models and which of them can be ported
  port show    JA NAME [-o DIR]          one of them before anything is converted: bones, surfaces, skins, shaders, a picture
  port targets [GAME [JA NAME]]          the classes of fighters; with GAME their skeletons, with a model how well it goes with them
  port map     GAME JA NAME              which bone goes where, how sure that is, and what has no partner
  port preview GAME JA NAME... -o DIR    pictures, the checks and a report; no model is written
  port export  GAME JA NAME... --class CLASS -o DIR     <name>_rots.pk3 with pictures and report beside it
  port again   GAME JA PACK... -o DIR    an earlier result with the same settings, or with others given here

GAME is the folder of the unpacked disc, JA the folder "base" of Jedi Academy. Both are only read. For preview and export a NAME
may be NAME=CLASS, so that several models get different fighters."""
import argparse
import contextlib
import glob
import os
import sys
import zipfile

from . import port, port_build, port_convert, port_fit, port_look
from .common import FormatError
from .game import Game

MARK = {'ok': ' ', 'look': '!', 'bad': 'X'}


def add(commands):
    """Puts "port" with its sub-commands into the parser of rots.py."""
    top = commands.add_parser('port', help='player models of Jedi Academy on the original skeletons', description=__doc__,
                              formatter_class=argparse.RawDescriptionHelpFormatter)
    inner = top.add_subparsers(dest='step', required=True)

    def command(name, run, text, *places):
        sub = inner.add_parser(name, help=text)
        for place, words in places:
            sub.add_argument(place, help=words)
        sub.set_defaults(run_port=run)
        return sub
    game, ja = ('game', 'folder of the unpacked disc'), ('ja', 'folder "base" of Jedi Academy')
    sub = command('list', _list, 'the player models of an installation', ja)
    sub.add_argument('pattern', nargs='?', default='*', help='for example "jedi_*"')
    sub.add_argument('--portable', action='store_true', help='only those that can be ported')
    _packs(sub)
    sub = command('show', _show, 'one player model as it is', ja)
    sub.add_argument('name')
    sub.add_argument('-o', '--output', metavar='DIR', help='a picture of the model and its bones goes there')
    sub.add_argument('--skin', help='which skin the picture shows, for example "red"')
    _packs(sub)
    sub = command('targets', _targets, 'the classes of fighters and their skeletons')
    sub.add_argument('game', nargs='?', help=game[1])
    sub.add_argument('ja', nargs='?', help=ja[1])
    sub.add_argument('name', nargs='?', help='a player model: how well it goes with each skeleton')
    sub.add_argument('--bones', action='store_true', help='the bones of every skeleton as a tree')
    sub.add_argument('--profile', action='append', default=[], metavar='DIR', help='folder with mappings that were kept')
    _packs(sub)
    sub = command('map', _map, 'the mapping of the bones', game, ja)
    sub.add_argument('name')
    _packs(sub)
    _choices(sub)
    sub.add_argument('--save-profile', metavar='DIR', help='keep the lines set by hand for all models on this skeleton')
    for name, run, text in (('preview', _preview, 'a picture and the checks'), ('export', _export, 'the finished pack')):
        sub = command(name, run, text, game, ja)
        sub.add_argument('names', nargs='+', metavar='NAME')
        _packs(sub)
        _choices(sub)
        _output(sub, name == 'export')
        sub.add_argument('--all-clips', action='store_true', help='tries every clip of the class instead of about 30 (about a minute)')
    sub = command('again', _again, 'an earlier result once more', game, ja)
    sub.add_argument('names', nargs='+', metavar='PACK', help='a .pk3 or a port.json made by this tool')
    _packs(sub)
    _choices(sub)
    _output(sub, True)


def _packs(sub):
    sub.add_argument('--add', action='append', default=[], metavar='PATH', help='a further .pk3 or folder that lies over the installation')


def _choices(sub):
    sub.add_argument('--class', dest='fighter', help='class of the fighter, see "port targets"')
    sub.add_argument('--bone', action='append', default=[], metavar='BONE=TO', help='sends a bone of the model to a part of the body or a bone of the game')
    sub.add_argument('--turn', action='append', default=[], metavar='PART=X,Y,Z', help='turns a limb by so many degrees on top of what was found')
    sub.add_argument('--fit', action='append', default=[], metavar='WHAT=0..1',
                     help='how far the joints go to those of the skeleton (1) or stay as they are (0): ' + ', '.join(port_fit.SLIDERS))
    sub.add_argument('--size', type=float, help='factor for the whole model; otherwise the height of the head decides')
    sub.add_argument('--cape', help='auto, off or the names of the surfaces that follow the cape of the original character')
    sub.add_argument('--saber', action='append', default=[], metavar='NAME', help='a lightsaber of Jedi Academy instead of the one of the class; once more for the next hand')
    sub.add_argument('--blade', choices=port_convert.BLADES, help='colour of the blades of a saber chosen with --saber, for bot and NPC')
    sub.add_argument('--no-face', action='store_true', help='jaw, lips and eyes stay still')
    sub.add_argument('--profile', action='append', default=[], metavar='DIR', help='folder with mappings that were kept')


def _output(sub, export):
    sub.add_argument('-o', '--output', required=True, metavar='DIR')
    if not export:
        return
    sub.add_argument('--name', help='name of the new model instead of <name>_rots')
    sub.add_argument('--title', help='name of the fighter that players see')
    sub.add_argument('--copy-textures', action='store_true', help='textures and shaders come into the pack instead of staying where they are')
    sub.add_argument('--loose', action='store_true', help='files in folders instead of a .pk3')
    sub.add_argument('--accept', action='store_true', help='export although the checks say that it does not fit')
    sub.add_argument('--no-picture', action='store_true', help='without the preview beside the pack')


def _pairs(texts, value=str):
    out = {}
    for text in texts:
        name, equal, what = text.partition('=')
        if not equal:
            raise FormatError('"%s": NAME=VALUE expected' % text)
        try:
            out[name.strip()] = value(what.strip())
        except ValueError:
            raise FormatError('"%s": a number expected' % text) from None
    return out


def _angles(text):
    values = [float(v) for v in text.split(',')]
    if len(values) != 3:
        raise ValueError(text)
    return values


def _settings(options, stored=None):
    """What the user asks for here, over what an earlier result had."""
    chosen = dict(stored or {})
    chosen['bones'] = dict(chosen.get('bones', {}), **_pairs(options.bone))
    chosen['turns'] = dict(chosen.get('turns', {}), **_pairs(options.turn, _angles))
    chosen['fit'] = dict(chosen.get('fit', {}), **_pairs(options.fit, float))
    if options.size is not None:
        chosen['size'] = options.size
    if options.cape:
        chosen['cape'] = options.cape
    if options.no_face:
        chosen['face'] = False
    if options.saber:
        chosen['sabers'] = options.saber
    if options.blade:
        chosen['blade'] = options.blade
    if getattr(options, 'copy_textures', False):
        chosen['textures'] = 'copy'
    return port_convert.settings(**chosen)


def words(settings):
    """The options that make _settings() give these settings again."""
    start, out = port_convert.settings(), []
    for option, name in (('--bone', 'bones'), ('--fit', 'fit')):
        out += [word for key, value in sorted(settings[name].items()) for word in (option, '%s=%s' % (key, value))]
    out += [word for name, angles in sorted(settings['turns'].items()) for word in ('--turn', '%s=%s' % (name, ','.join('%g' % a for a in angles)))]
    if settings['size'] is not None:
        out += ['--size', repr(settings['size'])]
    if settings['cape'] != start['cape']:
        out += ['--cape', settings['cape']]
    out += [word for name in settings['sabers'] for word in ('--saber', name)]
    if settings['blade']:
        out += ['--blade', settings['blade']]
    return out + ['--no-face'] * (not settings['face']) + ['--copy-textures'] * (settings['textures'] == 'copy')


def _named(names, fighter):
    """["a=Yoda", "b"] -> ["a", "b"], {"a": "Yoda", "b": fighter}"""
    classes = {}
    for word in names:
        name, _, own = word.partition('=')
        if name.lower() in map(str.lower, classes):
            raise FormatError('%s is named twice; make the second fighter in a call of its own, with another --name' % name)
        classes[name] = own or fighter
    return list(classes), classes


def run(options, cache=None):
    options.cache = cache
    for folder in getattr(options, 'profile', []):
        if not os.path.isdir(folder):
            raise FormatError('--profile %s: no such folder; it is the folder in which the mappings were kept' % folder)
    for stream in (sys.stdout, sys.stderr):                    # a console that lacks a letter shows "?" and does not stop the work
        if hasattr(stream, 'reconfigure'):
            stream.reconfigure(errors='replace')
    return options.run_port(options)


@contextlib.contextmanager
def _installation(options):
    """The files of Jedi Academy. What could not be read of them is said at the end, also when the work itself failed."""
    with port.Files(options.ja, options.add) as files:
        try:
            yield files
        finally:
            for problem in files.problems:
                print('PROBLEM', problem)


# ---------------------------------------------------------------------------------------------------- without the game
def _list(options):
    with _installation(options) as files:
        models = port.find(files, options.pattern, options.cache)
        for entry in models:
            if options.portable and not entry['portable']:
                continue
            print('%s %-28s %5.1f high %6d triangles %2d skins  %-34s %s' % (
                ' ' if entry['portable'] else 'X', entry['name'], entry['shown_height'], entry['triangles'], len(entry['skins']),
                os.path.basename(entry['pack']), entry['reason']))
        print('%d models, %d can be ported' % (len(models), sum(e['portable'] for e in models)))
        beside = port.neighbours(files)
        if beside:
            print('not looked at, use --add "%s%s..." for one of them: %s' % (os.path.dirname(beside[0]), os.sep, ', '.join(os.path.basename(f) for f in beside)))
    return 0 if models else 1


def _show(options):
    with _installation(options) as files:
        entry = next(iter(port.find(files, glob.escape(options.name), options.cache)), None)
        if entry is None:
            raise FormatError('no player model "%s" in %s' % (options.name, files.folder))
        source = port.Source(files, options.name) if 'problem' not in entry and entry.get('bones_id') else None
        print('%s  from %s' % (entry['name'], entry['pack']))
        print('  skeleton  %s, %d bones (%s)' % (entry['skeleton'], entry['bones'], entry.get('bones_id') or 'missing'))
        print('  mesh      %d surfaces, %d triangles, %d levels of detail, %.1f units high' % (entry['surfaces'], entry['triangles'], entry['levels'], entry['height']))
        print('  skins     %s' % (', '.join(entry['skins']) or 'none'))
        if source:
            _facts(port_look.model_facts(source))
            if options.output:
                folder = port.output_folder(options.output, options.ja)
                print('  picture   ' + port_build.write_beside(folder, port_build.result_name(source.name)[:-5] + '_original.png', port.original(source, options.skin)))
        if entry['portable']:
            print('  proposed  %s (%s)' % port.suggest(source))
        else:
            print('  cannot be ported: ' + entry['reason'])
    return 0


def _facts(facts):
    print('  pictures  %s' % (', '.join(facts['pictures']) or 'none'))
    print('  others    %s' % (', '.join(facts['others']) or 'none'))
    print('  skeleton file from %s, %d frames' % (facts['skeleton_pack'], facts['clips_in_skeleton']))
    print('  shaders')
    for shader in facts['shaders']:
        print('    %-44s %s%s' % (shader['name'], ', '.join(sorted({t['pack'] for t in shader['textures']})) or 'no picture',
                                  '; MISSING ' + ', '.join(shader['missing']) if shader['missing'] else ''))
    print('  surfaces')
    for s in facts['surfaces']:
        print('    %-24s %-7s below %-18s %s' % (s['name'], s['kind'], s['parent'] or '-', '' if s['kind'] in ('bolt', 'empty') else '%d triangles, %d bones, %s' % (
            s['triangles'][0], s['bones'], s['shader'] or 'no shader')))
    print('  bones')
    _tree(facts['bones'])


def _tree(bones):
    for bone in bones:
        print('    %s%s' % ('  ' * bone['depth'], bone['name']))


def _targets(options):
    if not options.game:
        for entry in port.targets():
            print('%-12s %-20s %-20s %s' % (entry['name'], entry['title'], entry['rig'], ', '.join(entry['hilts'])))
        return 0
    if options.ja and not options.name:
        raise FormatError('name a player model behind the folder of Jedi Academy')
    with Game(options.game, options.cache) as game:
        found = port.Workshop(game).skeletons()
        source = None
        if options.name:
            with _installation(options) as files:
                source = port.Source(files, options.name)
        for entry in found:
            print('%s: %d bones, root %s, body from %s, %.0f units high' % (entry['rig'], len(entry['bones']), entry['root'], entry['own_root'], entry['height']))
            print('  characters  ' + ', '.join(entry['characters']))
            for c in entry['classes']:
                print('  class       %-12s %4d clips, %s%s%s' % (c['name'], c['clips'], ' '.join(c['hilts']), ', moves a cape' if c['cape'] else '', '' if c['face'] else ', no face'))
            print('  lacks       ' + (', '.join(entry['lacks']) or 'nothing that a model of Jedi Academy has'))
            if source:
                fit = port_look.match(source, entry['rig'], profiles=options.profile)
                print('  %-11s %s%s' % (source.name, fit['text'], ' (%s)' % fit['profile'] if fit['profile'] else ''))
            if options.bones:
                _tree(entry['bones'])
    return 0


# ------------------------------------------------------------------------------------------------------- with the game
def _tell(text):
    print('... ' + text, flush=True)


def _map(options):
    with Game(options.game, options.cache) as game, _installation(options) as files:
        made = port.Port(port.Workshop(game), files, options.name, options.fighter, _settings(options), options.profile, _tell)
        print('%s as %s on %s%s' % (options.name, made.target.fighter.name, made.target.fighter.rig.name, ', with ' + made.profile if made.profile else ''))
        for line in made.mapping():
            print('  %-24s %-14s %-20s %3.0f %%  %s' % (line['bone'], line['part'], line['to'], 100 * line['confidence'], line['why']))
        follows, alone = made.pairs().loose()
        print('bones of %s that only move with their parent: %s' % (options.name, ', '.join(follows) or 'none'))
        print('bones of the skeleton without a partner: %s' % (', '.join('%s (%s)' % (b['name'], b['why']) for b in alone) or 'none'))
        if options.save_profile:
            print('kept in ' + made.save_profile(options.save_profile))
    return 0


def _each(options, names, work):
    """work(name, files, workshop) for every model; one that fails does not stop the others."""
    failed, options.written = 0, set()
    with Game(options.game, options.cache) as game, _installation(options) as files:
        workshop = port.Workshop(game)
        for name in names:
            try:
                work(name, files, workshop)
            except Exception as error:
                text = str(error.args[0] if len(error.args) == 1 else error)
                if not isinstance(error, (FormatError, KeyError, OSError)):
                    text = '%s: %s (a damaged file, or a fault of this tool)' % (type(error).__name__, text)
                print('%s: NOT DONE, %s' % (name, text[len(name) + 2:] if text.startswith(name + ': ') else text))
                failed += 1
    return 1 if failed else 0


def _say(name, made, every=False):
    verdict = made.checks(every)
    print('%s as %s: %s' % (name, made.target.fighter.name, {'ok': 'fits', 'look': 'look at the picture', 'bad': 'does not fit'}[verdict.level]))
    for line in verdict.lines:
        print('  %s %-14s %s' % (MARK[line['level']], line['what'], line['text']))


def _beside(made, folder, name, pictures, package=None, path=None):
    """What the user judges the result by: pictures and the acceptance list."""
    if pictures:
        print('  picture: ' + port_build.write_beside(folder, name + '_preview.png', made.preview()))
        print('  picture: ' + port_build.write_beside(folder, name + '_skeletons.png', made.skeletons()))
    print('  report:  ' + port_build.write_beside(folder, name + '_report.txt', made.report(package, path).encode('utf8')))


def _preview(options):
    names, classes = _named(options.names, options.fighter)
    folder = port.output_folder(options.output, options.game, options.ja)

    def work(name, files, workshop):
        made = port.Port(workshop, files, name, classes[name], _settings(options), options.profile, _tell)
        if not made.chosen:
            print('%s: proposed is %s (%s)' % ((name,) + made.suggestion))
        _say(name, made, options.all_clips)
        _beside(made, folder, port_build.name_for(made.source), True)
    return _each(options, names, work)


def _write(options, folder, made, name, title):
    name = port_build.checked_name(made.source, name)
    if name in options.written:
        raise FormatError('this call has written "%s" already; make this one in a call of its own, with another --name' % name)
    made.checks(getattr(options, 'all_clips', False))
    path, package = made.export(folder, name, title, options.loose, options.accept)
    _say(made.source.name, made)
    for note in package.notes:
        print('  - ' + note)
    options.written.add(name)
    _beside(made, folder, name, not options.no_picture, package, path)
    print('  written: %s (%d files)' % (path, len(package.files)))


def _export(options):
    names, classes = _named(options.names, options.fighter)
    if (options.name or options.title) and len(names) > 1:
        raise FormatError('--name and --title go with one model only')
    folder = port.output_folder(options.output, options.game, options.ja)

    def work(name, files, workshop):
        if not classes[name]:
            raise FormatError('say with --class what it becomes; proposed is %s (%s)' % port.suggest(port.Source(files, name)))
        made = port.Port(workshop, files, name, classes[name], _settings(options), options.profile, _tell)
        _write(options, folder, made, options.name, options.title)
    return _each(options, names, work)


def _stored(path):
    """The record of an earlier result: from its pack or from the port.json itself."""
    def read():
        if path.lower().endswith('.pk3'):
            with zipfile.ZipFile(path) as pack:
                return pack.read(next(n for n in pack.namelist() if n.endswith('/' + port_build.RECORD)))
        with open(path, 'rb') as handle:
            return handle.read()
    try:
        record = port_build.record_of(read)
    except (StopIteration, RuntimeError, zipfile.BadZipFile):
        record = None
    if record is None:
        raise FormatError(path + ': no result of this tool')
    source = record.get('source')
    if not isinstance(source, dict) or not isinstance(record.get('settings'), dict) \
            or not all(isinstance(text, str) for text in [record.get(k) for k in ('name', 'title', 'class')] + [source.get(k) for k in ('model', 'pack', 'sha256')]):
        raise FormatError(path + ': its port.json was changed and is not complete')
    return record


def _still_there(files, source):
    """An earlier result knows from which packs its model and its skeleton came."""
    for what, path, pack in (('model', port_build.PLAYERS + source['model'].lower() + '/model.glm', source['pack']),
                             ('skeleton', str(source.get('skeleton')) + '.gla', source.get('skeleton_pack'))):
        if not files.has(path):
            raise FormatError('its %s is not in this installation; it was in %s: name that pack or folder with --add' % (what, pack or 'another pack'))


def _again(options):
    folder = port.output_folder(options.output, options.game, options.ja)

    def work(path, files, workshop):
        record = _stored(path)
        name = record['source']['model']
        _still_there(files, record['source'])
        made = port.Port(workshop, files, name, options.fighter or record['class'], _settings(options, record['settings']), options.profile, _tell)
        if port_build.digest(made.source.data) != record['source']['sha256']:
            print('%s: the original has changed since then' % name)
        _write(options, folder, made, options.name or record['name'], options.title or record['title'])
    return _each(options, options.names, work)
