import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
import drivables_author as author
from author_kit import features, schema


class FeatureTests(unittest.TestCase):
    def test_feature_schema_tracks_native_parser(self):
        if not schema.FEATURE_SOURCE.is_file():
            self.skipTest("source parity requires a repository checkout")
        self.assertEqual(json.loads(schema.FEATURE_SNAPSHOT.read_text()), schema.extract_features(schema.FEATURE_SOURCE))
        rules = schema.load_features()['sections']
        self.assertTrue(rules['Door']['sProp']['required'])
        self.assertEqual(rules['Bumper']['mLooseRotation']['count'], 9)
        self.assertFalse(rules['Bonnet']['iLatchGraceMs']['required'])
        self.assertTrue(rules['SteeringWheel']['fLockDegrees']['required'])
        self.assertFalse(rules['Gauge']['fStart']['required'])
        self.assertTrue(rules['Gauge']['sReading']['required'])

    def parse(self, content):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / 'parts.ini'
            path.write_text(content)
            report = author.Report()
            result = features.validate_features([('sParts', author.Ini(path))], 'example.cars', report, lambda name: Path(name), author.qualified, author.FORM, {'example.esp'}, [])
            return report, result

    def test_glass_limits_and_duplicate_shapes(self):
        text = '[Glass left]\nsParts=example.cars:body\nsShape=LeftWindow\nsGroup=primary\nbMeshPicking=1\n'
        report, (registry, groups) = self.parse(text)
        self.assertTrue(report.ok, report.errors)
        self.assertIn('example.cars:body', groups)
        report, _ = self.parse(text + text.replace('Glass left', 'Glass right').replace('bMeshPicking=1', 'bMeshPicking=0'))
        self.assertTrue(any('duplicate slot/shape' in e for e in report.errors))
        self.assertTrue(any('must match' in e for e in report.errors))

    def test_steering_wheel_and_gauge_rules(self):
        wheel = '[SteeringWheel wheel]\nsParts=example.cars:body\nsNode=Wheel\nfLockDegrees=450\n'
        speed = '[Gauge speed]\nsParts=example.cars:body\nsNode=NeedleSpeed\nsReading=speed\nfMaximum=160\nsUnits=kmh\n'
        fuel = '[Gauge fuel]\nsParts=example.cars:body\nsNode=FuelBar\nsReading=fuel\nfMaximum=1\nsMotion=slide\nfStart=0\nfSweep=2\n'
        report, (registry, groups) = self.parse(wheel + speed + fuel)
        self.assertTrue(report.ok, report.errors)
        self.assertIn(('Gauge', 'example.cars:fuel'), registry)
        cases = [
            (wheel.replace('sNode=Wheel\n', ''), 'missing required field sNode'),
            (wheel.replace('450', '1081'), 'must not exceed 1080'),
            (wheel + wheel.replace('wheel]', 'spare]'), 'only one steering wheel'),
            (speed.replace('sReading=speed', 'sReading=oil'), 'gauge reading'),
            (fuel.replace('fSweep=2\n', ''), 'require fStart and fSweep'),
            (fuel + 'sUnits=mph\n', 'speed gauges only'),
            (speed.replace('sUnits=kmh', 'sMotion=spin'), 'turn or slide'),
            (speed + speed.replace('speed]', 'again]'), 'duplicate slot/shape'),
            (''.join(speed.replace('speed]', f'g{i}]').replace('NeedleSpeed', f'N{i}') for i in range(8)), 'gauge capacity is 7'),
        ]
        for text, message in cases:
            report, _ = self.parse(text)
            self.assertTrue(any(message in e for e in report.errors), (message, report.errors))

    def test_part_rejects_malformed_rotations_and_unknown_keys(self):
        text = '''[Bumper front]
sParts=example.cars:body
iSlot=0
sProp=Example.esp|001234
sNode=FrontBumper
sMarker=BumperPivot
vPivot=0,0,0
vCenterOffset=0,0,0
vMinimum=-10,-10,-10
vMaximum=10,10,10
mLooseRotation=-1,0,0,0,1,0,0,0,1
fHealth=80
sWrong=oops
'''
        report, _ = self.parse(text)
        self.assertTrue(any('positive determinant' in e for e in report.errors))
        self.assertTrue(any('unknown feature field' in e for e in report.errors))

    @patch.object(features, 'inspect_nif')
    def test_driver_requires_paired_clip_duration(self, inspect):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / 'animations.ini'
            path.write_text('[DriverPack coupe]\nsFolder=example/driver\nsIdlePath=idle.kf\nfIdleSeconds=2\nsBrakePath=brake.kf\n')
            report = author.Report()
            features.validate_features([('sAnimations', author.Ini(path))], 'example.cars', report, lambda name: Path(name), author.qualified, author.FORM, set(), [])
            self.assertTrue(any('supplied together' in e for e in report.errors))
            self.assertEqual(inspect.call_count, 2)


if __name__ == '__main__':
    unittest.main()
