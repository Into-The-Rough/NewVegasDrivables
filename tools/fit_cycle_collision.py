"""Fit bicycle and light motorcycle collision without changing their mass properties."""

import argparse
import io
import json
from pathlib import Path

import numpy as np
from scipy.optimize import linear_sum_assignment
from scipy.spatial.distance import cdist
from pyffi.formats.nif import NifFormat as N
from build_vehicle_onebody import ROOT, load
from build_phys_proxy import convex_shape
from fit_motorcycle_collision import bounded_hull
from make_esp import write_atomic

VEHICLES = ('bicycle', 'bmx', 'shuriken', 'scrambler')
#a pedal cycle's axle-end hulls stop this high so its tyre model alone meets the road
AXLE_CLEARANCE = {'bicycle': 24.0, 'bmx': 21.5}
#a cycle listed here holds its frame and steering hulls as high, a landing's whole spring travel clear of the road
BODY_CLEARANCE = {'bmx': 21.5}
GROUPS = ('frame', 'steering', 'front', 'rear')


def geometry(root, vehicle):
	groups = {name: [] for name in GROUPS}

	def visit(node, ancestors=()):
		if isinstance(node, N.NiTriShape) and node.data:
			if node.name.startswith((b'##', b'StandDown')) or node.name == b'HeadlightConeL':
				return
			group = 'front' if b'WheelFL' in ancestors else 'rear' if b'WheelRL' in ancestors \
				else 'steering' if b'SteerFL' in ancestors else 'frame'
			matrix = np.array(node.get_transform(root).as_list())
			posed = node.get_skin_deformation()[0] if node.skin_instance else node.data.vertices
			points = np.array([v.as_list() for v in posed]) @ matrix[:3, :3] + matrix[3, :3]
			if vehicle == 'bicycle' and node.name == b'HeadlampGlowL':
				alpha = np.array([colour.a for colour in node.data.vertex_colors])
				points = points[alpha > 0]
			if len(points):
				assert np.isfinite(points).all()
				groups[group].append(points)
		for child in getattr(node, 'children', []):
			if child is not None:
				visit(child, ancestors + (node.name,))

	visit(root)
	assert all(groups.values()), 'missing frame, steering or wheel geometry'
	return {name: np.vstack(points) for name, points in groups.items()}


def children(shape):
	result = list(shape.sub_shapes) if isinstance(shape, N.bhkListShape) else [shape]
	assert all(isinstance(child, N.bhkConvexVerticesShape) for child in result)
	return result


def preserve_planes(old, new):
	#qhull can reorder coplanar facets or change the last bits of a near-zero component
	if old.num_vertices != new.num_vertices or old.num_normals != new.num_normals:
		return
	if any(a.as_list() != b.as_list() for a, b in zip(old.vertices, new.vertices)):
		return
	errors = cdist([n.as_list() for n in old.normals], [n.as_list() for n in new.normals])
	if not np.isfinite(errors).all() or np.max(errors[linear_sum_assignment(errors)]) > 1e-12:
		return
	for a, b in zip(old.normals, new.normals):
		b.x, b.y, b.z, b.w = a.as_list()


def replacement(root, name):
	body = root.collision_object.body
	previous = children(body.shape)
	floor = min(v.z for shape in previous for v in shape.vertices) * 7
	shape = N.bhkListShape()
	shape.material.material = previous[0].material.material
	for index in range(6):
		shape.unknown_floats[index] = -0.0 if index in (2, 5) else 0.0
	for index, (group, points) in enumerate(geometry(root, name).items()):
		clearance = AXLE_CLEARANCE if group in ('front', 'rear') else BODY_CLEARANCE
		bottom = max(floor, clearance.get(name, floor))
		points[:, 2] = np.maximum(points[:, 2], bottom)
		child, _, _ = convex_shape(bounded_hull(points), shape.material.material)
		child.radius = previous[0].radius
		if len(previous) == len(GROUPS):
			preserve_planes(previous[index], child)
		shape.add_shape(child)
	for index in range(shape.num_unknown_ints):
		shape.unknown_ints[index] = 0
	return shape


def fit(root, name):
	shape = replacement(root, name)
	body = root.collision_object.body
	if shape.get_hash() == body.shape.get_hash():
		return False
	body.shape = shape
	return True


def write(path, data):
	stream = io.BytesIO()
	data.write(stream)
	check = N.Data()
	check.read(io.BytesIO(stream.getvalue()))
	assert check.roots[0].collision_object.body.shape.get_hash() == data.roots[0].collision_object.body.shape.get_hash()
	write_atomic(path, stream.getvalue())


def main():
	parser = argparse.ArgumentParser(description=__doc__)
	parser.add_argument('vehicles', nargs='*', choices=VEHICLES)
	parser.add_argument('--check', action='store_true')
	parser.add_argument('--report', type=Path)
	args = parser.parse_args()
	report = []
	for name in args.vehicles or VEHICLES:
		folder = ROOT / 'mod/meshes/drivables' / name
		path = folder / (name + '_onebody.nif')
		data = load(path)
		changed = fit(data.roots[0], name)
		if args.check:
			assert not changed, f'{name} collision needs fitting'
		elif changed:
			write(path, data)
		shape = data.roots[0].collision_object.body.shape
		proxy_path = folder / (name + '_physproxy.nif')
		if proxy_path.is_file():
			proxy = load(proxy_path)
			proxy_body = proxy.roots[0].collision_object.body
			if proxy_body.shape.get_hash() != shape.get_hash():
				assert not args.check, f'{name} proxy collision needs fitting'
				proxy_body.shape = shape
				write(proxy_path, proxy)
		report.append(dict(vehicle=name, changed=changed, pieces=[child.num_vertices for child in children(shape)]))
	if args.report:
		args.report.write_text(json.dumps(report, indent=2) + '\n')
	print(json.dumps(report))


if __name__ == '__main__':
	main()
