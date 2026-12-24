"""Finer hilts for the fighters: the lightsabers rots_* show the models of another package of Jedi Academy.

Only .sab files are written. They bear the names of those that "native" makes, so whichever package is read later counts; the models and
textures stay in the package they come from, which has to be installed as well. Colour, sound and the length of the blade, on which
the fighting rests, remain those of the original."""
import os
import re
import zipfile

from . import native
from .common import FormatError

# The names in the saber pack "saber_plasma", which has nearly all hilts of the film, and that of the Chancellor in "saber_sidious_hd". The game gives nameless Jedi, Serra and Grievous one
# hilt; the two here come close to it. "rots_obi_green" is the one with which the game arms Cin Drallig.
KNOWN = {'rots_anakin': 'saber_anakin', 'rots_anakinduel': 'saber_anakin', 'rots_obi': 'saber_obi_wan', 'rots_obi_green': 'saber_cin',
         'rots_obiduel': 'saber_obi_wan', 'rots_dooku': 'saber_dooku', 'rots_mace': 'saber_mace', 'rots_yoda': 'saber_yoda',
         'rots_knight': 'saber_qui_gon', 'rots_knight_blue': 'saber_shaak_ti',
         'rots_sniper': 'saber_ki_adi', 'rots_jdbrute': 'saber_temple_guard', 'rots_chancellor': 'saber_sidious_hd_hero'}


def models(path):
    """{name of a lightsaber in small letters: its model} of a .pk3. A model that the package does not hold is left out."""
    out = {}
    try:
        with zipfile.ZipFile(path) as package:
            there = {name.lower() for name in package.namelist()}
            for name in package.namelist():
                if name.lower().startswith('ext_data/sabers/') and name.lower().endswith('.sab'):
                    text = re.sub(r'//[^\n]*', '', package.read(name).decode('latin1'))
                    for title, body in re.findall(r'([^\s{}]+)\s*\{([^{}]*)\}', text):
                        model = re.search(r'(?im)^\s*saberModel\s+"?([^"\s]+)', body)
                        if model and model.group(1).lower() in there:
                            out[title.lower()] = model.group(1)
    except (zipfile.BadZipFile, OSError) as error:
        raise FormatError('%s: %s' % (path, error)) from None
    return out


def entries(game, found, chosen):
    """{path of a .sab: its text}, [line for a report]"""
    files, report = {}, []
    hilts = {}
    for info in native.BODIES.values():
        for hilt, colour in info.hilts:
            hilts.setdefault(hilt, set()).add(colour)
    known = {'%s%s' % (native.hilt_name(h), end) for h, colours in hilts.items() for end in [''] + ['_' + c for c in colours]}
    unknown = sorted(set(chosen) - known)
    if unknown:
        raise FormatError('no lightsaber %s; there are %s' % (', '.join(unknown), ', '.join(sorted(known))))
    for hilt, colours in sorted(hilts.items()):
        name = native.hilt_name(hilt)
        _, blades = native.build_hilt(game, hilt, native.Materials(game))
        made = []
        for colour in sorted(colours):
            full = '%s_%s' % (name, colour)
            wanted = chosen.get(full) or chosen.get(name) or KNOWN.get(full) or KNOWN.get(name)
            model = found.get((wanted or '').lower())
            if wanted and not model and (full in chosen or name in chosen):
                raise FormatError('the package has no lightsaber "%s" with its model' % wanted)
            text = native.saber_entry(full, '%s (Episode III, %s)' % (native.hilt_title(hilt), colour), hilt, colour, blades)
            if model:
                text = re.sub(r'(?m)^(\tsaberModel\t).*$', lambda m: '%s"%s"' % (m.group(1), model), text)
            made.append(text)
            report.append('%-24s %s' % (full, '%s, %s' % (wanted, model) if model else 'stays as it is'))
        files['ext_data/sabers/%s.sab' % name] = '\n'.join(['// written by tools/rots of NicJK\n'] + made)
    return files, report


def add_options(sub):
    sub.add_argument('pack', nargs='+', help='the .pk3 with the finer hilts; there may be several')
    sub.add_argument('-o', '--output', required=True, metavar='PK3', help='for example zz_rots_zhilts.pk3; its name has to come after zz_rots_shared.pk3')
    sub.add_argument('--use', action='append', default=[], metavar='HILT=SABER', help='another choice, for example rots_knight=saber_fisto or rots_knight_blue=saber_plo')


def export(game, options):
    chosen = {}
    for word in options.use:
        name, equals, saber = word.partition('=')
        if not equals or not name or not saber:
            raise FormatError('--use %s: HILT=SABER expected' % word)
        chosen[name.lower()] = saber
    found = {}
    for pack in options.pack:
        found.update(models(pack))
    files, report = entries(game, found, chosen)
    if os.path.exists(options.output) and not _ours(options.output):
        raise FormatError('%s is not a package of this command; it stays as it is' % options.output)
    with zipfile.ZipFile(options.output, 'w', zipfile.ZIP_DEFLATED) as package:
        for path, text in files.items():
            package.writestr(path, text.encode('latin1'))
    print('\n'.join(report))
    return 0


def _ours(path):
    try:
        with zipfile.ZipFile(path) as package:
            return all(name.startswith('ext_data/sabers/rots_') for name in package.namelist())
    except (zipfile.BadZipFile, OSError):
        return False
