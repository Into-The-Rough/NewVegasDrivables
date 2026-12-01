"""Fit the motorcycle's rigid collision to its solid visible parts."""

import argparse
import io
import json
from pathlib import Path

import numpy as np
from scipy.spatial import ConvexHull, HalfspaceIntersection
from pyffi.formats.nif import NifFormat as N
from build_vehicle_onebody import ROOT, load, body_summary
from build_phys_proxy import convex_shape
from make_esp import write_atomic


DIRECTORY = ROOT / "mod/meshes/drivables/motorcycle"
MODELS = (DIRECTORY / "motorcycle_onebody.nif", DIRECTORY / "motorcycle_physproxy.nif")
EXCLUDED = {b"HeadlightConeL", b"StandDownSteel", b"StandDownFoot"}
FLOOR = 20.0
TOLERANCE = 3.0
MAX_VERTICES = 64


def visible_points(root):
	parts = []
	for shape in root.tree():
		if not isinstance(shape, N.NiTriShape) or shape.name in EXCLUDED:
			continue
		assert shape.data is not None
		matrix = np.array(shape.get_transform(root).as_list())
		posed = shape.get_skin_deformation()[0] if shape.skin_instance else shape.data.vertices
		vertices = np.array([v.as_list() for v in posed])
		parts.append(vertices @ matrix[:3, :3] + matrix[3, :3])
	assert parts
	return np.vstack(parts)


def envelope(root):
	points = visible_points(root)
	assert np.isfinite(points).all()
	#the springs own the road contact below the existing chassis floor
	points[:, 2] = np.maximum(points[:, 2], FLOOR)
	return bounded_hull(points)


def bounded_hull(points):
	planes = ConvexHull(points).equations
	low, high = points.min(axis=0), points.max(axis=0)
	constraints = np.column_stack((np.vstack((np.eye(3), -np.eye(3))), np.r_[-high, low]))
	interior = points.mean(axis=0)
	for _ in range(MAX_VERTICES):
		hull = HalfspaceIntersection(constraints, interior).intersections
		assert len(hull) <= MAX_VERTICES, "collision fit exceeded its vertex budget"
		distance = hull @ planes[:, :3].T + planes[:, 3]
		index = np.unravel_index(np.argmax(distance), distance.shape)
		if distance[index] <= TOLERANCE:
			assert len(hull) <= MAX_VERTICES
			return hull
		constraints = np.vstack((constraints, planes[index[1]]))
	raise ValueError("collision fit did not converge")


def fit(body, points):
	assert isinstance(body.shape, N.bhkConvexVerticesShape)
	before = body_summary(body)
	before.pop("hull")
	shape, _, _ = convex_shape(points, body.shape.material.material)
	shape.radius = body.shape.radius
	if shape.get_hash() == body.shape.get_hash():
		return False
	body.shape = shape
	after = body_summary(body)
	after.pop("hull")
	assert before == after
	return True


def main():
	parser = argparse.ArgumentParser(description=__doc__)
	parser.add_argument("--check", action="store_true")
	parser.add_argument("--report", type=Path)
	args = parser.parse_args()
	points = envelope(load(MODELS[0]).roots[0])
	report = []
	for path in MODELS:
		model = load(path)
		changed = fit(model.roots[0].collision_object.body, points)
		if args.check:
			assert not changed, f"{path.name} needs its collision fitted"
		elif changed:
			stream = io.BytesIO()
			model.write(stream)
			check = N.Data()
			check.read(io.BytesIO(stream.getvalue()))
			assert not fit(check.roots[0].collision_object.body, points)
			write_atomic(path, stream.getvalue())
		report.append(dict(model=path.name, changed=changed, vertices=len(points),
			minimum=points.min(axis=0).tolist(), maximum=points.max(axis=0).tolist()))
	if args.report:
		args.report.write_text(json.dumps(report, indent=2) + "\n")
	print(json.dumps(report))


if __name__ == "__main__":
	main()
