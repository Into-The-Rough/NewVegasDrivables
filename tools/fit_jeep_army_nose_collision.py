"""Carry the army jeep shells' lower front collision out to the front bumper face, so a head-on crash meets the bumper."""

import argparse
import io
import json
from pathlib import Path

import numpy as np
from scipy.spatial import ConvexHull
from pyffi.formats.nif import NifFormat as N
from build_vehicle_onebody import ROOT, load, body_summary
from build_phys_proxy import convex_shape
from fit_pedestrian_bonnet_collision import render_contract
from build_jeep_army import VARIANTS
from make_esp import write_atomic

MESHES = ROOT / "mod/meshes/drivables"
BUMPER = b"JeepArmyFrontBumperPanel"
PANE = b"JeepArmyGlass_Front"
#the chassis pieces lead the list and alone carry the mass properties
CHASSIS = 2
#how far the nose runs into the chassis hull behind the bumper's lowest point
OVERLAP = 1.0
UNITS = 7.0


def bumper_points(root):
	shape = next(s for s in root.tree() if isinstance(s, N.NiTriBasedGeom) and s.name == BUMPER)
	matrix = np.array(shape.get_transform(root).as_list())
	return np.array([v.as_list() for v in shape.data.vertices]) @ matrix[:3, :3] + matrix[3, :3]


def piece_points(piece):
	return np.array([v.as_list()[:3] for v in piece.vertices]) * UNITS


def reach(pieces, y, z):
	"""furthest x the pieces cover at (y, z), game units"""
	best = -np.inf
	for piece in pieces:
		planes = np.array([n.as_list() for n in piece.normals], dtype=float)
		bound = -(planes[:, 1] * y + planes[:, 2] * z + planes[:, 3] * UNITS)
		ahead, behind, level = planes[:, 0] > 1e-6, planes[:, 0] < -1e-6, np.abs(planes[:, 0]) <= 1e-6
		if np.any(bound[level] < -1e-4):
			continue
		front = np.min(bound[ahead] / planes[ahead, 0])
		back = np.max(bound[behind] / planes[behind, 0], initial=-np.inf)
		if front >= back:
			best = max(best, float(front))
	return best


def nose(root, chassis):
	points = bumper_points(root)
	rear = reach(chassis, 0.0, float(points[:, 2].min())) - OVERLAP
	assert np.isfinite(rear) and rear < points[:, 0].min(), (rear, points[:, 0].min())
	back = points.copy()
	back[:, 0] = rear
	cloud = np.vstack((points, back))
	return cloud[ConvexHull(cloud).vertices]


def same(a, b):
	return [v.as_list() for v in a.vertices] == [v.as_list() for v in b.vertices] \
		and [n.as_list() for n in a.normals] == [n.as_list() for n in b.normals] \
		and a.radius == b.radius and a.material.material == b.material.material


def extents(pieces):
	points = np.vstack([piece_points(p) for p in pieces])
	return [points.min(axis=0).round(3).tolist(), points.max(axis=0).round(3).tolist()]


def fit(model):
	root = model.roots[0]
	body = root.collision_object.body
	assert isinstance(body.shape, N.bhkListShape)
	pieces = list(body.shape.sub_shapes)
	assert all(isinstance(p, N.bhkConvexVerticesShape) for p in pieces)
	glazed = any(isinstance(s, N.NiTriBasedGeom) and s.name == PANE for s in root.tree())
	base = CHASSIS + glazed
	assert len(pieces) in (base, base + 1), len(pieces)
	properties = body_summary(body)
	properties.pop("hull")
	graphics = render_contract(model)
	replacement, _, _ = convex_shape(nose(root, pieces[:CHASSIS]), pieces[CHASSIS - 1].material.material)
	replacement.radius = pieces[CHASSIS - 1].radius
	assert replacement.num_vertices <= 64
	if len(pieces) == base + 1 and same(pieces[-1], replacement):
		return False
	output = pieces[:base] + [replacement]
	shape = body.shape
	shape.num_sub_shapes = len(output)
	shape.sub_shapes.update_size()
	shape.num_unknown_ints = len(output)
	shape.unknown_ints.update_size()
	for i, piece in enumerate(output):
		shape.sub_shapes[i] = piece
		shape.unknown_ints[i] = 0
	check = body_summary(body)
	check.pop("hull")
	assert check == properties and render_contract(model) == graphics
	return True


def summary(model):
	root = model.roots[0]
	pieces = list(root.collision_object.body.shape.sub_shapes)
	bumper = bumper_points(root)
	heights = np.linspace(bumper[:, 2].min(), bumper[:, 2].max(), 5)
	return {
		"pieces": len(pieces),
		"chassis": extents(pieces[:CHASSIS]),
		"shell": extents(pieces),
		"last_piece": extents(pieces[-1:]),
		"bumper": [bumper.min(axis=0).round(3).tolist(), bumper.max(axis=0).round(3).tolist()],
		"reach_at_bumper_height": [[round(float(z), 2), round(reach(pieces, 0.0, float(z)), 3)] for z in heights],
	}


def main():
	parser = argparse.ArgumentParser(description=__doc__)
	parser.add_argument("--report", type=Path)
	args = parser.parse_args()
	report = {"overlap": OVERLAP, "models": []}
	for key in VARIANTS.values():
		path = MESHES / key / f"{key}_onebody.nif"
		model = load(path)
		before = summary(model)
		changed = fit(model)
		if changed:
			stream = io.BytesIO()
			model.write(stream)
			check = N.Data()
			check.read(io.BytesIO(stream.getvalue()))
			assert not fit(check), "fit must be idempotent after serialization"
			write_atomic(path, stream.getvalue())
		report["models"].append({"path": str(path.relative_to(ROOT)), "changed": changed, "before": before,
			"after": summary(model)})
	if args.report:
		args.report.write_text(json.dumps(report, indent=2) + "\n")
	print(json.dumps(report, indent=1))


if __name__ == "__main__":
	main()
