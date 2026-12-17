"""Check front collision contraction against retained exterior triangle fragments."""

import hashlib
import io
import subprocess
import sys
from pathlib import Path

import numpy as np
from pyffi.formats.nif import NifFormat as N

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from build_vehicle_onebody import load
from fit_old_rusty_lower_hull import DIRECTORY, MODEL, EXTERIOR, front_profile, fit_front
from fit_sedan_clearance import fit as fit_clearance
from validate_pedestrian_bonnet_collision import occupied


def equations(shape):
	return np.array([[p.x, p.y, p.z, p.w * 7] for p in shape.normals])


def polygon_clip(points, planes):
	for plane in planes:
		if not len(points):
			break
		values = points @ plane[:3] + plane[3]
		if np.all(values <= 0):
			continue
		output = []
		for i, a in enumerate(points):
			j = (i + 1) % len(points)
			if values[i] <= 0:
				output.append(a)
			if values[i] * values[j] < 0:
				output.append(a + (points[j] - a) * values[i] / (values[i] - values[j]))
		points = np.array(output)
	return points


model = load(MODEL)
boundary, planes = front_profile(model.roots[0])
triangles = []
for shape in model.roots[0].tree():
	if not isinstance(shape, N.NiTriBasedGeom) or shape.name.decode() not in EXTERIOR:
		continue
	vertices = shape.get_skin_deformation()[0] if shape.skin_instance else shape.data.vertices
	matrix = np.array(shape.get_transform(model.roots[0]).as_list())
	points = np.array([v.as_list() for v in vertices]) @ matrix[:3, :3] + matrix[3, :3]
	triangles.extend(t for t in points[np.array(shape.data.get_triangles())] if t[:, 0].max() >= boundary)

for suffix, count in (("onebody", 5), ("physproxy", 4)):
	path = DIRECTORY / f"old_rusty_car_{suffix}.nif"
	old = N.Data()
	old.read(io.BytesIO(subprocess.check_output([
		"git", "show", "01f823c2:" + path.relative_to(ROOT).as_posix()], cwd=ROOT)))
	new = load(path)
	a, b = old.roots[0].collision_object.body.shape, new.roots[0].collision_object.body.shape
	assert b.num_sub_shapes == b.num_unknown_ints == count
	assert all(value == 0 for value in b.unknown_ints)
	old_planes, new_planes = [equations(s) for s in a.sub_shapes], [equations(s) for s in b.sub_shapes]
	fragments = 0
	for triangle in triangles:
		for original in old_planes:
			for side in (-1, 1):
				fragment = polygon_clip(triangle, np.vstack((original, [-1, 0, 0, boundary], [0, side, 0, 0], [0, 0, -1, 26.4])))
				if len(fragment) < 3:
					continue
				assert any(np.max(fragment @ p[:, :3].T + p[:, 3]) <= .002 for p in new_planes), "collidable bodywork removed"
				fragments += 1
	assert fragments > 100
	for shape in b.sub_shapes:
		points = np.array([v.as_list()[:3] for v in shape.vertices]) * 7
		assert any(np.max(points @ p[:, :3].T + p[:, 3]) <= .002 for p in old_planes), "hull expanded"
	grid = np.array(np.meshgrid(np.linspace(-221, boundary - .01, 61),
		np.linspace(-81, 81, 29), np.linspace(0, 134, 31), indexing="ij")).reshape(3, -1).T
	expected = occupied(a.sub_shapes, grid) & (grid[:, 2] >= 26.4)
	assert np.array_equal(expected, occupied(b.sub_shapes, grid)), "rear fit changed beyond clearance"
	probe = np.array([[174.111, 46.207, 21.5], [174.111, -46.207, 21.5]])
	assert occupied(a.sub_shapes, probe).all() and not occupied(b.sub_shapes, probe).any()
	assert not fit_front(new, boundary, planes), "repeat fit changed serialized collision"
	assert fit_front(old, boundary, planes), "fresh baseline did not change"
	stream, current = io.BytesIO(), path.read_bytes()
	#replay the original fit on the glazed car
	glazed = N.Data()
	glazed.read(io.BytesIO(subprocess.check_output([
		"git", "show", "373fcc55c:" + path.relative_to(ROOT).as_posix()], cwd=ROOT)))
	glazed.roots[0].collision_object.body.shape = old.roots[0].collision_object.body.shape
	assert fit_clearance(glazed, "old_rusty_car")
	glazed.write(stream)
	assert hashlib.sha256(stream.getvalue()).digest() == hashlib.sha256(current).digest(), "build not reproducible"
	print(f"PASS {suffix}: {fragments} exterior fragments retained above floor, rear clipped to 26.4, front void removed, repeatable fit")
