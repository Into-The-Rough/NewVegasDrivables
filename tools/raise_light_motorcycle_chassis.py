"""Author suspension clearance without moving the tyre contact datum."""
import hashlib
import json
import math
import struct
import numpy as np
from pathlib import Path
from pyffi.formats.nif import NifFormat as N
from build_vertibird_onebody import load, find

ROOT = Path(__file__).resolve().parents[1]
LIFT = 10.0


def update_normals(shape):
	v = np.array([p.as_list() for p in shape.data.vertices])
	t = np.array(shape.data.get_triangles())
	n = np.zeros_like(v)
	faces = np.cross(v[t[:, 1]] - v[t[:, 0]], v[t[:, 2]] - v[t[:, 0]])
	for corner in range(3):
		np.add.at(n, t[:, corner], faces)
	length = np.linalg.norm(n, axis=1)
	for index, normal in enumerate(shape.data.normals):
		if length[index] > 1e-8:
			normal.x, normal.y, normal.z = map(float, n[index] / length[index])


def components(shape):
	from scipy.sparse import coo_matrix
	from scipy.sparse.csgraph import connected_components
	vertices = np.array([v.as_list() for v in shape.data.vertices])
	_, inverse = np.unique(np.round(vertices, 4), axis=0, return_inverse=True)
	triangles = inverse[np.array(shape.data.get_triangles())]
	a = np.concatenate([triangles[:, 0], triangles[:, 1], triangles[:, 2]])
	b = np.concatenate([triangles[:, 1], triangles[:, 2], triangles[:, 0]])
	_, labels = connected_components(coo_matrix((np.ones(len(a)), (a, b)),
		shape=(inverse.max() + 1,) * 2), directed=False)
	return vertices, labels[inverse]


def skin_linkage(shape, parent, follower, chassis, displacement):
	from author_vehicle_doors import set_bone_data, replace_weights
	from split_corvega_hood import build_partition
	assert not shape.skin_instance and np.allclose(shape.translation.as_list(), 0)
	for i, vertex in enumerate(shape.data.vertices):
		vertex.z += float(displacement[i])
	shape.data.update_center_radius()
	#rebuild normals for the authored longer links, preserving split UV/hard-edge vertices.
	update_normals(shape)
	shape.update_tangent_space()
	for prop in shape.properties:
		if isinstance(prop, N.BSShaderPPLightingProperty):
			prop.shader_flags.sf_skinned = True
	skin = N.NiSkinInstance()
	skin.data = N.NiSkinData()
	skin.skeleton_root = parent
	skin.num_bones = skin.data.num_bones = 2
	skin.bones.update_size()
	skin.data.bone_list.update_size()
	skin.data.skin_transform.rotation.set_identity()
	skin.data.skin_transform.scale = 1
	shape.skin_instance = skin
	from build_vertibird_onebody import make_node
	frame = make_node('DrvSuspensionFrame', (0, 0, 0))
	parent.add_child(frame)
	for index, bone in enumerate((frame, follower)):
		skin.bones[index] = bone
		entries = [(i, float(w if index == 0 else 1 - w)) for i, w in enumerate(chassis)
			if (w if index == 0 else 1 - w) > 0]
		hinge = (0, 0, 0) if index == 0 else bone.translation.as_list()
		set_bone_data(skin.data.bone_list[index], hinge, shape.data.vertices, {i for i, w in entries})
		replace_weights(skin.data.bone_list[index], entries)
	partition = build_partition(shape.data.num_vertices, list(shape.data.get_triangles()))
	part = partition.skin_partition_blocks[0]
	part.num_bones = 2
	part.bones.update_size()
	part.bones[0], part.bones[1] = 0, 1
	for i, weight in enumerate(chassis):
		for slot in range(4):
			part.bone_indices[i][slot] = 1 if slot == 1 else 0
			part.vertex_weights[i][slot] = float(weight if slot == 0 else 1 - weight if slot == 1 else 0)
	skin.skin_partition = skin.data.skin_partition = partition


def scrambler_linkages(root):
	from build_vertibird_onebody import make_node
	body = find(root, 'Body')
	wheel = find(root, 'WheelRL')
	follower = make_node('DrvMotorcycleRearSuspension', wheel.translation.as_list())
	body.add_child(follower)
	shape = find(root, 'scrambler_Body_0')
	shape.translation.z = 0
	vertices, labels = components(shape)
	assert len(vertices) == 4490 and labels.max() == 70, 'source rear linkage topology changed'
	weight = np.ones(len(vertices))
	#source-connected pieces: chain/guard, swingarm, axle and lower shock attachments.
	arm = np.isin(labels, [2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 16])
	weight[arm] = np.clip((vertices[arm, 0] + 50.75) / (50.75 - 18.8), 0, 1)
	weight[labels == 4] = 0
	#the two spring/damper assemblies span the lower swingarm eyes and upper frame eyes.
	shock = np.isin(labels, [14, 15, 17, 18, 19, 20, 21, 22])
	weight[shock] = np.clip((vertices[shock, 2] - 23.4) / (44 - 23.4), 0, 1)
	skin_linkage(shape, body, follower, weight, weight * LIFT)
	steer = find(root, 'SteerFL')
	shape = find(root, 'scrambler_SteerFL_0')
	vertices, labels = components(shape)
	assert len(vertices) == 1291 and labels.max() == 20, 'source fork topology changed'
	weight = np.ones(len(vertices))
	shaft = np.isin(labels, [15, 16])
	world_z = vertices[:, 2] + 61
	weight[shaft] = np.clip((world_z[shaft] - 42.89642715) / (61 - 42.89642715), 0, 1)
	skin_linkage(shape, steer, find(root, 'DrvMotorcycleMudguard'), weight, (weight - 1) * LIFT)


def extend_stand(root):
	stand = find(root, 'DrvMotorcycleStandDown')
	stand.translation.z -= LIFT
	for shape in stand.children:
		if isinstance(shape, N.NiTriShape):
			for vertex in shape.data.vertices:
				vertex.z += LIFT * (vertex.z - 3.8791936) / (22 - 3.8791936)
			shape.data.update_center_radius()
			update_normals(shape)
			shape.update_tangent_space()



def shuriken_linkages(root):
	from build_vertibird_onebody import make_node
	body = find(root, 'Body')
	wheel = find(root, 'WheelRL')
	follower = make_node('DrvMotorcycleRearSuspension', wheel.translation.as_list())
	body.add_child(follower)
	shape = find(root, 'shuriken_Body_8')
	shape.translation.z = 0
	vertices, labels = components(shape)
	assert len(vertices) == 905 and labels.max() == 11, 'source rear linkage topology changed'
	weight = np.ones(len(vertices))
	#chain, swingarm and axle fittings, anchored between the rear axle and frame pivot.
	arm = np.isin(labels, [0, 1, 2, 3, 4, 5, 6])
	weight[arm] = np.clip((vertices[arm, 0] + 53.55) / (53.55 - 16), 0, 1)
	#monoshock lower eye moves with its point on the arm, not the full axle stroke.
	shock = np.isin(labels, [7, 8, 9, 10])
	lower_share = (23 - 16) / (53.55 - 16)
	weight[shock] = 1 - lower_share * np.clip((39.08 - vertices[shock, 2]) / (39.08 - 24.34), 0, 1)
	skin_linkage(shape, body, follower, weight, weight * LIFT)
	steer = find(root, 'SteerFL')
	shape = find(root, 'shuriken_SteerFL_5')
	vertices, labels = components(shape)
	assert len(vertices) == 2426 and labels.max() == 47, 'source fork topology changed'
	weight = np.ones(len(vertices))
	shaft = np.isin(labels, [37, 38])
	world_z = vertices[:, 2] + 67
	bottom = world_z[shaft].min()
	weight[shaft] = np.clip((world_z[shaft] - bottom) / (67 - bottom), 0, 1)
	cable = labels == 35
	bottom = world_z[cable].min()
	weight[cable] = np.clip((world_z[cable] - bottom) / (67 - bottom), 0, 1)
	skin_linkage(shape, steer, find(root, 'DrvMotorcycleMudguard'), weight, (weight - 1) * LIFT)


def apply(data, name='scrambler'):
	root = data.roots[0]
	if any(e.name == b'DrvChassisClearance' for e in root.get_extra_datas()):
		return False
	body = find(root, 'Body')
	for child in body.children:
		if child and child.name not in (b'WheelRL', b'TireSmokeRL'):
			child.translation.z += LIFT
	steer = find(root, 'SteerFL')
	for node_name in ('WheelFL', 'DrvMotorcycleMudguard', 'TireSmokeFL'):
		node = find(steer, node_name)
		assert node in steer.children, node_name
		node.translation.z -= LIFT
	wheel = find(root, 'WheelFL')
	find(wheel, 'DrvWheelRest').translation.z = wheel.translation.z
	(shuriken_linkages if name == 'shuriken' else scrambler_linkages)(root)
	extend_stand(root)
	rigid = root.collision_object.body
	assert isinstance(rigid.shape, N.bhkConvexVerticesShape)
	for v in rigid.shape.vertices:
		v.z += LIFT / 7
	for plane in rigid.shape.normals:
		plane.w -= plane.z * LIFT / 7
	rigid.center.z += LIFT / 7
	#translation preserves the inertia tensor about the translated centre of mass.
	for extra in root.get_extra_datas():
		if isinstance(extra, N.BSBound):
			extra.center.z += LIFT / 2
			extra.dimensions.z += LIFT / 2
	marker = N.NiIntegerExtraData()
	marker.name = b'DrvChassisClearance'
	marker.integer_data = int(LIFT)
	root.add_extra_data(marker)
	return True


def raised_report(report):
	if report.get('chassis_lift') == LIFT:
		return report
	report['chassis_lift'] = LIFT
	for key in ('pelvis', 'grip', 'foot', 'steer', 'lamp'):
		report[key][2] += LIFT
	for point in report['exhaust']:
		point[2] += LIFT
	report['bounds'][1][2] += LIFT
	return report


def main():
	import argparse
	parser = argparse.ArgumentParser()
	parser.add_argument('--bike', choices=('scrambler', 'shuriken'), default='scrambler')
	name = parser.parse_args().bike
	for suffix in ('onebody', 'hulk'):
		path = ROOT / f'mod/meshes/drivables/{name}/{name}_{suffix}.nif'
		data = load(path)
		if apply(data, name):
			with path.open('wb') as stream:
				data.write(stream)
	path = ROOT / f'assets/work/new_bikes/{name}/build_report.json'
	report = raised_report(json.loads(path.read_text()))
	path.write_text(json.dumps(report, indent=2) + '\n')
	path = ROOT / 'tools/esp_manifest.json'
	manifest = json.loads(path.read_text())
	from make_esp import manifest_records, build_esp
	for record in manifest_records(manifest):
		if record.get('editor_id') in ('Drv' + name.title(), 'Drv' + name.title() + 'Hulk'):
			for sub in record['subrecords']:
				if sub['type'] == 'OBND':
					sub['hex'] = struct.pack('<6h', *map(math.floor, report['bounds'][0]),
						*map(math.ceil, report['bounds'][1])).hex()
	manifest.pop('expected_sha256', None)
	manifest['expected_sha256'] = hashlib.sha256(build_esp(manifest)).hexdigest()
	path.write_text(json.dumps(manifest, indent='\t') + '\n')


if __name__ == '__main__':
	main()
