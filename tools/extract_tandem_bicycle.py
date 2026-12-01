#!/usr/bin/env python3
"""Read the Tandem Bicycle FBX into Drivables axes, rig groups and control points, cut to a game budget."""
import json
import math
import subprocess
import tempfile
import zipfile
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'assets/source/tandem-bicycle/source.zip'
WORK = ROOT / 'assets/work/tandem-bicycle'
BLENDER = Path('/mnt/c/Program Files/Blender Foundation/Blender 5.2/blender.exe')
FBX = 'source/tandem bicycle_low.fbx'
#game units per source unit, the wheel matches the rusty bicycle's 24.5
SCALE = 22.5
#CycleContact::Sample reads each foot's stroke off the rusty bicycle's left pedal at rest
REST_LEFT_PEDAL = (10.1670008, -8.6706724)
#share of each part's triangles kept, a part not named keeps DEFAULT_CUT, a small one keeps all
DEFAULT_CUT = 0.25
SMALL = 200
CUTS = {
	'NurbsPath.010': 0.12, 'NurbsPath.011': 0.12, 'Circle': 0.15, 'Circle.001': 0.15,
	'rear_wheel_joint_2_low.001': 0.15, 'rear_wheel_joint_2_low.002': 0.15,
	'Gear.001': 0.2, 'Gear.002': 0.2, 'Gear.003': 0.2, 'Gear.004': 0.2,
	'Cylinder.013': 0.2, 'Cylinder.014': 0.2, 'Cylinder.015': 0.2,
	'tyre_rear_low': 0.4, 'Cylinder.008': 0.4, 'Cylinder.004': 0.35, 'Cylinder.007': 0.35,
	'Cylinder.024': 1.0, 'Cylinder.035': 1.0, 'Cylinder': 0.35,
}
JOINTS = {
	'Crank': ('pedal_low', 'pedal_low.001', 'pedal_rod_low', 'pedal_rod_low.001', 'chain_rod_low', 'Gear.001', 'Cylinder.013'),
	'StokerCrank': ('pedal_low.002', 'pedal_low.003', 'pedal_rod_low.002', 'pedal_rod_low.003', 'chain_rod_low.001',
		'Gear.002', 'Gear.003', 'Cylinder.014', 'Cylinder.015'),
	'WheelFL': ('tyre_rear_low', 'Cylinder.004', 'Cylinder.035', 'rear_wheel_joint_low.002', 'rear_wheel_joint_2_low.002'),
	'WheelRL': ('Cylinder.008', 'Cylinder.007', 'Cylinder.024', 'rear_wheel_joint_low.001', 'rear_wheel_joint_2_low.001', 'Gear.004'),
	'SteerFL': ('NurbsPath', 'Cylinder.012', 'Tee Joint.001', 'Cylinder.017', 'Cylinder.003', 'NurbsPath.001',
		'NurbsPath.005', 'NurbsPath.004', 'Cylinder.011', 'Cylinder.002', 'Cylinder.006'),
}
#the tyres, the head tube, the two cranks' pedals and grips by the side they sit on
TYRES = {'WheelFL': 'tyre_rear_low', 'WheelRL': 'Cylinder.008'}
HEAD = 'Tee Joint'
CRANKS = {'Crank': ('chain_rod_low', 'pedal_low.001', 'pedal_low'),
	'StokerCrank': ('chain_rod_low.001', 'pedal_low.002', 'pedal_low.003')}
GRIPS = {'Bicycle': 'Cylinder.012', 'Stoker': 'Cylinder.019'}
SADDLES = {'captain': 'seat', 'stoker': 'seat.001'}


def win(path):
	return subprocess.check_output(['wslpath', '-w', str(path)], text=True).strip()


def dump(cut):
	"""The FBX through Blender, every part cut by its share, in source space."""
	with tempfile.TemporaryDirectory(dir=WORK) as folder:
		folder = Path(folder)
		with zipfile.ZipFile(SOURCE) as archive:
			(folder / 'model.fbx').write_bytes(archive.read(FBX))
		(folder / 'cuts.json').write_text(json.dumps(cut))
		subprocess.run([str(BLENDER), '-b', '--factory-startup', '--python', win(ROOT / 'tools/dump_tandem_fbx.py'), '--',
			win(folder / 'model.fbx'), win(folder / 'cuts.json'), win(folder / 'parts.json')],
			check=True, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL)
		parts = json.loads((folder / 'parts.json').read_text())
	return {name: dict(rows=np.array(part['rows'], dtype=float), t=np.array(part['triangles'], dtype=int))
		for name, part in parts.items()}


def centre(points):
	return (points.min(axis=0) + points.max(axis=0)) / 2


def main():
	WORK.mkdir(parents=True, exist_ok=True)
	full = dump({})
	cut = {name: (1.0 if len(part['t']) <= SMALL else CUTS.get(name, DEFAULT_CUT)) for name, part in full.items()}
	parts = dump(cut)
	assert set(parts) == set(full)
	grouped = {name for names in JOINTS.values() for name in names}
	assert grouped <= set(parts), grouped - set(parts)
	#measurements come from the uncut source, the cut only changes what is drawn
	source = {name: part['rows'][:, :3] for name, part in full.items()}
	axle = {key: centre(source[name]) for key, name in TYRES.items()}
	radius = {key: float(np.hypot(*(source[name][:, 1:] - axle[key][1:]).T).max()) for key, name in TYRES.items()}
	assert abs(axle['WheelFL'][2] - axle['WheelRL'][2]) < 1e-3 and abs(radius['WheelFL'] - radius['WheelRL']) < 1e-3
	middle = (axle['WheelFL'][1] + axle['WheelRL'][1]) / 2
	ground = axle['WheelFL'][2] - radius['WheelFL']

	#front is -y, up is z, so +x is the rider's left: game x forward, y left, z up
	def game(points):
		points = np.asarray(points, dtype=float)
		return np.stack(((middle - points[..., 1]) * SCALE, points[..., 0] * SCALE, (points[..., 2] - ground) * SCALE), axis=-1)

	def turn(vectors):
		vectors = np.asarray(vectors, dtype=float)
		return np.stack((-vectors[..., 1], vectors[..., 0], vectors[..., 2]), axis=-1)

	#each crank turned about its axle to the rest phase the rider reads, its left pedal there
	phases = {}
	for joint, (spindle, left, _) in CRANKS.items():
		pivot = game(centre(source[spindle]))
		arm = game(centre(source[left])) - pivot
		swing = math.atan2(REST_LEFT_PEDAL[1], REST_LEFT_PEDAL[0]) - math.atan2(arm[2], arm[0])
		phases[joint] = (pivot, swing)

	def crank_turn(joint, points, vectors=False):
		pivot, swing = phases[joint]
		c, s = math.cos(swing), math.sin(swing)
		out = np.array(points, dtype=float)
		x, z = (out[..., 0], out[..., 2]) if vectors else (out[..., 0] - pivot[0], out[..., 2] - pivot[2])
		rx, rz = c * x - s * z, s * x + c * z
		out[..., 0], out[..., 2] = (rx, rz) if vectors else (rx + pivot[0], rz + pivot[2])
		return out

	owner = {name: joint for joint, names in JOINTS.items() for name in names}
	groups = {}
	for name, part in sorted(parts.items()):
		joint = owner.get(name, 'Body')
		rows = part['rows']
		points, normals = game(rows[:, :3]), turn(rows[:, 3:6])
		if joint in phases:
			points, normals = crank_turn(joint, points), crank_turn(joint, normals, True)
		normals /= np.linalg.norm(normals, axis=1, keepdims=True)
		block = np.concatenate((points, normals, np.stack((rows[:, 6], 1 - rows[:, 7]), axis=1)), axis=1)
		group = groups.setdefault(joint, dict(rows=[], triangles=[], count=0, parts=[]))
		group['rows'].append(block)
		group['triangles'].append(part['t'] + group['count'])
		group['count'] += len(block)
		group['parts'].append(name)

	#the head tube's long axis, upward, through the middle of its lower section
	head = source[HEAD]
	centred = head - head.mean(axis=0)
	axis = np.linalg.svd(centred)[2][0]
	axis = axis if axis[2] > 0 else -axis
	low = head[(head[:, 2] > 0.25) & (head[:, 2] < 0.45)]
	steer_axis = turn(axis)
	steer_axis[1] = 0.0
	steer_axis /= np.linalg.norm(steer_axis)
	pivot = game(np.array([0.0, centre(low)[1], centre(low)[2]]))

	pedals = {}
	for joint, (spindle, left, right) in CRANKS.items():
		prefix = 'Bicycle' if joint == 'Crank' else 'Stoker'
		pedals[prefix + 'PedalL'] = crank_turn(joint, game(centre(source[left]))).tolist()
		pedals[prefix + 'PedalR'] = crank_turn(joint, game(centre(source[right]))).tolist()
	grips = {}
	for prefix, name in GRIPS.items():
		for side, letter in ((1, 'L'), (-1, 'R')):
			end = source[name][source[name][:, 0] * side > 0]
			along = np.linalg.svd(end - end.mean(axis=0))[2][0]
			along = turn(along)
			along = along if along[0] > 0 else -along
			grips[prefix + 'Grip' + letter] = dict(centre=game(centre(end)).tolist(), along=along.tolist())
	saddles = {}
	for seat, name in SADDLES.items():
		points = game(source[name])
		#the rider sits on the saddle's widest stretch, the raised cantle behind it is a backrest
		width = [(np.ptp(points[(points[:, 0] >= x) & (points[:, 0] < x + 2.25), 1]), x)
			for x in np.arange(points[:, 0].min(), points[:, 0].max() - 2.25, 0.5)]
		x = max(width)[1] + 1.125
		band = points[np.abs(points[:, 0] - x) < 2.25]
		saddles[seat] = dict(sit=[float(x), 0.0, float(band[:, 2].max())], top=float(points[:, 2].max()),
			front=float(points[:, 0].max()), back=float(points[:, 0].min()))

	everything = np.concatenate([g['rows'][i][:, :3] for g in groups.values() for i in range(len(g['rows']))])
	report = dict(
		scale=SCALE,
		wheels={key: dict(centre=game(axle[key]).tolist(), radius=radius[key] * SCALE) for key in TYRES},
		cranks={joint: dict(centre=pivot_.tolist(), turned=math.degrees(swing)) for joint, (pivot_, swing) in phases.items()},
		steer=dict(pivot=pivot.tolist(), axis=steer_axis.tolist()),
		pedals=pedals, grips=grips, saddles=saddles,
		bounds=[everything.min(axis=0).tolist(), everything.max(axis=0).tolist()],
		source_triangles=sum(len(p['t']) for p in full.values()),
		groups=[],
	)
	geometry = dict(report, groups=[])
	for joint, group in sorted(groups.items()):
		rows, triangles = np.concatenate(group['rows']), np.concatenate(group['triangles'])
		assert len(rows) < 65536 and triangles.max() < len(rows)
		report['groups'].append(dict(joint=joint, vertices=len(rows), triangles=len(triangles), parts=group['parts']))
		geometry['groups'].append(dict(joint=joint, rows=rows.round(6).tolist(), triangles=triangles.tolist()))
	(WORK / 'geometry.json').write_text(json.dumps(geometry))
	(WORK / 'extract_report.json').write_text(json.dumps(report, indent='\t') + '\n')
	print(json.dumps({key: value for key, value in report.items() if key != 'groups'}, indent=1))
	for group in report['groups']:
		print(group['joint'], group['vertices'], 'vertices', group['triangles'], 'triangles')
	print(sum(g['triangles'] for g in report['groups']), 'of', report['source_triangles'], 'triangles kept')


if __name__ == '__main__':
	main()
