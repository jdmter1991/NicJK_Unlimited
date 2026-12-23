"""python rots.py moves GAME -o FOLDER: the moves of the fighters as program.json."""
import os
import time

from .. import bnm
from . import image, prove, reader


def add_options(parser):
    parser.add_argument('-o', '--output', required=True)
    parser.add_argument('--class', action='append', dest='classes', metavar='NAME', default=[],
                        help='only this fighter, for example Anakin (may be given several times)')
    parser.add_argument('--all-code', action='store_true',
                        help="the code of the Force powers too, where the engine has a finished function for it")
    parser.add_argument('--prove', type=_number_of_runs, metavar='RUNS', default=0,
                        help='run the original code beside each list, so many times with random values, and compare; 10 take 10 minutes')


def _number_of_runs(text):
    runs = int(text)
    if runs < 1:
        raise ValueError
    return runs


def clip_ticks(game):
    """Name of an animation -> its length in ticks, or None if the disc has no such animation."""
    paths, lengths = {}, {None: None}
    for path in game.names('animation\\*.bnm'):
        paths.setdefault(path.rsplit('\\', 1)[-1][:-4].lower(), path)

    def ticks(name):
        if name not in lengths:
            path = paths.get(name.lower())
            lengths[name] = bnm.Animation(game.read(path), path).ticks if path else None
        return lengths[name]
    return ticks


def run(game, options, folder):
    """folder: where to write, already checked."""
    started = time.time()

    def say(text):
        print('%5.0f s  %s' % (time.time() - started, text), flush=True)
    with open(game.program, 'rb') as file:
        program = image.Program(file.read(), game.program)
    work = reader.Reader(program, options.all_code, clip_ticks(game), say)
    say('%s: %s' % (game.program, work.known.data['program']['name']))
    result = work.read(options.classes)
    text = reader.text_of(result)
    path = os.path.join(folder, 'program.json')
    with open(path, 'w', encoding='ascii', newline='\n') as file:
        file.write(text)
    print('\n'.join(report(result, work.problems, work.code.unset)))
    say('%s, md5 %s' % (path, reader.digest(text)))
    failures = _prove(work, result, options, say) if options.prove else 0
    return 1 if work.problems or failures else 0


def _prove(work, result, options, say):
    failures = 0
    for name, one in result['classes'].items():
        if one.get('playable'):
            proof = prove.prove_class(work, result, name, options.prove)
            say('%-11s %d runs of the original, %d of %d items reached, %d lists differ' % (
                name, proof.runs, proof.reached, proof.items, len(proof.failures)))
            for where, text in proof.failures[:20]:
                print('DIFFERENT %s: %s' % (where, text))
            failures += len(proof.failures)
    return failures


def report(result, problems, unset=()):
    of_class, whole = reader.counts(result)
    columns = 'slots links events handlers states walls substitutions incomplete'.split()
    lines = ['%-11s' % 'class' + ''.join('%14s' % column for column in columns)]
    lines += ['%-11s' % name + ''.join('%14d' % count[column] for column in columns) for name, count in of_class.items()]
    lines.append(', '.join('%d %s' % (number, name) for name, number in whole.items()))
    for where, text in problems[:50]:
        lines.append('PROBLEM %s: %s' % (where, text))
    lines.append('%d problems' % len(problems))
    if unset:
        lines.append('%d lists use a local variable that the original has not set on every way; 0 stands there' % len(unset))
    return lines
