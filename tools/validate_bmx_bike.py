#!/usr/bin/env python3
"""Check the BMX bike's built model, textures, record, profile and skatepark berth against each other."""
import configparser
import json
import math
import os
import struct
import sys
from pathlib import Path

if os.environ.get('PYTHONHASHSEED') != '0':
	os.execve(sys.executable, [sys.executable] + sys.argv, dict(os.environ, PYTHONHASHSEED='0'))

from pyffi.formats.nif import NifFormat as N
from build_vehicle_onebody import load
from build_fleet_punctures import selected
from build_truck_puncture import validate_wheel
from fit_cycle_collision import fit as fit_cycle_collision
from make_esp import manifest_records
from add_arena_loans import BMX, BMX_BASE
from build_bmx_bike import fist_centre

ROOT = Path(__file__).resolve().parents[1]
MODEL = ROOT / 'mod/meshes/drivables/bmx/bmx_onebody.nif'
SECTION = 'Vehicle63'
SHAPES = {'BmxFrame': 'Body', 'BmxSaddle': 'Body', 'BmxChain': 'Body', 'BmxCrank': 'Crank', 'BmxSteering': 'SteerFL',
	'WheelFL_Geometry': 'WheelFL', 'WheelRL_Geometry': 'WheelRL', 'WheelRL_Hub': 'WheelRL'}
SOURCE_TRIANGLES = 32422


def world(node, root):
	return [float(v) for v in node.get_transform(root).as_list()[3][:3]]


def near(a, b, tolerance=0.02):
	return all(abs(x - y) <= tolerance for x, y in zip(a, b))


def main():
	report = json.loads((MODEL.parent / 'build_report.json').read_text())
	root = load(MODEL).roots[0]
	assert isinstance(root, N.BSFadeNode) and root.name == b'bmx'
	nodes = {}
	for block in root.tree():
		if isinstance(block, N.NiAVObject) and block.name:
			assert block.name not in nodes or block.name.startswith(b'DrvTyre') or block.name == b'DrvWheelRest', block.name
			nodes.setdefault(block.name.decode(), block)
	for name in ('Bip01', 'Base', 'RotControl', 'BodyAdjust', 'Body', 'Crank', 'SteerAlign', 'SteerFL', 'WheelFL', 'WheelRL', 'Rider',
			'BicycleGripL', 'BicycleGripR', 'BicyclePedalL', 'BicyclePedalR', 'TireSmokeFL', 'TireDustFL', 'TireSmokeRL', 'TireDustRL'):
		assert name in nodes, name
	assert 'HeadlightL' not in nodes
	for name in ('Base', 'RotControl', 'BodyAdjust', 'Body'):
		assert near(world(nodes[name], root), (0, 0, 0), 1e-4)
	for name, centre in ((key, value['centre']) for key, value in report['wheels'].items()):
		assert near(world(nodes[name], root), centre), name
	assert near(world(nodes['Crank'], root), report['crank'])
	for name, point in report['pedals'].items():
		assert near(world(nodes[name], root), point), name
	#a grip socket is a wrist: the fist it carries closes on the grip's centre line, the knuckle row along the bar,
	#the fingers over the top and forward, the wrist behind the bar
	for name, point in report['grips'].items():
		socket = nodes[name].get_transform(root)
		axes = [[getattr(socket, f'm_{row + 1}{column + 1}') for column in range(3)] for row in range(3)]
		wrist = world(nodes[name], root)
		centre = fist_centre(name[-1])
		hole = [wrist[i] + sum(centre[axis] * axes[axis][i] for axis in range(3)) for i in range(3)]
		assert near(hole, point, 1e-3), name
		assert near(axes[2], (0, 1, 0), 1e-4) and axes[0][0] > 0.9 and axes[1][2] < -0.9, name
		determinant = sum(axes[0][i] * (axes[1][(i + 1) % 3] * axes[2][(i + 2) % 3] - axes[1][(i + 2) % 3] * axes[2][(i + 1) % 3]) for i in range(3))
		assert abs(determinant - 1) < 1e-4 and wrist[0] < point[0] - 3, name
	assert nodes['BicycleGripL'] in nodes['SteerFL'].children and nodes['BicycleGripR'] in nodes['SteerFL'].children
	assert nodes['BicyclePedalL'] in nodes['Crank'].children and nodes['BicyclePedalR'] in nodes['Crank'].children
	#the left pedal leads and the two stand opposite on one arm length, as the rider's stroke model reads them
	crank = report['crank']
	left = [a - b for a, b in zip(report['pedals']['BicyclePedalL'], crank)]
	right = [a - b for a, b in zip(report['pedals']['BicyclePedalR'], crank)]
	assert left[1] > 0 > right[1] and abs(math.hypot(left[0], left[2]) - math.hypot(right[0], right[2])) < 0.01
	assert abs(left[0] + right[0]) < 0.01 and abs(left[2] + right[2]) < 0.01
	assert abs(math.degrees(math.atan2(left[2], left[0])) + 40.46) < 0.1
	#the steering axis runs up the head tube
	rotation = nodes['SteerAlign'].rotation
	assert near((rotation.m_31, rotation.m_32, rotation.m_33), report['steer']['axis'], 1e-4)
	triangles = 0
	for block in root.tree():
		if not isinstance(block, N.NiTriShape):
			continue
		name = block.name.decode()
		owner = nodes[SHAPES[name]]
		assert any(child is block for child in owner.tree()), name
		assert block.data.num_vertices and len(block.data.tangents) == block.data.num_vertices, name + ' needs tangents'
		assert bool(block.skin_instance) == name.endswith('_Geometry'), name
		shader = next(p for p in block.properties if isinstance(p, N.BSShaderPPLightingProperty))
		assert bool(shader.shader_flags.sf_skinned) == bool(block.skin_instance), name
		for slot in (0, 1):
			texture = shader.texture_set.textures[slot].decode()
			assert texture.startswith('textures\\drivables\\bmx\\bmx_'), texture
			header = (ROOT / 'mod' / texture.replace('\\', '/')).read_bytes()[:128]
			height, width = struct.unpack_from('<II', header, 12)
			mips = struct.unpack_from('<I', header, 28)[0]
			assert width == height and width in (512, 1024) and mips == width.bit_length()
			assert header[84:88] == (b'DXT1', b'DXT5')[slot]
		triangles += block.data.num_triangles
	assert triangles == SOURCE_TRIANGLES == report['triangles']
	rigs = [validate_wheel(wheel, shape, prefix) for wheel, shape, _, prefix, _ in selected(root, 'bmx')]
	assert len(rigs) == 2 and all(abs(rig['radius'] - report['wheels'][rig['wheel']]['radius']) < 0.01 for rig in rigs)
	body = root.collision_object.body
	assert abs(body.mass - report['mass']) < 1e-3 and body.motion_system == 3 and body.quality_type == 5
	assert body.havok_col_filter.layer == 35 and not fit_cycle_collision(root, 'bmx')
	low = min(v.z for shape in body.shape.sub_shapes for v in shape.vertices) * 7
	assert low >= 11.99, 'hull must clear a 12-unit lip below the frame'

	config = configparser.ConfigParser(strict=False, interpolation=None)
	config.optionxform = str
	config.read(ROOT / 'config/NewVegasDrivables.ini', encoding='utf-8')
	profile = config[SECTION]
	assert profile['sForm'] == f'New Vegas Drivables.esm|{BMX_BASE & 0xFFFFFF:06X}'
	radius = report['wheels']['WheelFL']['radius']
	assert abs(profile.getfloat('wheelRadiusUnitF') - radius) < 0.01 and abs(profile.getfloat('wheelRadiusUnitR') - radius) < 0.01
	front = report['wheels']['WheelFL']['centre'][0]
	rear = report['wheels']['WheelRL']['centre'][0]
	assert abs(profile.getfloat('fDynamicsFrontDistance') - front) < 0.01 and abs(profile.getfloat('fDynamicsRearDistance') + rear) < 0.01
	assert abs(profile.getfloat('fProbeFrontPosX') - front) < 0.01 and abs(profile.getfloat('fProbeRearPosX') - rear) < 0.01
	assert abs(profile.getfloat('fMass') - report['mass']) < 1e-3
	assert profile.getint('bBicycle') == 1 and profile.getint('bBicycleAnimPack') == 1 and profile.getint('bOneBody') == 1
	assert profile.getfloat('fBicycleStandRise') > 0 and 'iHeadlamps' not in profile and 'sTrafficGroup' not in profile
	#the seated pelvis rides 5.8 over the saddle top as on the rusty bicycle, the pack pelvis is 67.8 over its root
	seat = profile.getfloat('fRiderZOffset') + profile.getfloat('fBicycleAnimZ') + 67.8
	assert abs(seat - report['saddle']['top'] - 5.8) < 2.0, seat

	manifest = json.loads((ROOT / 'tools/esp_manifest.json').read_text())
	records = {int(r['form_id'], 16): r for r in manifest_records(manifest)}
	hull = records[BMX_BASE]
	subs = {entry['type']: entry for entry in hull['subrecords']}
	assert hull['signature'] == 'CONT' and hull['editor_id'] == 'DrvBmxBike'
	assert subs['MODL']['text'] == 'drivables\\bmx\\bmx_onebody.nif\0' and 'SCRI' in subs
	blob = (ROOT / 'dist/world_blobs/thunderdome_WRLD.bin').read_bytes()
	at = blob.find(b'TDSkateparkBmxREF\0')
	assert at > 0 and blob.count(b'TDSkateparkBmxREF\0') == 1
	assert struct.unpack_from('<I', blob, at - 30 + 12)[0] == BMX
	print(f'PASS bmx: {triangles} triangles, rider sockets on the bars and pedals, two tyre rigs, profile and record agree, berth in the skatepark')


if __name__ == '__main__':
	main()
