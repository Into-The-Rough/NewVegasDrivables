#!/usr/bin/env python3
"""carve the Highwayman front doors into rigid shapes under visual hinges."""

from collections import defaultdict
from pathlib import Path

from pyffi.formats.nif import NifFormat

from split_corvega_hood import build_partition, set_bound


ROOT = Path(__file__).resolve().parents[1]
PATH = ROOT / "mod" / "meshes" / "drivables" / "highwayman" / "highwayman_onebody.nif"
HINGES = {
	"DoorFL": (25.0, 69.0, 55.0),
	"DoorFR": (25.0, -69.0, 55.0),
}
ATTACHMENT_TRIANGLES = {8, 760, 976, 1008}
DOOR_PLANES = (
	(4.0, 70.0, -1024.0),
	(-68.0, 24.0, 412.0),
	(2.0, -90.0, 7310.0),
	(62.0, -4.0, 3730.0),
)


def name(block):
	return block.name.decode() if block.name else ""


def make_node(node_name, translation):
	node = NifFormat.NiNode()
	node.name = node_name.encode()
	node.flags = 14
	node.rotation.set_identity()
	node.translation.x, node.translation.y, node.translation.z = translation
	node.scale = 1.0
	return node


def copy_vertex(data, destination, source):
	data.vertices[destination].x = data.vertices[source].x
	data.vertices[destination].y = data.vertices[source].y
	data.vertices[destination].z = data.vertices[source].z
	data.normals[destination].x = data.normals[source].x
	data.normals[destination].y = data.normals[source].y
	data.normals[destination].z = data.normals[source].z
	data.tangents[destination].x = data.tangents[source].x
	data.tangents[destination].y = data.tangents[source].y
	data.tangents[destination].z = data.tangents[source].z
	data.bitangents[destination].x = data.bitangents[source].x
	data.bitangents[destination].y = data.bitangents[source].y
	data.bitangents[destination].z = data.bitangents[source].z
	for uv_set in range(data.num_uv_sets & 0x3F):
		data.uv_sets[uv_set][destination].u = data.uv_sets[uv_set][source].u
		data.uv_sets[uv_set][destination].v = data.uv_sets[uv_set][source].v
	if data.has_vertex_colors:
		data.vertex_colors[destination].r = data.vertex_colors[source].r
		data.vertex_colors[destination].g = data.vertex_colors[source].g
		data.vertex_colors[destination].b = data.vertex_colors[source].b
		data.vertex_colors[destination].a = data.vertex_colors[source].a


def append_interpolated_vertex(data, left, right, amount):
	destination = data.num_vertices
	data.num_vertices += 1
	data.vertices.update_size()
	data.normals.update_size()
	data.tangents.update_size()
	data.bitangents.update_size()
	data.uv_sets.update_size()
	data.vertex_colors.update_size()
	for axis in "xyz":
		start = getattr(data.vertices[left], axis)
		end = getattr(data.vertices[right], axis)
		setattr(data.vertices[destination], axis, start + (end - start) * amount)
	for vectors in (data.normals, data.tangents, data.bitangents):
		values = []
		for axis in "xyz":
			start = getattr(vectors[left], axis)
			end = getattr(vectors[right], axis)
			values.append(start + (end - start) * amount)
		length = sum(value * value for value in values) ** 0.5
		if length > 1e-8:
			values = [value / length for value in values]
		for axis, value in zip("xyz", values):
			setattr(vectors[destination], axis, value)
	for uv_set in range(data.num_uv_sets & 0x3F):
		for axis in "uv":
			start = getattr(data.uv_sets[uv_set][left], axis)
			end = getattr(data.uv_sets[uv_set][right], axis)
			setattr(data.uv_sets[uv_set][destination], axis,
				start + (end - start) * amount)
	if data.has_vertex_colors:
		for channel in "rgba":
			start = getattr(data.vertex_colors[left], channel)
			end = getattr(data.vertex_colors[right], channel)
			setattr(data.vertex_colors[destination], channel,
				start + (end - start) * amount)
	return destination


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


def welded_groups(shape, triangle_indices):
	vertices = shape.data.vertices
	triangles = shape.data.get_triangles()
	uses = defaultdict(list)
	for triangle_index in triangle_indices:
		for vertex_index in triangles[triangle_index]:
			point = vertices[vertex_index]
			key = (round(point.x, 3), round(point.y, 3), round(point.z, 3))
			uses[key].append(triangle_index)
	adjacency = {triangle_index: set() for triangle_index in triangle_indices}
	for connected in uses.values():
		for triangle_index in connected:
			adjacency[triangle_index].update(connected)
	groups = []
	seen = set()
	for start in triangle_indices:
		if start in seen:
			continue
		pending = [start]
		seen.add(start)
		group = []
		while pending:
			triangle_index = pending.pop()
			group.append(triangle_index)
			for neighbour in adjacency[triangle_index]:
				if neighbour not in seen:
					seen.add(neighbour)
					pending.append(neighbour)
		groups.append(sorted(group))
	return groups


def bounds(shape, triangle_indices):
	triangles = shape.data.get_triangles()
	vertices = shape.data.vertices
	points = [vertices[vertex_index] for triangle_index in triangle_indices
		for vertex_index in triangles[triangle_index]]
	return (
		tuple(min(getattr(point, axis) for point in points) for axis in "xyz"),
		tuple(max(getattr(point, axis) for point in points) for axis in "xyz"),
	)


def panel_candidates(shape, side):
	selected = []
	for triangle_index, triangle in enumerate(shape.data.get_triangles()):
		points = [shape.data.vertices[index] for index in triangle]
		if all(side * point.y > 55.0 and all(a * point.x + b * point.z + c >= 0
				for a, b, c in DOOR_PLANES) for point in points):
			selected.append(triangle_index)
	return selected


def plane_distance(vertex, plane):
	a, b, c = plane
	return a * vertex.x + b * vertex.z + c


def split_polygon(data, polygon, plane_index, intersections):
	plane = DOOR_PLANES[plane_index]
	inside = []
	outside = []
	for slot, left in enumerate(polygon):
		right = polygon[(slot + 1) % len(polygon)]
		left_distance = plane_distance(data.vertices[left], plane)
		right_distance = plane_distance(data.vertices[right], plane)
		left_inside = left_distance >= -1e-5
		right_inside = right_distance >= -1e-5
		(inside if left_inside else outside).append(left)
		if left_inside == right_inside:
			continue
		if abs(left_distance) <= 1e-5:
			intersection = left
		elif abs(right_distance) <= 1e-5:
			intersection = right
		else:
			key = (plane_index, min(left, right), max(left, right))
			intersection = intersections.get(key)
			if intersection is None:
				amount = left_distance / (left_distance - right_distance)
				intersection = append_interpolated_vertex(data, left, right, amount)
				intersections[key] = intersection
		inside.append(intersection)
		outside.append(intersection)

	def clean(values):
		result = []
		for value in values:
			if not result or result[-1] != value:
				result.append(value)
		if len(result) > 1 and result[0] == result[-1]:
			result.pop()
		return result

	return clean(inside), clean(outside)


def triangulate(data, polygon):
	triangles = []
	for index in range(1, len(polygon) - 1):
		triangle = (polygon[0], polygon[index], polygon[index + 1])
		left, middle, right = (data.vertices[vertex] for vertex in triangle)
		first = (middle.x - left.x, middle.y - left.y, middle.z - left.z)
		second = (right.x - left.x, right.y - left.y, right.z - left.z)
		cross = (first[1] * second[2] - first[2] * second[1],
			first[2] * second[0] - first[0] * second[2],
			first[0] * second[1] - first[1] * second[0])
		if sum(value * value for value in cross) > 1e-12:
			triangles.append(triangle)
	return triangles


def clip_panel(shape, side, whole_door):
	data = shape.data
	original_triangles = list(data.get_triangles())
	original_vertex_count = data.num_vertices
	body_triangles = []
	door_triangles = []
	intersections = {}
	for triangle_index, triangle in enumerate(original_triangles):
		if triangle_index in whole_door:
			door_triangles.append(triangle)
			continue
		if not all(side * data.vertices[index].y > 55.0 for index in triangle):
			body_triangles.append(triangle)
			continue
		inside = [list(triangle)]
		outside = []
		for plane_index in range(len(DOOR_PLANES)):
			next_inside = []
			for polygon in inside:
				kept, rejected = split_polygon(data, polygon, plane_index,
					intersections)
				if len(kept) >= 3:
					next_inside.append(kept)
				if len(rejected) >= 3:
					outside.append(rejected)
			inside = next_inside
			if not inside:
				break
		for polygon in outside:
			body_triangles.extend(triangulate(data, polygon))
		for polygon in inside:
			door_triangles.extend(triangulate(data, polygon))
	all_triangles = body_triangles + door_triangles
	data.num_triangles = len(all_triangles)
	data.num_triangle_points = len(all_triangles) * 3
	data.triangles.update_size()
	for slot, triangle in enumerate(all_triangles):
		data.triangles[slot].v_1, data.triangles[slot].v_2, \
			data.triangles[slot].v_3 = triangle
	if data.num_vertices > original_vertex_count:
		body = shape.skin_instance.data.bone_list[0]
		weights = [(weight.index, weight.weight) for weight in body.vertex_weights]
		weights.extend((index, 1.0) for index in
			range(original_vertex_count, data.num_vertices))
		replace_weights(body, weights)
	return list(range(len(body_triangles), len(all_triangles)))


def attachment_groups(shape, side):
	groups = welded_groups(shape, range(shape.data.num_triangles))
	selected = []
	for group in groups:
		if len(group) not in ATTACHMENT_TRIANGLES:
			continue
		minimum, maximum = bounds(shape, group)
		lateral_minimum = minimum[1] if side > 0 else -maximum[1]
		if lateral_minimum > 55.0 and minimum[0] > -55.0 and maximum[0] < 40.0 \
				and minimum[2] > 70.0 and maximum[2] < 109.0:
			selected.extend(group)
	return selected


def door_triangles(shape, side):
	shape_name = name(shape)
	if shape_name == "HighwaymanBody0":
		attachments = set(attachment_groups(shape, side))
		return clip_panel(shape, side, attachments)
	if shape_name == "HighwaymanBody1":
		candidates = panel_candidates(shape, side)
		groups = welded_groups(shape, candidates)
		return max(groups, key=len)
	return []


def split_side(shape, marker, hinge, side):
	data = shape.data
	selected_indices = door_triangles(shape, side)
	triangles = list(data.get_triangles())
	selected = [triangles[index] for index in selected_indices]
	selected_set = set(selected_indices)
	rest = [triangle for index, triangle in enumerate(triangles)
		if index not in selected_set]
	used = sorted({index for triangle in selected for index in triangle})
	rest_used = {index for triangle in rest for index in triangle}
	boundary = sorted(set(used).intersection(rest_used))
	interior = sorted(set(used).difference(rest_used))
	old_vertex_count = data.num_vertices
	duplicates = {index: old_vertex_count + slot
		for slot, index in enumerate(boundary)}
	data.num_vertices = old_vertex_count + len(boundary)
	data.vertices.update_size()
	data.normals.update_size()
	data.tangents.update_size()
	data.bitangents.update_size()
	data.uv_sets.update_size()
	data.vertex_colors.update_size()
	for source, destination in duplicates.items():
		copy_vertex(data, destination, source)

	def owned(index):
		return duplicates.get(index, index)

	remapped = [tuple(owned(index) for index in triangle) for triangle in selected]
	all_triangles = rest + remapped
	data.num_triangles = len(all_triangles)
	data.num_triangle_points = len(all_triangles) * 3
	data.triangles.update_size()
	for slot, triangle in enumerate(all_triangles):
		data.triangles[slot].v_1, data.triangles[slot].v_2, \
			data.triangles[slot].v_3 = triangle

	skin = shape.skin_instance
	skin_data = skin.data
	old_bone_count = skin.num_bones
	old_weights = [[(weight.index, weight.weight) for weight in bone.vertex_weights]
		for bone in skin_data.bone_list]
	door_vertices = set(interior).union(duplicates.values())
	skin.num_bones = old_bone_count + 1
	skin.bones.update_size()
	skin.bones[old_bone_count] = marker
	skin_data.num_bones = old_bone_count + 1
	skin_data.bone_list.update_size()
	replace_weights(skin_data.bone_list[0], [(index, weight)
		for index, weight in old_weights[0] if index not in interior])
	for bone_index in range(1, old_bone_count):
		replace_weights(skin_data.bone_list[bone_index], old_weights[bone_index])
	set_bone_data(skin_data.bone_list[old_bone_count], hinge,
		data.vertices, door_vertices)
	partition = build_partition(data.num_vertices, all_triangles)
	part = partition.skin_partition_blocks[0]
	part.num_bones = old_bone_count + 1
	part.bones.update_size()
	for bone_index in range(old_bone_count + 1):
		part.bones[bone_index] = bone_index
	for bone_index in range(1, old_bone_count):
		for index, weight in old_weights[bone_index]:
			if weight > 0.999:
				part.bone_indices[index][0] = bone_index
	for index in door_vertices:
		part.bone_indices[index][0] = old_bone_count
	skin.skin_partition = partition
	skin_data.skin_partition = partition
	set_bound(data)
	return len(selected), len(door_vertices), len(boundary)


def split_shape(shape, doors):
	results = {}
	for door_name, marker in doors.items():
		hinge = HINGES[door_name]
		side = 1 if door_name.endswith("L") else -1
		results[door_name] = split_side(shape, marker, hinge, side)
	return results


def main():
	from repair_car_doors import build
	build('highwayman', PATH)


if __name__ == "__main__":
	main()
