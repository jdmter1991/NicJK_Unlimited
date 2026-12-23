"""The game folder: every resource of all archives under its own name.

The same name holds the same bytes in every archive (checked over the whole disc: animations differ only in unused
pointers, one camera file has three versions), so one copy of each is enough and the first one is used.
"""
import fnmatch
import json
import os
import tempfile

from . import pak
from .common import FormatError

INDEX_VERSION = 1


class Game:
    """game = Game(folder); game.read('animation\\\\anakin\\\\anakin_atk_fo.bnm')

    folder is the unpacked disc, the folder with default.xbe and pak. Names are compared without case and with either
    slash. cache is a folder for the index of the archives (it makes the second start fast); None = no cache."""

    def __init__(self, folder, cache=None):
        self.folder = find_folder(folder)
        self.read_only = [self.folder, os.path.abspath(folder)]        # what the user named may lie above it and hold more
        self.pak_folder = _child(self.folder, 'pak')
        self.program = _child(self.folder, 'default.xbe')
        self.problems = []
        self._open = {}
        self._index = self._load_index(cache)

    # ------------------------------------------------------------------------------------------------------- index
    def _load_index(self, cache):
        files = sorted(f for f in os.listdir(self.pak_folder) if f.lower().endswith('.pak'))
        if not files:
            raise FormatError(self.pak_folder + ': no .pak files')
        stamp = []
        for name in files:
            info = os.stat(os.path.join(self.pak_folder, name))
            stamp.append([name, info.st_size, int(info.st_mtime)])
        path = os.path.join(cache, 'rots_index.json') if cache else None
        if path and os.path.isfile(path):
            try:
                with open(path, encoding='utf8') as handle:
                    stored = json.load(handle)
                if stored.get('version') == INDEX_VERSION and stored.get('stamp') == stamp:
                    self.problems = stored['problems']
                    return {k: tuple(v) for k, v in stored['index'].items()}
            except (ValueError, KeyError, OSError):
                pass                                   # a damaged index is simply built again
        index = self._build_index(files)
        if path:
            os.makedirs(cache, exist_ok=True)
            handle, temporary = tempfile.mkstemp(dir=cache, suffix='.tmp')
            with os.fdopen(handle, 'w', encoding='utf8') as out:
                json.dump({'version': INDEX_VERSION, 'stamp': stamp, 'problems': self.problems, 'index': index}, out,
                          separators=(',', ':'))
            try:
                os.replace(temporary, path)
            except OSError:                            # another process reads or writes it: the next run stores it
                os.remove(temporary)
        return index

    def _build_index(self, files):
        """name -> (stored name, type, file, where, offset, size, number of copies)"""
        index, copies, segments = {}, {}, {}
        for name in files:
            if '_seg' in name.lower():
                continue
            try:
                with pak.LevelPak(os.path.join(self.pak_folder, name)) as level:
                    waiting = {}
                    for entry in level.entries():
                        key = entry.name.lower()
                        copies[key] = copies.get(key, 0) + 1
                        if entry.where != pak.SEGMENT:
                            index.setdefault(key, (entry.name, entry.type, name, entry.where, entry.offset, entry.size))
                        elif key not in segments:
                            waiting.setdefault(entry.segment, {})[key] = entry
                    self._index_segments(level, name, waiting, segments)
            except FormatError as error:
                self.problems.append(str(error))
        for key, value in segments.items():
            index.setdefault(key, value)
        return {k: v + (copies[k],) for k, v in sorted(index.items())}

    def _index_segments(self, level, name, waiting, segments):
        for number, entries in waiting.items():
            file = '%s_seg%02d.pak' % (name[:-4], number)
            path = os.path.join(self.pak_folder, file)
            if not os.path.isfile(path):
                self.problems.append('%s: segment archive missing' % file)
                continue
            by_stem = {(k.rsplit('.', 1)[0], e.type): k for k, e in entries.items()}
            with pak.SegmentPak(path) as segment:
                for pos, size, type_id, _, folder, text in segment.records:
                    key = by_stem.get(((level.folders[folder] + '\\' + level.string(text)).lower(), type_id))
                    if key:
                        segments[key] = (entries[key].name, type_id, file, pak.SEGMENT, pos, size)

    # ------------------------------------------------------------------------------------------------------ access
    @staticmethod
    def key(name):
        return name.replace('/', '\\').lower()

    def has(self, name):
        return self.key(name) in self._index

    def info(self, name):
        """(stored name, type, archive, where, offset, size, copies)"""
        try:
            return self._index[self.key(name)]
        except KeyError:
            raise KeyError('no such resource: ' + name) from None

    def names(self, pattern='*', type_id=None):
        """Stored names that fit a pattern such as 'animation\\\\anakin\\\\*.bnm'."""
        pattern = self.key(pattern).replace('[', '[[]')
        return [v[0] for k, v in self._index.items()
                if (type_id is None or v[1] == type_id) and fnmatch.fnmatchcase(k, pattern)]

    def read(self, name):
        _, type_id, file, where, offset, size, _ = self.info(name)
        archive = self._open.get(file)
        if archive is None:
            archive = self._open[file] = (pak.SegmentPak if where == pak.SEGMENT else pak.LevelPak)(
                os.path.join(self.pak_folder, file))
        if where == pak.SEGMENT:
            if type_id != pak.TYPE_TEXTURE:
                raise FormatError(name + ': meshes in segment archives (level scenery) are not supported')
            return archive.texture(offset)
        return bytes(archive.data[offset:offset + size])

    def text(self, name):
        return self.read(name).decode('latin1').replace('\r', '')

    def close(self):
        for archive in self._open.values():
            archive.close()
        self._open = {}

    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.close()


def _child(folder, name):
    """The entry of a folder, whatever its case."""
    try:
        for entry in os.listdir(folder):
            if entry.lower() == name:
                return os.path.join(folder, entry)
    except OSError:
        pass
    return None


def find_folder(folder):
    """The folder with default.xbe and pak: the given one or one below it."""
    folder = os.path.abspath(folder)
    candidates = [folder]
    if os.path.isdir(folder):
        candidates += [os.path.join(folder, d) for d in sorted(os.listdir(folder)) if os.path.isdir(os.path.join(folder, d))]
    for candidate in candidates:
        if _child(candidate, 'pak') and _child(candidate, 'default.xbe'):
            return candidate
    raise FormatError('%s: no unpacked disc here (a folder "pak" next to "default.xbe" is needed)' % folder)
