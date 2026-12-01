"""Check the two shipped bike rigs, textures, collision and private rider clips."""
import configparser
import json
import math
import struct
from pathlib import Path

import numpy as np
from pyffi.formats.nif import NifFormat as N
from build_vertibird_onebody import load, find
from validate_motorcycle_rider_kf import check_structure, animation_pose
from author_motorcycle_grips import AXIS, palm_offset
from make_esp import build_record, manifest_records
from validate_vehicle_records import record
from build_truck_puncture import validate_wheel

ROOT = Path(__file__).resolve().parents[1]


def matrix(node, root):
	return np.array(node.get_transform(root).as_list()).T


def points(shape, root):
	vertices = shape.get_skin_deformation()[0] if shape.skin_instance else shape.data.vertices
	return np.array([v.as_list() + [1] for v in vertices]) @ matrix(shape, root).T


def is_tyre(shape, name):
	return shape.name in [f'{name}_{wheel}_{6 if name == "shuriken" else 0}'.encode()
		for wheel in ('WheelFL', 'WheelRL')]


def is_suspension(shape, name):
	return shape.name in ({'scrambler': (b'scrambler_Body_0', b'scrambler_SteerFL_0'),
		'shuriken': (b'shuriken_Body_8', b'shuriken_SteerFL_5')}.get(name, ()))


def check_surface_shaders(root):
	for shape in root.tree():
		if not isinstance(shape, N.NiTriShape):
			continue
		for prop in shape.properties:
			if isinstance(prop, N.BSShaderPPLightingProperty):
				assert prop.shader_type == N.BSShaderType.SHADERDEFAULT, (
					shape.name, 'surface geometry must use SHADER_DEFAULT, not the PyFFI grass default',
					prop.shader_type)


def check_dds(path):
	data = path.read_bytes()
	assert data[:4] == b'DDS ' and struct.unpack_from('<I', data, 4)[0] == 124, path
	height, width = struct.unpack_from('<II', data, 12)
	assert height and width and not (height & (height - 1)) and not (width & (width - 1)), path
	mips, = struct.unpack_from('<I', data, 28)
	assert mips == int(math.log2(max(width, height))) + 1, path
	assert data[84:88] == (b'DXT5' if path.stem.endswith('_n') else b'DXT1'), path
	block_size = 16 if data[84:88] == b'DXT5' else 8
	expected = 128 + sum(max(1, (max(1, width >> i) + 3) // 4)
		* max(1, (max(1, height >> i) + 3) // 4) * block_size for i in range(mips))
	assert len(data) == expected, (path, 'truncated DDS mip chain')


def check_native_model(data, name):
	assert (data.version, data.user_version, data.user_version_2) == (0x14020007, 11, 34)
	assert len(data.roots) == 1 and isinstance(data.roots[0], N.BSFadeNode)
	root = data.roots[0]
	check_surface_shaders(root)
	assert any(isinstance(extra, N.BSXFlags) and extra.integer_data & 2 for extra in root.get_extra_datas())
	parents = {child: parent for parent in root.tree() if isinstance(parent, N.NiNode) for child in parent.children if child}
	for shape in root.tree():
		if not isinstance(shape, N.NiTriShape) or not shape.name.startswith(name.encode() + b'_'):
			continue
		node = shape
		while node:
			assert not node.flags & 1 and node.scale > 0, (shape.name, node.name, 'hidden surface')
			assert np.linalg.det(matrix(node, root)[:3, :3]) > 0, (node.name, 'mirrored transform')
			node = parents.get(node)
		mesh = shape.data
		assert mesh.has_vertices and mesh.has_normals and len(mesh.uv_sets) == 1, shape.name
		vertices = np.array([v.as_list() for v in mesh.vertices])
		triangles = np.array(mesh.get_triangles())
		assert triangles.shape == (mesh.num_triangles, 3) and triangles.min() >= 0 and triangles.max() < len(vertices)
		assert np.isfinite(vertices).all() and np.isfinite([uv.as_list() for uv in mesh.uv_sets[0]]).all()
		assert np.linalg.norm(vertices - np.array(mesh.center.as_list()), axis=1).max() <= mesh.radius + .001
		for field in ('normals', 'tangents', 'bitangents'):
			values = np.array([v.as_list() for v in getattr(mesh, field)])
			assert values.shape == vertices.shape and np.isfinite(values).all(), (shape.name, field)
		shader, = [p for p in shape.properties if isinstance(p, N.BSShaderPPLightingProperty)]
		material, = [p for p in shape.properties if isinstance(p, N.NiMaterialProperty)]
		assert material.alpha == 1 and shader.shader_flags.sf_z_buffer_test and shader.shader_flags_2.sf_2_z_buffer_write
		assert bool(shader.shader_flags.sf_skinned) == bool(shape.skin_instance) == (is_tyre(shape, name) or is_suspension(shape, name)), shape.name
		assert not any(isinstance(p, N.NiAlphaProperty) for p in shape.properties), shape.name
		for texture in list(shader.texture_set.textures)[:2]:
			assert texture and b'..' not in texture and b':' not in texture
			check_dds(ROOT / 'mod' / texture.decode().replace('\\', '/'))
		if is_tyre(shape, name):
			wheel = parents[parents[shape]]
			validate_wheel(wheel, shape)
			assert parents[shape].name == b'DrvTyrev1' and wheel.name in (b'WheelFL', b'WheelRL')
			radial = vertices[:, [0, 2]]
			radius = np.linalg.norm(radial, axis=1)
			tread = radius > radius.max() * .99
			normals = np.array([v.as_list() for v in mesh.normals])[:, [0, 2]]
			#split knob edges also contain tangential side-face normals
			outward = np.sum(radial[tread] * normals[tread], axis=1) / radius[tread]
			assert outward.min() > -.05 and outward.mean() > .2, (shape.name, 'inward tread')
	body = root.collision_object.body
	assert root.collision_object.target is root and body.mass > 0
	assert body.motion_system == 3 and body.quality_type == 5 and body.havok_col_filter.layer == 35
	assert np.allclose(body.translation.as_list(), 0)
	assert np.allclose([body.rotation.x, body.rotation.y, body.rotation.z, body.rotation.w], (0, 0, 0, 1))
	parts = list(body.shape.sub_shapes) if isinstance(body.shape, N.bhkListShape) else [body.shape]
	assert len(parts) == (4 if isinstance(body.shape, N.bhkListShape) else 1)
	for shape in parts:
		assert isinstance(shape, N.bhkConvexVerticesShape)
		assert shape.num_vertices >= 4 and shape.num_normals >= 4
		vertices = np.array([v.as_list() for v in shape.vertices])
		planes = np.array([v.as_list() for v in shape.normals])
		assert np.isfinite(vertices).all() and np.isfinite(planes).all()
		assert (vertices[:, :3] @ planes[:, :3].T + planes[:, 3]).max() < .0001
		assert vertices[:, 2].min() > 0, 'chassis collision protrudes through the tyre contact plane'
		if isinstance(body.shape, N.bhkListShape):
			assert shape.num_vertices <= 64
	assert np.linalg.eigvalsh(np.array(body.inertia.as_list())[:3, :3]).min() > 0


def main():
	config = configparser.ConfigParser(interpolation=None)
	config.read(ROOT / 'config/NewVegasDrivables.ini')
	records = {r['editor_id']: r for r in manifest_records(json.loads((ROOT / 'tools/esp_manifest.json').read_text())) if 'editor_id' in r}
	esp = (ROOT / 'dist/New Vegas Drivables.esm').read_bytes()
	for name, section in (('shuriken', 52), ('scrambler', 53)):
		spec = json.loads((ROOT / f'assets/work/new_bikes/{name}/build_report.json').read_text())
		profile = config[f'Vehicle{section}']
		data = load(ROOT / f'mod/meshes/drivables/{name}/{name}_onebody.nif')
		check_native_model(data, name)
		for suffix in ('', 'Hulk', 'BodyIdle', 'ArmsIdle'):
			expected = records['Drv' + name.title() + suffix]
			assert record(esp, expected['signature'].encode(), int(expected['form_id'], 16)) == build_record(expected)
		assert (data.version, data.user_version, data.user_version_2) == (0x14020007, 11, 34)
		root = data.roots[0]
		check_surface_shaders(root)
		parents = {child: parent for parent in root.tree() if isinstance(parent, N.NiNode) for child in parent.children if child}
		shapes = [n for n in root.tree() if isinstance(n, N.NiTriShape)]
		source = [n for n in shapes if n.name.startswith(name.encode() + b'_')]
		assert sum(n.data.num_triangles for n in source) == spec['triangles']
		world = np.concatenate([points(n, root)[:, :3] for n in source])
		assert np.allclose([world.min(0), world.max(0)], spec['bounds'], atol=.001)
		bounds = next(s['hex'] for s in records['Drv' + name.title()]['subrecords'] if s['type'] == 'OBND')
		bounds = np.array(struct.unpack('<6h', bytes.fromhex(bounds))).reshape(2, 3)
		assert (bounds[0] <= world.min(0) + .001).all() and (bounds[1] >= world.max(0) - .001).all()
		assert np.allclose(matrix(find(root, 'RotControl'), root), np.eye(4), atol=.0001)
		shaders = []
		for shape in shapes:
			for field in ('vertices', 'normals', 'tangents', 'bitangents'):
				values = np.array([v.as_list() for v in getattr(shape.data, field)])
				assert np.isfinite(values).all(), (name, shape.name, field)
			for prop in shape.properties:
				if isinstance(prop, N.BSShaderPPLightingProperty):
					shaders.append(id(prop))
			if shape not in source:
				continue
			assert bool(shape.skin_instance) == (is_tyre(shape, name) or is_suspension(shape, name)) and not shape.controller
			normals = np.array([v.as_list() for v in shape.data.normals])
			assert np.allclose(np.linalg.norm(normals, axis=1), 1, atol=.002)
			shader, = [p for p in shape.properties if isinstance(p, N.BSShaderPPLightingProperty)]
			for texture in list(shader.texture_set.textures)[:2]:
				path = ROOT / 'mod' / texture.decode().replace('\\', '/')
				header = path.read_bytes()[:128]
				assert header[:4] == b'DDS ' and struct.unpack_from('<I', header, 28)[0] > 1
				assert header[84:88] in (b'DXT1', b'DXT5')
		assert len(shaders) == len(set(shaders)), 'shared per-geometry shader cache'
		for suffix, joint, parent in (('F', 'WheelFL', 'SteerFL'), ('R', 'WheelRL', 'Body')):
			wheel = find(root, joint)
			assert parents[wheel] is find(root, parent)
			assert np.allclose(matrix(wheel, root)[:3, 3], spec['wheels'][joint]['centre'], atol=.001)
			tyres = [n for n in wheel.tree() if n in source and (name != 'shuriken' or n.name.endswith(b'_6'))]
			vertices = np.concatenate([points(n, root)[:, :3] for n in tyres])
			assert abs(vertices[:, 2].min()) < .001
			assert abs(float(profile['wheelRadiusUnit' + suffix]) - vertices[:, 2].max() / 2) < .002
			marker = find(wheel, 'DrvMotorcycleContact')
			hull = next(e for e in marker.get_extra_datas() if e.name == b'TyreHullXYZ')
			xyz = np.array(list(hull.data)).reshape(-1, 3)
			assert np.isfinite(xyz).all() and 4 <= len(xyz) <= 1024
			assert abs(xyz[:, 2].min() + matrix(wheel, root)[2, 3]) < .001
			local = np.concatenate([points(n, wheel)[:, :3] for n in tyres])
			for spin in np.arange(0, 2 * np.pi, np.pi / 6):
				for lean in (-np.pi / 4, 0, np.pi / 4):
					normal = [np.sin(spin) * np.cos(lean), np.sin(lean), np.cos(spin) * np.cos(lean)]
					assert abs((xyz @ normal).min() - (local @ normal).min()) < .002, (name, joint, 'contact hull misses tread')
			assert abs(find(wheel, 'DrvWheelRest').translation.z - wheel.translation.z) < .001
		assert parents[find(root, 'DrvMotorcycleMudguard')] is find(root, 'SteerFL')
		assert not (find(root, 'DrvMotorcycleStandUp').flags & 1)
		assert find(root, 'DrvMotorcycleStandDown').flags & 1
		assert parents[find(root, 'HeadlightL')] is find(root, 'SteerFL')
		for key in ('HeadlightConeL', 'HeadlampGlowL', 'HeadlampDeadL'):
			assert find(root, key).flags & 1
		assert find(root, 'HeadlightR') is None
		for key in ('TireSmokeFL', 'TireSmokeRL', 'TireSmokeFR'):
			assert find(root, key).scale == 0
		body = root.collision_object.body
		assert root.collision_object.target is root and body.mass == spec['mass']
		assert body.motion_system == 3 and body.quality_type == 5
		assert np.allclose(body.translation.as_list(), 0)
		assert isinstance(body.shape, N.bhkListShape) and body.shape.num_sub_shapes == 4
		for mode, kind, duration in (('_male', 'Rider', 600), ('_1stperson', 'Arms', 600)):
			sequence = load(ROOT / f'mod/meshes/characters/{mode}/idleanims/drivables/SpecialIdle_Drv{name.title()}{kind}.kf').roots[0]
			template = load(ROOT / f'mod/meshes/characters/{mode}/idleanims/drivables/SpecialIdle_DrvMotorcycle{kind}.kf').roots[0]
			check_structure(sequence, ('SpecialIdle_Drv' + name.title() + kind).encode(), duration,
				[link.get_node_name() for link in template.controlled_blocks])
			if mode == '_male':
				body_sequence = sequence
		skeleton = ROOT / 'assets/work/wheelchair/rider_sources/vanilla_skeleton.nif'
		if skeleton.exists():
			pose = animation_pose(load(skeleton).roots[0], body_sequence)
			seat = np.array([0, spec['pelvis'][0], spec['pelvis'][2] - 74.2])
			assert float(profile['fRiderFwdOffset']) == seat[1]
			assert abs(float(profile['fRiderZOffset']) - seat[2]) < .001
			def bone(key):
				rotation, position = pose(key.encode())
				out = np.eye(4)
				out[:3, :3] = AXIS @ rotation
				out[:3, 3] = AXIS @ (np.array(position) + seat)
				return out
			for side, sign in (('L', 1), ('R', -1)):
				grip = find(root, 'BicycleGrip' + side)
				assert parents[grip] is find(root, 'SteerFL')
				palm = matrix(grip, root) @ np.r_[palm_offset(bone, side), 1]
				assert np.allclose(palm[:3], np.array(spec['grip']) * [1, sign, 1], atol=.002)
				shoulder, elbow, wrist = [bone('Bip01 ' + side + ' ' + part)[:3, 3]
					for part in ('UpperArm', 'Forearm', 'Hand')]
				#niftools bone-axis conversion leaves sub-unit error; the old targets missed by nine units
				assert np.linalg.norm(wrist - matrix(grip, root)[:3, 3]) < .5, (name, side, 'idle wrist misses steering target')
				upper, fore = shoulder - elbow, wrist - elbow
				bend = np.degrees(np.arccos(np.clip(upper @ fore / np.linalg.norm(upper) / np.linalg.norm(fore), -1, 1)))
				assert 80 < bend < 165 and wrist[0] > shoulder[0] + 10, (name, side, 'folded or locked arm', bend)
			pelvis, neck = [bone(key)[:3, 3] for key in ('Bip01 Pelvis', 'Bip01 Neck')]
			lean = np.degrees(np.arctan2(neck[0] - pelvis[0], neck[2] - pelvis[2]))
			assert 0 < lean < 32, (name, 'excessive crouch', lean)
		else:
			raise RuntimeError('extract the vanilla skeleton before validating rider grasp')
		wreck_data = load(ROOT / f'mod/meshes/drivables/{name}/{name}_hulk.nif')
		check_native_model(wreck_data, name)
		wreck = wreck_data.roots[0]
		check_surface_shaders(wreck)
		assert wreck.collision_object and find(wreck, 'Body')
		print(name + ': mesh, rig, collision, textures, lighting, effects, rider controls and steering grips passed')


if __name__ == '__main__':
	main()
