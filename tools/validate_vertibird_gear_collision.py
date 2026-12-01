"""Check deployed gear coverage, native collision flags and the additive record."""
import configparser
import hashlib
import json
import struct
from pathlib import Path

import numpy as np
from build_gear_collision import gear_geometry, verify, N, UNITS_PER_HAVOK
from make_esp import manifest_records, value_bytes, build_esp

ROOT = Path(__file__).resolve().parents[1]
folder = ROOT / 'mod/meshes/drivables/vertibird'
report = json.loads((folder / 'gear_collision_report.json').read_text())
path = folder / 'vertibird_gear_collision.nif'
assert hashlib.sha256(path.read_bytes()).hexdigest() == report['sha256']
verify(path, 23, -29.13)
mesh = N.Data()
with path.open('rb') as stream:
    mesh.read(stream)
body = mesh.roots[0].collision_object.body
assert body.havok_col_filter_copy.layer == 1
assert not (body.havok_col_filter_copy.flags_and_part_number & 0x40)
assert body.quality_type == 1
faces = []
for shape in body.shape.sub_shapes:
    assert isinstance(shape, N.bhkConvexVerticesShape) and 4 <= shape.num_vertices <= 64
    vertices = np.array([v.as_list()[:3] for v in shape.vertices]) * UNITS_PER_HAVOK
    planes = np.array([[p.x, p.y, p.z, p.w * UNITS_PER_HAVOK] for p in shape.normals])
    assert np.isfinite(vertices).all() and np.isfinite(planes).all()
    assert np.max(vertices @ planes[:, :3].T + planes[:, 3]) < .01
    faces.append(planes)

def inside(points, tolerance):
    return np.any([np.all(points @ f[:, :3].T + f[:, 3] <= tolerance, axis=1) for f in faces], axis=0)

parts = gear_geometry('vertibird')
assert len(parts) == 23
for name, points in parts.items():
    assert inside(points, 2).all(), name
#the four independently measured wheel contact patches must all be solid
wheels = np.array([[-331.914, -.160, -25.998], [-7.102, -203.854, -29.130],
                   [-5.614, 203.223, -23.862], [221.407, 2.968, -25.996]])
assert inside(wheels, 2).all()
assert not inside(np.array([[0, 0, 0], [0, 100, 0], [0, -100, 0]]), 0).any()
manifest = json.loads((ROOT / 'tools/esp_manifest.json').read_text())
records = {int(r['form_id'], 16): r for r in manifest_records(manifest)}
record = records[0x01000C61]
assert record['signature'] == 'MSTT' and record['editor_id'] == 'DrvVertibirdGearCollision'
values = {s['type']: value_bytes(s) for s in record['subrecords']}
assert values['MODL'] == b'drivables\\vertibird\\vertibird_gear_collision.nif\0'
assert list(struct.unpack('<6h', values['OBND'])) == report['bounds']
assert (ROOT / 'dist/New Vegas Drivables.esm').read_bytes() == build_esp(manifest)
ini = configparser.ConfigParser(interpolation=None)
ini.read(ROOT / 'config/NewVegasDrivables.ini')
assert ini['Vehicle20']['sGearCollisionID'] == '000C61'
print('vertibird gear: all four wheels and 23 deployed parts covered; gaps, native filters, record and profile passed')
