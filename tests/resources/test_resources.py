"""Resource staging regression checks; no Qt compilation or application launch."""
import configparser
import importlib.util
import json
from pathlib import Path
import shutil
import tempfile
import unittest
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location('stage', ROOT / 'scripts/stage-resources.py')
stage = importlib.util.module_from_spec(spec)
spec.loader.exec_module(stage)


class ResourceTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.source = Path(self.temp.name) / 'source'
        self.build = Path(self.temp.name) / 'build'
        self.source.mkdir()
        shutil.copy(ROOT / 'project.json', self.source)
        shutil.copytree(ROOT / 'resources', self.source / 'resources')
        # Each test owns its catalogs; adding real translations must not change
        # these isolated staging fixtures or require a prior application build.
        translations = self.source / 'resources/external/translations'
        for pattern in ('*.ts', '*.qm'):
            for catalog in translations.glob(pattern):
                catalog.unlink()

    def test_external_resources_and_deployment(self):
        root = self.source / 'resources/external'
        (root / 'themes/extra').mkdir()
        (root / 'themes/extra/decoration.png').write_bytes(b'extra image')
        (root / 'themes/added.qss').write_text('QWidget {color: red;}')
        # An incremental build may still contain the old, overly broad stage.
        # Remove the entire source-icon copy, including helpers and native icons.
        shutil.copytree(root / 'icons', self.build / 'resources/icons')
        output = stage.stage(self.source, self.build)
        self.assertTrue((output / 'sounds/notification.wav').is_file())
        self.assertEqual((output / 'overrides.ini.sample').read_bytes(),
                         (root / 'overrides.ini.sample').read_bytes())
        self.assertFalse((output / 'overrides.ini').exists())
        sharing = output / 'social-networks'
        config = configparser.ConfigParser(interpolation=None)
        config.read(sharing / 'configuration.ini', encoding='utf-8')
        ids = [key.strip() for key in config['services']['order'].split(',')]
        self.assertEqual(len(ids), len({key.lower() for key in ids}))
        self.assertEqual(set(config.sections()), {'services', *ids})
        for key in ids:
            self.assertRegex(key, r'^[A-Za-z0-9_-]+$')
            self.assertNotIn('icon', config[key])
            self.assertNotIn('action', config[key])
            # Ship both styles even though custom services can omit either.
            self.assertTrue((sharing / (key + '.png')).is_file(), key)
            svg = ET.parse(sharing / (key + '.svg'))
            self.assertEqual(svg.getroot().tag, '{http://www.w3.org/2000/svg}svg')
        self.assertTrue((output / 'styles/extra/decoration.png').is_file())
        self.assertFalse((output / 'images').exists())
        self.assertFalse((output / 'html').exists())
        self.assertFalse((output / 'embedded').exists())
        self.assertFalse((output / 'external').exists())
        self.assertFalse((output / 'styles/system.qss').exists())
        self.assertFalse((output / 'styles/news.css').exists())
        self.assertFalse((output / 'styles/fixed-indicators.css').exists())
        self.assertTrue((output / 'styles/light.qss').is_file())
        self.assertIn('Name[ru]=Глубокая чёрная (OLED)',
                      (output / 'styles/oled.qss').read_text(encoding='utf-8'))
        self.assertIn('Name[zh_CN]=深色',
                      (output / 'styles/dark.qss').read_text(encoding='utf-8'))
        self.assertFalse((output / 'icons').exists())
        self.assertTrue((root / 'icons/application.ico').is_file())
        self.assertEqual([p.relative_to(output) for p in output.rglob('*.md')],
                         [Path('styles/README.md')])
        self.assertEqual((output / 'styles/README.md').read_bytes(),
                         (root / 'themes/README.md').read_bytes())
        installed = Path(self.temp.name) / 'installed'
        shutil.copytree(output, installed / 'resources')
        stage.verify(self.source, self.build, installed)
        (installed / 'resources/styles/added.qss').unlink()
        with self.assertRaises(ValueError):
            stage.verify(self.source, self.build, installed)
        (root / 'themes/added.qss').unlink()
        stage.stage(self.source, self.build)
        self.assertFalse((output / 'styles/added.qss').exists())

    def test_configured_theme_root(self):
        project = self.source / 'project.json'
        metadata = json.loads(project.read_text(encoding='utf-8'))
        metadata['resources']['root'] = 'assets'
        project.write_text(json.dumps(metadata), encoding='utf-8')
        assets = self.source / 'assets'
        (self.source / 'resources').rename(assets)
        output = stage.stage(self.source, self.build)
        self.assertEqual(output, self.build / 'assets')
        self.assertTrue((output / 'styles/dark.qss').is_file())
        with self.assertRaises(ValueError):
            stage.load_theme_generator().generate_all(assets, assets / 'themes')

    def test_translation_compilation_contract(self):
        translations = self.source / 'resources/external/translations'
        (translations / 'NotQuiteRSS_xx.qm').write_bytes(b'prebuilt')
        (translations / 'NotQuiteRSS_yy.qm').write_bytes(b'old prebuilt')
        (translations / 'NotQuiteRSS_yy.ts').write_text('<TS/>')
        output = stage.stage(self.source, self.build, allow_missing=True)
        self.assertEqual((output / 'translations/NotQuiteRSS_xx.qm').read_bytes(), b'prebuilt')
        self.assertFalse((output / 'translations/NotQuiteRSS_yy.qm').exists())
        with self.assertRaises(ValueError):
            stage.stage(self.source, self.build)
        (self.build / 'qm').mkdir()
        (self.build / 'qm/NotQuiteRSS_yy.qm').write_bytes(b'compiled fixture, not a real QM')
        stage.stage(self.source, self.build)
        self.assertEqual((output / 'translations/NotQuiteRSS_yy.qm').read_bytes(), b'compiled fixture, not a real QM')
        self.assertFalse(list(output.rglob('*.ts')))

    def test_source_guard(self):
        before = (self.source / 'resources/external/icons/256x256/notquiterss.png').read_bytes()
        with self.assertRaises(ValueError):
            stage.stage(self.source, self.source)
        self.assertEqual((self.source / 'resources/external/icons/256x256/notquiterss.png').read_bytes(), before)

    def test_classic_icon_coverage(self):
        resources = ET.parse(ROOT / 'app.qrc')
        modern = resources.find("qresource[@prefix='/icons']")
        classic = resources.find("qresource[@prefix='/classic/icons']")
        expected = {}
        for entry in modern:
            if entry.text.endswith('.svg'):
                png = Path(entry.text).with_suffix('.png')
                if (ROOT / png).is_file():
                    expected[entry.get('alias')] = png.as_posix()
        self.assertEqual(expected, {entry.get('alias'): entry.text for entry in classic})

    def test_qrc_paths_and_aliases(self):
        seen = set()
        for section in ET.parse(ROOT / 'app.qrc').getroot():
            for file in section:
                self.assertTrue((ROOT / file.text).is_file(), file.text)
                alias = section.get('prefix') + '/' + file.get('alias', file.text)
                self.assertNotIn(alias, seen)
                seen.add(alias)
                if file.text.startswith('resources/'):
                    self.assertIsNotNone(file.get('alias'))
        self.assertIn('/icons/application-256', seen)
        self.assertIn('/html/description', seen)
        self.assertIn('/style/system', seen)


if __name__ == '__main__':
    unittest.main()
