"""Fit the Formula Racer's collision box under its nose to the drawn body underside."""

import argparse
import io
import json
from pathlib import Path

import numpy as np
from pyffi.formats.nif import NifFormat as N
from build_vehicle_onebody import ROOT, load, body_summary
from build_phys_proxy import convex_shape
from fit_pedestrian_bonnet_collision import clipped, render_contract
from make_esp import write_atomic

DIRECTORY = ROOT / "mod/meshes/drivables/formula"
MODELS = (DIRECTORY / "formula_onebody.nif", DIRECTORY / "formula_physproxy.nif")
BODY = {"FormulaBody", "DrvDirtFormulaBody"}
#the front axle, the box bottom keeps its height behind it
PIVOT_X = 92.0
MARGIN = 0.3
RADIUS = 0.35


def body_points(root):
	points, found = [], set()
	for shape in root.tree():
		if not isinstance(shape, N.NiTriBasedGeom) or shape.name.decode() not in BODY:
			continue
		found.add(shape.name.decode())
		vertices = shape.get_skin_deformation()[0] if shape.skin_instance else shape.data.vertices
		matrix = np.array(shape.get_transform(root).as_list())
		points.extend(np.array([v.as_list() for v in vertices]) @ matrix[:3, :3] + matrix[3, :3])
	assert found == BODY, found
	return np.array(points)


def nose_planes(root, bottom):
	"""lower convex chain of the drawn underside from the axle to the tip, as z >= z0 + s (x - x0) half-spaces"""
	points = body_points(root)
	points = points[points[:, 0] > PIVOT_X][:, [0, 2]]
	points = points[np.argsort(points[:, 0])]
	points[:, 1] -= MARGIN
	x0, z0 = PIVOT_X, bottom
	planes = []
	while len(points):
		slopes = (points[:, 1] - z0) / np.maximum(points[:, 0] - x0, 1e-6)
		index = int(np.argmin(slopes))
		if slopes[index] <= 0:
			points = points[index + 1:]
			continue
		s = float(slopes[index])
		planes.append([s, 0.0, -1.0, z0 - s * x0])
		x0, z0 = points[index]
		points = points[index + 1:]
	planes = np.array(planes)
	return planes / np.linalg.norm(planes[:, :3], axis=1)[:, None]


def fit(model, planes):
	body = model.roots[0].collision_object.body
	shape = body.shape
	assert isinstance(shape, N.bhkConvexVerticesShape)
	properties = body_summary(body)
	properties.pop("hull")
	graphics = render_contract(model)
	points = np.array([v.as_list()[:3] for v in shape.vertices]) * 7
	if np.max(points @ planes[:, :3].T + planes[:, 3]) <= 0.0001:
		return False, len(points)
	for plane in planes:
		points = clipped(points, plane[:3], plane[3])
		assert points is not None
		points = points[np.unique(np.round(points, 4), axis=0, return_index=True)[1]]
	replacement, _, _ = convex_shape(points, shape.material.material)
	replacement.radius = shape.radius
	assert replacement.num_vertices <= 64
	body.shape = replacement
	check = body_summary(body)
	check.pop("hull")
	assert check == properties and render_contract(model) == graphics
	return True, replacement.num_vertices


def main():
	parser = argparse.ArgumentParser(description=__doc__)
	parser.add_argument("--report", type=Path)
	args = parser.parse_args()
	source = load(MODELS[0])
	bottom = min(v.z for v in source.roots[0].collision_object.body.shape.vertices) * 7 - RADIUS
	planes = nose_planes(source.roots[0], bottom)
	report = {"pivot_x": PIVOT_X, "margin": MARGIN, "planes": planes.tolist(), "models": []}
	for path in MODELS:
		model = load(path)
		changed, count = fit(model, planes)
		if changed:
			stream = io.BytesIO()
			model.write(stream)
			check = N.Data()
			check.read(io.BytesIO(stream.getvalue()))
			assert not fit(check, planes)[0], "fit must be idempotent after serialization"
			write_atomic(path, stream.getvalue())
		report["models"].append({"path": str(path.relative_to(ROOT)), "vertices": count, "changed": changed})
	if args.report:
		args.report.write_text(json.dumps(report, indent=2) + "\n")
	print(json.dumps(report["models"]))


if __name__ == "__main__":
	main()
