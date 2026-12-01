#!/usr/bin/env python3
"""Build the BMX one-body NIF on the rusty bicycle's rig: same nodes and sockets, its own geometry."""
import json
import math
import os
import re
import sys
from pathlib import Path

if os.environ.get('PYTHONHASHSEED') != '0':
	os.execve(sys.executable, [sys.executable] + sys.argv, dict(os.environ, PYTHONHASHSEED='0'))

import numpy as np
from pyffi.formats.nif import NifFormat as N
from build_vertibird_onebody import load, find
from split_corvega_hood import make_node
from build_fleet_punctures import SPECS as PUNCTURES
from build_truck_puncture import rig_wheel
from fit_cycle_collision import fit as fit_cycle_collision

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT / 'assets/work/bmx-bike'
TEMPLATE = ROOT / 'mod/meshes/drivables/bicycle/bicycle_onebody.nif'
OUTPUT = ROOT / 'mod/meshes/drivables/bmx/bmx_onebody.nif'
MASS = 30.0
SHAPES = {('Body', 'base'): 'BmxFrame', ('Body', 'saddle'): 'BmxSaddle', ('Body', 'chain'): 'BmxChain',
	('Crank', 'pedals'): 'BmxCrank', ('SteerFL', 'base'): 'BmxSteering',
	('WheelFL', 'wheels'): 'WheelFL_Geometry', ('WheelRL', 'wheels'): 'WheelRL_Geometry', ('WheelRL', 'pedals'): 'WheelRL_Hub'}
SKELETON = ROOT / 'assets/work/wheelchair/rider_sources/vanilla_skeleton.nif'
FIST = ROOT / 'drivables/BicycleHandPoseData.h'
#degrees the knuckles stand above the wrist with the fist closed on the bar
GRIP_KNUCKLES_UP = 15.0
#the rusty bicycle's emitters sit 17 behind and 25 below a 24.5 unit wheel
FX_BEHIND, FX_BELOW, FX_WHEEL = 17.0, 25.0, 24.5


def properties(material):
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
		shader.texture_set.textures[slot] = f'textures\\drivables\\bmx\\bmx_{material}_{suffix}.dds'.encode()
	surface = N.NiMaterialProperty()
	surface.name = f'bmx_{material}'.encode()
	surface.ambient_color.r = surface.ambient_color.g = surface.ambient_color.b = 1
	surface.diffuse_color.r = surface.diffuse_color.g = surface.diffuse_color.b = 1
	surface.specular_color.r = surface.specular_color.g = surface.specular_color.b = 1
	surface.glossiness = 60
	surface.alpha = 1
	return [surface, shader]


def trishape(name, material, rows, triangles):
	shape = N.NiTriShape()
	shape.name = name.encode()
	shape.flags = 14
	shape.scale = 1
	shape.rotation.set_identity()
	shape.set_properties(properties(material))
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


def fist_centre(side):
	"""Where a bar runs through the closed fist, in the hand bone's frame: the circle the curled middle fingers lie on."""
	pose = {name: np.array([float(value.rstrip('f')) for value in values.split(',')]).reshape(3, 3)
		for name, values in re.findall(r'\{ "(Bip01 \w \w+)", \{ ([^}]*) \} \}', FIST.read_text())}
	assert len(pose) == 30
	joints = {}

	def walk(node, rotation, position):
		for child in node.children:
			if not isinstance(child, N.NiNode):
				continue
			name = child.name.decode()
			at = position + rotation @ np.array([child.translation.x, child.translation.y, child.translation.z])
			turned = rotation @ pose.get(name, np.array(child.rotation.as_list()).T)
			joints[name] = at
			walk(child, turned, at)

	walk(find(load(SKELETON).roots[0], f'Bip01 {side} Hand'), np.eye(3), np.zeros(3))
	centres = []
	for digit in ('Finger2', 'Finger3'):
		p, q, r = (joints[f'Bip01 {side} {digit}{suffix}'] for suffix in ('', '1', '2'))
		u, v = q - p, r - p
		normal = np.cross(u, v)
		normal /= np.linalg.norm(normal)
		centres.append(p + np.linalg.solve(np.array([2 * u, 2 * v, normal]), [u @ u, v @ v, 0]))
	return np.mean(centres, axis=0)


def grip_frame():
	"""The hand bone's axes in bike space with the fist on a bar across the bike: fingers forward over the top, the knuckle row along the bar."""
	lift = math.radians(GRIP_KNUCKLES_UP)
	return np.array([[math.cos(lift), 0, math.sin(lift)], [math.sin(lift), 0, -math.cos(lift)], [0, 1, 0]])


def place(node, position):
	node.translation.x, node.translation.y, node.translation.z = map(float, position)


def build():
	report = json.loads((WORK / 'geometry.json').read_text())
	data = load(TEMPLATE)
	root = data.roots[0]
	root.name = b'bmx'
	joint = {name: find(root, name) for name in ('RotControl', 'Body', 'Crank', 'SteerAlign', 'SteerFL', 'WheelFL', 'WheelRL')}
	assert all(joint.values())
	#a point of the bike in each joint's own frame: rows are the joint's axes in bike space
	axis = np.array(report['steer']['axis'])
	rake = np.array([[axis[2], 0, -axis[0]], [0, 1, 0], axis])
	pivot = np.array(report['steer']['pivot'])
	wheel_f, wheel_r = (np.array(report['wheels'][key]['centre']) for key in ('WheelFL', 'WheelRL'))
	origin = {'Body': np.zeros(3), 'Crank': np.array(report['crank']), 'SteerFL': pivot, 'WheelFL': wheel_f, 'WheelRL': wheel_r}
	frame = {'Body': np.eye(3), 'Crank': np.eye(3), 'SteerFL': rake, 'WheelFL': rake, 'WheelRL': np.eye(3)}

	def local(name, point):
		return (np.asarray(point, dtype=float) - origin[name]) @ frame[name].T

	steer = joint['SteerAlign']
	place(steer, pivot)
	for row in range(3):
		for column in range(3):
			setattr(steer.rotation, f'm_{row + 1}{column + 1}', float(rake[row, column]))
	place(joint['SteerFL'], (0, 0, 0))
	place(joint['Crank'], origin['Crank'])
	place(joint['WheelRL'], wheel_r)
	place(joint['WheelFL'], local('SteerFL', wheel_f))
	for name, point in report['pedals'].items():
		socket = find(root, name)
		assert socket in joint['Crank'].children
		socket.rotation.set_identity()
		place(socket, local('Crank', point))
	#a grip socket is the wrist with the hand bone's rotation, the grip's centre line through the fist
	hand = grip_frame()
	for name, point in report['grips'].items():
		socket = find(root, name)
		assert socket in joint['SteerFL'].children
		place(socket, local('SteerFL', np.array(point) - fist_centre(name[-1]) @ hand))
		for row in range(3):
			for column in range(3):
				setattr(socket.rotation, f'm_{row + 1}{column + 1}', float((rake @ hand[row])[column]))
	#the lamp and the old geometry go, the sockets and emitters stay
	keep = {'Body': (), 'Crank': ('BicyclePedalL', 'BicyclePedalR'),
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
		joint[key].add_child(trishape(SHAPES[key, group['material']], group['material'], rows, group['triangles']))
	pattern, fraction = PUNCTURES['bmx']
	rigs = []
	for key in ('WheelFL', 'WheelRL'):
		wheel = joint[key]
		wheel.add_child(make_node('DrvWheelRest', wheel.translation.as_tuple()))
		tyre = find(wheel, pattern.format(wheel=key))
		radius = max(math.hypot(v.x, v.z) for v in tyre.data.vertices)
		assert abs(radius - report['wheels'][key]['radius']) < 0.01, (key, radius)
		rigs.append(rig_wheel(root, wheel, tyre, radius * fraction, 'DrvTyre'))
	body = root.collision_object.body
	low, high = np.array(report['bounds'])
	#the shorter, lower frame turns and pitches about its axles more readily than the roadster it is rigged on
	template_low, template_high = np.array([-70.25, -15.0, 0.0]), np.array([67.4, 15.0, 79.7])
	length = ((high[0] - low[0]) / (template_high[0] - template_low[0])) ** 2
	height = ((high[2] - low[2]) / (template_high[2] - template_low[2])) ** 2
	body.inertia.m_11 *= height
	body.inertia.m_22 *= length
	body.inertia.m_33 *= length
	body.center.z *= (high[2] - low[2]) / (template_high[2] - template_low[2])
	assert abs(body.mass - MASS) < 1e-3 and body.motion_system == 3 and body.quality_type == 5
	OUTPUT.parent.mkdir(parents=True, exist_ok=True)
	with OUTPUT.open('wb') as stream:
		data.write(stream)
	#the first fit clamps to the template's floor, the second to the bike's own and is the one a refit reproduces
	for _ in range(2):
		check = load(OUTPUT)
		fit_cycle_collision(check.roots[0], 'bmx')
		with OUTPUT.open('wb') as stream:
			check.write(stream)
	assert not fit_cycle_collision(load(OUTPUT).roots[0], 'bmx')
	summary = {key: value for key, value in report.items() if key != 'groups'}
	summary.update(mass=MASS, triangles=triangles, tyres=rigs,
		inertia=[body.inertia.m_11, body.inertia.m_22, body.inertia.m_33], centre_of_mass=body.center.z * 7)
	(OUTPUT.parent / 'build_report.json').write_text(json.dumps(summary, indent='\t') + '\n')
	print('bmx:', triangles, 'triangles ->', OUTPUT.relative_to(ROOT))


if __name__ == '__main__':
	build()
