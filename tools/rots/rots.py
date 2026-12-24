"""rots - reads the user's own copy of "Revenge of the Sith" (Xbox, 2005) for NicJK.

  python rots.py check   GAME                       are all archives complete and readable
  python rots.py list    GAME [PATTERN]             names of the resources, for example "animation\\yoda\\*"
  python rots.py show    GAME NAME                  what is in a mesh, an animation, a texture ...
  python rots.py extract GAME PATTERN -o FOLDER     copies resources as they are; --png turns textures into pictures
  python rots.py native  GAME -o FOLDER             the original characters on their own skeletons for Jedi Academy
  python rots.py ja      GAME JA_BASE -o FOLDER     the original characters and their moves on Jedi Academy's skeleton
  python rots.py map     GAME [SET ...]             which bones of the game and of Jedi Academy's skeleton belong together
  python rots.py moves   GAME -o FOLDER             the moves of the fighters, read from the program of the game (default.xbe)
  python rots.py dat     GAME -o FOLDER             the same with tables and animations as rots.dat, which the engine loads
  python rots.py port    STEP ...                   player models of Jedi Academy on these skeletons, see "port --help"
  python rots.py serve   GAME --ja JA_BASE --open   all of this in a window, with a view of models and animations

GAME is the folder of the unpacked disc (with default.xbe and pak). It is only read.
"""
import argparse
import fnmatch
import os
import sys
import time

from rots_core import VERSION, attach, ban, bnm, hilts, ja, ja_map, msh, native, pak, port, port_cli, provenance, serve, stx
from rots_core.common import FormatError
from rots_core.game import Game
from rots_core.skeleton import Skeleton
from rots_core.xbe import command as moves
from rots_core.xbe import dat

KINDS = {pak.TYPE_TEXTURE: 'texture', pak.TYPE_MESH: 'mesh', pak.TYPE_TABLE: 'table', pak.TYPE_ANIMATION: 'animation',
         pak.TYPE_CLASS: 'class'}


def output_folder(game, folder):
    """A folder for results. Never inside the game."""
    return port.output_folder(folder, *game.read_only)


def check(game, _):
    counts = {}
    for name in game.names():
        kind = KINDS.get(game.info(name)[1], 'other')
        counts[kind] = counts.get(kind, 0) + 1
    print('%s\n%s' % (game.folder, ', '.join('%d %s' % (n, k) for k, n in sorted(counts.items()))))
    for problem in game.problems:
        print('PROBLEM', problem)
    print('%d problems' % len(game.problems))
    return 1 if game.problems else 0


def show_list(game, options):
    for name in game.names(options.pattern):
        print('%9d  %s' % (game.info(name)[5], name))
    return 0


def show(game, options):
    name, data = options.name, game.read(options.name)
    stored, kind, archive, _, _, size, copies = game.info(name)
    print('%s\n  %s, %d bytes, in %s (%d copies)' % (stored, KINDS.get(kind, 'type %d' % kind), size, archive, copies))
    ending = os.path.splitext(stored)[1].lower()
    if kind == pak.TYPE_MESH and msh.is_mesh(data):
        for model in msh.MeshFile(data, name).models:
            print('  model %s, %d bones' % (model.name, len(model.bones)))
            for mesh in model.meshes:
                for group in mesh.groups:
                    print('    %-16s %5d vertices %5d triangles  %s' % (
                        mesh.name, group.count, len(group.triangles()),
                        ', '.join(layer.texture for layer in group.layers if layer.texture)))
    elif kind == pak.TYPE_ANIMATION and ending == '.bnm':
        clip, bones = bnm.Animation(data, name), bnm.BoneNames(game.text(bnm.BoneNames.PATH))
        print('  %s: %d ticks (%.2f s), root mode "%s"' % (clip.name, clip.ticks, clip.seconds, bnm.ROOT_MODES[clip.root_mode]))
        for number, track in enumerate(clip.tracks):
            print('    %3d %-20s %4d turns %4d places' % (number, bones[track.bone], len(track.rot), len(track.pos)))
        for slot, track in sorted(clip.auxiliary.items()):
            print('    extra track %d on %s: %d turns, %d places' % (
                slot, bones[clip.tracks[track.parent].bone], len(track.rot), len(track.pos)))
    elif ending == '.stx':
        picture = stx.Texture(data, name)
        print('  %d x %d, format %#x' % (picture.width, picture.height, picture.format))
    elif ending == '.ban':
        keys = ban.animation_keys(game)
        for number, key in enumerate(ban.BindingFile(data, name).resolve(keys)):
            print('  %4d %s' % (number, key or '-'))
    elif ending == '.xbl_gat':
        for point in attach.attachments(data, name):
            print('  %-20s on %-14s at %6.2f %6.2f %6.2f' % ((point.name, point.bone) + point.position))
    elif ending in ('.csv', '.txt', '.xml', '.ini'):
        print(data.decode('latin1'))
    return 0


def extract(game, options):
    folder, count = output_folder(game, options.output), 0
    for name in game.names(options.pattern):
        path = os.path.normpath(os.path.join(folder, name.replace('\\', os.sep)))
        if not path.startswith(folder + os.sep):
            raise FormatError(name + ': a name that leads out of the folder')
        data = game.read(name)
        if options.png and name.lower().endswith('.stx'):
            path, data = os.path.splitext(path)[0] + '.png', stx.png(stx.Texture(data, name).rgba())
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, 'wb') as out:
            out.write(data)
        count += 1
    print('%d files in %s' % (count, folder))
    return 0 if count else 1


def _levels_of_detail(data):
    """The lower levels of a .glm, made by tools/glm_lod.py of this repository."""
    sys.path.append(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    import glm_lod
    model = glm_lod.parse(data)
    return glm_lod.write(model, glm_lod.build(model)[0])


def export_native(game, options):
    folder, started = output_folder(game, options.output), time.time()

    def write(path, data):
        path = os.path.join(folder, *path.split('/'))
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, 'wb') as out:
            out.write(data)
    unknown = [body for body in options.body or () if body not in native.BODIES]
    if unknown:
        raise FormatError('no body %s; there are %s' % (', '.join(unknown), ', '.join(native.BODIES)))
    only = (lambda clip: any(fnmatch.fnmatchcase(clip, pattern) for pattern in options.clip)) if options.clip else None
    report = native.export(game, write, 60 // options.rate, options.body, only, None if options.no_lod else _levels_of_detail,
                           with_rigs=not options.bodies_only, options=dict(rate=options.rate, clip=options.clip, no_lod=options.no_lod, bodies_only=options.bodies_only))
    print('\n'.join(report) + '\n%.0f seconds, written to %s' % (time.time() - started, folder))
    return 0


def export_ja(game, options):
    folder, started = port.output_folder(options.output, *game.read_only, options.ja_base), time.time()

    def write(path, data):
        path = os.path.join(folder, *path.split('/'))
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, 'wb') as out:
            out.write(data)
    unknown = [body for body in options.body or () if body not in native.BODIES]
    if unknown:
        raise FormatError('no body %s; there are %s' % (', '.join(unknown), ', '.join(native.BODIES)))
    unknown = [name for name in options.set or () if name not in ja.MOVES['sets']]
    if unknown:
        raise FormatError('no set %s; there are %s' % (', '.join(unknown), ', '.join(ja.MOVES['sets'])))
    base = ja.JaBase(options.ja_base, options.nicjk, options.map)
    try:
        report = ja.export(game, base, write, options.body, None if options.no_lod else _levels_of_detail, options=dict(
            no_lod=options.no_lod, map=[os.path.basename(path) for path in options.map], nicjk=base.nicjk and os.path.basename(base.nicjk), set=options.set), sets=options.set)
    finally:
        base.close()
    print('\n'.join(report) + '\n%.0f seconds, written to %s' % (time.time() - started, folder))
    return 0


def show_map(game, options):
    """The bones that the tool finds by itself, beside the table that it uses; with -o the proposal as a mapping to be edited"""
    unknown = [name for name in options.set if name not in ja.MOVES['sets']]
    if unknown:
        raise FormatError('no set %s; there are %s' % (', '.join(unknown), ', '.join(ja.MOVES['sets'])))
    folder = output_folder(game, options.output) if options.output else None
    for name in options.set or ja.MOVES['sets']:
        bones, more = ja_map.load(options.map, name), {}
        for body in ja.MOVES['sets'][name]['bodies']:
            skeleton = Skeleton(native.body_mesh(game, body).bones)
            drives, follows = ja_map.propose(skeleton)
            other = ja_map.differences(skeleton, bones, drives, follows)
            unsure = [bone for guesses in (drives, follows) for bone, guess in guesses.items() if guess.confidence < ja_map.NAMES]
            print('%s: %d bones; %d of %d as in %s; %d to look at' % (body, len(skeleton.names), len(drives) + len(follows) - len(other), len(drives) + len(follows),
                                                                      bones.path or "the tool's table", len(unsure)))
            for bone, said, guess in other:
                print('  %-16s %s, proposed: %s  (%.0f %%, %s)' % (bone, said, ', '.join(guess.to) if isinstance(guess.to, list) else guess.to, 100 * guess.confidence, guess.why))
            if options.all:
                for guesses, sign in ((drives, '<-'), (follows, '->')):
                    for bone, guess in guesses.items():
                        print('    %-20s %s %-28s %3.0f %%  %s' % (bone, sign, ', '.join(guess.to) if isinstance(guess.to, list) else guess.to, 100 * guess.confidence, guess.why))
            more.setdefault('found', (drives, follows))
            more.setdefault('drives', {}).update({bone: guess.to for bone, _, guess in other if bone in drives})
            more.setdefault('follows', {}).update({bone: guess.to for bone, _, guess in other if bone in follows})
        if folder:
            print('  written to ' + ja_map.save(folder, name, ja_map.Bones(None, dict(bones.drives, **more['drives']), dict(bones.said, **more['follows'])), more['found']))
    return 0


def export_moves(game, options):
    return moves.run(game, options, output_folder(game, options.output))


def export_dat(game, options):
    folder = output_folder(game, options.output)
    with provenance.follow(game) as trail:
        code = dat.run(game, options, folder)
    if not code:
        with open(os.path.join(folder, 'rots_dat_source.json'), 'wb') as out:
            out.write(provenance.text(trail.record(game, 'dat', {}, ['rots.dat', 'rots_dat_source.json'])))
    return code


def main(arguments=None):
    parser = argparse.ArgumentParser(prog='rots', description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--version', action='version', version='rots ' + VERSION)
    parser.add_argument('--cache', default=os.environ.get('ROTS_CACHE'),
                        help='folder for the index of the archives (makes the next start fast)')
    commands = parser.add_subparsers(dest='command', required=True)

    def command(name, run, text):
        sub = commands.add_parser(name, help=text)
        sub.add_argument('game', help='folder of the unpacked disc')
        sub.set_defaults(run=run)
        return sub
    command('check', check, 'are all archives complete and readable')
    command('list', show_list, 'names of the resources').add_argument('pattern', nargs='?', default='*')
    command('show', show, 'what is in a resource').add_argument('name')
    sub = command('extract', extract, 'copy resources out of the archives')
    sub.add_argument('pattern')
    sub.add_argument('-o', '--output', required=True)
    sub.add_argument('--png', action='store_true', help='textures as pictures')
    sub = command('native', export_native, 'the original characters as models of Jedi Academy')
    sub.add_argument('-o', '--output', required=True)
    sub.add_argument('--body', action='append', help='only this body (may be given several times)')
    sub.add_argument('--clip', action='append', help='only clips with such a name, for example "anakin/*_nav_*"')
    sub.add_argument('--rate', type=int, choices=(30, 60), default=30, help='frames a second in the skeleton file')
    sub.add_argument('--no-lod', action='store_true', help='without lower levels of detail')
    sub.add_argument('--bodies-only', action='store_true', help='leave the skeletons and their animations as they are')
    sub = command('ja', export_ja, "the original characters on the skeleton of Jedi Academy, for every mode of the game")
    sub.add_argument('ja_base', help='the base folder of Jedi Academy with assets0.pk3 to assets3.pk3')
    sub.add_argument('-o', '--output', required=True)
    sub.add_argument('--body', action='append', help='only this body and the moves of its fighter (may be given several times)')
    sub.add_argument('--set', action='append', help='only the moves of this set, without a body, for models of Jedi Academy (may be given several times): %s' % ', '.join(ja.MOVES['sets']))
    sub.add_argument('--no-lod', action='store_true', help='without lower levels of detail')
    sub.add_argument('--nicjk', metavar='PACK', help="NicJK's japro-assets.pk3 with the moves for climbing a ledge; looked for beside JA_BASE otherwise")
    sub.add_argument('--map', action='append', default=[], metavar='PATH', help='a mapping of the bones of your own (ja_map_SET.json) or a folder with some; see "map"')
    sub = command('map', show_map, 'which bones belong together: what the tool finds by itself beside what it uses')
    sub.add_argument('set', nargs='*', help='a skeleton: %s; all without one' % ', '.join(ja.MOVES['sets']))
    sub.add_argument('--all', action='store_true', help='every bone, not only where the two differ')
    sub.add_argument('--map', action='append', default=[], metavar='PATH', help='compare with this mapping of your own instead')
    sub.add_argument('-o', '--output', metavar='FOLDER', help='write the proposal as ja_map_SET.json, to be edited and given to "ja --map"')
    moves.add_options(command('moves', export_moves, 'what the fighters can do, as program.json for the compiler'))
    dat.add_options(command('dat', export_dat, 'moves, tables and animations of the fighters as rots.dat for the engine'))
    hilts.add_options(command('hilts', hilts.export, 'the lightsabers of the fighters with the finer models of another package'))
    port_cli.add(commands)
    serve.add(commands)
    options = parser.parse_args(arguments)
    try:
        if options.command == 'port':
            return port_cli.run(options, options.cache)
        if options.command == 'serve':
            return serve.run(options, options.cache)
        with Game(options.game, options.cache) as game:
            return options.run(game, options)
    except (FormatError, KeyError, OSError) as error:
        print('rots: %s' % (error.args[0] if isinstance(error, KeyError) else error), file=sys.stderr)
        return 2


if __name__ == '__main__':
    sys.exit(main())
