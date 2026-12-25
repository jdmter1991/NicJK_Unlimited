"""NicJK Pack Builder: makes the packages for the fighters of Revenge of the Sith and for the effects of The Old Republic.

NicJK brings no file of these games. Whoever has them makes the packages here, from his own copies, and keeps them for himself:

  from Star Wars Episode III: Revenge of the Sith (Xbox, American version), the disc image (.iso) or the unpacked disc
    zz_rots_anims.pk3        the original skeletons with their animations, and the rules of the fights (rots.dat)
    zz_rots_models.pk3       the characters with their lightsabers
    zz_rots_humanoids.pk3    the same moves on Jedi Academy's skeleton, for models of Jedi Academy
  from an installation of Star Wars: The Old Republic
    zz_swtorfx_all.pk3       effects, sounds, icons and animations of the expanded Force powers

The games are only read. Without the packages NicJK works as always, and the options that need them are grey.
"""
import argparse
import concurrent.futures
import heapq
import json
import os
import re
import shutil
import string
import subprocess
import sys
import tempfile
import time
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
TOOLS = HERE if os.path.isdir(os.path.join(HERE, 'rots')) else os.path.dirname(HERE)        # installed, or in the source code
SETS = ('anakin', 'brute', 'chancellor', 'cin', 'dooku', 'knight', 'mace', 'obi', 'obiold', 'padawan', 'sentinel', 'serra_people', 'vader', 'yoda_people')
ANIMS, MODELS, HUMANOIDS, SWTOR = 'zz_rots_anims.pk3', 'zz_rots_models.pk3', 'zz_rots_humanoids.pk3', 'zz_swtorfx_all.pk3'
PROGRAM = '6460ef37862de3af364a0563a0a18c4e'        # default.xbe of the American version, the only one that the tools know
GIGABYTE = 1 << 30
SEARCH_SECONDS, SEARCH_DEPTH = 30, 3
LIKELY = re.compile(r'(?i)sith|revenge|episode|rots|xbox|star ?wars|jedi|iso')
SKIPPED = {'windows', '$recycle.bin', 'system volume information', 'programdata', 'node_modules', 'appdata', '.git'}


NO_SWTOR = 'This version of the builder cannot make the package of The Old Republic yet.'


class Stop(Exception):
    """A reason to end that the user can read."""


def say(text=''):
    print(text, flush=True)


def child(folder, name):
    """The entry of a folder, whatever its case"""
    try:
        return next((os.path.join(folder, e) for e in os.listdir(folder) if e.lower() == name), None)
    except OSError:
        return None


# ---------------------------------------------------------------------------------------------------------- where things are
def game_folder(given):
    """The folder nicjk, and Jedi Academy's base beside it"""
    nicjk = os.path.abspath(given) if given else os.path.dirname(HERE)
    base = child(os.path.dirname(nicjk), 'base')
    if not base or not child(base, 'assets0.pk3'):
        raise Stop('Jedi Academy was not found: there is no base folder with assets0.pk3 beside\n  %s\nStart the builder in GameData\\nicjk\\tools, or name the folder: --nicjk "...\\GameData\\nicjk"' % nicjk)
    if not os.path.isfile(os.path.join(nicjk, 'japro-assets.pk3')):
        raise Stop('%s has no japro-assets.pk3: this is not the folder of NicJK' % nicjk)
    return nicjk, base


def rots_there(path):
    from rots_core import game, xiso
    from rots_core.common import FormatError
    if os.path.isfile(path):
        return xiso.is_game(path)
    try:
        return bool(game.find_folder(path))
    except (FormatError, OSError):
        return False


def find_rots(nicjk):
    """Looks at the places where people put such things: beside the builder, in the game, and three folders deep on every drive"""
    drives = ['%s:\\' % letter for letter in string.ascii_uppercase if os.path.isdir('%s:\\' % letter)] if os.name == 'nt' else [os.path.expanduser('~')]
    end, number, waiting = time.time() + SEARCH_SECONDS, 0, []

    def later(folder, depth):
        """Folders with a likely name come first, then the ones that lie less deep"""
        nonlocal number
        number += 1
        heapq.heappush(waiting, (depth - (3 if LIKELY.search(os.path.basename(folder)) else 0), number, folder, depth))
    for folder in [HERE, os.path.dirname(nicjk)] + drives:
        later(folder, 0)
    while waiting and time.time() < end:
        _, _, folder, depth = heapq.heappop(waiting)
        try:
            entries = list(os.scandir(folder))
        except OSError:
            continue
        if {'default.xbe', 'pak'} <= {e.name.lower() for e in entries} and rots_there(folder) and right_program(folder):
            return folder
        for one in entries:
            try:
                if one.name.lower().endswith('.iso') and one.is_file() and one.stat().st_size > GIGABYTE and rots_there(one.path) and right_program(one.path):
                    return one.path
                if depth < SEARCH_DEPTH and one.is_dir(follow_symlinks=False) and one.name.lower() not in SKIPPED:
                    later(one.path, depth + 1)
            except OSError:
                continue
    return None


def program_sum(path):
    import hashlib
    from rots_core import game, xiso
    if os.path.isfile(path):
        with xiso.Image(path) as image:
            pieces, digest = image.pieces(image.find('default.xbe')), hashlib.md5()
            for piece in pieces:
                digest.update(piece)
            return digest.hexdigest()
    with open(child(game.find_folder(path), 'default.xbe'), 'rb') as handle:
        return hashlib.md5(handle.read()).hexdigest()


def right_program(path):
    try:
        return program_sum(path) == PROGRAM
    except (OSError, ValueError):
        return False


def swtor_there(path):
    assets = child(path, 'assets')
    return bool(assets and any(name.lower().endswith('.tor') for name in os.listdir(assets)))


def swtor_places():
    if os.name != 'nt':
        yield from (os.path.expanduser('~/.steam/steam/steamapps/common/Star Wars - The Old Republic'), os.path.expanduser('~/.local/share/Steam/steamapps/common/Star Wars - The Old Republic'))
        return
    import winreg

    def value(root, key, name):
        try:
            with winreg.OpenKey(root, key) as opened:
                return str(winreg.QueryValueEx(opened, name)[0])
        except OSError:
            return None
    for key in (r'SOFTWARE\WOW6432Node\BioWare\Star Wars-The Old Republic', r'SOFTWARE\BioWare\Star Wars-The Old Republic'):
        yield value(winreg.HKEY_LOCAL_MACHINE, key, 'Install Dir')
    steam = value(winreg.HKEY_CURRENT_USER, r'Software\Valve\Steam', 'SteamPath') or r'C:\Program Files (x86)\Steam'
    libraries = [steam]
    try:
        with open(os.path.join(steam, 'steamapps', 'libraryfolders.vdf'), encoding='utf8', errors='replace') as handle:
            libraries += [path.replace('\\\\', '\\') for path in re.findall(r'"path"\s+"([^"]+)"', handle.read())]
    except OSError:
        pass
    for library in libraries:
        yield os.path.join(library, 'steamapps', 'common', 'Star Wars - The Old Republic')
    for letter in string.ascii_uppercase:
        for folder in (r'Program Files (x86)\Electronic Arts\BioWare\Star Wars - The Old Republic', r'Program Files\EA Games\Star Wars - The Old Republic', 'Star Wars - The Old Republic'):
            yield '%s:\\%s' % (letter, folder)


def find_swtor(_):
    return next((os.path.normpath(path) for path in swtor_places() if path and swtor_there(path)), None)


def choose(title, given, kept, there, find, nicjk, ask):
    """The place of a game: named, used the last time, found, or asked for. None = without this game"""
    if given and given.lower() in ('no', 'none'):
        return None
    if given:
        given = os.path.abspath(given)
        if not there(given):
            raise Stop('%s is not in\n  %s' % (title, given))
        return given
    if kept and os.path.exists(kept) and there(kept):
        found = kept
    else:
        say('Looking for %s ...' % title)
        found = find(nicjk)
    if found:
        say('%s: %s' % (title, found))
        return found
    say('%s was not found.' % title)
    while ask:
        answer = input('Its place (drag it into this window, or only Enter to go on without it): ').strip().strip('"')
        if not answer:
            return None
        if there(answer):
            return os.path.abspath(answer)
        say('It is not there.')
    return None


# ----------------------------------------------------------------------------------------------------------------- packages
def pack(path, files):
    """files: {name in the package: file}. Written beside its place first: a package is whole or it is not there."""
    part = path + '.part'
    with zipfile.ZipFile(part, 'w', zipfile.ZIP_DEFLATED, compresslevel=6) as out:
        for name in sorted(files):
            out.write(files[name], name)
    return part


def below(folder):
    return {os.path.relpath(os.path.join(root, name), folder).replace('\\', '/'): os.path.join(root, name) for root, _, names in os.walk(folder) for name in names}


def split_native(files):
    """The skeletons with their rules, and the characters. The reports of the tool say from what a file was made and stay with it."""
    anims = {k: v for k, v in files.items() if k.startswith(('models/players/rots_rig_', 'ext_data/rots/'))}
    return anims, {k: v for k, v in files.items() if k not in anims}


def run(arguments, log, cwd, env=None, show=False):
    """One tool. What it prints goes into the log; show = also into the window, for the steps that take minutes"""
    lines = []
    with open(log, 'w', encoding='utf8') as out:
        tool = subprocess.Popen([sys.executable, '-u', *arguments], cwd=cwd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, encoding='utf8', errors='replace',
                                env=dict(os.environ, PYTHONIOENCODING='utf8', **(env or {})))
        try:
            for line in tool.stdout:
                out.write(line)
                lines = lines[-11:] + [line]
                if show:
                    say('  ' + line.rstrip())
        except BaseException:
            tool.kill()
            raise
        finally:
            tool.wait()
    if tool.returncode:
        raise Stop('A step did not work: %s\n%s' % (' '.join(arguments[:3]), ''.join(lines)))


def build_rots(source, base, nicjk, work, options):
    from rots_core import xiso
    if not right_program(source) and not options.other_version:
        raise Stop('This is another version of Revenge of the Sith than the American one for the Xbox. The tools do not know it.\n(--other-version tries it all the same.)')
    began, game = time.time(), source
    if os.path.isfile(source):
        say('  taking the files that are needed out of the disc image')
        game = os.path.join(work, 'disc')
        xiso.unpack(source, game)
    native, env, tool = os.path.join(work, 'native'), {'ROTS_CACHE': os.path.join(work, 'cache')}, os.path.join('rots', 'rots.py')
    run([tool, 'check', game], os.path.join(work, 'check.log'), TOOLS, env)          # makes the index that the others use

    def characters():
        run([tool, 'native', game, '-o', native], os.path.join(work, 'native.log'), TOOLS, env)
        return 'the characters and their animations'

    def rules():
        run([tool, 'dat', game, '-o', os.path.join(work, 'dat')], os.path.join(work, 'dat.log'), TOOLS, env)
        return 'the rules of the fights'

    def one_set(name):
        run([tool, 'ja', game, base, '-o', os.path.join(work, 'sets', name), '--set', name, '--nicjk', os.path.join(nicjk, 'japro-assets.pk3')], os.path.join(work, 'set_%s.log' % name), TOOLS, env)
        return 'moves on Jedi Academy\'s skeleton: ' + name
    jobs = [(characters,), (rules,)] + [(one_set, name) for name in SETS]
    with concurrent.futures.ThreadPoolExecutor(options.jobs) as pool:
        waiting = [pool.submit(*job) for job in jobs]
        try:
            for number, done in enumerate(concurrent.futures.as_completed(waiting), 1):
                say('  %2d of %d, %4d s: %s' % (number, len(jobs), time.time() - began, done.result()))
        except BaseException:
            for one in waiting:
                one.cancel()
            raise
    anims, models = split_native(below(native))
    anims['ext_data/rots/rots.dat'] = os.path.join(work, 'dat', 'rots.dat')
    if options.hilts:
        extra = os.path.join(work, 'hilts.pk3')
        run([tool, 'hilts', game, *map(os.path.abspath, options.hilts), '-o', extra], os.path.join(work, 'hilts.log'), TOOLS, env)
        with zipfile.ZipFile(extra) as finer:
            finer.extractall(os.path.join(work, 'hilts'))
        models.update(below(os.path.join(work, 'hilts')))
    humanoids = {}
    for name in SETS:
        humanoids.update({k: v for k, v in below(os.path.join(work, 'sets', name)).items() if k.startswith('models/players/_humanoid_rots_')})
    say('  packing')
    return {name: pack(os.path.join(nicjk, name), files) for name, files in ((ANIMS, anims), (MODELS, models), (HUMANOIDS, humanoids))}


def swtor_tool(name, source, base, nicjk, work, log, *arguments):
    """The tool wants a name that ends with .pk3, and a pk3 that is not finished must not lie in nicjk: so it is made in the work folder"""
    made, part = os.path.join(work, 'made_' + name), os.path.join(nicjk, name) + '.part'
    run(['-m', 'swtorfx.build', source, *arguments, '--out', made, '--ja', base, '--nicjk', os.path.join(nicjk, 'japro-assets.pk3')], os.path.join(work, log), TOOLS, show=True)
    if not os.path.isfile(made):
        raise Stop('A step did not work: %s was not made' % name)
    shutil.copyfile(made, part)
    os.remove(made)
    return {name: part}


def build_swtor(source, base, nicjk, work):
    return swtor_tool(SWTOR, source, base, nicjk, work, 'swtor.log')


def add_casts(source, base, nicjk, work):
    """The animations of the Force powers of The Old Republic for the moves of Revenge of the Sith on Jedi Academy's skeleton"""
    return swtor_tool(HUMANOIDS, source, base, nicjk, work, 'casts.log', '--sets', os.path.join(nicjk, HUMANOIDS))


def has_casts(pack):
    """Whether the moves of Revenge of the Sith have the animations of the Force powers already"""
    with zipfile.ZipFile(pack) as there:
        return any(name.lower().endswith('swtor_casts.cfg') for name in there.namelist())


def put(made, nicjk, base):
    """Tests the finished packages and gives them their names. What is done stays, whatever happens to the rest."""
    for name, part in list(made.items()):
        with zipfile.ZipFile(part) as test:
            if test.testzip():
                raise Stop('%s is damaged; is the disk all right?' % name)
        try:
            os.replace(part, os.path.join(nicjk, name))
        except OSError:
            raise Stop('%s cannot be written. Close Jedi Academy and start again.' % name) from None
        del made[name]
        say('  %-24s %4d MB' % (name, os.path.getsize(os.path.join(nicjk, name)) >> 20))
        other = elsewhere(base, name)
        if other:
            say('  There is one of this name in base too: %s\n  The one in nicjk counts; you can remove the other.' % other)


def elsewhere(base, name):
    """A package of the same name in base, where it could be too"""
    return next((os.path.join(root, f) for root, _, files in os.walk(base) for f in files if f.lower() == name), None)


def main(arguments=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--rots', metavar='PLACE', help='the disc image or the folder of Revenge of the Sith; "no" = without it')
    parser.add_argument('--swtor', metavar='FOLDER', help='the folder of The Old Republic; "no" = without it')
    parser.add_argument('--nicjk', metavar='FOLDER', help='the folder nicjk in GameData, if the builder is not inside it')
    parser.add_argument('--hilts', metavar='PACK', action='append', help='a saber package that you have, whose finer hilts the fighters of Revenge of the Sith shall hold')
    parser.add_argument('--work', metavar='FOLDER', help='where to work: about 6 GB are needed for a while; beside the builder if not given')
    parser.add_argument('--jobs', type=int, default=max(1, min(3, (os.cpu_count() or 2) // 3)), help='how many steps at the same time (%(default)s); each takes up to 2 GB of memory')
    parser.add_argument('--again', action='store_true', help='make packages again that are there already')
    parser.add_argument('--other-version', action='store_true', help=argparse.SUPPRESS)
    parser.add_argument('--yes', action='store_true', help='ask nothing')
    options = parser.parse_args(arguments)
    sys.path[:0] = [TOOLS, os.path.join(TOOLS, 'rots')]
    work = None
    made = {}
    try:
        nicjk, base = game_folder(options.nicjk)
        memory, kept = os.path.join(HERE, 'nicjk_packs.json'), {}
        try:
            with open(memory, encoding='utf8') as handle:
                kept = json.load(handle)
        except (OSError, ValueError):
            pass
        ask = not options.yes and sys.stdin.isatty()
        say('NicJK Pack Builder\nThe packages go into %s\n' % nicjk)
        rots = choose('Revenge of the Sith (Xbox)', options.rots, kept.get('rots'), rots_there, find_rots, nicjk, ask)
        swtor = choose('The Old Republic', options.swtor, kept.get('swtor'), swtor_there, find_swtor, nicjk, ask)
        if not rots and not swtor:
            raise Stop('Neither game is there, so there is nothing to make. NicJK works without them; the options that need them stay grey.')
        try:
            with open(memory, 'w', encoding='utf8') as handle:
                json.dump({'rots': rots, 'swtor': swtor}, handle, indent=1)
        except OSError:
            pass
        there = [name for name in (ANIMS, MODELS, HUMANOIDS, SWTOR) if os.path.isfile(os.path.join(nicjk, name))]
        want_rots = bool(rots) and (options.again or not {ANIMS, MODELS, HUMANOIDS} <= set(there))
        can_swtor = os.path.isfile(os.path.join(TOOLS, 'swtorfx', 'build.py'))
        want_swtor = bool(swtor) and can_swtor and (options.again or SWTOR not in there)
        casts = bool(swtor) and can_swtor and (want_rots or HUMANOIDS in there and not has_casts(os.path.join(nicjk, HUMANOIDS)))
        if not want_rots and not want_swtor and not casts:
            if swtor and not can_swtor:
                say('\n' + NO_SWTOR)
            if not there:
                return 1
            say('\nThese packages are there already: %s\n--again makes them anew.' % ', '.join(there))
            return 0
        place = os.path.abspath(options.work) if options.work else HERE
        os.makedirs(place, exist_ok=True)
        for folder, needed in ((place, 6 if want_rots else 3), (nicjk, 1)):
            if shutil.disk_usage(folder).free < needed * GIGABYTE:
                raise Stop('Not enough space: %d GB are needed in %s (--work names another place to work in)' % (needed, folder))
        work, began = tempfile.mkdtemp(prefix='nicjk_packs_', dir=place), time.time()
        if want_rots:
            say('\nRevenge of the Sith')
            made.update(build_rots(rots, base, nicjk, work, options))
            put(made, nicjk, base)
        if want_swtor:
            say('\nThe Old Republic')
            made.update(build_swtor(swtor, base, nicjk, work))
            put(made, nicjk, base)
        if casts:
            say('\nThe animations of the Force powers for the moves of Revenge of the Sith')
            made.update(add_casts(swtor, base, nicjk, work))
            put(made, nicjk, base)
        if swtor and not can_swtor:
            say('\n' + NO_SWTOR)
        say('\nReady after %d minutes. The options are open now.\nThese packages contain parts of the two games. They are for you alone: do not pass them on.' % ((time.time() - began + 59) // 60))
        return 0
    except Stop as reason:
        say('\n%s' % reason)
        return 1
    except KeyboardInterrupt:
        say('\nEnded. Packages that were finished stay.')
        return 1
    finally:
        for part in made.values():
            if os.path.exists(part):
                os.remove(part)
        if work:
            shutil.rmtree(work, ignore_errors=True)


if __name__ == '__main__':
    sys.exit(main())
