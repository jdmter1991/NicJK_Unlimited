"""Runs the test programs of the fighters of Revenge of the Sith, several at a time.

    python run.py FOLDER                 without the game: a made-up fighter, wild input, damaged files
    python run.py FOLDER ROTS.DAT        all rules and the computer fighters, with the file of one's own copy of the game (about 20 seconds)

FOLDER holds the built programs duel and bots (CMakeLists.txt or build.bat). Ends with 1 when something is wrong.
"""
import argparse
import concurrent.futures
import os
import random
import re
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
CLASSES = 'Anakin Obiwan Dooku Mace Yoda Grievous Vader Serra CinDrallig OldObiwan'.split()
SANITIZER = re.compile('AddressSanitizer|runtime error|LeakSanitizer')


def program(folder, name):
    for end in ('.exe', ''):
        path = os.path.join(os.path.abspath(folder), name + end)
        if os.path.isfile(path):
            return path
    raise SystemExit('there is no %s in %s' % (name, folder))


def run(command, seconds):
    """What it printed and how it ended; None = it took too long."""
    try:
        done = subprocess.run(command, capture_output=True, timeout=seconds)
        return (done.stdout + done.stderr).decode('utf-8', 'replace'), done.returncode
    except subprocess.TimeoutExpired as late:
        return (late.stdout or b'').decode('utf-8', 'replace'), None


def clean(command, seconds):
    """Runs a check that has to end with "0 wrong". Returns what is wrong, or ''."""
    text, code = run(command, seconds)
    lines = text.strip().splitlines()
    wrong = [line for line in lines if 'WRONG' in line or SANITIZER.search(line)]
    if code is None:
        wrong.append('takes more than %d seconds' % seconds)
    elif code or not lines or lines[-1].strip() != '0 wrong':
        wrong.append('ends with %s: %s' % (code, lines[-1][:120] if lines else 'nothing'))
    return '; '.join(wrong[:3])


def survives(command, seconds):
    """A damaged file may be refused or played, but nothing may crash."""
    text, code = run(command, seconds)
    if code is None:
        return 'takes more than %d seconds' % seconds
    if code not in (0, 1, 2) or SANITIZER.search(text):
        report = SANITIZER.search(text)
        return 'ends with %s: %s' % (code, text[report.start():][:200] if report else text[-120:])
    return ''


def damaged(whole, folder, count):
    """Files cut short, and files with a few wrong bytes, the same ones every time."""
    chance = random.Random(3)
    paths = []
    for number in range(count):
        content = bytearray(whole)
        if number % 4 == 0:
            del content[chance.randrange(len(content)):]
        else:
            for _ in range(chance.choice((1, 2, 8))):
                at = chance.randrange(len(content))
                content[at] = chance.choice((0, 1, 0x7F, 0x80, 0xFF, content[at] ^ 1 << chance.randrange(8)))
        path = os.path.join(folder, 'damaged_%d.dat' % number)
        with open(path, 'wb') as file:
            file.write(content)
        paths.append(path)
    return paths


def jobs_damaged(duel, path, folder, count):
    with open(path, 'rb') as file:
        whole = file.read()
    return [(os.path.basename(p), survives, [duel, p] + mode) for p in damaged(whole, folder, count)
            for mode in (['random', '1', '400', '2'], ['shows'])]


def jobs_made_up(duel, folder, count):
    path = os.path.join(folder, 'rots.dat')
    subprocess.run([sys.executable, os.path.join(HERE, '..', '..', 'tools', 'rots', 'tests', 'made_up.py'), path], check=True,
                   stdout=subprocess.DEVNULL)
    jobs = [('wild input %d' % seed, clean, [duel, path, 'random', str(seed), '20000', str(2 + seed % 4)] + extra)
            for seed, extra in ((1, []), (2, ['lag=4']), (3, ['ai']), (4, ['ai', 'lag=6']))]
    jobs += [('what is seen of %s' % name, clean, [duel, path, 'shows', name]) for name in ('Tester', 'Twin')]
    return jobs + jobs_damaged(duel, path, folder, count)


def jobs_game(duel, bots, path):
    jobs = [('bots', clean, [bots, path]), ('areas', clean, [duel, path, 'areas'])]
    jobs += [('%s %s' % (mode, name), clean, [duel, path, mode, name]) for mode in ('moves', 'shots', 'bots', 'shows') for name in CLASSES]
    return jobs + [('wild input %d' % seed, clean, [duel, path, 'random', str(seed), '12000', str(2 + seed % 4)] + extra)
                   for seed, extra in ((1, []), (2, ['lag=4']), (3, ['ai']), (4, ['ai', 'lag=6']), (5, []), (6, ['lag=2']))]


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('folder')
    parser.add_argument('data', nargs='?')
    parser.add_argument('--at-once', type=int, default=min(4, os.cpu_count() or 1))
    parser.add_argument('--seconds', type=int, default=80, help='the longest that one part may take')
    parser.add_argument('--damaged', type=int, help='how many damaged files (200, or 40 of the real one)')
    options = parser.parse_args()

    duel, bad = program(options.folder, 'duel'), 0
    with tempfile.TemporaryDirectory() as folder:
        if options.data:
            jobs = jobs_game(duel, program(options.folder, 'bots'), options.data)
            jobs += jobs_damaged(duel, options.data, folder, 40 if options.damaged is None else options.damaged)
        else:
            jobs = jobs_made_up(duel, folder, 200 if options.damaged is None else options.damaged)
        with concurrent.futures.ThreadPoolExecutor(options.at_once) as pool:
            for (name, _, command), wrong in zip(jobs, pool.map(lambda job: job[1](job[2], options.seconds), jobs)):
                if wrong:
                    bad += 1
                    print('%s: %s' % (name, wrong))
    print('%d of %d parts without a fault' % (len(jobs) - bad, len(jobs)))
    return bad != 0


if __name__ == '__main__':
    sys.exit(main())
