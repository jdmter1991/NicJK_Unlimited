"""rots - reads the user's own copy of "Revenge of the Sith" (Xbox, 2005) for NicJK.

  python rots.py check   GAME                       are all archives complete and readable
  python rots.py list    GAME [PATTERN]             names of the resources, for example "animation\\yoda\\*"
  python rots.py show    GAME NAME                  what is in a mesh, an animation, a texture ...
  python rots.py extract GAME PATTERN -o FOLDER     copies resources as they are; --png turns textures into pictures
  python rots.py native  GAME -o FOLDER             the original characters on their own skeletons for Jedi Academy

GAME is the folder of the unpacked disc (with default.xbe and pak). It is only read.
"""
import argparse
import fnmatch
import os
import sys
import time

from rots_core import VERSION, attach, ban, bnm, msh, native, pak, stx
from rots_core.common import FormatError
from rots_core.game import Game

KINDS = {pak.TYPE_TEXTURE: 'texture', pak.TYPE_MESH: 'mesh', pak.TYPE_TABLE: 'table', pak.TYPE_ANIMATION: 'animation',
         pak.TYPE_CLASS: 'class'}


def output_folder(game, folder):
    """A folder for results. Never inside the game."""
    folder = os.path.abspath(folder)
    wanted, forbidden = (os.path.normcase(os.path.realpath(f)) + os.sep for f in (folder, game.folder))
    if wanted.startswith(forbidden):
        raise FormatError('%s lies inside the game folder, which is only read' % folder)
    above = wanted
    while above != os.path.dirname(above):
        above = os.path.dirname(above)
        if os.path.exists(os.path.join(above, '.git')):
            raise FormatError('%s lies inside the source code of %s; files made from the game do not belong there' % (folder, above))
    os.makedirs(folder, exist_ok=True)
    return folder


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
                           with_rigs=not options.bodies_only)
    print('\n'.join(report) + '\n%.0f seconds, written to %s' % (time.time() - started, folder))
    return 0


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
    options = parser.parse_args(arguments)
    try:
        with Game(options.game, options.cache) as game:
            return options.run(game, options)
    except (FormatError, KeyError, OSError) as error:
        print('rots: %s' % (error.args[0] if isinstance(error, KeyError) else error), file=sys.stderr)
        return 2


if __name__ == '__main__':
    sys.exit(main())
