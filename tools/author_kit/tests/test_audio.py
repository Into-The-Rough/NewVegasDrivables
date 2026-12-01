import json
from pathlib import Path
import sys
import tempfile
import unittest
import wave

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
import drivables_author as author
from author_kit import audio, schema
from author_kit.assets import find_file


class AudioTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.root = Path(self.temp.name)
        (self.root / 'Sound/fx/test').mkdir(parents=True)
        with wave.open(str(self.root / 'Sound/fx/test/loop.wav'), 'wb') as stream:
            stream.setparams((1, 2, 22050, 1, 'NONE', 'not compressed'))
            stream.writeframes(b'\0\0')

    def tearDown(self):
        self.temp.cleanup()

    def parse(self, text):
        path = self.root / 'audio.ini'
        path.write_text(text)
        report = author.Report()
        ids = audio.validate_audio([author.Ini(path)], 'example.cars', author.qualified, lambda name: find_file(self.root, name), report)
        return report, ids

    def test_schema_matches_production(self):
        if not schema.AUDIO_SOURCE.is_file():
            self.skipTest("source parity requires a repository checkout")
        self.assertEqual(json.loads(schema.AUDIO_SNAPSHOT.read_text()), schema.extract_audio())

    def test_namespaced_engine_and_impact_audio(self):
        report, (engines, impacts) = self.parse('[AudioProfile engine]\nengine.on.count=1\nengine.on.0=900|Data\\Sound\\fx\\test\\loop.wav|1\n[ImpactBank body.generic_rigid]\nsHitFolder=Data\\Sound\\fx\\test\\\nfGainDb=-3\n')
        self.assertTrue(report.ok, report.errors + report.incomplete)
        self.assertEqual(engines, {'example.cars:engine'})
        self.assertEqual(impacts, {'example.cars:body'})

    def test_rejects_bad_rpm_order_and_extra_nodes(self):
        text = '[AudioProfile engine]\nengine.on.count=2\nengine.on.0=900|Data\\Sound\\fx\\test\\loop.wav\nengine.on.1=800|Data\\Sound\\fx\\test\\loop.wav\n'
        report, _ = self.parse(text)
        self.assertTrue(any('strictly increasing' in e for e in report.errors))
        report, _ = self.parse(text.replace('count=2', 'count=1'))
        self.assertTrue(any('extra node' in e for e in report.errors))

    def test_rejects_global_impact_policy_and_unknown_class(self):
        report, _ = self.parse('[ImpactBank body.generic_rigid]\nfSameTargetCooldown=.1\n')
        self.assertTrue(any('unknown impact-bank key' in e for e in report.errors))
        report, _ = self.parse('[ImpactBank body.unknown]\nfGainDb=0\n')
        self.assertFalse(report.ok)

    def test_path_and_wave_contract(self):
        text = '[AudioProfile engine]\nengine.on.count=1\nengine.on.0=900|Data\\Sound\\..\\private.wav\n'
        report, _ = self.parse(text)
        self.assertFalse(report.ok)
        (self.root / 'Sound/fx/test/loop.wav').write_bytes(b'not a wave file')
        report, _ = self.parse(text.replace('..\\private.wav', 'fx\\test\\loop.wav'))
        self.assertTrue(any('RIFF WAV' in e for e in report.errors))


if __name__ == '__main__':
    unittest.main()
