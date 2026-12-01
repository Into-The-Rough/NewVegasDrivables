"""Check the motorcycle's collision coverage and its serialized physics contract."""

import argparse
import hashlib
import io
import json
from pathlib import Path
import subprocess
import sys

import numpy as np
from scipy.spatial import ConvexHull
from scipy.optimize import linprog
from pyffi.formats.nif import NifFormat as N

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from build_vehicle_onebody import load, body_summary
from normalize_motorcycle_rig import normalize

MODELS = ROOT / "mod/meshes/drivables/motorcycle"


def vertices(model):
	body = model.roots[0].collision_object.body
	assert isinstance(body.shape, N.bhkConvexVerticesShape)
	assert 4 <= body.shape.num_vertices <= 64
	assert body.shape.radius == np.float32(.05)
	points = np.array([v.as_list()[:3] for v in body.shape.vertices]) * 7
	planes = np.array([n.as_list() for n in body.shape.normals])
	assert np.isfinite(planes).all() and np.allclose(np.linalg.norm(planes[:, :3], axis=1), 1)
	assert np.max(points @ planes[:, :3].T + planes[:, 3] * 7) < .002
	return points


def graphics(model):
	collision = model.roots[0].collision_object
	model.roots[0].collision_object = None
	stream = io.BytesIO()
	model.write(stream)
	model.roots[0].collision_object = collision
	return stream.getvalue()


def coverage(model):
	root = model.roots[0]
	vertices(model)
	planes = np.array([n.as_list() for n in root.collision_object.body.shape.normals])
	planes[:, 3] *= 7
	surface = []
	checked = 0
	for shape in root.tree():
		if not isinstance(shape, N.NiTriShape) or shape.name in {
			b"HeadlightConeL", b"StandDownSteel", b"StandDownFoot"}:
			continue
		mesh = shape.get_skin_deformation()[0] if shape.skin_instance else shape.data.vertices
		matrix = np.array(shape.get_transform(root).as_list())
		points = np.array([v.as_list() for v in mesh]) @ matrix[:3, :3] + matrix[3, :3]
		surface.append(points.copy())
		points = points[points[:, 2] >= 20]
		if not len(points):
			continue
		gap = np.max(points @ planes[:, :3].T + planes[:, 3])
		assert gap < .002, (shape.name, "unprotected visible surface", gap)
		checked += len(points)
	assert checked > 20000
	assert abs(vertices(model)[:, 2].min() - 20) < .001
	cloud = np.vstack(surface)
	cloud[:, 2] = np.maximum(cloud[:, 2], 20)
	outer = ConvexHull(cloud).equations
	assert np.max(vertices(model) @ outer[:, :3].T + outer[:, 3]) < 3.002
	return checked


def overlap(points, shift):
	a = ConvexHull(points).equations
	b = ConvexHull(points + np.array(shift)).equations
	planes = np.vstack((a, b))
	return linprog([0, 0, 0], A_ub=planes[:, :3], b_ub=-planes[:, 3] - .01,
		bounds=[(None, None)] * 3, method="highs").success


def main():
	parser = argparse.ArgumentParser(description=__doc__)
	parser.add_argument("--before", type=Path)
	args = parser.parse_args()
	for name in ("motorcycle_onebody.nif", "motorcycle_physproxy.nif"):
		path = MODELS / name
		model = load(path)
		old = N.Data()
		raw = (args.before / name).read_bytes() if args.before else subprocess.check_output(
			["git", "show", "HEAD:" + path.relative_to(ROOT).as_posix()], cwd=ROOT)
		old.read(io.BytesIO(raw))
		if name == "motorcycle_onebody.nif":
			normalize(old.roots[0])
		assert graphics(model) == graphics(old), "visuals, rig, effects or skin data changed"
		bodies = [b for b in model.get_global_iterator() if isinstance(b, N.bhkRigidBody)]
		assert len(bodies) == 1 and bodies[0] is model.roots[0].collision_object.body
		a, b = body_summary(bodies[0]), body_summary(old.roots[0].collision_object.body)
		a.pop("hull")
		b.pop("hull")
		assert a == b, "mass, inertia, filter or another body property changed"
		points = vertices(model)
		assert np.isfinite(points).all()
		assert overlap(points, [180, 0, 0]), "front/rear collision gap remains"
		assert overlap(points, [0, 45, 0]), "handlebars can still pass through each other"
		assert not overlap(points, [250, 0, 0]) and not overlap(points, [0, 100, 0])
		if name == "motorcycle_onebody.nif":
			print("covered visible vertices:", coverage(model))
			digest = hashlib.sha256(path.read_bytes()).digest()
			folder = ROOT / "mod/meshes/drivables/effects/carcrush"
			entries = [e for e in json.loads((folder / "manifest.json").read_text())
				if e["model"].lower() == "meshes\\drivables\\motorcycle\\motorcycle_onebody.nif"]
			assert len(entries) == 1 and entries[0]["sha256"] == digest.hex()
			for suffix in (".ccrush", ".ccollision"):
				assert digest in (folder / ("drv_motorcycle_onebody" + suffix)).read_bytes()[:256]
	print("PASS motorcycle collision coverage, pair overlap, road clearance, unchanged visuals/physics and matching crush assets")


if __name__ == "__main__":
	main()
