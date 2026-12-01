"""Check shipped suspension attachments through native skin transforms and GPU weights."""
import json
import sys
from pathlib import Path
import numpy as np

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
from build_vertibird_onebody import load, find
from validate_light_motorcycles import check_native_model, points
from pyffi.formats.nif import NifFormat as N

def check(bike, mass, com_z, inertia, belly):
	source = json.loads((ROOT / f'assets/work/new_bikes/{bike}/geometry.json').read_text())
	for suffix in ('onebody', 'hulk'):
		data = load(ROOT / f'mod/meshes/drivables/{bike}/{bike}_{suffix}.nif')
		check_native_model(data, bike)
		root = data.roots[0]
		body = root.collision_object.body
		parts = list(body.shape.sub_shapes) if isinstance(body.shape, N.bhkListShape) else [body.shape]
		assert abs(body.mass - mass) < .001
		assert abs(body.center.z - (com_z + 10 / 7)) < .0001
		for shape in parts:
			vertices = np.array([v.as_list()[:3] for v in shape.vertices])
			planes = np.array([p.as_list() for p in shape.normals])
			assert (vertices @ planes[:, :3].T + planes[:, 3]).max() < .0001
		assert abs(body.inertia.m_22 - inertia) < .003
		clearance = min((min(v.z for v in shape.vertices) - shape.radius) * 7 for shape in parts)
		assert abs(clearance - belly) < .02 and clearance - 14 > 4
		for name in ('WheelFL', 'WheelRL'):
			wheel = find(root, name)
			world = np.array(wheel.get_transform(root).as_list()).T
			assert np.allclose(world[:3, 3], source['wheels'][name]['centre'], atol=.001)
			shape = find(wheel, bike + '_' + name + ('_6' if bike == 'shuriken' else '_0'))
			assert abs(points(shape, root)[:, 2].min()) < .001
			assert abs(find(wheel, 'DrvWheelRest').translation.z - wheel.translation.z) < .001
		for name, follower_name in (('Body', 'DrvMotorcycleRearSuspension'), ('SteerFL', 'DrvMotorcycleMudguard')):
			material = ('8' if name == 'Body' else '5') if bike == 'shuriken' else '0'
			shape = find(root, bike + '_' + name + '_' + material)
			follower = find(root, follower_name)
			skin = shape.skin_instance
			assert skin.num_bones == 2 and skin.bones[1] is follower
			assert skin.bones[0] in skin.skeleton_root.children
			assert skin.bones[0].name == b'DrvSuspensionFrame'
			part = skin.skin_partition.skin_partition_blocks[0]
			assert list(part.vertex_map) == list(range(shape.data.num_vertices))
			assert tuple(part.get_triangles()) == tuple(shape.data.get_triangles())
			weights = np.zeros((shape.data.num_vertices, 2))
			for bone in range(2):
				for entry in skin.data.bone_list[bone].vertex_weights:
					weights[entry.index, bone] = entry.weight
			gpu = np.zeros_like(weights)
			for i in range(len(weights)):
				for slot in range(4):
					gpu[i, part.bones[part.bone_indices[i][slot]]] += part.vertex_weights[i][slot]
			assert np.allclose(weights, gpu) and np.allclose(weights.sum(1), 1)
			assert (weights[:, 0] < 1e-5).any() and (weights[:, 0] > 1 - 1e-5).any()
			rest = np.array([v.as_list() for v in shape.get_skin_deformation()[0]])
			assert np.allclose(rest, [v.as_list() for v in shape.data.vertices], atol=.001)
			z = follower.translation.z
			for travel in (-28, -10, 0, 6, 14, 0):
				follower.translation.z = z + travel
				moved = np.array([v.as_list() for v in shape.get_skin_deformation()[0]])
				delta = moved - rest
				assert np.allclose(delta[:, :2], 0, atol=.001)
				assert np.allclose(delta[:, 2], weights[:, 1] * travel, atol=.001)
				assert np.allclose(delta[weights[:, 0] > 1 - 1e-5], 0, atol=.001), 'frame attachment moved'
				assert np.allclose(delta[weights[:, 0] < 1e-5, 2], travel, atol=.001), 'axle attachment separated'
				assert np.isfinite(moved).all()
			follower.translation.z = z
		print(f'PASS {bike} {suffix}: tyre datum, {clearance / .7:.1f}cm clearance, 20cm compression, attachment sweep, CPU/GPU skin parity')

check('scrambler', 186, 5.6228819, 5256.4224, 18.3782)
check('shuriken', 156, 5.8198457, 5566.728, 21.1583)
