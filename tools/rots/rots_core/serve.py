"""rots.py serve: the window of this tool, a page on 127.0.0.1 that a browser or a program with a browser view can show.

  python rots.py serve GAME [--ja BASE] [-o FOLDER] [--port N] [--open]

GAME and BASE are only read. Results go to FOLDER or to another one named on the page, never into the two. Everything the page
does is asked for below /api with the key of this run, so other pages in the browser cannot use it:

  GET  status, characters, model, clips, clip, texture                       the characters of the game
       tables, table                                                         their combat tables
       ja/sets, ja/model, ja/clip, ja/texture                                their versions for normal Jedi Academy combat
       ja/bones                                                              which bones of the two skeletons belong together
       cache                                                                 what lies in the folder of the cache
       port/models, port/problems, port/look, port/original, port/skeletons, port/targets, port/suggest                         the porting tool: before
       port/state, port/model, port/target, port/clip, port/picture, port/report, port/texture                   and after a conversion
       job                                                                   what is running, its lines, its result
  POST port/add, port/open, port/check, port/keep, port/export, ja/bones, ja/bones/keep, export, cancel

Work that takes longer runs as a job, one at a time. Exports run in a process of their own.
"""
import contextlib
import http.server
import json
import mimetypes
import os
import re
import secrets
import subprocess
import sys
import threading
import time
import traceback
import urllib.parse

from . import VERSION, fights, ja, ja_map, native, port, port_bones, port_build, port_cli, port_convert, port_fit, port_look, scene, stx, tables
from .common import FormatError
from .game import Game

HERE = os.path.dirname(os.path.abspath(__file__))
WEB = os.path.join(HERE, 'web')
MOST_BODY = 1 << 20
CACHED = {'rots_index.json': 'where every resource lies in the archives of the game', 'port_models.json': 'the player models of Jedi Academy and what is known about them'}
KINDS = {'a_': 'attacks', 'r_': 'reactions to them', 'b_': 'hits on the body'}


class Cancelled(Exception):
    pass


class Job:
    """lines: what happened so far; state: runs, done, failed, cancelled; result: for the page."""

    def __init__(self, title):
        self.title, self.lines, self.state, self.result, self.process, self._stop = title, [], 'runs', None, None, False

    def say(self, text):
        if self._stop:
            raise Cancelled()
        self.lines.append(str(text))

    def cancel(self):
        self._stop = True
        if self.process and self.process.poll() is None:
            self.process.terminate()

    @property
    def stopped(self):
        return self._stop

    def data(self):
        return dict(title=self.title, lines=self.lines[-200:], state=self.state, result=self.result)


class Window:
    """What the page can ask for. One thread at a time works with the archives."""
    dat, log_folder, _moves = None, None, None
    exported = None, None                      # the pack made last from the open model, and its path

    def __init__(self, game_folder, ja_folder=None, output=None, cache=None, more=(), dat=None, logs=None):
        self.lock, self.game = threading.RLock(), Game(game_folder, cache)
        self.cache, self.output = cache, os.path.abspath(output) if output else None
        self.ja_folder = os.path.abspath(ja_folder) if ja_folder else None
        if self.ja_folder and not os.path.isdir(self.ja_folder):
            raise FormatError(self.ja_folder + ': no such folder')
        self.dat, self.log_folder = dat and os.path.abspath(dat), logs and os.path.abspath(logs)
        self.originals, self._humanoid, self._files, self._workshop = scene.Originals(self.game), None, None, None
        self.more, self._source = list(more), None
        self.job, self.made, self.pictures, self.shown = None, None, {}, None

    # ------------------------------------------------------------------------------------------------ the parts on demand
    def _needs_ja(self):
        if not self.ja_folder:
            raise FormatError('start the tool with --ja and the base folder of Jedi Academy for this')
        return self.ja_folder

    @property
    def humanoid(self):
        if self._humanoid is None:
            self._humanoid = scene.OnHumanoid(self.game, self._needs_ja(), [self.output] if self.output and os.path.isdir(self.output) else [])
        return self._humanoid

    @property
    def files(self):
        if self._files is None:
            self._files = port.Files(self._needs_ja(), self.more)
        return self._files

    @property
    def workshop(self):
        self._workshop = self._workshop or port.Workshop(self.game)
        return self._workshop

    def source(self, name):
        """The model at which the user looks, read once"""
        if self._source is None or self._source.name != name.lower():
            self._source = port.Source(self.files, name)
        return self._source

    # ----------------------------------------------------------------------------------------------------------- questions
    def status(self, _):
        return dict(version=VERSION, game=self.game.folder, ja=self.ja_folder, output=self.output, problems=self.game.problems,
                    dat=self.dat, logs=self.log_folder,
                    profiles=dict(native='original skeleton and combat', ja='Jedi Academy skeleton and combat'))

    def characters(self, _):
        return self.originals.summary()

    def model(self, ask):
        return self.originals.model(ask['name'])

    def clips(self, ask):
        return self.originals.clips(ask['name'])

    def clip(self, ask):
        return self.originals.clip(ask['name'], ask['clip'])

    def texture(self, ask):
        if not ask['path'].lower().endswith('.stx'):
            raise FormatError('no texture: ' + ask['path'])
        return 'image/png', self.originals.texture(ask['path'])

    def tables(self, _):
        out = []
        for path in self.game.names(tables.FOLDER + '*.csv'):
            name = path.rsplit('\\', 1)[1][:-len('.csv')].lower()
            if name[:2] in KINDS:
                out.append(dict(name=name, path=path, kind=KINDS[name[:2]]))
        return sorted(out, key=lambda entry: entry['name'])

    def table(self, ask):
        path = next((entry['path'] for entry in self.tables(ask) if entry['name'] == ask['name'].lower()), None)
        if path is None:
            raise FormatError('no table ' + ask['name'])
        return dict(name=ask['name'], rows=[row for row in tables._rows(self.game.text(path)) if any(cell.strip() for cell in row)])

    @property
    def moves(self):
        if not self.dat:
            raise FormatError('start the tool with --dat and a rots.dat for this; "rots.py dat" makes one')
        time = os.path.getmtime(self.dat)
        if self._moves is None or self._moves[0] != time:
            self._moves = time, fights.Moves(self.dat)
        return self._moves[1]

    def fighters(self, _):
        return self.moves.profiles()

    def fighter(self, ask):
        return self.moves.profile(ask['name'])

    def logs(self, _):
        return fights.logs(self.log_folder) if self.log_folder and os.path.isdir(self.log_folder) else []

    def log(self, ask):
        if not self.log_folder:
            raise FormatError('start the tool with --logs and the folder rots_logs of NicJK for this')
        return fights.log(self.log_folder, ask['name'])

    def ja_sets(self, _):
        return self.humanoid.sets()

    def ja_model(self, ask):
        return self.humanoid.model(ask['name'])

    def ja_clip(self, ask):
        return self.humanoid.clip(ask['name'], ask['clip'], ask.get('low') == '1')

    def ja_bones(self, ask):
        return self.humanoid.mapping(ask['name'])

    def ja_try_bones(self, ask):
        """Another mapping, in memory only"""
        self.humanoid.try_bones(ask['name'], ask.get('drives') or {}, ask.get('follows') or {})
        return self.humanoid.mapping(ask['name'])

    def ja_keep_bones(self, ask):
        self.ja_try_bones(ask)
        return dict(path=self.humanoid.keep_bones(ask['name'], self._folder(ask)))

    def cache_list(self, _):
        folder = os.path.abspath(self.cache) if self.cache else None
        files = [entry for entry in os.scandir(folder) if entry.is_file()] if folder and os.path.isdir(folder) else []
        return dict(folder=folder, files=[dict(name=entry.name, size=entry.stat().st_size, what=CACHED.get(entry.name, 'not from this tool'),
                                               time=time.strftime('%Y-%m-%d %H:%M', time.localtime(entry.stat().st_mtime))) for entry in sorted(files, key=lambda e: e.name)])

    def ja_texture(self, ask):
        data = self.humanoid.textures.get(ask['path'] + '.png')
        if data is None:
            raise KeyError(ask['path'])
        return 'image/png', data

    # ------------------------------------------------------------------------------------------------------- porting tool
    def port_models(self, ask):
        return port.find(self.files, ask.get('pattern') or None, self.cache)

    def port_problems(self, _):
        """Packs and texts of the installation that cannot be read; complete after port/models"""
        return self.files.problems

    def port_add(self, ask):
        """One more pack or folder whose models count, over the others."""
        path = ask['path'].strip().strip('"')
        if not os.path.isabs(path):
            raise FormatError('%s: the whole path is needed' % path)
        files = port.Files(self._needs_ja(), self.more + [path])
        if self._files:
            self._files.close()
        self._files, self._source, self.more = files, None, self.more + [path]
        self.made = self.shown = None                          # it read the files that are closed now: the page converts it anew
        return dict(more=self.more)

    def port_look(self, ask):
        """All about a model before anything is converted"""
        source = self.source(ask['model'])
        return dict(port_look.model_facts(source), suggestion=port.suggest(source))

    def port_original(self, ask):
        data, pictures = scene.original_model(self.source(ask['model']), ask.get('skin'))
        self.pictures.update({'original/' + name: picture for name, picture in pictures.items()})
        return data

    def port_skeletons(self, ask):
        """The skeletons of the game; with a model how well it goes with each"""
        found, folders = self.workshop.skeletons(), [self.output] if self.output else []
        source = self.source(ask['model']) if ask.get('model') else None
        return [dict(entry, match=port_look.match(source, entry['rig'], profiles=folders) if source else None) for entry in found]

    def port_targets(self, _):
        table = port_bones.Table()
        return dict(beside=port.neighbours(self.files) if self.ja_folder else [], more=self.more, tints=port_look.TINTS, meaning=port_look.MEANING, targets=port.targets(), parts=sorted(table.to), sliders=list(port_fit.SLIDERS), settings=port_convert.settings())

    def port_suggest(self, ask):
        fighter, why = port.suggest(port.Source(self.files, ask['model']))
        return {'class': fighter, 'why': why}

    def port_state(self, _):
        return self.shown or {}

    def port_model(self, ask):
        data, pictures = scene.ported_model(self._open_port(), ask.get('marks') == '1')
        self.pictures.update(pictures)
        return data

    def port_target(self, ask):
        return scene.target_model(self._open_port(), ask.get('rest') == '1')

    def port_report(self, _):
        return 'text/plain; charset=utf-8', self._open_port().report(*self.exported).encode('utf8')

    def port_clip(self, ask):
        return scene.ported_clip(self._open_port(), ask['clip'])

    def port_picture(self, _):
        return 'image/png', self._open_port().preview()

    def port_texture(self, ask):
        return 'image/png', stx.png(self.pictures[ask['path']])

    def _open_port(self):
        if self.made is None:
            raise FormatError('open a model first')
        return self.made

    # --------------------------------------------------------------------------------------------------------------- jobs
    def start(self, title, work):
        if self.job and self.job.state == 'runs':
            raise FormatError('"%s" is still running' % self.job.title)
        job = self.job = Job(title)

        def run():
            try:
                job.result = work(job)
                job.state = 'done'
            except Cancelled:
                job.state = 'cancelled'
            except (FormatError, KeyError, OSError, ValueError) as error:
                job.lines.append(message(error))
                job.state = 'failed'
            except Exception:                                  # a fault of this tool: the page shows it instead of waiting for ever
                job.lines += traceback.format_exc().rstrip().split('\n')
                job.state = 'failed'
        threading.Thread(target=run, daemon=True).start()
        return job.data()

    def job_state(self, _):
        return self.job.data() if self.job else {}

    def cancel(self, _):
        if self.job:
            self.job.cancel()
        return {}

    def port_open(self, ask):
        name, fighter, settings = ask['model'], ask.get('class') or None, settings_of(ask)
        folder = ask.get('folder') or self.output              # only to look for a kept mapping: a text that names no folder is no error here
        folders = [folder] if folder and os.path.isabs(folder) else []

        def work(job):
            with self.lock:
                made = port.Port(self.workshop, self.files, name, fighter, settings, folders, job.say)
                made.checks()
                self.made, self.exported, made.progress = made, (None, None), lambda text: None
                return self._show()
        return self.start('%s on the original skeleton' % name, work)

    def _show(self):
        made, verdict, pairs = self.made, self.made.checks(), self.made.pairs()
        self.shown = dict(
            model=made.source.name, fighter=made.target.fighter.name, suggestion=made.suggestion, profile=made.profile, mapping=made.mapping(),
            level=verdict.level, checks=verdict.lines, clips=scene.ported_clips(made), settings=made.asked, start=port_convert.START.get(made.target.fighter.rig.name, {}), facts=made.result.facts,
            bones=[n for n in made.target.number if n != 'model_root'], result=port_build.name_for(made.source), every=verdict.every,
            title=made.target.fighter.title, follows=pairs.loose()[0], alone=pairs.loose()[1], regions={b['name']: b['region'] for b in pairs.source})
        return self.shown

    def port_check(self, _):
        """The open model in every clip of its class"""
        def work(job):
            with self.lock:
                made = self._open_port()
                with telling(made, job):
                    made.checks(every=True)
                return self._show()
        return self.start('all clips of %s' % self._open_port().target.fighter.title, work)

    def port_keep(self, ask):
        with self.lock:
            return dict(path=self._open_port().save_profile(self._folder(ask)))

    def port_export(self, ask):
        """One model as it is open, or several, each with the class and the settings given for it."""
        folder = self._folder(ask)
        models = [(entry['model'], entry['class'], port_cli.words(settings_of(entry))) for entry in ask.get('models') or []]

        def one(job):
            with self.lock:
                made = self._open_port()
                made.chosen = True                             # the page shows the class above the button
                with telling(made, job):
                    path, package = made.export(folder, ask.get('name') or None, ask.get('title') or None, False, bool(ask.get('accept')))
                    self.exported = package, path
                    name, written = package.record['name'], [path]
                    for ending, data in (('_preview.png', made.preview()), ('_skeletons.png', made.skeletons()), ('_report.txt', made.report(package, path).encode('utf8'))):
                        written.append(port_build.write_beside(folder, name + ending, data))
                return dict(written=written, notes=package.notes, report=data.decode('utf8'))

        def several(job):
            made, failed = [], []
            for model, fighter, words in models:
                job.say('%s as %s' % (model, fighter))
                arguments = ['port', 'export', self.game.folder, self.ja_folder, model, '--class', fighter, '-o', folder] + ['--profile', folder] * os.path.isdir(folder)
                arguments += [word for path in self.more for word in ('--add', path)] + words
                (failed if self._run(job, arguments) else made).append(model)
            return dict(written=made, failed=failed)
        self._needs_ja()
        if models:
            return self.start('%s on the original skeletons' % ', '.join(model for model, _, _ in models), several)
        return self.start('export of ' + self._open_port().source.name, one)

    def export(self, ask):
        """profiles: {character: "native", "ja" or "both"}"""
        folder, chosen = self._folder(ask), ask.get('profiles') or {}
        unknown = [name for name in chosen if name not in native.BODIES]
        if unknown or not chosen:
            raise FormatError('no character ' + ', '.join(unknown) if unknown else 'choose a character')
        wanted = {kind: [name for name, profile in chosen.items() if profile in (kind, 'both')] for kind in ('native', 'ja')}
        if wanted['ja']:
            self._needs_ja()

        def work(job):
            for kind, names in wanted.items():
                if names:
                    arguments = [kind, self.game.folder] + ([self.ja_folder] if kind == 'ja' else []) + ['-o', folder]
                    if kind == 'ja' and os.path.isdir(folder) and any(ja_map.file_name(name) in os.listdir(folder) for name in ja.MOVES['sets']):
                        arguments += ['--map', folder]
                    if self._run(job, arguments + [word for name in names for word in ('--body', name)]):
                        raise FormatError('the export did not finish')
            return dict(written=[folder])
        return self.start('export of ' + ', '.join(chosen), work)

    def _run(self, job, arguments):
        """This tool once more, in a process of its own; its lines become those of the job. -> exit code"""
        command = [sys.executable, os.path.join(os.path.dirname(HERE), 'rots.py')] + (['--cache', self.cache] if self.cache else []) + arguments
        flags = getattr(subprocess, 'CREATE_NO_WINDOW', 0) | getattr(subprocess, 'BELOW_NORMAL_PRIORITY_CLASS', 0)
        job.process = subprocess.Popen(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL, text=True,
                                       encoding='utf8', errors='replace', env=dict(os.environ, PYTHONUNBUFFERED='1', PYTHONIOENCODING='utf8'),
                                       creationflags=flags)
        for line in job.process.stdout:
            job.lines.append(line.rstrip())
        code = job.process.wait()
        if job.stopped:
            raise Cancelled()
        return code

    def _folder(self, ask):
        """The folder for results. Who writes there makes it: a request that is refused leaves nothing behind."""
        folder = ask.get('folder') or self.output
        if not folder:
            raise FormatError('name a folder for the results')
        if not os.path.isabs(folder):
            raise FormatError('%s: the whole path of the folder is needed' % folder)
        return port.allowed_folder(folder, *self.game.read_only, *([self.ja_folder] if self.ja_folder else []))

    def close(self):
        if self.job:
            self.job.cancel()
        self.game.close()


@contextlib.contextmanager
def telling(made, job):
    """The open model reports to this job as long as it works for it."""
    made.progress = job.say
    try:
        yield
    finally:
        made.progress = lambda text: None


def settings_of(ask):
    """What the page set for a model"""
    given = ask.get('settings') or {}
    try:
        if not isinstance(given, dict):
            raise FormatError('settings: {name: value} expected')
        return port_convert.settings(**given)
    except FormatError as error:
        raise FormatError('%s: %s' % (ask['model'], error)) from None


def message(error):
    return str(error.args[0] if isinstance(error, KeyError) and error.args else error)


GET = {'status': 'status', 'characters': 'characters', 'model': 'model', 'clips': 'clips', 'clip': 'clip', 'texture': 'texture',
       'tables': 'tables', 'table': 'table', 'fighters': 'fighters', 'fighter': 'fighter', 'logs': 'logs', 'log': 'log',
       'cache': 'cache_list', 'ja/bones': 'ja_bones', 'ja/sets': 'ja_sets', 'ja/model': 'ja_model', 'ja/clip': 'ja_clip', 'ja/texture': 'ja_texture',
       'port/models': 'port_models', 'port/problems': 'port_problems', 'port/targets': 'port_targets', 'port/suggest': 'port_suggest', 'port/state': 'port_state', 'port/model': 'port_model',
       'port/clip': 'port_clip', 'port/picture': 'port_picture', 'port/texture': 'port_texture', 'port/look': 'port_look', 'port/original': 'port_original',
       'port/skeletons': 'port_skeletons', 'port/target': 'port_target', 'port/report': 'port_report', 'job': 'job_state'}
POST = {'port/add': 'port_add', 'port/open': 'port_open', 'port/check': 'port_check', 'port/keep': 'port_keep', 'port/export': 'port_export',
        'ja/bones': 'ja_try_bones', 'ja/bones/keep': 'ja_keep_bones', 'export': 'export', 'cancel': 'cancel'}
FREE = ('status', 'cache', 'job', 'cancel', 'port/state', 'port/open', 'port/check', 'port/export', 'export')             # answered while a job works


class Handler(http.server.BaseHTTPRequestHandler):
    protocol_version = 'HTTP/1.1'

    def log_message(self, *_):
        pass

    def _answer(self, code, kind, data):
        self.send_response(code)
        self.send_header('Content-Type', kind)
        self.send_header('Content-Length', str(len(data)))
        self.send_header('Cache-Control', 'no-store')
        self.send_header('X-Content-Type-Options', 'nosniff')
        self.end_headers()
        if self.command != 'HEAD':
            self.wfile.write(data)

    def _allowed(self, query):
        host = (self.headers.get('Host') or '').rsplit(':', 1)[0]
        key = self.headers.get('X-Rots-Key') or query.get('key', '')
        return host in ('127.0.0.1', 'localhost') and secrets.compare_digest(key, self.server.key)

    def _call(self, table, name, ask):
        window = self.server.window
        if name not in table:
            return self._answer(404, 'text/plain', b'unknown')
        try:
            if name in FREE:
                found = getattr(window, table[name])(ask)
            else:
                with window.lock:
                    found = getattr(window, table[name])(ask)
        except (FormatError, KeyError, OSError, ValueError) as error:
            return self._answer(400, 'application/json', json.dumps(dict(error=message(error))).encode())
        except Exception:
            traceback.print_exc()
            return self._answer(500, 'application/json', json.dumps(dict(error=traceback.format_exc(limit=-3))).encode())
        if isinstance(found, tuple):
            return self._answer(200, *found)
        if isinstance(found, bytes):
            return self._answer(200, 'application/octet-stream', found)
        return self._answer(200, 'application/json', json.dumps(found, default=plain).encode())

    def do_GET(self):
        path, _, query = self.path.partition('?')
        query = dict(urllib.parse.parse_qsl(query))
        if path.startswith('/api/'):
            if not self._allowed(query):
                return self._answer(403, 'text/plain', b'the key is wrong')
            return self._call(GET, path[5:], query)
        name = path.lstrip('/') or 'index.html'
        file = os.path.join(WEB, name)
        if not re.fullmatch(r'[a-z_]+\.(html|js|css)', name) or not os.path.isfile(file):
            return self._answer(404, 'text/plain', b'unknown')
        with open(file, 'rb') as handle:
            return self._answer(200, (mimetypes.guess_type(name)[0] or 'text/plain').replace('text/plain', 'text/javascript' if name.endswith('.js')
                                                                                              else 'text/plain') + '; charset=utf-8', handle.read())

    def do_POST(self):
        size = int(self.headers.get('Content-Length') or 0)
        if not self._allowed({}) or not self.path.startswith('/api/') or size > MOST_BODY:
            self.close_connection = True
            return self._answer(403, 'text/plain', b'not allowed')
        try:
            ask = json.loads(self.rfile.read(size) or b'{}')
            if not isinstance(ask, dict):
                raise ValueError
        except ValueError:
            return self._answer(400, 'application/json', b'{"error": "no JSON"}')
        return self._call(POST, self.path[5:], ask)


def plain(value):
    """numpy numbers and lists for JSON"""
    return value.tolist() if hasattr(value, 'tolist') else list(value) if isinstance(value, (set, tuple)) else str(value)


class Server(http.server.ThreadingHTTPServer):
    daemon_threads = True

    def __init__(self, window, number=0, key=None):
        super().__init__(('127.0.0.1', number), Handler)
        self.window, self.key = window, key or secrets.token_urlsafe(18)

    @property
    def address(self):
        return 'http://127.0.0.1:%d/#key=%s' % (self.server_address[1], self.key)


def add(commands):
    sub = commands.add_parser('serve', help='the window of this tool: characters, animations, tables, porting')
    sub.add_argument('game', help='folder of the unpacked disc')
    sub.add_argument('--ja', metavar='BASE', help='folder "base" of Jedi Academy; needed for its versions and for porting')
    sub.add_argument('--add', action='append', default=[], metavar='PATH', help='a further .pk3 or folder whose models can be ported too')
    sub.add_argument('-o', '--output', metavar='DIR', help='folder for results')
    sub.add_argument('--dat', metavar='FILE', help='a rots.dat, to look at the fighters and their moves; "rots.py dat" makes it')
    sub.add_argument('--logs', metavar='DIR', help='folder rots_logs of NicJK, to look at fights that "rots log NAME" wrote')
    sub.add_argument('--port', type=int, default=0, metavar='N', help='otherwise a free one is taken')
    sub.add_argument('--open', action='store_true', help='show the page in the browser')
    sub.add_argument('--until-closed', action='store_true', help='end when standard input is closed, that is with the program that started this one')
    return sub


def run(options, cache=None):
    window = Window(options.game, options.ja, options.output, cache, [os.path.abspath(path) for path in options.add], options.dat, options.logs)
    if window.output:
        window._folder({})
    server = Server(window, options.port)
    print(server.address, flush=True)
    if options.open:
        import webbrowser
        webbrowser.open(server.address)
    if options.until_closed:
        def wait():
            while sys.stdin.buffer.read(1024):
                pass
            server.shutdown()
        threading.Thread(target=wait, daemon=True).start()
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        server.server_close()
        window.close()
    return 0
