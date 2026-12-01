#!/usr/bin/env python3
"""Carry each car's dust skins onto its detached panel props.

A door, bonnet, boot or bumper shot off a car is a separate model, so it came
away without the DrvDirt twin that build_fleet_dust.py and
build_highwayman_dirt.py lay over the panel on the one-body model, and a dusty
car shed clean parts. For every prop model whose paint shapes also live on the
one-body model, the twins beside those shapes are copied across. Each twin is
taken through its own transform into the panel's frame (Highwayman door dust
sits at the hinge, its panels cancel it), then moved by the same rigid
transform that takes the one-body panel into the prop shape's frame, so the
baked vertex alpha and box projected texture land exactly where they do on the
car. VehicleDirt hands a detached prop the car's dust amount at the moment it
comes off. Runs are idempotent: a prop that already carries a twin is left,
unless --rebuild replaces its twins with fresh copies."""

import argparse
import io
import os
import sys
from pathlib import Path

if os.environ.get("PYTHONHASHSEED") != "0":
	env = os.environ.copy()
	env["PYTHONHASHSEED"] = "0"
	os.execve(sys.executable, [sys.executable] + sys.argv, env)

import numpy as np
from pyffi.formats.nif import NifFormat as N


ROOT = Path(__file__).resolve().parents[1]
MESHES = ROOT / "mod/meshes/drivables"
PREFIX = "DrvDirt"
PROP_SUFFIXES = ("_door_left", "_door_right", "_door_rear_left", "_door_rear_right", "_bonnetprop", "_hoodprop",
	"_bootprop", "_bumper_front", "_bumper_rear")


def load(path):
	data = N.Data()
	with path.open("rb") as stream:
		data.read(stream)
	return data


def geometries(data):
	return [b for b in data.blocks if isinstance(b, N.NiGeometry) and b.data is not None and b.data.num_vertices]


def parent_of(data, block):
	return next((b for b in data.blocks if isinstance(b, N.NiNode) and any(c is block for c in b.children)), None)


def points(shape):
	return np.array([[v.x, v.y, v.z] for v in shape.data.vertices], np.float64)


def rigid_fit(source, target):
	#rotation and translation taking source points onto target points, least squares
	cs, ct = source.mean(0), target.mean(0)
	h = (source - cs).T @ (target - ct)
	u, _, vt = np.linalg.svd(h)
	d = np.sign(np.linalg.det(vt.T @ u.T))
	rotation = vt.T @ np.diag([1, 1, d]) @ u.T
	translation = ct - rotation @ cs
	residual = np.abs((source @ rotation.T + translation) - target).max()
	return rotation, translation, residual


def local_matrix(block):
	#column form of the block's transform relative to its parent
	return np.array(block.get_transform().as_list(), np.float64).T


def relative_matrix(source, twin):
	#twin frame into the source panel's frame, both under the same parent node
	inverse = np.eye(4)
	matrix = local_matrix(source)
	inverse[:3, :3] = matrix[:3, :3].T / (source.scale * source.scale)
	inverse[:3, 3] = -inverse[:3, :3] @ matrix[:3, 3]
	return inverse @ local_matrix(twin)


def copy_twin(twin, linear, translation, scale):
	#a fresh shape with the twin's geometry moved into the prop's frame and its own properties
	shape = N.NiTriShape()
	shape.name = twin.name
	#hidden until VehicleDirt hands the part its dust, so a clean car's part never flashes dusty
	shape.flags = twin.flags | 1
	source = twin.data
	data = N.NiTriShapeData()
	data.num_vertices = source.num_vertices
	data.has_vertices = True
	data.vertices.update_size()
	verts = points(twin) @ linear.T + translation
	for index, vertex in enumerate(data.vertices):
		vertex.x, vertex.y, vertex.z = (float(c) for c in verts[index])
	data.has_normals = source.has_normals
	if source.has_normals:
		data.normals.update_size()
		normals = np.array([[n.x, n.y, n.z] for n in source.normals]) @ (linear / scale).T
		for index, normal in enumerate(data.normals):
			normal.x, normal.y, normal.z = (float(c) for c in normals[index])
	data.has_vertex_colors = source.has_vertex_colors
	if source.has_vertex_colors:
		data.vertex_colors.update_size()
		for index, colour in enumerate(data.vertex_colors):
			original = source.vertex_colors[index]
			colour.r, colour.g, colour.b, colour.a = original.r, original.g, original.b, original.a
	data.num_uv_sets = source.num_uv_sets
	data.uv_sets.update_size()
	for set_index, uv_set in enumerate(source.uv_sets):
		for index, uv in enumerate(uv_set):
			data.uv_sets[set_index][index].u, data.uv_sets[set_index][index].v = uv.u, uv.v
	if source.has_normals and len(source.tangents):
		data.tangents.update_size()
		data.bitangents.update_size()
		tangents = np.array([[t.x, t.y, t.z] for t in source.tangents]) @ (linear / scale).T
		bitangents = np.array([[t.x, t.y, t.z] for t in source.bitangents]) @ (linear / scale).T
		for index in range(source.num_vertices):
			data.tangents[index].x, data.tangents[index].y, data.tangents[index].z = (float(c) for c in tangents[index])
			data.bitangents[index].x, data.bitangents[index].y, data.bitangents[index].z = (float(c) for c in bitangents[index])
	data.consistency_flags = source.consistency_flags
	data.num_triangles = source.num_triangles
	data.num_triangle_points = source.num_triangle_points
	data.has_triangles = True
	data.triangles.update_size()
	for index, triangle in enumerate(data.triangles):
		original = source.triangles[index]
		triangle.v_1, triangle.v_2, triangle.v_3 = original.v_1, original.v_2, original.v_3
	data.update_center_radius()
	shape.data = data
	#the twin's own property blocks serve the copy, they become blocks of the prop file on write
	for prop in twin.properties:
		shape.add_property(prop)
	return shape


def match(name, shape, by_name, onebody):
	#prop shapes carry their node's name as a suffix, a few were renamed, so fall back to the one
	#same sized panel that has twins beside it
	count = shape.data.num_vertices
	candidates = [name]
	parts = name.split("_")
	for cut in range(1, min(3, len(parts))):
		candidates.append("_".join(parts[:-cut]))
	for candidate in candidates:
		source = by_name.get(candidate)
		if source is not None and source.data.num_vertices == count:
			return source
	sized = [g for g in by_name.values() if g.data.num_vertices == count and not g.name.decode().startswith(PREFIX)]
	twinned = [g for g in sized if any(c is not None and isinstance(c, N.NiGeometry)
		and c.name.decode().startswith(PREFIX) for c in (parent_of(onebody, g).children if parent_of(onebody, g) else []))]
	return twinned[0] if len(twinned) == 1 else None


def process(car_dir, rebuild=False):
	onebody_path = car_dir / f"{car_dir.name}_onebody.nif"
	if not onebody_path.is_file():
		return
	onebody = None
	for prop_path in sorted(car_dir.glob(f"{car_dir.name}_*.nif")):
		if not any(prop_path.stem.endswith(suffix) for suffix in PROP_SUFFIXES):
			continue
		prop = load(prop_path)
		if rebuild:
			for g in geometries(prop):
				if g.name.decode().startswith(PREFIX):
					parent_of(prop, g).remove_child(g)
			#reread so the block list drops the removed skins
			stream = io.BytesIO()
			prop.write(stream)
			stream.seek(0)
			prop = N.Data()
			prop.read(stream)
		existing = {g.name.decode() for g in geometries(prop)}
		if any(name.startswith(PREFIX) for name in existing):
			unhidden = [g for g in geometries(prop) if g.name.decode().startswith(PREFIX) and not int(g.flags) & 1]
			for g in unhidden:
				g.flags = int(g.flags) | 1
			if unhidden:
				with prop_path.open("wb") as stream:
					prop.write(stream)
			print(f"{prop_path.relative_to(ROOT)}: already dusted{', skins now start hidden' if unhidden else ''}")
			continue
		if onebody is None:
			onebody = load(onebody_path)
			by_name = {g.name.decode(): g for g in geometries(onebody)}
		added = []
		for shape in list(geometries(prop)):
			name = shape.name.decode()
			source = match(name, shape, by_name, onebody)
			if source is None:
				continue
			node = parent_of(onebody, source)
			twins = [c for c in (node.children if node else []) if c is not None
				and isinstance(c, N.NiGeometry) and c.name.decode().startswith(PREFIX)]
			if not twins:
				continue
			rotation, translation, residual = rigid_fit(points(source), points(shape))
			if residual > 0.05:
				print(f"{prop_path.relative_to(ROOT)}: {name} does not match the one-body panel (residual {residual:.3f}), skipped")
				continue
			parent = parent_of(prop, shape)
			for twin in twins:
				if twin.name.decode() in existing:
					continue
				relative = relative_matrix(source, twin)
				copy = copy_twin(twin, rotation @ relative[:3, :3], rotation @ relative[:3, 3] + translation,
					twin.scale / source.scale)
				for axis in "xyz":
					setattr(copy.translation, axis, getattr(shape.translation, axis))
				for field in ("m_11", "m_12", "m_13", "m_21", "m_22", "m_23", "m_31", "m_32", "m_33"):
					setattr(copy.rotation, field, getattr(shape.rotation, field))
				copy.scale = shape.scale
				parent.add_child(copy)
				existing.add(twin.name.decode())
				added.append(twin.name.decode())
		if added:
			with prop_path.open("wb") as stream:
				prop.write(stream)
		print(f"{prop_path.relative_to(ROOT)}: {'added ' + ', '.join(added) if added else 'no matching panel'}")


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("vehicles", nargs="*", help="car folders, every car when omitted")
	parser.add_argument("--rebuild", action="store_true", help="replace the dust skins a prop already carries")
	args = parser.parse_args()
	for car_dir in sorted(p for p in MESHES.iterdir() if p.is_dir()):
		if not args.vehicles or car_dir.name in args.vehicles:
			process(car_dir, args.rebuild)


if __name__ == "__main__":
	main()
