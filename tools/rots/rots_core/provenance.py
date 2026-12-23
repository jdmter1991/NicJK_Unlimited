"""Where the files of an export come from: rots_source.json beside them.

  tool      name and version of this tool          made       the command and its options
  program   SHA-256 of the disc's default.xbe      sources    {resource of the game or file of Jedi Academy: [SHA-256, archive]}
  files     what was written with it

The record names things of the user's own copies; it holds nothing out of them. Ported models have port.json instead."""
import contextlib
import hashlib
import json

from . import VERSION

RECORD = 'rots_source.json'
RECORD_VERSION = 1
_programs = {}


def digest(data):
    return hashlib.sha256(data).hexdigest()


class Trail:
    """Everything that was read while it was followed: {name: (SHA-256, archive)}"""

    def __init__(self):
        self.sources = {}

    def note(self, name, data, archive):
        if name not in self.sources:
            self.sources[name] = digest(data), archive

    def record(self, game, command, options, files, **more):
        return dict({'version': RECORD_VERSION, 'tool': 'rots ' + VERSION, 'made': dict(command=command, **{k: v for k, v in options.items() if v not in (None, False, [])}),
                     'program': program(game), 'sources': {name: list(found) for name, found in sorted(self.sources.items())}, 'files': sorted(files)}, **more)


def program(game):
    path = getattr(game, 'program', None)
    if path and path not in _programs:
        with open(path, 'rb') as file:
            _programs[path] = digest(file.read())
    return _programs.get(path)


def text(record):
    return (json.dumps(record, indent=1, ensure_ascii=False) + '\n').encode('utf-8')


@contextlib.contextmanager
def follow(game, *others):
    """Notes what is read from the game and from others: (object with read(name) and where(name) -> archive)"""
    trail, before = Trail(), []

    def watch(source, archive_of):
        read = source.read

        def noted(name):
            data = read(name)
            trail.note(name.replace('/', '\\').lower() if source is game else name.lower(), data, archive_of(name))
            return data
        before.append((source, source.__dict__.get('read')))
        source.read = noted
    watch(game, lambda name: game.info(name)[2])
    for other in others:
        watch(other, other.archive_of)
    try:
        yield trail
    finally:
        for source, old in before:
            if old is None:
                del source.read
            else:
                source.read = old


def noted(write):
    """write() that also remembers the names -> (write, list)"""
    names = []

    def writing(path, data):
        names.append(path)
        write(path, data)
    return writing, names


class Recorder:
    """Writes a record for every part of an export:

      with recorder('models/players/rots_yoda/') as write: ...

    common: what was read for all parts together; others: see follow()"""

    def __init__(self, game, write, command, options, *others):
        self.game, self.write, self.command, self.options, self.others, self.shared = game, write, command, options, others, {}

    @contextlib.contextmanager
    def common(self):
        with follow(self.game, *self.others) as trail:
            yield
        self.shared.update(trail.sources)

    @contextlib.contextmanager
    def __call__(self, folder, **more):
        writing, names = noted(self.write)
        with follow(self.game, *self.others) as trail:
            yield writing
        for source in self.others:
            trail.sources.update(getattr(source, 'more_sources', {}))
        trail.sources.update(self.shared)
        self.write(folder + RECORD, text(trail.record(self.game, self.command, self.options, names + [folder + RECORD], **more)))
