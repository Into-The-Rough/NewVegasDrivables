"""Fit the sedan's box-derived lower corners to its closed exterior."""

import argparse
import io
import json
from pathlib import Path

import numpy as np
from scipy.optimize import linprog
from scipy.spatial import ConvexHull, HalfspaceIntersection
from pyffi.formats.nif import NifFormat as N
from build_vehicle_onebody import ROOT, load, body_summary
from build_phys_proxy import convex_shape, compound_belly_points
from fit_pedestrian_bonnet_collision import clipped, render_contract
from fit_sedan_clearance import fit as fit_clearance
from make_esp import write_atomic

DIRECTORY = ROOT / "mod/meshes/drivables/old_rusty_car"
MODEL = DIRECTORY / "old_rusty_car_onebody.nif"
EXTERIOR = {
	"OldRustyCarBody", "OldRustyCarDetail", "OldRustyCarBody_DoorFL",
	"OldRustyCarBody_DoorFR", "OldRustyBonnetPanel", "OldRustyFrontBumperPanel",
	"OldRustyRearBumperPanel", "OldRustyBootOuter",
}


def exterior_points(root):
	points, found = [], set()
	for shape in root.tree():
		if not isinstance(shape, N.NiTriBasedGeom) or shape.name.decode() not in EXTERIOR:
			continue
		found.add(shape.name.decode())
		vertices = shape.get_skin_deformation()[0] if shape.skin_instance else shape.data.vertices
		matrix = np.array(shape.get_transform(root).as_list())
		points.extend(np.array([v.as_list() for v in vertices]) @ matrix[:3, :3] + matrix[3, :3])
	assert {"OldRustyCarBody", "OldRustyCarDetail"} <= found, found
	return np.array(points)


def lower_planes(root):
	points = exterior_points(root)
	planes = ConvexHull(points).equations
	planes = planes[planes[:, 2] < -0.1].copy()
	planes[:, 3] -= 0.35
	#the canonical wedges keep selection independent of an already-fitted input
	vertices = np.array([v.as_list()[:3] for s in root.collision_object.body.shape.sub_shapes for v in s.vertices]) * 7
	pieces = compound_belly_points(vertices, 21, 47, 18, 0)
	selected = []
	for _ in range(12):
		violations = (np.concatenate(pieces) @ planes[:, :3].T + planes[:, 3]).max(axis=0)
		index = int(np.argmax(violations))
		if violations[index] < 1:
			break
		plane = planes[index]
		selected.append(plane)
		pieces = [clipped(p, plane[:3], plane[3]) for p in pieces]
		pieces = [p[ConvexHull(p).vertices] for p in pieces]
	assert selected and np.max(points @ np.array(selected)[:, :3].T + np.array(selected)[:, 3]) < 0
	return np.array(selected)


def fit(model, planes):
	root = model.roots[0]
	body = root.collision_object.body
	assert isinstance(body.shape, N.bhkListShape)
	properties = body_summary(body)
	properties.pop("hull")
	graphics = render_contract(model)
	changed = False
	counts = []
	for index, shape in enumerate(list(body.shape.sub_shapes)):
		assert isinstance(shape, N.bhkConvexVerticesShape)
		points = np.array([v.as_list()[:3] for v in shape.vertices]) * 7
		if np.max(points @ planes[:, :3].T + planes[:, 3]) <= 0.0001:
			counts.append(len(points))
			continue
		for plane in planes:
			points = clipped(points, plane[:3], plane[3])
			assert points is not None
			points = points[ConvexHull(points).vertices]
		assert len(points) <= 64
		replacement, _, _ = convex_shape(points, shape.material.material)
		replacement.radius = shape.radius
		body.shape.sub_shapes[index] = replacement
		counts.append(len(points))
		changed = True
	check = body_summary(body)
	check.pop("hull")
	assert check == properties and render_contract(model) == graphics
	return changed, counts


def front_profile(root):
	triangles = []
	boundary = None
	for shape in root.tree():
		if not isinstance(shape, N.NiTriBasedGeom) or shape.name.decode() not in EXTERIOR:
			continue
		vertices = shape.get_skin_deformation()[0] if shape.skin_instance else shape.data.vertices
		matrix = np.array(shape.get_transform(root).as_list())
		points = np.array([v.as_list() for v in vertices]) @ matrix[:3, :3] + matrix[3, :3]
		if shape.name == b"OldRustyFrontBumperPanel":
			boundary = float(points[:, 0].min())
		triangles.extend(points[np.array(shape.data.get_triangles())])
	assert boundary is not None
	points = []
	for triangle in triangles:
		for i, a in enumerate(triangle):
			b = triangle[(i + 1) % 3]
			if a[0] >= boundary:
				points.append(a)
			if (a[0] - boundary) * (b[0] - boundary) < 0:
				points.append(a + (b - a) * (boundary - a[0]) / (b[0] - a[0]))
	planes = ConvexHull(np.unique(np.round(points, 7), axis=0)).equations
	planes = planes[planes[:, 2] < -0.1].copy()
	planes[:, 3] -= 0.35
	return boundary, planes


def intersect_planes(planes):
	#intersect once to avoid accumulating rounded coplanar vertices at each cut
	centre = linprog([0, 0, 0, -1],
		A_ub=np.column_stack((planes[:, :3], np.linalg.norm(planes[:, :3], axis=1))),
		b_ub=-planes[:, 3], bounds=[(None, None)] * 3 + [(0, None)], method="highs")
	assert centre.success and centre.x[3] > 0.0001, "empty collision piece"
	points = HalfspaceIntersection(planes, centre.x[:3]).intersections
	return points[ConvexHull(points).vertices]


def fit_front(model, boundary, planes):
	body = model.roots[0].collision_object.body
	output = []
	changed = False
	for shape in body.shape.sub_shapes:
		points = np.array([v.as_list()[:3] for v in shape.vertices]) * 7
		if points[:, 0].max() <= boundary + 0.0001:
			output.append(shape)
			continue
		original = ConvexHull(points).equations
		front_planes = np.vstack((original, [-1, 0, 0, boundary]))
		front = intersect_planes(front_planes)
		if np.max(front @ planes[:, :3].T + planes[:, 3]) <= 1.0001:
			output.append(shape)
			continue
		changed = True
		if points[:, 0].min() < boundary - 0.0001:
			back = intersect_planes(np.vstack((original, [1, 0, 0, -boundary])))
			replacement, _, _ = convex_shape(back, shape.material.material)
			replacement.radius = shape.radius
			assert replacement.num_vertices <= 64
			output.append(replacement)
		for _ in range(len(planes)):
			violations = (front @ planes[:, :3].T + planes[:, 3]).max(axis=0)
			index = int(np.argmax(violations))
			if violations[index] <= 1:
				break
			front_planes = np.vstack((front_planes, planes[index]))
			front = intersect_planes(front_planes)
		assert np.max(front @ planes[:, :3].T + planes[:, 3]) <= 1.0001
		pieces = [front]
		if len(front) > 64:
			pieces = [intersect_planes(np.vstack((front_planes, [0, side, 0, 0]))) for side in (-1, 1)]
		for part in pieces:
			replacement, _, _ = convex_shape(part, shape.material.material)
			replacement.radius = shape.radius
			assert replacement.num_vertices <= 64
			output.append(replacement)
	if changed:
		body.shape.num_sub_shapes = len(output)
		body.shape.sub_shapes.update_size()
		body.shape.num_unknown_ints = len(output)
		body.shape.unknown_ints.update_size()
		for i, shape in enumerate(output):
			body.shape.sub_shapes[i] = shape
			body.shape.unknown_ints[i] = 0
	return changed


def main():
	parser = argparse.ArgumentParser(description=__doc__)
	parser.add_argument("--report", type=Path)
	args = parser.parse_args()
	planes = lower_planes(load(MODEL).roots[0])
	boundary, front_planes = front_profile(load(MODEL).roots[0])
	report = {"planes": planes.tolist(), "front_boundary": boundary, "models": []}
	for path in (MODEL, DIRECTORY / "old_rusty_car_physproxy.nif"):
		model = load(path)
		changed, counts = fit(model, planes)
		changed = fit_front(model, boundary, front_planes) or changed
		changed = fit_clearance(model, "old_rusty_car") or changed
		if changed:
			stream = io.BytesIO()
			model.write(stream)
			check = N.Data()
			check.read(io.BytesIO(stream.getvalue()))
			assert not fit(check, planes)[0], "fit must be idempotent after serialization"
			assert not fit_front(check, boundary, front_planes), "front fit must be idempotent"
			write_atomic(path, stream.getvalue())
		counts = [shape.num_vertices for shape in model.roots[0].collision_object.body.shape.sub_shapes]
		report["models"].append({"path": str(path.relative_to(ROOT)), "vertices": counts})
	if args.report:
		args.report.write_text(json.dumps(report, indent=2) + "\n")
	print(json.dumps(report["models"]))


if __name__ == "__main__":
	main()
