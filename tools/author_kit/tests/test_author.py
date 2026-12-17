import importlib.util
import json
from pathlib import Path
import struct
import sys
import tempfile
import unittest
from unittest.mock import patch
import zipfile
import zlib

TOOLS = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(TOOLS))
import drivables_author as author
from author_kit import assets, schema


def field(kind, value):
    return kind.encode() + struct.pack('<H', len(value)) + value


def record(kind, form, body, flags=0):
    return struct.pack('<4sIIIIHH', kind.encode(), len(body), flags, form, 0, 15, 0) + body


def plugin(kind='CONT', compressed=False, master=False):
    header = record('TES4', 0, field('MAST', b'FalloutNV.esm\0') if master else b'')
    body = field('MODL', b'example/coupe.nif\0')
    flags = 0
    if compressed:
        body = struct.pack('<I', len(body)) + zlib.compress(body)
        flags = 0x00040000
    idle = record('IDLE', 0x01001235 if master else 0x00001235, b'')
    item = record(kind, 0x01001234 if master else 0x00001234, body, flags)
    item += idle
    group = b'GRUP' + struct.pack('<I', 24 + len(item)) + kind.encode() + bytes(12) + item
    return header + group


class AuthorTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.root = Path(self.temp.name)
        self.project = self.root / 'example'
        author.create('road-car-v1', 'example.cars', self.project)
        self.data, self.folder = author.locate(self.project)
        self.vehicle = self.folder / 'vehicles/coupe.ini'

    def tearDown(self):
        self.temp.cleanup()

    def finish_config(self):
        text = self.vehicle.read_text().replace('TODO.esp', 'Example.esp')
        text = text.replace('=TODO', '=10').replace('iGears=10', 'iGears=1')
        text = text.replace('fEngineRedlineRPM=10', 'fEngineRedlineRPM=1000')
        self.vehicle.write_text(text)
        manifest = self.folder / 'pack.ini'
        manifest.write_text(manifest.read_text().replace('TODO.esp', 'Example.esp'))
        (self.data / 'Example.esp').write_bytes(plugin())
        model = self.data / 'meshes/example/coupe.nif'
        model.parent.mkdir(parents=True)
        model.write_bytes(b'fixture inspected by mock, not a runnable NIF')
        (self.project / 'authoring.json').write_text(json.dumps({'format': 1, 'installFiles': ['Example.esp', 'meshes/example/coupe.nif']}))

    def test_starter_fails_and_package_does_not_write(self):
        report = author.validate(self.project)
        self.assertFalse(report.ok)
        self.assertTrue(any('unfinished' in e for e in report.errors))
        target = self.root / 'unfinished.zip'
        self.assertFalse(author.package(self.project, target).ok)
        self.assertFalse(target.exists())

    def test_pack_path_resolves_to_same_data(self):
        self.assertEqual(author.locate(self.folder), (self.data, self.folder))

    def test_generator_refuses_overwrite_and_long_combined_id(self):
        with self.assertRaises(ValueError):
            author.create('road-car-v1', 'example.cars', self.project)
        with self.assertRaises(ValueError):
            author.create('road-car-v1', 'a' * 95, self.root / 'long')

    def test_parser_schema_tracks_production(self):
        if not schema.SOURCE.is_file():
            self.skipTest("source parity requires a repository checkout")
        extracted = schema.extract(schema.SOURCE)
        snapshot = json.loads(schema.SNAPSHOT.read_text())
        self.assertEqual(snapshot, extracted, 'regenerate with python tools/author_kit/schema.py')
        self.assertIn('wheelRadiusUnitF', extracted['keys'])
        self.assertIn('fPassenger3CreatureFwdOffset', extracted['keys'])
        self.assertNotIn('bWorldPlacements', extracted['keys'])
        self.assertNotIn('iSpeedUnits', extracted['keys'])
        transition = schema.extract_features(schema.FEATURE_SOURCE)['sections']['Transition']
        self.assertEqual({'sMountPath', 'sDismountPath'}, {key for key in transition if key.endswith('Path')})
        self.assertEqual(json.loads(schema.FEATURE_SNAPSHOT.read_text()), schema.extract_features(schema.FEATURE_SOURCE))

    def test_reserved_namespaces(self):
        for namespace in ('drivables', 'legacy.example'):
            with self.assertRaises(ValueError):
                author.create('road-car-v1', namespace, self.root / namespace)
            manifest = self.folder / 'pack.ini'
            manifest.write_text(manifest.read_text().replace('sID=example.cars', 'sID=' + namespace))
            original = self.folder
            self.folder = original.with_name(namespace)
            original.rename(self.folder)
            self.assertTrue(any('pack ID' in error for error in author.validate(self.project).errors))
            manifest = self.folder / 'pack.ini'
            manifest.write_text(manifest.read_text().replace('sID=' + namespace, 'sID=example.cars'))
            self.folder.rename(original)
            self.folder = original

    def test_numeric_types(self):
        for key, value in [('fMass', 'nan'), ('fMass', '1e40'), ('fMass', '-5'), ('bOneBody', '2'), ('bOneBody', 'true'), ('iGears', '7'), ('iNumCompanions', '4')]:
            self.assertIsNotNone(author.scalar_error(key, value), (key, value))
        self.assertIsNone(author.scalar_error('fDriverSeatSide', '-5'))
        self.assertIsNone(author.scalar_error('bOneBody', '1'))

    def test_qualified_record_is_owned_not_master_override(self):
        path = self.root / 'Example.esp'
        path.write_bytes(plugin(master=True, compressed=True))
        masters, records = assets.read_plugin(path)
        self.assertEqual(masters, ['FalloutNV.esm'])
        self.assertEqual(records[0x1234][0], 'CONT')
        path.write_bytes(plugin(master=True).replace(struct.pack('<I', 0x01001234), struct.pack('<I', 0x00001234)))
        self.assertNotIn(0x1234, assets.read_plugin(path)[1])

    def test_parser_rejects_truncated_groups(self):
        path = self.root / 'bad.esp'
        path.write_bytes(plugin()[:-1])
        with self.assertRaisesRegex(ValueError, 'exceeds'):
            assets.read_plugin(path)

    def test_path_escape_and_case_collision(self):
        for name in ('../pack.ini', 'a/../../x', 'C:\\x', '/tmp/x', 'a//b', 'a/./b', 'a./b'):
            with self.assertRaises(ValueError, msg=name):
                assets.relative_path(name)
        (self.root / 'collision').mkdir()
        (self.root / 'collision/Name.esp').touch()
        (self.root / 'collision/name.esp').touch()
        if len(list((self.root / 'collision').iterdir())) != 2:
            self.skipTest('filesystem cannot create case-colliding names')
        with self.assertRaisesRegex(ValueError, 'case-colliding'):
            assets.find_file(self.root, 'collision/NAME.esp')

    def test_symlinks_are_not_exported(self):
        outside = self.root / 'private.nif'
        outside.write_bytes(b'private')
        try:
            (self.data / 'linked.nif').symlink_to(outside)
        except OSError as exc:
            if getattr(exc, 'winerror', None) == 1314:
                self.skipTest('Windows user lacks symlink privilege')
            raise
        with self.assertRaisesRegex(ValueError, 'symlink'):
            assets.find_file(self.data, 'linked.nif')

    @patch.object(author, 'inspect_nif')
    def test_minimal_pack_and_zip_allowlist(self, inspect):
        self.finish_config()
        (self.data / 'private.blend').write_bytes(b'private source')
        report = author.validate(self.project)
        self.assertTrue(report.ok, report.errors + report.incomplete)
        inspect.assert_called_once()
        output = self.root / 'example.zip'
        self.assertTrue(author.package(self.project, output).ok)
        with zipfile.ZipFile(output) as archive:
            self.assertEqual(set(archive.namelist()), {'Example.esp', 'meshes/example/coupe.nif', 'config/NewVegasDrivables/addons/example.cars/pack.ini', 'config/NewVegasDrivables/addons/example.cars/vehicles/coupe.ini'})
        self.assertFalse(author.package(self.project, output).ok)

    @patch.object(author, 'inspect_nif', side_effect=assets.Incomplete('NIF reader missing'))
    def test_missing_nif_reader_blocks_package(self, inspect):
        self.finish_config()
        output = self.root / 'incomplete.zip'
        report = author.package(self.project, output)
        self.assertFalse(report.ok)
        self.assertIn('NIF reader missing', report.incomplete)
        self.assertFalse(output.exists())

    @patch.object(author, 'inspect_nif')
    def test_record_type_and_duplicate_identity_errors(self, inspect):
        self.finish_config()
        (self.data / 'Example.esp').write_bytes(plugin(kind='CREA'))
        self.vehicle.write_text(self.vehicle.read_text() + '\nsLiveryIDs=example.ESP|001234\n')
        report = author.validate(self.project)
        self.assertTrue(any('duplicate base/livery' in e for e in report.errors))
        self.assertTrue(any("expected ['CONT'], found CREA" in e for e in report.errors))

    @patch.object(author, 'inspect_nif')
    def test_unknown_global_keys_and_missing_measurements(self, inspect):
        self.finish_config()
        self.vehicle.write_text(self.vehicle.read_text().replace('fMass=10\n', '') + '\nbWorldPlacements=1\nfFake=20\n')
        errors = author.validate(self.project).errors
        self.assertTrue(any('fMass' in e for e in errors))
        self.assertEqual(sum('unknown or global-only' in e for e in errors), 2)

    @patch.object(author, 'inspect_nif')
    def test_dependency_cycle_and_missing_pack(self, inspect):
        self.finish_config()
        manifest = self.folder / 'pack.ini'
        manifest.write_text(manifest.read_text().replace('[Files]', 'sDependencies=other.pack\n\n[Files]'))
        external = self.root / 'resolved'
        other = external / author.ADDONS / 'other.pack'
        other.mkdir(parents=True)
        (other / 'pack.ini').write_text('[Pack]\nsID=other.pack\nsDependencies=example.cars\n[Files]\nsVehicles=\n')
        report = author.validate(self.project, external)
        self.assertTrue(any('cycle' in e for e in report.errors))
        (other / 'pack.ini').unlink()
        self.assertTrue(any('missing pack' in e for e in author.validate(self.project, external).errors))

    @patch.object(author, 'inspect_nif')
    def test_asset_list_cannot_sneak_source_into_archive(self, inspect):
        self.finish_config()
        (self.data / 'source.blend').touch()
        metadata = self.project / 'authoring.json'
        values = json.loads(metadata.read_text())
        values['installFiles'].append('source.blend')
        metadata.write_text(json.dumps(values))
        report = author.validate(self.project)
        self.assertTrue(any('not a supported distributable asset' in e for e in report.errors))


if __name__ == '__main__':
    unittest.main()
