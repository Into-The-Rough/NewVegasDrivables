"""Check solid cycle coverage, suspension clearance and shape-only NIF changes."""

import argparse
import hashlib
import io
import json
from pathlib import Path
import subprocess
import sys

import numpy as np
from scipy.optimize import linprog
from scipy.spatial import ConvexHull
from pyffi.formats.nif import NifFormat as N

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
from build_vehicle_onebody import load
from fit_cycle_collision import fit


def serialized(data):
	stream = io.BytesIO()
	data.write(stream)
	return stream.getvalue()


def points(shape):
	return np.array([v.as_list()[:3] for v in shape.vertices]) * 7


def planes(shape):
	result = np.array([n.as_list() for n in shape.normals])
	result[:, 3] *= 7
	return result


def inside(vertices, equations):
	return np.min([np.max(vertices @ p[:, :3].T + p[:, 3], axis=1) for p in equations], axis=0)


def overlaps(shapes, shift):
	for a in shapes:
		for b in shapes:
			eq = np.vstack((ConvexHull(a).equations, ConvexHull(b + shift).equations))
			if linprog([0, 0, 0], A_ub=eq[:, :3], b_ub=-eq[:, 3] - .01,
					bounds=[(None, None)] * 3, method='highs').success:
				return True
	return False


def check(path, old):
	data = load(path)
	root = data.roots[0]
	body = root.collision_object.body
	assert root.collision_object.target is root
	assert len([b for b in data.get_global_iterator() if isinstance(b, N.bhkRigidBody)]) == 1
	assert isinstance(body.shape, N.bhkListShape) and body.shape.num_sub_shapes == 4
	assert np.allclose(body.translation.as_list(), 0)
	assert [body.rotation.x, body.rotation.y, body.rotation.z, body.rotation.w] == [0, 0, 0, 1]
	parts = list(body.shape.sub_shapes)
	old_shape = old.roots[0].collision_object.body.shape
	old_parts = list(old_shape.sub_shapes) if isinstance(old_shape, N.bhkListShape) else [old_shape]
	for part in parts:
		assert isinstance(part, N.bhkConvexVerticesShape) and 4 <= part.num_vertices <= 64
		assert part.material.material == old_parts[0].material.material and part.radius == old_parts[0].radius
		eq = planes(part)
		assert np.isfinite(points(part)).all() and np.isfinite(eq).all()
		assert np.allclose(np.linalg.norm(eq[:, :3], axis=1), 1)
		assert np.max(points(part) @ eq[:, :3].T + eq[:, 3]) < .002
	floor = min(points(part)[:, 2].min() for part in old_parts)
	assert abs(min(points(part)[:, 2].min() for part in parts) - floor) < .001
	old.roots[0].collision_object.body.shape = body.shape
	assert serialized(old) == serialized(data), 'a property other than the collision shape changed'
	equations = [planes(part) for part in parts]
	checked = 0
	for mesh in root.tree():
		if not isinstance(mesh, N.NiTriShape) or mesh.name.startswith((b'##', b'StandDown')) or mesh.name == b'HeadlightConeL':
			continue
		vertices = mesh.get_skin_deformation()[0] if mesh.skin_instance else mesh.data.vertices
		matrix = np.array(mesh.get_transform(root).as_list())
		vertices = np.array([v.as_list() for v in vertices]) @ matrix[:3, :3] + matrix[3, :3]
		if path.parent.name == 'bicycle' and mesh.name == b'HeadlampGlowL':
			#the outer ring of the glow disc is fully transparent
			alpha = [colour.a for colour in mesh.data.vertex_colors]
			assert alpha == [1] * 13 + [0] * 12
			vertices = vertices[np.array(alpha) > 0]
		bottom = max(floor, 24) if path.parent.name == 'bicycle' and mesh.name.startswith(b'Wheel') else floor
		vertices = vertices[vertices[:, 2] >= bottom]
		if len(vertices):
			assert inside(vertices, equations).max() < .002, (mesh.name, 'visible surface has no collision')
			checked += len(vertices)
	if path.name.endswith('_onebody.nif'):
		assert checked > 2000
		assert not fit(root, path.parent.name), 'collision fitting would modify the deployed model'
		shapes = [points(p) for p in parts]
		shift = [120, 0, 0] if path.parent.name == 'bicycle' else [140 if path.parent.name == 'shuriken' else 130, 0, 0]
		assert overlaps(shapes, np.array(shift)), 'front/rear contact gap remains'
		assert overlaps(shapes, np.array([0, 25 if path.parent.name == 'bicycle' else 45, 0])), 'handlebar contact gap remains'
		assert not overlaps(shapes, np.array([200, 0, 0])) and not overlaps(shapes, np.array([0, 80, 0]))
		#space beside the rear frame, behind and level with the handlebars
		empty = [[-40, 13, 60], [-40, -13, 60]] if path.parent.name == 'bicycle' else [[-30, 25, 75], [-30, -25, 75]]
		assert (inside(np.array(empty), equations) > 2).all(), 'collision fills open space behind the handlebars'
		folder = ROOT / 'mod/meshes/drivables/effects/carcrush'
		digest = hashlib.sha256(path.read_bytes()).digest()
		model = 'meshes\\drivables\\' + path.parent.name + '\\' + path.name
		entry, = [e for e in json.loads((folder / 'manifest.json').read_text()) if e['model'].lower() == model]
		assert entry['sha256'] == digest.hex()
		for suffix in ('.ccrush', '.ccollision'):
			assert digest in (folder / ('drv_' + path.stem + suffix)).read_bytes()[:256]
	print(path.name, 'PASS', checked, 'covered vertices, four bounded pieces, shape-only change')


def main():
	parser = argparse.ArgumentParser(description=__doc__)
	parser.add_argument('--before', type=Path)
	args = parser.parse_args()
	for name in ('bicycle', 'shuriken', 'scrambler'):
		for suffix in ('onebody', 'physproxy') if name == 'bicycle' else ('onebody',):
			path = ROOT / 'mod/meshes/drivables' / name / (name + '_' + suffix + '.nif')
			raw = (args.before / name / path.name).read_bytes() if args.before else subprocess.check_output(
				['git', 'show', 'HEAD:' + path.relative_to(ROOT).as_posix()], cwd=ROOT)
			old = N.Data()
			old.read(io.BytesIO(raw))
			check(path, old)


if __name__ == '__main__':
	main()
