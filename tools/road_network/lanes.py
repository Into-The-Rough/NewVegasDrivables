import hashlib
import subprocess
import tempfile
from pathlib import Path

import numpy as np

from road_network.corridor import wall_room

ROOT = Path(__file__).resolve().parents[2]
#the runtime sources the lane placement is compiled from
kSources = ('tools/road_network/lane_bodies.cpp', 'src/LaneRoad.cpp', 'src/LaneRoad.h', 'dynamics/RoadCorridor.h', 'src/LaneTraffic.h')
#a body's cross section is measured at points no further apart than this
kBodyStep = 8.0
#dynamics/DriverModel.h KindOf, a class's kind letter for lane_bodies
kKinds = {'motorcycle': 'b', 'horse': 'h', 'car': 'c', 'truck': 't'}


def helper(cache):
	"""lane_bodies built against the runtime's sources, kept under cache by their content"""
	digest = hashlib.sha256(b''.join((ROOT / s).read_bytes() for s in kSources)).hexdigest()[:16]
	exe = Path(cache) / f'lane_bodies-{digest}'
	if not exe.exists():
		Path(cache).mkdir(parents=True, exist_ok=True)
		subprocess.run(['g++', '-std=c++20', '-O2', '-I', str(ROOT), str(ROOT / kSources[0]), str(ROOT / kSources[1]), '-o', str(exe)], check=True)
	return exe


def placed(text, traffic, classes, cache, step=16.0):
	"""each class's lane on a road file's text as the runtime places it, per class name and way: own along samples' forward
	along, centre x y z, heading and the lane's across in the road frame"""
	with tempfile.NamedTemporaryFile('wb', suffix='.txt') as road:
		road.write(text)
		road.flush()
		out = subprocess.run([str(helper(cache)), road.name, f'{traffic:g}', f'{step:g}'] + [f'{half:g}{kKinds[c]}' for c, half in classes],
			capture_output=True, text=True, check=True).stdout
	rows = np.array([[float(v) for v in line.split()] for line in out.splitlines()])
	result = {}
	for c, half in classes:
		for way in (0, 1):
			take = (np.abs(rows[:, 0] - float(f'{half:.1f}')) < .01) & (rows[:, 1] == way)
			result[c, way] = rows[take, 2:]
	return result


def body_room(lane, half, walls, floors):
	"""the room left round a body of the half width at each lane sample to the walls in the band over the floor it stands on"""
	if not len(lane):
		return np.zeros(0)
	right = np.column_stack((np.cos(lane[:, 4]), -np.sin(lane[:, 4])))
	offsets = np.linspace(-half, half, int(np.ceil(2 * half / kBodyStep)) + 1)
	across = lane[:, 5][:, None] + offsets[None, :]
	points = np.stack((lane[:, 1][:, None] + right[:, 0][:, None] * across, lane[:, 2][:, None] + right[:, 1][:, None] * across,
		np.repeat(lane[:, 3][:, None], len(offsets), 1)), -1).reshape(-1, 3)
	return wall_room(points, walls, floors=floors).reshape(len(lane), len(offsets)).min(1)
