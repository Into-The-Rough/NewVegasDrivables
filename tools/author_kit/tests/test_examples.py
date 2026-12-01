import json
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from author_kit.assets import find_file, inspect_nif, read_plugin

try:
    from author_kit.pyffi_compat import load_nif
    N = load_nif()
except ImportError:
    N = None

EXAMPLES = Path(__file__).resolve().parents[1] / 'examples'


class ExampleRecordTests(unittest.TestCase):
    def test_same_local_forms_are_owned_by_separate_plugins(self):
        owners = []
        for name, plugin in [('red-car', 'ExampleRedCar.esp'), ('blue-car', 'ExampleBlueCar.esp')]:
            masters, records = read_plugin(EXAMPLES / name / 'Data' / plugin)
            self.assertEqual(masters, ['FalloutNV.esm'])
            self.assertEqual(records[0x1234][0], 'CONT')
            owners.append((plugin, 0x1234))
        self.assertNotEqual(*owners)
        self.assertEqual(read_plugin(EXAMPLES / 'blue-car/Data/ExampleBlueCar.esp')[1][0x1235][0], 'MSTT')


@unittest.skipUnless(N, 'pyffi is required for exported NIF inspection')
class ExampleAssetTests(unittest.TestCase):
    def read(self, name, filename='coupe.nif'):
        spec = json.loads((EXAMPLES / (name + '.json')).read_text())
        data_path = EXAMPLES / name / 'Data'
        path = data_path / 'meshes' / spec['id'] / filename
        inspect_nif(path, lambda resource: find_file(data_path, resource), road_rig=filename == 'coupe.nif')
        data = N.Data()
        with path.open('rb') as stream:
            data.read(stream)
        return spec, data

    def test_serialized_collision_geometry_and_inertia(self):
        for name in ('red-car', 'blue-car'):
            spec, data = self.read(name)
            body = data.roots[0].collision_object.body
            self.assertEqual(body.mass, spec['mass'])
            vertices = [(v.x * 7, v.y * 7, v.z * 7) for v in body.shape.vertices]
            bounds = [min(v[a] for v in vertices) for a in range(3)] + [max(v[a] for v in vertices) for a in range(3)]
            for got, expected in zip(bounds, spec['bodyBounds']):
                self.assertAlmostEqual(got, expected, places=3)
            spans = [(spec['bodyBounds'][a + 3] - spec['bodyBounds'][a]) / 7 for a in range(3)]
            for axis, field in enumerate(('m_11', 'm_22', 'm_33')):
                expected = spec['mass'] / 12 * sum(spans[a] ** 2 for a in range(3) if a != axis)
                self.assertAlmostEqual(getattr(body.inertia, field) / expected, 1, places=6)
            self.assertEqual(body.collision_response, 1)
            self.assertEqual(body.motion_system, 3)
            self.assertEqual(body.quality_type, 5)
            self.assertEqual(body.havok_col_filter.layer, 35)

    def test_all_original_convex_visuals_have_outward_winding(self):
        for name in ('red-car', 'blue-car'):
            _, data = self.read(name)
            for shape in data.get_global_iterator():
                if not isinstance(shape, N.NiTriShape):
                    continue
                vertices = [(v.x, v.y, v.z) for v in shape.data.vertices]
                center = [sum(v[a] for v in vertices) / len(vertices) for a in range(3)]
                for indices in shape.data.get_triangles():
                    a, b, c = [vertices[i] for i in indices]
                    u, v = [b[i] - a[i] for i in range(3)], [c[i] - a[i] for i in range(3)]
                    normal = [u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]]
                    offset = [(a[i] + b[i] + c[i]) / 3 - center[i] for i in range(3)]
                    self.assertGreater(sum(x * y for x, y in zip(normal, offset)), 0, shape.name)

    def test_blue_bonnet_prop_has_spawn_contract_and_marker(self):
        _, data = self.read('blue-car', 'bonnet.nif')
        root = data.roots[0]
        body = root.collision_object.body
        self.assertEqual(root.name, b'ExampleBlueBonnetDebris')
        self.assertEqual(type(body).__name__, 'bhkRigidBody')
        self.assertEqual(root.collision_object.flags, 13)
        self.assertEqual(body.mass, 25)
        self.assertEqual(body.havok_col_filter.layer, 10)
        self.assertEqual(body.havok_col_filter.flags_and_part_number, 0x40)
        self.assertEqual(body.havok_col_filter_copy.flags_and_part_number, 0x40)
        self.assertEqual((body.center.x, body.center.y, body.center.z), (0, 0, 0))


if __name__ == '__main__':
    unittest.main()
