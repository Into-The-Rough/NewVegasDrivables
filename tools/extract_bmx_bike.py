#!/usr/bin/env python3
"""Read the BMX Bike Collada source into Drivables axes, rig groups and control points."""
import io
import json
import math
import xml.etree.ElementTree as ET
import zipfile
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'assets/source/bmx-bike/source.zip'
WORK = ROOT / 'assets/work/bmx-bike'
NS = '{http://www.collada.org/2005/11/COLLADASchema}'
#a fifth over the 0.225 of a true 20 inch wheel, the game's rider is cramped on a life-size frame
SCALE = 0.27
#CycleContact::Sample reads each foot's stroke off the rusty bicycle's left pedal at rest
REST_LEFT_PEDAL = (10.1670008, -8.6706724)
#the stretched arm keeps its spindle boss, source units from the axle
CRANK_BOSS = 8.0
PARTS = {
	'Cylinder': ('Body', 'base'), 'Cylinder.001': ('Body', 'base'), 'Cylinder.002': ('Body', 'base'),
	'Cylinder.003': ('Body', 'base'), 'Cylinder.007': ('Body', 'base'), 'Cylinder.008': ('Body', 'base'),
	'Cube': ('Body', 'saddle'), 'Cube.004': ('Body', 'chain'),
	'Cylinder.004': ('SteerFL', 'base'), 'Cylinder.011': ('SteerFL', 'base'), 'Cube.005': ('SteerFL', 'base'),
	'Cylinder.006': ('WheelFL', 'wheels'), 'Cube.002': ('WheelFL', 'wheels'), 'Cube.003': ('WheelFL', 'wheels'),
	'Cylinder.005': ('WheelRL', 'wheels'), 'Cube.013': ('WheelRL', 'wheels'), 'Cube.001': ('WheelRL', 'wheels'),
	'Cylinder.010': ('WheelRL', 'pedals'),
	'Cylinder.009': ('Crank', 'pedals'), 'Cube.006': ('Crank', 'pedals'), 'Cube.007': ('Crank', 'pedals'),
}
MATERIALS = {'Base': 'base', 'wheels': 'wheels', 'chair': 'saddle', 'chain': 'chain', 'pedals': 'pedals'}


def read_parts():
	with zipfile.ZipFile(SOURCE) as outer:
		with zipfile.ZipFile(io.BytesIO(outer.read('source/model.zip'))) as inner:
			scene = ET.fromstring(inner.read('model/model.dae'))
	assert scene.findtext(f'{NS}asset/{NS}up_axis') == 'Y_UP'
	meshes = {}
	for geometry in scene.iter(NS + 'geometry'):
		mesh = geometry.find(NS + 'mesh')
		sources = {}
		for source in mesh.findall(NS + 'source'):
			stride = int(source.find(f'{NS}technique_common/{NS}accessor').get('stride'))
			sources[source.get('id')] = np.array(source.find(NS + 'float_array').text.split(), dtype=float).reshape(-1, stride)
		faces = mesh.find(NS + 'polylist')
		inputs = {item.get('semantic'): (int(item.get('offset')), item.get('source')[1:]) for item in faces.findall(NS + 'input')}
		assert set(faces.find(NS + 'vcount').text.split()) == {'3'}
		index = np.array(faces.find(NS + 'p').text.split(), dtype=int).reshape(-1, max(o for o, _ in inputs.values()) + 1)
		corner = index[:, inputs['VERTEX'][0]]
		#every attribute shares the position index, so a vertex row is one source row
		assert all((index[:, offset] == corner).all() for offset, _ in inputs.values())
		position = sources[mesh.find(f'{NS}vertices/{NS}input').get('source')[1:]]
		normal, uv = sources[inputs['NORMAL'][1]], sources[inputs['TEXCOORD'][1]]
		assert len(position) == len(normal) == len(uv)
		meshes[geometry.get('id')] = position, normal, uv[:, :2], corner.reshape(-1, 3)
	parts = {}
	for node in scene.iter(NS + 'node'):
		instance = node.find(NS + 'instance_geometry')
		if instance is None:
			continue
		matrix = np.array(node.find(NS + 'matrix').text.split(), dtype=float).reshape(4, 4)
		linear = matrix[:3, :3]
		scale = np.linalg.norm(linear, axis=0)
		assert np.allclose(scale, scale[0], rtol=1e-4) and np.linalg.det(linear) > 0
		position, normal, uv, triangles = meshes[instance.get('url')[1:]]
		material = MATERIALS[instance.find(f'.//{NS}instance_material').get('target')[1:]]
		name = node.get('name')
		assert PARTS[name][1] == material, name
		parts[name] = dict(p=position @ linear.T + matrix[:3, 3], n=normal @ (linear / scale[0]).T, uv=uv.copy(),
			t=triangles.copy(), origin=matrix[:3, 3].copy(), linear=linear / scale[0])
	assert set(parts) == set(PARTS)
	return parts


def centre(points):
	return (points.min(axis=0) + points.max(axis=0)) / 2


def turn(angle):
	c, s = math.cos(angle), math.sin(angle)
	return np.array([[c, -s], [s, c]])


def true_wheels(parts):
	"""Put each wheel's spokes and hub on its rim's axle and match the rear tyre to the front."""
	front, rear = parts['Cylinder.006'], parts['Cylinder.005']
	axle_f, axle_r = front['origin'][:2].copy(), rear['origin'][:2].copy()
	assert abs(axle_f[1] - axle_r[1]) < 1e-3
	radius_f = np.hypot(*(front['p'][:, :2] - axle_f).T).max()
	radius_r = np.hypot(*(rear['p'][:, :2] - axle_r).T).max()
	for name, axle in (('Cube.002', axle_f), ('Cube.003', axle_f), ('Cube.013', axle_r), ('Cube.001', axle_r)):
		parts[name]['p'][:, :2] += axle - centre(parts[name]['p'])[:2]
	hub = parts['Cylinder.010']
	hub_was = centre(hub['p'])[:2]
	hub['p'][:, :2] += axle_r - hub_was
	grow = radius_f / radius_r
	for name in ('Cylinder.005', 'Cube.013', 'Cube.001'):
		points = parts[name]['p']
		points[:, :2] = axle_r + (points[:, :2] - axle_r) * grow
		points[:, 2] *= grow
	return axle_f, axle_r, radius_f, hub_was, grow


def true_crank(parts):
	"""Make the two crank arms one length and opposite, then turn the crank to the rest phase the rider reads."""
	crank, right, left = parts['Cylinder.009'], parts['Cube.006'], parts['Cube.007']
	ring = crank['p'][(crank['p'][:, 2] > 12.0) & (crank['p'][:, 2] < 13.75)]
	axle = centre(ring)[:2]
	assert np.allclose(axle, (-33.8, -42.5), atol=0.6), axle
	to_right, to_left = centre(right['p'])[:2] - axle, centre(left['p'])[:2] - axle
	length_r, length_l = np.linalg.norm(to_right), np.linalg.norm(to_left)
	unit_r, unit_l = to_right / length_r, to_left / length_l
	swing = turn(math.atan2(-unit_r[1], -unit_r[0]) - math.atan2(unit_l[1], unit_l[0]))
	stretch = (length_r - CRANK_BOSS) / (length_l - CRANK_BOSS)
	arm = crank['p'][:, 2] < -CRANK_BOSS
	offset = crank['p'][arm, :2] - axle
	along = offset @ unit_l
	across = offset - np.outer(along, unit_l)
	longer = np.where(along > CRANK_BOSS, CRANK_BOSS + (along - CRANK_BOSS) * stretch, along)
	crank['p'][arm, :2] = axle + (np.outer(longer, unit_l) + across) @ swing.T
	crank['n'][arm, :2] = crank['n'][arm, :2] @ swing.T
	pedal = centre(left['p'])[:2]
	left['p'][:, :2] = axle - length_r * unit_r + (left['p'][:, :2] - pedal) @ swing.T
	left['n'][:, :2] = left['n'][:, :2] @ swing.T
	phase = turn(math.atan2(REST_LEFT_PEDAL[1], REST_LEFT_PEDAL[0]) - math.atan2(-unit_r[1], -unit_r[0]))
	for part in (crank, right, left):
		part['p'][:, :2] = axle + (part['p'][:, :2] - axle) @ phase.T
		part['n'][:, :2] = part['n'][:, :2] @ phase.T
	return axle, length_r, length_l


def extract():
	parts = read_parts()
	axle_f, axle_r, radius, hub_was, grow = true_wheels(parts)
	crank, arm, short_arm = true_crank(parts)
	#the chain ran to the hub's old centre, it leans with the hub about the chainring
	chain = parts['Cube.004']['p']
	chain[:, 1] += (axle_r[1] - hub_was[1]) * (chain[:, 0] - crank[0]) / (hub_was[0] - crank[0])
	origin = (axle_f[0] + axle_r[0]) / 2
	ground = axle_f[1] - radius

	def point(x, y, z=0.0):
		return [(x - origin) * SCALE, -z * SCALE, (y - ground) * SCALE]

	def game(points):
		return np.stack(((points[:, 0] - origin) * SCALE, -points[:, 2] * SCALE, (points[:, 1] - ground) * SCALE), axis=1)

	groups = {}
	for name, part in parts.items():
		normal = part['n'] / np.linalg.norm(part['n'], axis=1, keepdims=True)
		rows = np.concatenate((game(part['p']), np.stack((normal[:, 0], -normal[:, 2], normal[:, 1]), axis=1),
			np.stack((part['uv'][:, 0], 1 - part['uv'][:, 1]), axis=1)), axis=1)
		group = groups.setdefault(PARTS[name], dict(rows=[], triangles=[], count=0))
		group['rows'].append(rows)
		group['triangles'].append(part['t'] + group['count'])
		group['count'] += len(rows)
	head = parts['Cylinder.002']
	steer_axis = head['linear'][:, 2]
	assert abs(steer_axis[2]) < 1e-3 and steer_axis[1] > 0.9
	bars = parts['Cylinder.011']['p']
	grips = {}
	for side, name in ((-1, 'BicycleGripL'), (1, 'BicycleGripR')):
		end = bars[bars[:, 2] * side > 85.0]
		grips[name] = point(*centre(end))
	saddle = parts['Cube']['p']
	seat = saddle[saddle[:, 1] > saddle[:, 1].max() - 6.0]
	everything = np.concatenate([game(part['p']) for part in parts.values()])
	report = dict(
		scale=SCALE,
		wheels=dict(WheelFL=dict(centre=point(*axle_f), radius=radius * SCALE),
			WheelRL=dict(centre=point(*axle_r), radius=radius * SCALE)),
		crank=point(*crank), crank_arm=arm * SCALE, source_arms=[arm * SCALE, short_arm * SCALE],
		rear_wheel_scale=grow, rear_hub_moved=[float(v) * SCALE for v in axle_r - hub_was],
		steer=dict(pivot=point(*head['origin'][:2]), axis=[float(steer_axis[0]), 0.0, float(steer_axis[1])]),
		grips=grips,
		pedals=dict(BicyclePedalL=point(*centre(parts['Cube.007']['p'])), BicyclePedalR=point(*centre(parts['Cube.006']['p']))),
		saddle=dict(top=float((seat[:, 1].max() - ground) * SCALE), centre=point(*centre(seat))[:2]),
		bounds=[everything.min(axis=0).tolist(), everything.max(axis=0).tolist()],
		groups=[],
	)
	geometry = dict(report, groups=[])
	for (joint, material), group in sorted(groups.items()):
		rows, triangles = np.concatenate(group['rows']), np.concatenate(group['triangles'])
		assert len(rows) < 65536 and triangles.max() < len(rows)
		report['groups'].append(dict(joint=joint, material=material, vertices=len(rows), triangles=len(triangles)))
		geometry['groups'].append(dict(joint=joint, material=material, rows=rows.round(6).tolist(), triangles=triangles.tolist()))
	return report, geometry


def main():
	report, geometry = extract()
	WORK.mkdir(parents=True, exist_ok=True)
	(WORK / 'geometry.json').write_text(json.dumps(geometry))
	(WORK / 'extract_report.json').write_text(json.dumps(report, indent='\t') + '\n')
	print(json.dumps({key: value for key, value in report.items() if key != 'groups'}, indent=1))
	print(sum(g['triangles'] for g in report['groups']), 'triangles in', len(report['groups']), 'groups')


if __name__ == '__main__':
	main()
