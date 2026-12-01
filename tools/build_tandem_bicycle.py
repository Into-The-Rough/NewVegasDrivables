#!/usr/bin/env python3
"""Build the tandem one-body NIF on the rusty bicycle's rig, with a second crank and a stoker's grips."""
import json
import math
import os
import sys
from pathlib import Path

if os.environ.get('PYTHONHASHSEED') != '0':
	os.execve(sys.executable, [sys.executable] + sys.argv, dict(os.environ, PYTHONHASHSEED='0'))

import numpy as np
from pyffi.formats.nif import NifFormat as N
from build_vertibird_onebody import load, find
from split_corvega_hood import make_node
from build_truck_puncture import rig_wheel
import fit_cycle_collision

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT / 'assets/work/tandem-bicycle'
TEMPLATE = ROOT / 'mod/meshes/drivables/bicycle/bicycle_onebody.nif'
OUTPUT = ROOT / 'mod/meshes/drivables/tandem/tandem_onebody.nif'
TEMPLATE_MASS, MASS = 30.0, 45.0
SHAPES = {'Body': 'TandemFrame', 'Crank': 'TandemCrank', 'StokerCrank': 'TandemStokerCrank', 'SteerFL': 'TandemSteering',
	'WheelFL': 'WheelFL_Geometry', 'WheelRL': 'WheelRL_Geometry'}
#wire wheel: the rim ends at 0.91 of the tyre's radius, the rubber is clear of it from 0.92
TYRE_BEAD = 0.92
FLAT_SHAPE = (1.0, 0.5, 0.5, 2.0)
#the rusty bicycle's emitters sit 17 behind and 25 below a 24.5 unit wheel
FX_BEHIND, FX_BELOW, FX_WHEEL = 17.0, 25.0, 24.5
#a pedal cycle's axle-end hulls stop this high so its tyre model alone meets the road
AXLE_CLEARANCE = 24.0
#the rusty bicycle's frame span, its inertia scales with the tandem's length and height over it
TEMPLATE_LOW, TEMPLATE_HIGH = np.array([-70.25, -15.0, 0.0]), np.array([67.4, 15.0, 79.7])


def properties():
	shader = N.BSShaderPPLightingProperty()
	#pyffi defaults to the grass shader
	shader.shader_type = N.BSShaderType.SHADERDEFAULT
	shader.shader_flags.sf_specular = True
	shader.shader_flags.sf_remappable_textures = True
	shader.shader_flags.sf_z_buffer_test = True
	shader.shader_flags_2.sf_2_z_buffer_write = True
	shader.texture_set = N.BSShaderTextureSet()
	shader.texture_set.num_textures = 6
	shader.texture_set.textures.update_size()
	for slot, suffix in enumerate(('d', 'n')):
		shader.texture_set.textures[slot] = f'textures\\drivables\\tandem\\tandem_{suffix}.dds'.encode()
	surface = N.NiMaterialProperty()
	surface.name = b'tandem'
	surface.ambient_color.r = surface.ambient_color.g = surface.ambient_color.b = 1
	surface.diffuse_color.r = surface.diffuse_color.g = surface.diffuse_color.b = 1
	#the gloss in the normal map's alpha does the work, a broad dull highlight
	surface.specular_color.r = surface.specular_color.g = surface.specular_color.b = 0.6
	surface.glossiness = 18
	surface.alpha = 1
	return [surface, shader]


def trishape(name, rows, triangles):
	shape = N.NiTriShape()
	shape.name = name.encode()
	shape.flags = 14
	shape.scale = 1
	shape.rotation.set_identity()
	shape.set_properties(properties())
	shape.data = N.NiTriShapeData()
	shape.data.num_vertices = len(rows)
	shape.data.has_vertices = shape.data.has_normals = True
	shape.data.vertices.update_size()
	shape.data.normals.update_size()
	shape.data.num_uv_sets = 1
	shape.data.uv_sets.update_size()
	shape.data.set_triangles(triangles)
	for dst, src in zip(shape.data.vertices, rows[:, :3]):
		dst.x, dst.y, dst.z = map(float, src)
	for dst, src in zip(shape.data.normals, rows[:, 3:6]):
		dst.x, dst.y, dst.z = map(float, src)
	for dst, src in zip(shape.data.uv_sets[0], rows[:, 6:8]):
		dst.u, dst.v = map(float, src)
	shape.data.update_center_radius()
	shape.update_tangent_space()
	return shape


def place(node, position):
	node.translation.x, node.translation.y, node.translation.z = map(float, position)


def orient(node, rows):
	for row in range(3):
		for column in range(3):
			setattr(node.rotation, f'm_{row + 1}{column + 1}', float(rows[row][column]))


def build():
	report = json.loads((WORK / 'geometry.json').read_text())
	data = load(TEMPLATE)
	root = data.roots[0]
	root.name = b'tandem'
	joint = {name: find(root, name) for name in ('RotControl', 'Body', 'Crank', 'SteerAlign', 'SteerFL', 'WheelFL', 'WheelRL')}
	assert all(joint.values())
	stoker_crank = make_node('StokerCrank', report['cranks']['StokerCrank']['centre'])
	joint['RotControl'].add_child(stoker_crank)
	joint['StokerCrank'] = stoker_crank
	#a point of the bike in each joint's own frame: rows are the joint's axes in bike space
	axis = np.array(report['steer']['axis'])
	rake = np.array([[axis[2], 0, -axis[0]], [0, 1, 0], axis])
	pivot = np.array(report['steer']['pivot'])
	wheel_f, wheel_r = (np.array(report['wheels'][key]['centre']) for key in ('WheelFL', 'WheelRL'))
	origin = {'Body': np.zeros(3), 'Crank': np.array(report['cranks']['Crank']['centre']),
		'StokerCrank': np.array(report['cranks']['StokerCrank']['centre']), 'SteerFL': pivot, 'WheelFL': wheel_f, 'WheelRL': wheel_r}
	frame = {'Body': np.eye(3), 'Crank': np.eye(3), 'StokerCrank': np.eye(3), 'SteerFL': rake, 'WheelFL': rake, 'WheelRL': np.eye(3)}

	def local(name, point):
		return (np.asarray(point, dtype=float) - origin[name]) @ frame[name].T

	steer = joint['SteerAlign']
	place(steer, pivot)
	orient(steer, rake)
	place(joint['SteerFL'], (0, 0, 0))
	place(joint['Crank'], origin['Crank'])
	place(joint['WheelRL'], wheel_r)
	place(joint['WheelFL'], local('SteerFL', wheel_f))
	for name, point in report['pedals'].items():
		parent = 'Crank' if name.startswith('Bicycle') else 'StokerCrank'
		socket = find(root, name)
		if socket is None:
			socket = make_node(name)
			joint[parent].add_child(socket)
		assert socket in joint[parent].children
		socket.rotation.set_identity()
		place(socket, local(parent, point))
	#a grip socket is the grip's centre, the rider's pack hand closes over it as on the rusty bicycle's swept bars
	for name, grip in report['grips'].items():
		parent = 'SteerFL' if name.startswith('Bicycle') else 'Body'
		socket = find(root, name)
		if socket is None:
			socket = make_node(name)
			joint[parent].add_child(socket)
		assert socket in joint[parent].children
		socket.rotation.set_identity()
		place(socket, local(parent, grip['centre']))
	#the lamp and the old geometry go, the sockets and emitters stay
	keep = {'Body': ('StokerGripL', 'StokerGripR'), 'Crank': ('BicyclePedalL', 'BicyclePedalR'),
		'StokerCrank': ('StokerPedalL', 'StokerPedalR'),
		'SteerFL': ('BicycleGripL', 'BicycleGripR', 'WheelFL', 'TireSmokeFL', 'TireDustFL'), 'WheelFL': (), 'WheelRL': ()}
	for name, names in keep.items():
		children = [child for child in joint[name].children if child is not None and child.name.decode() in names]
		assert len(children) == len(names), name
		joint[name].set_children(children)
	scale = report['wheels']['WheelFL']['radius'] / FX_WHEEL
	for wheel, parent, centre in (('FL', 'SteerFL', wheel_f), ('RL', None, wheel_r)):
		contact = centre + np.array([-FX_BEHIND * scale, 0, -FX_BELOW * scale])
		for kind in ('TireSmoke', 'TireDust'):
			emitter = find(root, kind + wheel)
			assert emitter in (joint[parent] if parent else joint['RotControl']).children
			place(emitter, local(parent, contact) if parent else contact)
	triangles = 0
	for group in report['groups']:
		key = group['joint']
		rows = np.array(group['rows'])
		rows[:, :3] = local(key, rows[:, :3])
		rows[:, 3:6] = rows[:, 3:6] @ frame[key].T
		triangles += len(group['triangles'])
		joint[key].add_child(trishape(SHAPES[key], rows, group['triangles']))
	rigs = []
	for key in ('WheelFL', 'WheelRL'):
		wheel = joint[key]
		wheel.add_child(make_node('DrvWheelRest', wheel.translation.as_tuple()))
		tyre = find(wheel, f'{key}_Geometry')
		radius = max(math.hypot(v.x, v.z) for v in tyre.data.vertices)
		assert abs(radius - report['wheels'][key]['radius']) < 0.3, (key, radius)
		rigs.append(rig_wheel(root, wheel, tyre, radius * TYRE_BEAD, 'DrvTyre', FLAT_SHAPE))
	body = root.collision_object.body
	low, high = np.array(report['bounds'])
	length = ((high[0] - low[0]) / (TEMPLATE_HIGH[0] - TEMPLATE_LOW[0])) ** 2
	height = ((high[2] - low[2]) / (TEMPLATE_HIGH[2] - TEMPLATE_LOW[2])) ** 2
	weight = MASS / TEMPLATE_MASS
	assert abs(body.mass - TEMPLATE_MASS) < 1e-3 and body.motion_system == 3 and body.quality_type == 5
	body.mass = MASS
	body.inertia.m_11 *= height * weight
	body.inertia.m_22 *= length * weight
	body.inertia.m_33 *= length * weight
	body.center.z *= (high[2] - low[2]) / (TEMPLATE_HIGH[2] - TEMPLATE_LOW[2])
	OUTPUT.parent.mkdir(parents=True, exist_ok=True)
	with OUTPUT.open('wb') as stream:
		data.write(stream)
	fit_cycle_collision.AXLE_CLEARANCE['tandem'] = AXLE_CLEARANCE
	#the first fit clamps to the template's floor, the second to the bike's own and is the one a refit reproduces
	for _ in range(2):
		check = load(OUTPUT)
		fit_cycle_collision.fit(check.roots[0], 'tandem')
		with OUTPUT.open('wb') as stream:
			check.write(stream)
	assert not fit_cycle_collision.fit(load(OUTPUT).roots[0], 'tandem')
	summary = {key: value for key, value in report.items() if key != 'groups'}
	summary.update(mass=MASS, triangles=triangles, tyres=rigs,
		inertia=[body.inertia.m_11, body.inertia.m_22, body.inertia.m_33], centre_of_mass=body.center.z * 7)
	(OUTPUT.parent / 'build_report.json').write_text(json.dumps(summary, indent='\t') + '\n')
	print('tandem:', triangles, 'triangles ->', OUTPUT.relative_to(ROOT))


if __name__ == '__main__':
	build()
