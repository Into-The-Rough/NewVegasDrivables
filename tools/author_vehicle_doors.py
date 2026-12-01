#!/usr/bin/env python3
"""carve rigid front-door geometry into supported one-body vehicle nifs."""

import argparse
import math
from collections import defaultdict
from pathlib import Path

from pyffi.formats.nif import NifFormat

from build_vehicle_onebody import load, same_scene, scene_metrics
from split_corvega_hood import build_partition


ROOT = Path(__file__).resolve().parents[1]
SPECS = {
	"hotrod": {
		"hinges": {"DoorFL": (28.1, 56.2, 54.0), "DoorFR": (28.1, -56.2, 54.0)},
		"total_triangles": 33202,
		"parts": {
			"HotrodPrimary": {"DoorFL": 64, "DoorFR": 66},
			"HotrodSecondary": {"DoorFL": 135, "DoorFR": 133},
		},
	},
	"old_rusty_car": {
		"hinges": {"DoorFL": (58.8, 73.7, 72.0), "DoorFR": (58.8, -73.7, 72.0)},
		"total_triangles": 13736,
		"parts": {"OldRustyCarBody": {"DoorFL": 212, "DoorFR": 214}},
	},
	"truck_flatbed": {
		"hinges": {"DoorFL": (166.9, 106.3, 140.0), "DoorFR": (166.9, -106.3, 140.0)},
	},
	"truck_army": {
		"hinges": {"DoorFL": (166.9, 106.3, 140.0), "DoorFR": (166.9, -106.3, 140.0)},
	},
	"truck_fire": {
		"hinges": {"DoorFL": (166.9, 106.3, 140.0), "DoorFR": (166.9, -106.3, 140.0)},
	},
	"death_car": {
		"hinges": {"DoorFL": (44.7, 68.3, 90.0), "DoorFR": (44.7, -68.3, 90.0)},
		"total_triangles": 15223,
		"parts": {
			"DeathCarBody": {"DoorFL": 51, "DoorFR": 51},
			"DeathCarChrome": {"DoorFL": 15, "DoorFR": 15},
			"DeathCarTrim": {"DoorFL": 24, "DoorFR": 0},
		},
	},
}
PRESENTATION_SHAPES = {"RearLampBrakeGlow", "RearLampReverseGlow"}


def block_name(block):
	return block.name.decode() if block.name else ""


def welded_components(shape):
	triangles = shape.data.get_triangles()
	vertices = shape.data.vertices
	uses = defaultdict(list)
	for triangle_index, triangle in enumerate(triangles):
		for vertex_index in triangle:
			vertex = vertices[vertex_index]
			key = (round(vertex.x, 3), round(vertex.y, 3), round(vertex.z, 3))
			uses[key].append(triangle_index)
	parents = list(range(len(triangles)))

	def find(index):
		while parents[index] != index:
			parents[index] = parents[parents[index]]
			index = parents[index]
		return index

	def union(left, right):
		left, right = find(left), find(right)
		if left != right:
			parents[right] = left

	for connected in uses.values():
		for triangle_index in connected[1:]:
			union(connected[0], triangle_index)
	groups = defaultdict(list)
	for triangle_index in range(len(triangles)):
		groups[find(triangle_index)].append(triangle_index)
	return list(groups.values())


def component_bounds(shape, triangle_indices):
	triangles = shape.data.get_triangles()
	vertices = shape.data.vertices
	points = [vertices[vertex_index] for triangle_index in triangle_indices
		for vertex_index in triangles[triangle_index]]
	return (
		tuple(min(getattr(point, axis) for point in points) for axis in "xyz"),
		tuple(max(getattr(point, axis) for point in points) for axis in "xyz"),
	)


def side_bounds(minimum, maximum, side):
	if side > 0:
		return minimum[1], maximum[1]
	return -maximum[1], -minimum[1]


def component_selection(shape, side, predicate):
	selected = []
	for component in welded_components(shape):
		minimum, maximum = component_bounds(shape, component)
		if predicate(minimum, maximum, *side_bounds(minimum, maximum, side)):
			selected.extend(component)
	return selected


def selected_triangles(vehicle, shape, side):
	name = block_name(shape)
	if vehicle == "hotrod" and name == "HotrodPrimary":
		return component_selection(shape, side, lambda lo, hi, side_min, side_max:
			lo[0] >= -16.5 and hi[0] <= 29.0 and side_min >= 45.0
			and lo[2] >= 30.0 and hi[2] <= 79.0)
	if vehicle == "hotrod" and name == "HotrodSecondary":
		return component_selection(shape, side, lambda lo, hi, side_min, side_max:
			lo[0] >= -11.0 and hi[0] <= 0.0 and side_min >= 55.0
			and side_max <= 59.0 and lo[2] >= 65.0 and hi[2] <= 71.0)
	if vehicle == "old_rusty_car" and name == "OldRustyCarBody":
		return component_selection(shape, side, lambda lo, hi, side_min, side_max:
			lo[0] >= -25.0 and hi[0] <= 59.0 and side_min >= 49.0
			and lo[2] >= 28.0 and hi[2] <= 125.0)
	triangles = shape.data.get_triangles()
	vertices = shape.data.vertices
	if vehicle == "death_car" and name in ("DeathCarBody", "DeathCarChrome"):
		return [index for index, triangle in enumerate(triangles)
			if all(side * vertices[vertex].y > 56.0
				and -32.2 <= vertices[vertex].x <= 45.0
				and 38.0 <= vertices[vertex].z <= 160.0 for vertex in triangle)]
	if vehicle == "death_car" and name == "DeathCarTrim":
		return component_selection(shape, side, lambda lo, hi, side_min, side_max:
			lo[0] >= -31.0 and hi[0] <= -10.0 and side_min >= 65.0
			and lo[2] >= 106.0 and hi[2] <= 114.0)
	return []


def make_node(name, translation):
	node = NifFormat.NiNode()
	node.name = name.encode()
	node.flags = 14
	node.rotation.set_identity()
	node.translation.x, node.translation.y, node.translation.z = translation
	node.scale = 1.0
	return node


def copy_vertex(data, destination, source):
	for axis in "xyz":
		setattr(data.vertices[destination], axis, getattr(data.vertices[source], axis))
		if data.has_normals:
			setattr(data.normals[destination], axis, getattr(data.normals[source], axis))
		if data.extra_vectors_flags:
			setattr(data.tangents[destination], axis, getattr(data.tangents[source], axis))
			setattr(data.bitangents[destination], axis, getattr(data.bitangents[source], axis))
	for uv_set in range(data.num_uv_sets & 0x3F):
		data.uv_sets[uv_set][destination].u = data.uv_sets[uv_set][source].u
		data.uv_sets[uv_set][destination].v = data.uv_sets[uv_set][source].v
	if data.has_vertex_colors:
		for channel in "rgba":
			setattr(data.vertex_colors[destination], channel,
				getattr(data.vertex_colors[source], channel))


def append_vertices(data, sources):
	start = data.num_vertices
	data.num_vertices += len(sources)
	data.vertices.update_size()
	data.normals.update_size()
	data.tangents.update_size()
	data.bitangents.update_size()
	data.uv_sets.update_size()
	data.vertex_colors.update_size()
	for slot, source in enumerate(sources):
		copy_vertex(data, start + slot, source)
	return {source: start + slot for slot, source in enumerate(sources)}


def replace_weights(bone_data, weights):
	bone_data.num_vertices = len(weights)
	bone_data.vertex_weights.update_size()
	for slot, (index, weight) in enumerate(weights):
		bone_data.vertex_weights[slot].index = index
		bone_data.vertex_weights[slot].weight = weight


def set_bone_data(bone_data, hinge, vertices, indices):
	bone_data.skin_transform.rotation.set_identity()
	bone_data.skin_transform.scale = 1.0
	bone_data.skin_transform.translation.x = -hinge[0]
	bone_data.skin_transform.translation.y = -hinge[1]
	bone_data.skin_transform.translation.z = -hinge[2]
	cx = sum(vertices[index].x for index in indices) / len(indices)
	cy = sum(vertices[index].y for index in indices) / len(indices)
	cz = sum(vertices[index].z for index in indices) / len(indices)
	bone_data.bounding_sphere_offset.x = cx - hinge[0]
	bone_data.bounding_sphere_offset.y = cy - hinge[1]
	bone_data.bounding_sphere_offset.z = cz - hinge[2]
	bone_data.bounding_sphere_radius = max(((vertices[index].x - cx) ** 2
		+ (vertices[index].y - cy) ** 2 + (vertices[index].z - cz) ** 2) ** 0.5
		for index in indices) + 1.0
	replace_weights(bone_data, [(index, 1.0) for index in sorted(indices)])


def skin_doors(vehicle, shape, doors, expected):
	skin = shape.skin_instance
	if skin is None or skin.num_bones != 1 or block_name(skin.bones[0]) != "Body":
		raise RuntimeError(f"{vehicle} {block_name(shape)} is not rigid-skinned to Body")
	body_weights = [(weight.index, weight.weight)
		for weight in skin.data.bone_list[0].vertex_weights]
	if len(body_weights) != shape.data.num_vertices \
			or any(abs(weight - 1.0) > 0.001 for _, weight in body_weights):
		raise RuntimeError(f"{vehicle} {block_name(shape)} has non-rigid body weights")
	triangles = list(shape.data.get_triangles())
	selected = {}
	claimed = set()
	for door_name, side in (("DoorFL", 1), ("DoorFR", -1)):
		indices = sorted(set(selected_triangles(vehicle, shape, side)))
		if len(indices) != expected[door_name]:
			raise RuntimeError(f"{vehicle} {block_name(shape)} {door_name} selected "
				f"{len(indices)} triangles, expected {expected[door_name]}")
		if claimed.intersection(indices):
			raise RuntimeError(f"{vehicle} {block_name(shape)} door selections overlap")
		claimed.update(indices)
		selected[door_name] = indices
	owned = {}
	for door_name, indices in selected.items():
		if not indices:
			continue
		used = {vertex for index in indices for vertex in triangles[index]}
		other = {vertex for index, triangle in enumerate(triangles)
			if index not in indices for vertex in triangle}
		boundary = sorted(used & other)
		duplicates = append_vertices(shape.data, boundary)
		for index in indices:
			triangles[index] = tuple(duplicates.get(vertex, vertex)
				for vertex in triangles[index])
		owned[door_name] = {duplicates.get(vertex, vertex) for vertex in used}
	if len(set().union(*owned.values())) != sum(len(indices) for indices in owned.values()):
		raise RuntimeError(f"{vehicle} {block_name(shape)} door vertices overlap")
	shape.data.num_triangles = len(triangles)
	shape.data.num_triangle_points = len(triangles) * 3
	shape.data.triangles.update_size()
	for index, triangle in enumerate(triangles):
		shape.data.triangles[index].v_1, shape.data.triangles[index].v_2, \
			shape.data.triangles[index].v_3 = triangle
	assigned_original = {index for indices in owned.values() for index in indices
		if index < len(body_weights)}
	replace_weights(skin.data.bone_list[0], [(index, weight)
		for index, weight in body_weights if index not in assigned_original])
	bone_names = ["Body"] + list(owned)
	skin.num_bones = len(bone_names)
	skin.bones.update_size()
	skin.data.num_bones = len(bone_names)
	skin.data.bone_list.update_size()
	for bone_index, door_name in enumerate(bone_names[1:], 1):
		skin.bones[bone_index] = doors[door_name]
		set_bone_data(skin.data.bone_list[bone_index],
			SPECS[vehicle]["hinges"][door_name], shape.data.vertices, owned[door_name])
	partition = build_partition(shape.data.num_vertices, triangles)
	part = partition.skin_partition_blocks[0]
	part.num_bones = len(bone_names)
	part.bones.update_size()
	for bone_index in range(len(bone_names)):
		part.bones[bone_index] = bone_index
	for bone_index, door_name in enumerate(bone_names[1:], 1):
		for vertex in owned[door_name]:
			part.bone_indices[vertex][0] = bone_index
	skin.skin_partition = partition
	skin.data.skin_partition = partition
	return selected


def direct_parent(root, child):
	parents = [node for node in root.tree() if isinstance(node, NifFormat.NiNode)
		and child in node.children]
	if len(parents) != 1:
		raise RuntimeError(f"{block_name(child)} has {len(parents)} direct parents")
	return parents[0]


def author(vehicle):
	if vehicle in ("truck_flatbed", "truck_army", "truck_fire"):
		from split_truck_doors import MODEL, build
		build(MODEL, vehicle)
		return
	spec = SPECS[vehicle]
	path = ROOT / "mod" / "meshes" / "drivables" / vehicle / f"{vehicle}_onebody.nif"
	model = load(path)
	root = model.roots[0]
	before = scene_metrics(root)
	all_nodes = list(root.tree())
	if any(isinstance(node, NifFormat.NiNode)
			and block_name(node) in spec["hinges"] for node in all_nodes):
		raise RuntimeError(f"{vehicle} one-body already has door hinges")
	body_hits = [node for node in all_nodes if isinstance(node, NifFormat.NiNode)
		and block_name(node) == "Body"]
	if len(body_hits) != 1:
		raise RuntimeError(f"{vehicle} one-body has {len(body_hits)} Body nodes")
	body = body_hits[0]
	doors = {name: make_node(name, hinge) for name, hinge in spec["hinges"].items()}
	for door in doors.values():
		body.add_child(door)
	shapes = {block_name(shape): shape for shape in root.tree()
		if isinstance(shape, NifFormat.NiTriShape)}
	for shape_name, expected in spec["parts"].items():
		if shape_name not in shapes:
			raise RuntimeError(f"{vehicle} is missing {shape_name}")
		shape = shapes[shape_name]
		if direct_parent(root, shape) is not root:
			raise RuntimeError(f"{vehicle} {shape_name} is not preserved under the root")
		if not shape.rotation.is_identity() or shape.scale != 1.0 \
				or max(abs(shape.translation.x), abs(shape.translation.y),
					abs(shape.translation.z)) > 0.001:
			raise RuntimeError(f"{vehicle} {shape_name} has a non-trivial transform")
		skin_doors(vehicle, shape, doors, expected)
	if not same_scene(scene_metrics(root), before):
		raise RuntimeError(f"{vehicle} door authoring moved the closed rest pose")
	with path.open("wb") as stream:
		model.write(stream)
	validate(vehicle)


def validate(vehicle):
	if vehicle in ("truck_flatbed", "truck_army", "truck_fire"):
		from split_truck_doors import MODEL, validate as validate_truck
		validate_truck(MODEL, vehicle)
		return
	spec = SPECS[vehicle]
	path = ROOT / "mod" / "meshes" / "drivables" / vehicle / f"{vehicle}_onebody.nif"
	model = load(path)
	root = model.roots[0]
	blocks = list(root.tree())
	body_hits = [node for node in blocks if isinstance(node, NifFormat.NiNode)
		and block_name(node) == "Body"]
	if len(body_hits) != 1:
		raise RuntimeError(f"{vehicle} validation found {len(body_hits)} Body nodes")
	body = body_hits[0]
	doors = {}
	for door_name, hinge in spec["hinges"].items():
		hits = [node for node in blocks if isinstance(node, NifFormat.NiNode)
			and block_name(node) == door_name]
		if len(hits) != 1 or hits[0] not in body.children:
			raise RuntimeError(f"{vehicle} {door_name} is not unique under Body")
		door = hits[0]
		actual = (door.translation.x, door.translation.y, door.translation.z)
		if max(abs(value - wanted) for value, wanted in zip(actual, hinge)) > 0.01 \
				or not door.rotation.is_identity() or door.scale != 1.0 \
				or door.collision_object is not None:
			raise RuntimeError(f"{vehicle} {door_name} hinge transform drifted")
		doors[door_name] = door
	if any(any(isinstance(child, NifFormat.NiTriShape) for child in door.children)
			for door in doors.values()):
		raise RuntimeError(f"{vehicle} still uses detached door shapes")
	shapes = {block_name(shape): shape for shape in blocks
		if isinstance(shape, NifFormat.NiTriShape)}
	door_points = {door_name: [] for door_name in doors}
	for shape_name, counts in spec["parts"].items():
		if shape_name not in shapes:
			raise RuntimeError(f"{vehicle} validation is missing {shape_name}")
		shape = shapes[shape_name]
		skin = shape.skin_instance
		expected_bones = ["Body"] + [door_name for door_name, count in counts.items() if count]
		if skin is None or [block_name(bone) for bone in skin.bones] != expected_bones \
				or direct_parent(root, shape) is not root or skin.skeleton_root is not root \
				or not skin.data.skin_transform.rotation.is_identity() \
				or skin.data.skin_transform.scale != 1.0:
			raise RuntimeError(f"{vehicle} {shape_name} did not retain its body skin")
		owners = {}
		for bone_index, bone_data in enumerate(skin.data.bone_list):
			for weight in bone_data.vertex_weights:
				if abs(weight.weight - 1.0) > 0.001 or weight.index in owners:
					raise RuntimeError(f"{vehicle} {shape_name} has invalid rigid weights")
				owners[weight.index] = bone_index
		if len(owners) != shape.data.num_vertices:
			raise RuntimeError(f"{vehicle} {shape_name} has unowned vertices")
		triangles = shape.data.get_triangles()
		claimed = set()
		for bone_index, door_name in enumerate(expected_bones[1:], 1):
			indices = sorted(set(selected_triangles(vehicle, shape,
				1 if door_name == "DoorFL" else -1)))
			if len(indices) != counts[door_name]:
				raise RuntimeError(f"{vehicle} {shape_name} {door_name} selection drifted")
			claimed.update(indices)
			vertices = {vertex for index in indices for vertex in triangles[index]}
			if any(owners[vertex] != bone_index for vertex in vertices):
				raise RuntimeError(f"{vehicle} {shape_name} {door_name} weights drifted")
			hinge = spec["hinges"][door_name]
			transform = skin.data.bone_list[bone_index].skin_transform.translation
			bone_transform = skin.data.bone_list[bone_index].skin_transform
			if not bone_transform.rotation.is_identity() or bone_transform.scale != 1.0 \
					or max(abs(getattr(transform, axis) + wanted)
						for axis, wanted in zip("xyz", hinge)) > 0.01:
				raise RuntimeError(f"{vehicle} {shape_name} {door_name} bind drifted")
			door_points[door_name].extend((shape.data.vertices[vertex].x,
				shape.data.vertices[vertex].y) for vertex in vertices)
		for index, triangle in enumerate(triangles):
			if index not in claimed and any(owners[vertex] != 0 for vertex in triangle):
				raise RuntimeError(f"{vehicle} {shape_name} body weights drifted")
		partition = skin.skin_partition.skin_partition_blocks[0]
		if partition.num_vertices != shape.data.num_vertices \
				or any(partition.bone_indices[index][0] != owners[index]
					for index in range(shape.data.num_vertices)):
			raise RuntimeError(f"{vehicle} {shape_name} partition drifted")
		shaders = [prop for prop in shape.get_properties()
			if isinstance(prop, NifFormat.BSShaderPPLightingProperty)]
		if len(shaders) != 1 or not shaders[0].shader_flags.sf_skinned:
			raise RuntimeError(f"{vehicle} {shape_name} lost its skinned shader flag")
	for door_name, points in door_points.items():
		side = 1.0 if door_name.endswith("L") else -1.0
		hinge = spec["hinges"][door_name]
		points = [(x - hinge[0], y - hinge[1]) for x, y in points]
		rear = min(points, key=lambda point: point[0])
		angle = -math.radians(65.0) * side
		opened_y = math.sin(angle) * rear[0] + math.cos(angle) * rear[1]
		if side * (opened_y - rear[1]) < 30.0:
			raise RuntimeError(f"{vehicle} {door_name} does not swing outward")
	if sum(shape.data.num_triangles for shape in blocks
			if isinstance(shape, NifFormat.NiTriShape)
			and block_name(shape) not in PRESENTATION_SHAPES) != spec["total_triangles"]:
		raise RuntimeError(f"{vehicle} triangle total drifted")
	bodies = [block for block in blocks if type(block).__name__.startswith("bhkRigidBody")]
	if len(bodies) != 1:
		raise RuntimeError(f"{vehicle} has {len(bodies)} rigid bodies after door authoring")
	source = load(ROOT / "mod" / "meshes" / "drivables" / vehicle / f"{vehicle}.nif")
	if not same_scene(scene_metrics(root, PRESENTATION_SHAPES), scene_metrics(source.roots[0])):
		raise RuntimeError(f"{vehicle} serialized closed pose drifted")
	print(f"{vehicle} doors: {len(spec['parts'])} skinned shapes, closed pose and outward swing PASS")


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("vehicles", nargs="+", choices=tuple(SPECS))
	args = parser.parse_args()
	for vehicle in args.vehicles:
		author(vehicle)


if __name__ == "__main__":
	main()
