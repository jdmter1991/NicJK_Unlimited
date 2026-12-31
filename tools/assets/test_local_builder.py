"""Exercise installed-game discovery and packaging without any commercial data."""
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch
from zipfile import ZipFile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'packs'))
import nicjk_packs as builder


class LocalBuilder(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.assets = self.root / 'Assets'
        self.assets.mkdir()
        (self.assets / 'swtor_test.tor').touch()

    def test_detect_install_or_assets(self):
        for folder in (self.root, self.assets):
            self.assertTrue(builder.swtor_there(str(folder)))
        with patch.object(builder, 'swtor_places', return_value=[None, str(self.root)]):
            self.assertEqual(builder.find_swtor(None), str(self.root))

    def test_missing_sources_prompt_independently(self):
        with patch('builtins.input', side_effect=['', 'wrong', f'"{self.assets}"']) as ask:
            self.assertIsNone(builder.choose('ROTS', None, None, builder.rots_there, lambda _: None, '', True))
            self.assertEqual(builder.choose('SWTOR', None, None, builder.swtor_there, lambda _: None, '', True), str(self.assets))
            self.assertIn('ISO', ask.call_args_list[0].args[0])
            self.assertIn('Assets', ask.call_args_list[1].args[0])

    def test_auto_and_explicit_skip_never_prompt(self):
        with patch('builtins.input', side_effect=AssertionError):
            for arg, expected in [('no', None), (None, str(self.root))]:
                self.assertEqual(builder.choose('SWTOR', arg, None, builder.swtor_there, lambda _: str(self.root), '', True), expected)

    def test_effects_command_excludes_casts(self):
        def fake_run(args, *other, **kwargs):
            self.assertNotIn('--ja', args)
            self.assertNotIn('--nicjk', args)
            with ZipFile(args[-1], 'w') as z:
                z.writestr('ext_data/swtorfx.cfg', b'ok')
        with patch.object(builder, 'run', fake_run):
            made = builder.build_swtor(str(self.root), str(self.root), str(self.root))
            self.assertEqual(list(made), ['swtorefx.pk3'])
            builder.put(made, str(self.root), str(self.assets))

    def test_optional_content_cannot_override_rigs(self):
        for pack, marker in [('swtorefx.pk3', 'ext_data/swtorfx.cfg'), ('rots-assets.pk3', 'ext_data/rots/rots.dat')]:
            path = self.root / (pack + '.part')
            with ZipFile(path, 'w') as z:
                z.writestr(marker, b'ok')
                z.writestr('models/players/rots_humanoid_test/_humanoid.gla', b'bad')
            with self.assertRaises(builder.Stop):
                builder.put({pack: path}, str(self.root), str(self.assets))

