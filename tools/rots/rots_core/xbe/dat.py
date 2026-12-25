"""python rots.py dat GAME -o FOLDER: everything the engine needs for the fighters in one file, rots.dat."""
import json
import os
import time

from .. import clip_tracks, tables
from ..common import FormatError
from . import command, compile, image, reader, variants


def add_options(parser):
    parser.add_argument('-o', '--output', required=True)
    parser.add_argument('--program', metavar='FILE', help='a program.json from "rots.py moves", to save the time of reading default.xbe again')
    parser.add_argument('--notes', action='store_true', help='print everything that was left out')


def unread(problems):
    """The problems of the reader that matter here: rots.dat has nothing of the handlers in compile.LEFT_OUT."""
    return [one for one in problems if one[0].rsplit(', ', 1)[-1] not in compile.LEFT_OUT]


def _program(game, options, say):
    if options.program:
        with open(options.program, encoding='ascii') as file:
            program = json.load(file)
        if program.get('schema') != reader.SCHEMA:
            raise FormatError('%s is from another version of "rots.py moves", make it again' % options.program)
        return program
    with open(game.program, 'rb') as file:
        work = reader.Reader(image.Program(file.read(), game.program), False, command.clip_ticks(game), say)
    result = work.read([])
    count = len(unread(work.problems))
    if count:
        raise FormatError('%d parts of default.xbe could not be read, "rots.py moves" lists them' % count)
    return json.loads(reader.text_of(result))


def run(game, options, folder):
    """folder: where to write, already checked."""
    started = time.time()

    def say(text):
        print('%5.0f s  %s' % (time.time() - started, text), flush=True)
    program = _program(game, options, say)
    baker = clip_tracks.Baker(game, program, say)
    clips, rows = baker.bake(), tables.load_all(game)
    variants.add(program, rows, clips)
    data, notes, counts = compile.compile_moves(program, rows, clips)
    path = os.path.join(folder, 'rots.dat')
    with open(path, 'wb') as file:
        file.write(data)
    notes = baker.notes + notes
    if options.notes:
        print('\n'.join(notes))
    print(', '.join('%d %s' % (count, name.lower()) for name, count in counts.items() if count))
    say('%s, %d bytes, %d notes' % (path, len(data), len(notes)))
    return 0
