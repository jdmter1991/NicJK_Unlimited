"""The window's server: who may ask, what it answers, how jobs run. Needs no game."""
import http.client
import json
import os
import struct
import sys
import tempfile
import threading
import time
import types
import unittest
from unittest import mock

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
from rots_core import scene, serve                                                       # noqa: E402
from rots_core.common import FormatError                                                 # noqa: E402


class FakeGame:
    def __init__(self, folder):
        self.folder, self.read_only, self.problems = folder, [folder, os.path.dirname(folder)], []

    def close(self):
        pass


class FakeWindow(serve.Window):
    def __init__(self, folder):
        self.lock, self.job, self.output, self.ja_folder, self.cache, self.shown = threading.RLock(), None, None, None, None, None
        self.game, self.made = FakeGame(folder), None
        self.stopped_at = None

    def clip(self, ask):
        if ask['name'] == 'fault':
            raise RuntimeError('a fault')
        return b'\1\2\3'

    def texture(self, ask):
        raise FormatError('no texture: ' + ask['path'])

    def export(self, ask):
        def work(job):
            for number in range(200):
                job.say(number)
                if ask.get('fail') and number == 3:
                    raise FormatError('it broke')
                if not ask.get('long') and number == 5:
                    return dict(written=['x'])
                time.sleep(0.01)
        return self.start('test', work)


class ServerTest(unittest.TestCase):
    def setUp(self):
        self.place = tempfile.TemporaryDirectory()
        self.disc = os.path.join(self.place.name, 'game', 'disc')
        os.makedirs(self.disc)
        self.window = FakeWindow(self.disc)
        self.server = serve.Server(self.window, 0, 'secret')
        threading.Thread(target=self.server.serve_forever, daemon=True).start()

    def tearDown(self):
        self.server.shutdown()
        self.server.server_close()
        self.place.cleanup()

    def ask(self, path, key='secret', body=None, host=None, method=None):
        line = http.client.HTTPConnection('127.0.0.1', self.server.server_address[1], timeout=10)
        headers = {'X-Rots-Key': key} if key else {}
        if host:
            headers['Host'] = host
        line.request(method or ('POST' if body is not None else 'GET'), path, None if body is None else body if isinstance(body, bytes) else json.dumps(body), headers)
        reply = line.getresponse()
        data = reply.read()
        line.close()
        return reply.status, data

    def test_only_with_the_key(self):
        self.assertEqual(self.ask('/api/status')[0], 200)
        for more in (dict(key=None), dict(key='other'), dict(host='evil.example'), dict(host='127.0.0.1.evil.example:80')):
            self.assertEqual(self.ask('/api/status', **more)[0], 403, more)
            self.assertEqual(self.ask('/api/export', body={}, **more)[0], 403, more)
        self.assertEqual(self.ask('/api/status?key=secret', key=None)[0], 200)
        self.assertEqual(self.ask('/api/cancel?key=secret', key=None, body={})[0], 403)      # an address alone changes nothing
        self.assertIsNone(self.window.job)

    def test_only_files_of_the_page(self):
        for name in ('/', '/app.js', '/view.js', '/style.css'):
            self.assertEqual(self.ask(name, key=None)[0], 200, name)
        for name in ('/../serve.py', '/..%2fserve.py', '/serve.py', '/web/app.js', '/C:/Windows/win.ini', '/app.js/', '/.html'):
            self.assertEqual(self.ask(name)[0], 404, name)

    def test_answers(self):
        self.assertEqual(self.ask('/api/clip?name=a'), (200, b'\1\2\3'))
        status, data = self.ask('/api/texture?path=b')
        self.assertEqual((status, json.loads(data)), (400, {'error': 'no texture: b'}))
        self.assertEqual(self.ask('/api/nothing')[0], 404)
        self.assertEqual(self.ask('/api/export')[0], 404)                 # changes need POST
        self.assertEqual(self.ask('/api/export', body=b'[1]')[0], 400)
        self.assertEqual(self.ask('/api/export', body=b'x{')[0], 400)
        self.assertEqual(self.ask('/api/clip')[0], 400)                   # without the name

    def _finished(self):
        for _ in range(300):
            job = json.loads(self.ask('/api/job')[1])
            if job['state'] != 'runs':
                return job
            time.sleep(0.02)
        self.fail('the job does not end')

    def test_jobs(self):
        self.assertEqual(json.loads(self.ask('/api/job')[1]), {})
        self.assertEqual(self.ask('/api/export', body={})[0], 200)
        job = self._finished()
        self.assertEqual((job['state'], job['result']), ('done', {'written': ['x']}))
        self.ask('/api/export', body={'fail': True})
        job = self._finished()
        self.assertEqual((job['state'], job['lines'][-1]), ('failed', 'it broke'))
        self.ask('/api/export', body={'long': True})
        self.assertEqual(self.ask('/api/export', body={})[0], 400)        # one at a time
        self.ask('/api/cancel', body={})
        self.assertEqual(self._finished()['state'], 'cancelled')
        self.assertEqual(self.ask('/api/export', body={})[0], 200)

    def test_results_stay_out_of_the_game(self):
        for folder in (self.disc, os.path.join(self.disc, 'a'), os.path.join(self.place.name, 'game', 'a'), 'relative', ''):
            with self.assertRaises(FormatError, msg=folder):
                self.window._folder({'folder': folder})
        self.assertEqual(os.listdir(os.path.dirname(self.disc)), ['disc'])
        wanted = os.path.join(self.place.name, 'results')
        self.assertEqual(self.window._folder({'folder': wanted}), wanted)

    def test_batch_with_settings(self):
        """Each model of a batch gets its own class and settings, and one that fails does not stop the others."""
        asked = []
        self.window._run = lambda job, words: asked.append(words) or int('b' in words)
        self.window.ja_folder, self.window.more = os.path.join(self.place.name, 'ja'), ['X:/mod']
        folder = os.path.join(self.place.name, 'results')
        self.ask('/api/port/export', body={'folder': folder, 'models': [{'model': 'a', 'class': 'Yoda', 'settings': {'size': 1.1, 'fit': {'arms': 0.5}}}, {'model': 'b', 'class': 'Mace'}]})
        self.assertEqual(self._finished()['result'], {'written': ['a'], 'failed': ['b']})
        self.assertEqual([w[4:7] for w in asked], [['a', '--class', 'Yoda'], ['b', '--class', 'Mace']])
        self.assertEqual(asked[0][-6:], ['--add', 'X:/mod', '--fit', 'arms=0.5', '--size', '1.1'])
        self.assertEqual(asked[1][-2:], ['--add', 'X:/mod'])
        status, data = self.ask('/api/port/export', body={'folder': folder, 'models': [{'model': 'a', 'class': 'Yoda'}, {'model': 'b', 'class': 'Mace', 'settings': {'turns': {'rhand': ['abc', 0, 0]}}}]})
        self.assertEqual((status, json.loads(data)['error']), (400, 'b: turn rhand: a number expected, not abc'))
        self.assertEqual(len(asked), 2, 'a wrong number of the second model is said before the first is made')

    def conversions(self):
        """Stands for port.Port. -> what it was asked for"""
        asked = []

        class Made:
            def __init__(self, workshop, files, name, fighter, settings, folders, say):
                asked.append(folders)
                self.source = types.SimpleNamespace(name=name)

            def checks(self):
                pass

            def report(self, package=None, path=None):
                return 'exported to %s' % path
        self.window._workshop, self.window._files, self.window._show = 1, 1, lambda: {}
        patch = mock.patch.object(serve.port, 'Port', Made)
        patch.start()
        self.addCleanup(patch.stop)
        return asked

    def test_conversion_writes_nothing(self):
        """So a half path in the field for the folder does not stop it, and a whole one is not made."""
        asked, folder = self.conversions(), os.path.join(self.place.name, 'later')
        for text, looked in (('results', []), ('', []), (folder, [folder])):
            self.ask('/api/port/open', body={'model': 'a', 'folder': text})
            self.assertEqual((self._finished()['state'], asked.pop()), ('done', looked))
        self.assertFalse(os.path.exists(folder))
        self.assertEqual(self.ask('/api/port/open', body={'model': 'a', 'settings': [1]})[0], 400)

    def test_report_knows_the_export(self):
        self.conversions()
        self.ask('/api/port/open', body={'model': 'a'})
        self._finished()
        self.window.exported = 'package', 'a_rots.pk3'
        self.assertEqual(self.ask('/api/port/report')[1], b'exported to a_rots.pk3')
        self.ask('/api/port/open', body={'model': 'a'})
        self._finished()
        self.assertEqual(self.ask('/api/port/report')[1], b'exported to None', 'the model was converted anew')

    def test_refused_export_makes_no_folder(self):
        self.conversions()
        self.ask('/api/port/open', body={'model': 'a'})
        self._finished()
        self.ask('/api/export', body={'long': True})
        folder = os.path.join(self.place.name, 'later')
        self.assertEqual(self.ask('/api/port/export', body={'folder': folder})[0], 400)
        self.ask('/api/cancel', body={})
        self._finished()
        self.assertFalse(os.path.exists(folder))

    def test_further_folder(self):
        for name in ('ja', 'mod'):
            os.makedirs(os.path.join(self.place.name, name, 'models', 'players'))
        self.window.ja_folder, self.window.more, self.window._files, self.window._source = os.path.join(self.place.name, 'ja'), [], None, None
        self.assertEqual(self.ask('/api/port/add', body={'path': 'mod'})[0], 400)
        self.assertEqual(self.ask('/api/port/add', body={'path': os.path.join(self.place.name, 'nothing')})[0], 400)
        self.assertEqual(self.window.more, [])
        self.window.made = made = object()
        self.assertEqual(self.ask('/api/port/add', body={'path': 'mod'})[0], 400)
        self.assertIs(self.window.made, made)
        self.assertEqual(self.ask('/api/port/add', body={'path': os.path.join(self.place.name, 'mod')})[0], 200)
        self.assertIsNone(self.window.made, 'it reads files that are closed now')
        self.assertEqual(self.window.files.more, self.window.more)
        self.assertEqual(json.loads(self.ask('/api/port/problems')[1]), [])
        with open(os.path.join(self.place.name, 'mod', 'broken.pk3'), 'wb') as out:
            out.write(b'no pack')
        self.assertEqual(self.ask('/api/port/add', body={'path': os.path.join(self.place.name, 'mod')})[0], 200)
        self.assertIn('broken.pk3', self.ask('/api/port/problems')[1].decode())


class BlobTest(unittest.TestCase):
    def test_reads_back(self):
        first, second = np.arange(3, dtype='u2'), np.arange(6, dtype='f4').reshape(2, 3)
        data = scene.blob({'name': 'ä'}, {'first': first, 'second': second})
        size = struct.unpack_from('<I', data)[0]
        header = json.loads(data[4:4 + size])
        self.assertEqual((header['name'], size % 4, header['arrays']['second']['at'] % 4), ('ä', 0, 0))
        back = np.frombuffer(data, 'f4', 6, 4 + size + header['arrays']['second']['at']).reshape(2, 3)
        np.testing.assert_array_equal(back, second)


if __name__ == '__main__':
    unittest.main()
