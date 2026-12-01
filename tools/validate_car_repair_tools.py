import json
import math
import struct
from pathlib import Path

import numpy as np
from PIL import Image
from pyffi.formats.nif import NifFormat

from validate_vehicle_records import one, record, subrecords


ROOT = Path(__file__).resolve().parents[1]


def main():
	report = json.loads((ROOT / 'assets/work/car-repair-tools/build_report.json').read_text())
	assert report['visual_triangles'] == 1652 and report['collision_triangles'] == 12
	data = NifFormat.Data()
	with (ROOT / 'mod/meshes/drivables/clutter/car_repair_tools.nif').open('rb') as f:
		data.read(f)
	assert (data.version, data.user_version, data.user_version_2) == (0x14020007, 11, 34)
	assert len(data.roots) == 1 and isinstance(data.roots[0], NifFormat.BSFadeNode)
	assert data.roots[0].name == b'DrvCarRepairTools'
	blocks = list(data.get_global_iterator())
	shapes = [b for b in blocks if isinstance(b, NifFormat.NiTriShape)]
	assert len(shapes) == 3 and sum(s.data.num_triangles for s in shapes) == 1652
	for shape in shapes:
		assert shape.data.has_normals and shape.data.num_uv_sets
		vertices = np.array([[v.x, v.y, v.z] for v in shape.data.vertices])
		normals = np.array([[v.x, v.y, v.z] for v in shape.data.normals])
		assert np.isfinite(vertices).all() and np.isfinite(normals).all()
		assert np.allclose(np.linalg.norm(normals, axis=1), 1, atol=0.002)
		for tri in shape.data.triangles:
			ids = [tri.v_1, tri.v_2, tri.v_3]
			a, b, c = vertices[ids]
			assert np.dot(np.cross(b-a, c-a), normals[ids].sum(axis=0)) >= -0.001, 'inverted triangle'
	bodies = [b for b in blocks if isinstance(b, NifFormat.bhkRigidBody)]
	assert len(bodies) == 1 and isinstance(bodies[0].shape, NifFormat.bhkConvexVerticesShape)
	assert int(bodies[0].havok_col_filter.layer) == 4 and abs(bodies[0].mass - 8) < 0.001
	assert any(isinstance(b, NifFormat.BSXFlags) and b.integer_data & 2 for b in blocks)
	expected = {f'textures\\drivables\\clutter\\car_repair_tools_{material}_{suffix}.dds'
		for material in ('toolbox', 'metal', 'latch') for suffix in ('d', 'n')}
	paths = {t.decode().lower() for b in blocks if isinstance(b, NifFormat.BSShaderTextureSet) for t in b.textures if t}
	assert paths == expected
	for path in paths:
		dds = (ROOT / 'mod' / path.replace('\\', '/')).read_bytes()
		size = 1024 if '_toolbox_' in path else 512
		assert dds[:4] == b'DDS ' and struct.unpack_from('<II', dds, 12) == (size, size)
		assert struct.unpack_from('<I', dds, 28)[0] == int(math.log2(size)) + 1
		assert dds[84:88] == (b'DXT5' if path.endswith('_n.dds') else b'DXT1')
	icon_path = ROOT / 'mod/textures/drivables/interface/icons/car_repair_tools.dds'
	icon = Image.open(icon_path).convert('RGBA')
	assert icon.size == (128, 128)
	alpha = np.asarray(icon)[:, :, 3]
	assert 0.1 < np.mean(alpha > 16) < 0.8 and alpha.min() == 0 and alpha.max() > 200
	subs = subrecords(record((ROOT / 'dist/New Vegas Drivables.esm').read_bytes(), b'MISC', 0x01000CA0))
	assert one(subs, 'EDID') == b'DrvCarRepairTools\0'
	assert one(subs, 'FULL') == b'Car Repair Tools\0'
	assert one(subs, 'MODL') == b'drivables\\clutter\\car_repair_tools.nif\0'
	assert one(subs, 'ICON') == b'drivables\\interface\\icons\\car_repair_tools.dds\0'
	assert struct.unpack('<If', one(subs, 'DATA')) == (100, 8.0)
	bounds = struct.unpack('<6h', one(subs, 'OBND'))
	assert all(bounds[i] <= report['visual_bounds'][0][i] and bounds[i+3] >= report['visual_bounds'][1][i] for i in range(3))
	print('repair tools passed: FNV NIF, 1652 outward triangles, UVs/normals, 3 materials, DDS mipmaps, dynamic collision, icon and MISC record')


if __name__ == '__main__':
	main()
