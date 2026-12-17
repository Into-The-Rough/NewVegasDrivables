#!/usr/bin/env python3
"""Build one persistent visual, physics and presentation NIF for road vehicles."""

import argparse
import os
import subprocess
import sys
from pathlib import Path

if os.environ.get("PYTHONHASHSEED") != "0":
	env = os.environ.copy()
	env["PYTHONHASHSEED"] = "0"
	os.execve(sys.executable, [sys.executable] + sys.argv, env)

from pyffi.formats.nif import NifFormat


ROOT = Path(__file__).resolve().parents[1]
UNITS_PER_HAVOK = 7.0
POSE_TOL = 0.1
CORE_NODES = {"Bip01", "Base", "RotControl", "Body", "SteerFL", "SteerFR",
	"WheelFL", "WheelFR", "WheelRL", "WheelRR"}
RIGID_VISUAL_NODES = {"Body", "WheelFL", "WheelFR", "WheelRL", "WheelRR"}
PRESERVED_SKINS = {
	"corvega": {"CorvegaBodyBody"},
	"hotrod": {"HotrodPrimary", "HotrodSecondary"},
	"old_rusty_car": {"OldRustyCarBody"},
	"truck_flatbed": {"Body_Flatbed", "Body_CabBed"},
	"truck_army": {"Body_CabBed"},
	"truck_fire": {"Body_CabBed", "Body_Ladder"},
	"death_car": {"DeathCarBody", "DeathCarChrome", "DeathCarTrim"},
	"pershing": {"TrackL", "TrackR"},
}
SPECS = {
	"go_kart": (170.0, 5.0),
	"buggy": (1200.0, 5.0),
	"hotrod": (1500.0, 5.0),
	"old_rusty_car": (1500.0, 5.0),
	"buggy_736": (1300.0, 5.0),
	"corvega": (1850.0, 5.0),
	"truck_flatbed": (6000.0, 5.0),
	"truck_army": (6500.0, 5.0),
	"truck_fire": (7500.0, 5.0),
	"patrol_car": (1500.0, 12.0),
	"death_car": (1600.0, 5.0),
	"golf_cart": (350.0, 5.0),
	"formula": (900.0, 5.0),
	"pershing": (42000.0, 5.0),
}
AUTHORED_DOOR_VEHICLES = {"hotrod", "old_rusty_car", "truck_flatbed", "truck_army", "truck_fire", "death_car"}
#overhangs the collision hull deliberately leaves out, a gun barrel is not armour
PROXY_OVERHANGS = {"pershing": {"Gun"}}
REAR_LAMP_SPECS = {
	"buggy": ("BuggyBodyLights", (24, 22), None),
	"buggy_736": ("Type73607Body", (26, 22), (26, 22)),
	"corvega": ("CorvegaBodyBody", (102, 90), (62, 72)),
	"death_car": ("DeathCarBody", (24, 20), (24, 20)),
	"hotrod": ("HotrodPrimary", (32, 28), None),
	"old_rusty_car": ("OldRustyCarBody", (28, 28), (28, 28)),
	"patrol_car": ("PatrolCarBody", (100, 48), (54, 32)),
	"truck_flatbed": ("Body_CabBed", (10, 6), (10, 6)),
	"truck_army": ("Body_CabBed", (10, 6), (10, 6)),
	"truck_fire": ("Body_CabBed", (10, 6), (10, 6)),
}
#the rear glow quads split into brake above and reverse below this height
REAR_LAMP_SPLIT = {"old_rusty_car": 60.5, "truck_flatbed": 96.8875, "truck_army": 96.8875, "truck_fire": 54.129}


def load(path):
	data = NifFormat.Data()
	with path.open("rb") as stream:
		data.read(stream)
	if len(data.roots) != 1:
		raise ValueError(f"{path} has {len(data.roots)} roots, expected one")
	return data


def mat3(rotation):
	return ((rotation.m_11, rotation.m_12, rotation.m_13),
		(rotation.m_21, rotation.m_22, rotation.m_23),
		(rotation.m_31, rotation.m_32, rotation.m_33))


def mat3_mul(a, b):
	return tuple(tuple(sum(a[i][k] * b[k][j] for k in range(3))
		for j in range(3)) for i in range(3))


def mat3_vec(a, value):
	return tuple(sum(a[i][k] * value[k] for k in range(3)) for i in range(3))


def world_map(root):
	result = {}

	def walk(node, rotation, translation, scale):
		local = (node.translation.x, node.translation.y, node.translation.z)
		rotated = mat3_vec(rotation, local)
		world_translation = tuple(translation[i] + scale * rotated[i] for i in range(3))
		#nif rotations act on row vectors, the map keeps the transposed column form mat3_vec applies
		local_rotation = mat3(node.rotation)
		world_rotation = mat3_mul(rotation, tuple(tuple(local_rotation[j][i] for j in range(3)) for i in range(3)))
		world_scale = scale * node.scale
		result[id(node)] = (world_rotation, world_translation, world_scale)
		for child in getattr(node, "children", []):
			if child is not None:
				walk(child, world_rotation, world_translation, world_scale)

	walk(root, ((1, 0, 0), (0, 1, 0), (0, 0, 1)), (0, 0, 0), 1.0)
	return result


def transform_point(world, vertex):
	rotation, translation, scale = world
	local = (vertex.x, vertex.y, vertex.z)
	rotated = mat3_vec(rotation, local)
	return tuple(translation[i] + scale * rotated[i] for i in range(3))


def scene_metrics(root, ignored=()):
	worlds = world_map(root)
	count = 0
	points = 0
	minimum = [float("inf")] * 3
	maximum = [float("-inf")] * 3
	total = [0.0] * 3
	total_sq = [0.0] * 3
	for shape in root.tree():
		if not isinstance(shape, NifFormat.NiTriShape):
			continue
		if shape.name and shape.name.decode() in ignored:
			continue
		for triangle in shape.data.get_triangles():
			count += 1
			for index in triangle:
				point = transform_point(worlds[id(shape)], shape.data.vertices[index])
				points += 1
				for axis in range(3):
					minimum[axis] = min(minimum[axis], point[axis])
					maximum[axis] = max(maximum[axis], point[axis])
					total[axis] += point[axis]
					total_sq[axis] += point[axis] * point[axis]
	return count, points, minimum, maximum, total, total_sq


def same_scene(a, b):
	if a[0] != b[0] or a[1] != b[1]:
		return False
	for values_a, values_b, tolerance in ((a[2], b[2], POSE_TOL),
			(a[3], b[3], POSE_TOL)):
		if any(abs(values_a[axis] - values_b[axis]) > tolerance for axis in range(3)):
			return False
	for axis in range(3):
		if abs(a[4][axis] - b[4][axis]) / a[1] > 0.01:
			return False
		if abs(a[5][axis] - b[5][axis]) / a[1] > 1.0:
			return False
	return True


def hull_points(body):
	shapes = list(body.shape.sub_shapes) \
		if type(body.shape).__name__ == "bhkListShape" else [body.shape]
	points = []
	for shape in shapes:
		if type(shape).__name__ != "bhkConvexVerticesShape":
			raise ValueError(f"proxy shape tree holds {type(shape).__name__}, expected convex children")
		points += [(vertex.x, vertex.y, vertex.z) for vertex in shape.vertices]
	return points


def check_shared_origin(root, body, tolerance, overhangs=()):
	hull = [[coordinate * UNITS_PER_HAVOK for coordinate in point]
		for point in hull_points(body)]
	vertices = [(vertex.x, vertex.y, vertex.z) for block in root.tree()
		if isinstance(block, NifFormat.NiTriShape) and block.name.decode() not in overhangs
		for vertex in block.data.vertices]
	for axis in (0, 1):
		for pick in (min, max):
			gap = abs(pick(point[axis] for point in hull)
				- pick(vertex[axis] for vertex in vertices))
			if gap > tolerance:
				raise ValueError(f"hull and visual bounds disagree by {gap:.1f} units on axis {axis}")


def body_summary(body):
	inertia = body.inertia
	return {
		"type": type(body).__name__,
		"mass": body.mass,
		"layer": (body.havok_col_filter.layer, body.havok_col_filter.flags_and_part_number),
		"layer_copy": (body.havok_col_filter_copy.layer,
			body.havok_col_filter_copy.flags_and_part_number),
		"motion_system": body.motion_system,
		"quality_type": body.quality_type,
		"center": (body.center.x, body.center.y, body.center.z),
		"inertia": (inertia.m_11, inertia.m_22, inertia.m_33,
			inertia.m_12, inertia.m_13, inertia.m_23),
		"translation": (body.translation.x, body.translation.y, body.translation.z),
		"rotation": (body.rotation.w, body.rotation.x, body.rotation.y, body.rotation.z),
		"damping": (body.linear_damping, body.angular_damping),
		"friction": body.friction,
		"restitution": body.restitution,
		"shape": type(body.shape).__name__,
		"hull": hull_points(body),
	}


def named_nodes(root, name):
	return [block for block in root.tree() if isinstance(block, NifFormat.NiNode)
		and block.name and block.name.decode() == name]


def set_bound(data):
	vertices = data.vertices
	cx = sum(vertex.x for vertex in vertices) / len(vertices)
	cy = sum(vertex.y for vertex in vertices) / len(vertices)
	cz = sum(vertex.z for vertex in vertices) / len(vertices)
	data.center.x, data.center.y, data.center.z = cx, cy, cz
	data.radius = max(((vertex.x - cx) ** 2 + (vertex.y - cy) ** 2
		+ (vertex.z - cz) ** 2) ** 0.5 for vertex in vertices)


def copy_vertex_data(source, indices, triangles):
	data = NifFormat.NiTriShapeData()
	data.num_vertices = len(indices)
	data.has_vertices = source.has_vertices
	data.vertices.update_size()
	data.has_normals = source.has_normals
	data.normals.update_size()
	data.num_uv_sets = source.num_uv_sets
	data.has_uv = source.has_uv
	data.uv_sets.update_size()
	data.has_vertex_colors = source.has_vertex_colors
	data.vertex_colors.update_size()
	data.extra_vectors_flags = source.extra_vectors_flags
	data.tangents.update_size()
	data.bitangents.update_size()
	data.consistency_flags = source.consistency_flags
	for new, old in enumerate(indices):
		data.vertices[new].x = source.vertices[old].x
		data.vertices[new].y = source.vertices[old].y
		data.vertices[new].z = source.vertices[old].z
		if source.has_normals:
			data.normals[new].x = source.normals[old].x
			data.normals[new].y = source.normals[old].y
			data.normals[new].z = source.normals[old].z
		if source.extra_vectors_flags:
			data.tangents[new].x = source.tangents[old].x
			data.tangents[new].y = source.tangents[old].y
			data.tangents[new].z = source.tangents[old].z
			data.bitangents[new].x = source.bitangents[old].x
			data.bitangents[new].y = source.bitangents[old].y
			data.bitangents[new].z = source.bitangents[old].z
		for uv_set in range(source.num_uv_sets & 0x3F):
			data.uv_sets[uv_set][new].u = source.uv_sets[uv_set][old].u
			data.uv_sets[uv_set][new].v = source.uv_sets[uv_set][old].v
		if source.has_vertex_colors:
			data.vertex_colors[new].r = source.vertex_colors[old].r
			data.vertex_colors[new].g = source.vertex_colors[old].g
			data.vertex_colors[new].b = source.vertex_colors[old].b
			data.vertex_colors[new].a = source.vertex_colors[old].a
	data.num_triangles = len(triangles)
	data.num_triangle_points = len(triangles) * 3
	data.has_triangles = True
	data.triangles.update_size()
	for index, triangle in enumerate(triangles):
		data.triangles[index].v_1, data.triangles[index].v_2, data.triangles[index].v_3 = triangle
	set_bound(data)
	return data


def clipped_lamp_data(source, triangles, height, above):
	records = []
	indices = {}
	mapped = []

	def record(index):
		vertex = source.vertices[index]
		normal = source.normals[index]
		uv = source.uv_sets[0][index]
		return ((vertex.x, vertex.y, vertex.z),
			(normal.x, normal.y, normal.z), (uv.u, uv.v))

	def mix(a, b, amount):
		return tuple(tuple(a[group][axis]
			+ (b[group][axis] - a[group][axis]) * amount
			for axis in range(len(a[group]))) for group in range(3))

	def add(value):
		position, normal, uv = value
		length = sum(axis * axis for axis in normal) ** 0.5
		normal = tuple(axis / length for axis in normal)
		value = position, normal, uv
		key = tuple(round(axis, 6) for group in value for axis in group)
		if key not in indices:
			indices[key] = len(records)
			records.append(value)
		return indices[key]

	def inside(value):
		return value[0][2] >= height if above else value[0][2] <= height

	for triangle in triangles:
		polygon = [record(index) for index in triangle]
		clipped = []
		for current, following in zip(polygon, polygon[1:] + polygon[:1]):
			current_inside = inside(current)
			following_inside = inside(following)
			if current_inside and following_inside:
				clipped.append(following)
			elif current_inside != following_inside:
				amount = (height - current[0][2]) \
					/ (following[0][2] - current[0][2])
				clipped.append(mix(current, following, amount))
				if following_inside:
					clipped.append(following)
		if len(clipped) < 3:
			continue
		polygon_indices = [add(value) for value in clipped]
		for index in range(1, len(polygon_indices) - 1):
			mapped.append((polygon_indices[0], polygon_indices[index],
				polygon_indices[index + 1]))

	data = NifFormat.NiTriShapeData()
	data.num_vertices = len(records)
	data.has_vertices = True
	data.vertices.update_size()
	data.has_normals = True
	data.normals.update_size()
	data.num_uv_sets = 1
	data.has_uv = True
	data.uv_sets.update_size()
	data.consistency_flags = source.consistency_flags
	for index, (position, normal, uv) in enumerate(records):
		data.vertices[index].x, data.vertices[index].y, data.vertices[index].z = position
		data.normals[index].x, data.normals[index].y, data.normals[index].z = normal
		data.uv_sets[0][index].u, data.uv_sets[0][index].v = uv
	data.num_triangles = len(mapped)
	data.num_triangle_points = len(mapped) * 3
	data.has_triangles = True
	data.triangles.update_size()
	for index, triangle in enumerate(mapped):
		data.triangles[index].v_1, data.triangles[index].v_2, \
			data.triangles[index].v_3 = triangle
	set_bound(data)
	return data


def new_shape(source, name, data):
	shape = NifFormat.NiTriShape()
	shape.name = name.encode()
	shape.flags = source.flags
	shape.rotation.set_identity()
	shape.scale = 1.0
	shape.data = data
	shape.num_properties = source.num_properties
	shape.properties.update_size()
	for index in range(source.num_properties):
		shape.properties[index] = source.properties[index]
	return shape


def clear_skinned_flag(shape):
	for prop in shape.get_properties():
		if "ShaderPPLighting" in type(prop).__name__ and prop.shader_flags.sf_skinned:
			prop.shader_flags.sf_skinned = 0


def lamp_properties(colour):
	texture_path = b"textures\\drivables\\rear_lamp_glow.dds"
	alpha = NifFormat.NiAlphaProperty()
	alpha.flags = 4109
	material = NifFormat.NiMaterialProperty()
	for field in (material.ambient_color, material.diffuse_color,
			material.emissive_color):
		field.r, field.g, field.b = colour
	material.glossiness = 18.0
	material.alpha = 1.0
	shader = NifFormat.BSShaderNoLightingProperty()
	shader.shader_type = 33
	shader.shader_flags.sf_empty = 1
	shader.shader_flags.sf_vertex_alpha = 1
	shader.shader_flags.sf_alpha_texture = 1
	shader.shader_flags.sf_remappable_textures = 1
	shader.shader_flags.sf_z_buffer_test = 1
	shader.texture_clamp_mode = 3
	shader.file_name = texture_path
	texture = NifFormat.NiSourceTexture()
	texture.use_external = 1
	texture.file_name = texture_path
	texture.pixel_layout = 6
	texture.use_mipmaps = 1
	texture.alpha_format = 3
	texture.is_static = 1
	texture.direct_render = True
	texturing = NifFormat.NiTexturingProperty()
	texturing.flags = 4
	texturing.texture_count = 9
	texturing.has_base_texture = True
	texturing.base_texture.source = texture
	texturing.base_texture.clamp_mode = 3
	texturing.base_texture.filter_mode = 2
	stencil = NifFormat.NiStencilProperty()
	stencil.flags = 19840
	return [alpha, material, shader, texturing, stencil]


def rear_lamp_triangles(vehicle, shape, brake):
	triangles = []
	for triangle in shape.data.get_triangles():
		vertices = [shape.data.vertices[index] for index in triangle]
		normals = [shape.data.normals[index] for index in triangle]
		uvs = [shape.data.uv_sets[0][index] for index in triangle]
		centre = [sum(getattr(vertex, axis) for vertex in vertices) / 3
			for axis in "xyz"]
		normal_x = sum(normal.x for normal in normals) / 3
		u = sum(uv.u for uv in uvs) / 3
		v = sum(uv.v for uv in uvs) / 3
		if vehicle == "patrol_car":
			selected = centre[0] < -175 and abs(centre[1]) > 60 \
				and 60 < centre[2] < 90 and u > 6.1 and 0.70 < v < 0.85 \
				and normal_x < -0.1 and ((centre[2] > 75) == brake)
		elif vehicle == "buggy_736":
			selected = centre[0] < -162 and 38 < centre[2] < 50 \
				and normal_x < -0.25 and 0.37 < v < 0.40 \
				and (abs(centre[1]) > 48 if brake else 35 < abs(centre[1]) < 40)
		elif vehicle == "buggy":
			selected = brake and centre[0] < -157 and abs(centre[1]) < 7 \
				and 70 < centre[2] < 77 and normal_x < -0.25 \
				and 0 < u < 0.55 and 0.39 < v < 0.74
		elif vehicle == "corvega":
			selected = centre[0] < -205 and ((68 < abs(centre[1]) < 88 \
				and 55 < centre[2] < 86 and u > 0.94 and 0.09 < v < 0.20)
				if brake else (centre[0] < -228 and 85 < abs(centre[1]) < 95 \
					and 51 < centre[2] < 61 and 0.45 < u < 0.53 \
					and 0.59 < v < 0.63))
		elif vehicle == "death_car":
			selected = normal_x < -0.99 and abs(centre[1]) > 68 \
				and ((centre[0] < -193.8 and 64 < centre[2] < 78) if brake
					else (centre[0] < -193 and 40 < centre[2] < 51))
		elif vehicle == "old_rusty_car":
			selected = centre[0] < -205.8 and 60 < abs(centre[1]) < 67 \
				and 52 < centre[2] < 73 and normal_x < -0.8 \
				and 0.60 < u < 0.65 and 0.19 < v < 0.205
		elif vehicle == "hotrod":
			selected = brake and centre[0] < -109.5 \
				and 29 < abs(centre[1]) < 35 and 54 < centre[2] < 59 \
				and normal_x < -0.9 and 0.82 < u < 0.845 \
				and 0.64 < v < 0.67
		elif vehicle in ("truck_flatbed", "truck_army"):
			selected = centre[0] < -368 and abs(centre[1]) > 90 \
				and 88 < centre[2] < 106 and normal_x < -0.99 \
				and 0 < u < 0.07 and 0.61 < v < 0.69
		elif vehicle == "truck_fire":
			#the same lamp pair sits low and inboard under the hose bed
			selected = -370 < centre[0] < -368 and 40 < abs(centre[1]) < 70 \
				and 45 < centre[2] < 63 and normal_x < -0.99 \
				and 0 < u < 0.07 and 0.61 < v < 0.69
		else:
			raise ValueError(f"{vehicle} has no rear lamp face contract")
		if selected:
			triangles.append(triangle)
	return triangles


def make_rear_lamp_shape(vehicle, source, name, brake, colour):
	triangles = rear_lamp_triangles(vehicle, source, brake)
	spec = REAR_LAMP_SPECS[vehicle][1 if brake else 2]
	if spec is None:
		raise ValueError(f"{vehicle} does not define {name}")
	if vehicle in REAR_LAMP_SPLIT:
		data = clipped_lamp_data(source.data, triangles, REAR_LAMP_SPLIT[vehicle], brake)
	else:
		used = sorted({index for triangle in triangles for index in triangle})
		remap = {old: new for new, old in enumerate(used)}
		mapped = [tuple(remap[index] for index in triangle) for triangle in triangles]
		data = copy_vertex_data(source.data, used, mapped)
	if (data.num_vertices, data.num_triangles) != spec:
		raise ValueError(f"{vehicle} {name} is {data.num_vertices}v/"
			f"{data.num_triangles}t, expected {spec[0]}v/{spec[1]}t")
	data.has_vertex_colors = True
	data.vertex_colors.update_size()
	for index, vertex in enumerate(data.vertices):
		normal = data.normals[index]
		vertex.x += normal.x * 0.72
		vertex.y += normal.y * 0.72
		vertex.z += normal.z * 0.72
		vertex_colour = data.vertex_colors[index]
		vertex_colour.r = vertex_colour.g = vertex_colour.b = vertex_colour.a = 1.0
	set_bound(data)
	shape = NifFormat.NiTriShape()
	shape.name = name.encode()
	shape.flags = source.flags & ~1
	shape.rotation.set_identity()
	shape.scale = 1.0
	shape.data = data
	properties = lamp_properties(colour)
	shape.num_properties = len(properties)
	shape.properties.update_size()
	for index, prop in enumerate(properties):
		shape.properties[index] = prop
	return shape


def add_rear_lamps(vehicle, root, rig):
	source_name = REAR_LAMP_SPECS[vehicle][0]
	shapes = [shape for shape in root.tree()
		if isinstance(shape, NifFormat.NiTriShape)
		and shape.name and shape.name.decode() == source_name]
	if len(shapes) != 1:
		raise ValueError(f"{vehicle} lamp source {source_name} is not unique")
	node_names = ["BrakeLights"]
	if REAR_LAMP_SPECS[vehicle][2] is not None:
		node_names.append("ReverseLights")
	for name in node_names:
		if named_nodes(root, name):
			raise ValueError(f"{vehicle} already contains {name}")
	brake = NifFormat.NiNode()
	brake.name = b"BrakeLights"
	brake.flags = 0xF
	brake.rotation.set_identity()
	brake.scale = 1.0
	brake.add_child(make_rear_lamp_shape(vehicle, shapes[0], "RearLampBrakeGlow",
		True, (1.0, 0.01, 0.002)))
	rig["Body"].add_child(brake)
	if REAR_LAMP_SPECS[vehicle][2] is not None:
		reverse = NifFormat.NiNode()
		reverse.name = b"ReverseLights"
		reverse.flags = 0xF
		reverse.rotation.set_identity()
		reverse.scale = 1.0
		reverse.add_child(make_rear_lamp_shape(vehicle, shapes[0],
			"RearLampReverseGlow", False, (1.0, 0.90, 0.72)))
		rig["Body"].add_child(reverse)


def validate_rear_lamps(vehicle, root):
	body = named_nodes(root, "Body")
	if len(body) != 1:
		raise ValueError(f"{vehicle} lamp validation cannot find Body")
	brake_spec, reverse_spec = REAR_LAMP_SPECS[vehicle][1:]
	contracts = [("BrakeLights", "RearLampBrakeGlow", *brake_spec)]
	if reverse_spec is not None:
		contracts.append(("ReverseLights", "RearLampReverseGlow", *reverse_spec))
	elif named_nodes(root, "ReverseLights"):
		raise ValueError(f"{vehicle} unexpectedly contains ReverseLights")
	for node_name, shape_name, vertices, triangles in contracts:
		nodes = named_nodes(root, node_name)
		if len(nodes) != 1 or nodes[0] not in body[0].children or not (nodes[0].flags & 1):
			raise ValueError(f"{vehicle} {node_name} is not authored hidden under Body")
		shapes = [block for block in root.tree()
			if isinstance(block, NifFormat.NiTriShape) and block.name
			and block.name.decode() == shape_name]
		if len(shapes) != 1 or shapes[0] not in nodes[0].children:
			raise ValueError(f"{vehicle} {shape_name} is not unique under {node_name}")
		shape = shapes[0]
		if shape.data.num_vertices != vertices or shape.data.num_triangles != triangles:
			raise ValueError(f"{vehicle} {shape_name} is {shape.data.num_vertices}v/"
				f"{shape.data.num_triangles}t, expected {vertices}v/{triangles}t")
		shaders = [prop for prop in shape.get_properties()
			if isinstance(prop, NifFormat.BSShaderNoLightingProperty)]
		if len(shaders) != 1 or shaders[0].file_name \
				!= b"textures\\drivables\\rear_lamp_glow.dds":
			raise ValueError(f"{vehicle} {shape_name} has the wrong glow texture")
		if not shaders[0].shader_flags.sf_vertex_alpha \
				or not shaders[0].shader_flags.sf_alpha_texture:
			raise ValueError(f"{vehicle} {shape_name} is not authored as a glow pass")
		alphas = [prop for prop in shape.get_properties()
			if isinstance(prop, NifFormat.NiAlphaProperty)]
		if len(alphas) != 1 or alphas[0].flags != 4109:
			raise ValueError(f"{vehicle} {shape_name} has the wrong alpha blend")
		if not shape.data.has_vertex_colors \
				or any(abs(colour.a - 1.0) > 1e-4 for colour in shape.data.vertex_colors):
			raise ValueError(f"{vehicle} {shape_name} has invalid glow vertex alpha")


def parent_rigid_shapes(root, rig, preserved=()):
	converted = 0
	for shape in list(root.children):
		if not isinstance(shape, NifFormat.NiTriShape):
			continue
		skin = shape.skin_instance
		if not skin:
			raise ValueError(f"{shape.name.decode()} is unskinned before conversion")
		overall = skin.data.skin_transform
		if not overall.rotation.is_identity() or overall.scale != 1.0 \
				or max(abs(overall.translation.x), abs(overall.translation.y),
					abs(overall.translation.z)) > 1e-4:
			raise ValueError(f"{shape.name.decode()} has a non-trivial overall skin transform")
		if not shape.rotation.is_identity() or shape.scale != 1.0 \
				or max(abs(shape.translation.x), abs(shape.translation.y),
					abs(shape.translation.z)) > 1e-4:
			raise ValueError(f"{shape.name.decode()} carries an unsupported local transform")
		bone_for_vertex = {}
		for bone_index, bone_data in enumerate(skin.data.bone_list):
			for weight in bone_data.vertex_weights:
				if weight.weight > 0.999:
					if weight.index in bone_for_vertex:
						raise ValueError(f"{shape.name.decode()} vertex {weight.index} has two rigid owners")
					bone_for_vertex[weight.index] = bone_index
				elif weight.weight > 0.001:
					raise ValueError(f"{shape.name.decode()} has deforming skin weights")
		if shape.name.decode() in preserved:
			for bone_index, bone in enumerate(skin.bones):
				bone_name = bone.name.decode()
				if bone_name not in rig:
					raise ValueError(f"{shape.name.decode()} uses missing rig bone {bone_name}")
				skin.bones[bone_index] = rig[bone_name]
			continue
		by_bone = {}
		for triangle in shape.data.get_triangles():
			owners = {bone_for_vertex.get(index) for index in triangle}
			if None in owners or len(owners) != 1:
				raise ValueError(f"{shape.name.decode()} has a cross-bone triangle")
			by_bone.setdefault(owners.pop(), []).append(triangle)
		root.remove_child(shape)
		for bone_index, triangles in sorted(by_bone.items()):
			bone = skin.bones[bone_index]
			bone_name = bone.name.decode()
			if bone_name not in rig:
				raise ValueError(f"{shape.name.decode()} uses missing rig bone {bone_name}")
			used = sorted({index for triangle in triangles for index in triangle})
			remap = {old: new for new, old in enumerate(used)}
			mapped = [tuple(remap[index] for index in triangle) for triangle in triangles]
			part_name = shape.name.decode() if len(by_bone) == 1 \
				else f"{shape.name.decode()}_{bone_name}"
			part = new_shape(shape, part_name,
				copy_vertex_data(shape.data, used, mapped))
			transform = skin.data.bone_list[bone_index].skin_transform
			part.rotation = transform.rotation
			part.translation.x = transform.translation.x
			part.translation.y = transform.translation.y
			part.translation.z = transform.translation.z
			part.scale = transform.scale
			clear_skinned_flag(part)
			rig[bone_name].add_child(part)
			converted += 1
	return converted


def build(vehicle):
	expected_mass, origin_tolerance = SPECS[vehicle]
	directory = ROOT / "mod" / "meshes" / "drivables" / vehicle
	visual_path = directory / f"{vehicle}.nif"
	proxy_path = directory / f"{vehicle}_physproxy.nif"
	skeleton_path = directory / "skeleton.nif"
	output_path = directory / f"{vehicle}_onebody.nif"
	visual = load(visual_path)
	proxy = load(proxy_path)
	skeleton = load(skeleton_path)
	root = visual.roots[0]
	proxy_root = proxy.roots[0]
	collision = proxy_root.collision_object
	if collision is None or type(collision).__name__ != "bhkCollisionObject":
		raise ValueError(f"{vehicle} physproxy root has no bhkCollisionObject")
	if root.collision_object is not None:
		raise ValueError(f"{vehicle} visual root already has collision")
	if abs(collision.body.mass - expected_mass) > 0.01:
		raise ValueError(f"{vehicle} proxy mass {collision.body.mass:.0f} != profile {expected_mass:.0f}")
	if collision.body.motion_system != 3 or collision.body.quality_type != 5:
		raise ValueError(f"{vehicle} proxy is not a dynamic moving rigid body")
	check_shared_origin(root, collision.body, origin_tolerance, PROXY_OVERHANGS.get(vehicle, ()))
	source_scene = scene_metrics(root)
	flat_names = sorted({bone.name.decode() for shape in root.children
		if isinstance(shape, NifFormat.NiTriShape) for bone in shape.skin_instance.bones})
	required_visual_nodes = RIGID_VISUAL_NODES
	if vehicle == "golf_cart":
		required_visual_nodes = required_visual_nodes - {"WheelFR"}
	#the tank's four contacts are empties on the outer road wheels, its running gear spins on its own bones
	if vehicle == "pershing":
		required_visual_nodes = {"Body"}
	if missing := required_visual_nodes - set(flat_names):
		raise ValueError(f"{vehicle} visual is missing rigid bones {sorted(missing)}")
	visual_worlds = world_map(root)
	bind_worlds = {}
	for name in flat_names:
		hits = [child for child in root.children if isinstance(child, NifFormat.NiNode)
			and child.name.decode() == name]
		if len(hits) != 1:
			raise ValueError(f"{vehicle} flat bone {name} occurs {len(hits)} times")
		bind_worlds[name] = visual_worlds[id(hits[0])][1]
	if skeleton.roots[0].num_children != 1:
		raise ValueError(f"{vehicle} skeleton does not hold one Bip01 chain")
	bip = skeleton.roots[0].children[0]
	if bip.name.decode() != "Bip01" or bip.num_children != 1 \
			or bip.children[0].name.decode() != "Base":
		raise ValueError(f"{vehicle} skeleton hierarchy is not Bip01/Base")
	base = bip.children[0]
	if base.num_children != 1 or base.children[0].name.decode() != "RotControl":
		raise ValueError(f"{vehicle} skeleton hierarchy is missing RotControl")
	base.rotation.set_identity()
	for node in bip.tree():
		if isinstance(node, NifFormat.NiAVObject):
			node.collision_object = None
	rig = {}
	for node in bip.tree():
		if isinstance(node, NifFormat.NiNode) and node.name:
			name = node.name.decode()
			if name in rig:
				raise ValueError(f"{vehicle} rig node {name} occurs more than once")
			rig[name] = node
	if missing := CORE_NODES - set(rig):
		raise ValueError(f"{vehicle} skeleton is missing {sorted(missing)}")
	root.__class__ = NifFormat.BSFadeNode
	root.add_child(bip)
	rig_worlds = world_map(root)
	for name in flat_names:
		gap = max(abs(bind_worlds[name][axis] - rig_worlds[id(rig[name])][1][axis])
			for axis in range(3))
		if gap > POSE_TOL:
			raise ValueError(f"{vehicle} rig {name} misses its bind by {gap:.4f}")
	preserved = PRESERVED_SKINS.get(vehicle, set())
	converted = parent_rigid_shapes(root, rig, preserved)
	for name in flat_names:
		hits = [child for child in list(root.children)
			if isinstance(child, NifFormat.NiNode) and child.name.decode() == name]
		if len(hits) != 1:
			raise ValueError(f"{vehicle} cannot drop flat bone {name}")
		root.remove_child(hits[0])
	if vehicle in REAR_LAMP_SPECS:
		add_rear_lamps(vehicle, root, rig)
	collision.body.havok_col_filter.layer = 35
	collision.body.havok_col_filter.flags_and_part_number = 0
	collision.body.havok_col_filter_copy.layer = 35
	collision.body.havok_col_filter_copy.flags_and_part_number = 0
	root.collision_object = collision
	collision.target = root
	proxy_bsx = [extra for extra in proxy_root.get_extra_datas()
		if isinstance(extra, NifFormat.BSXFlags)]
	skeleton_bsx = [extra for extra in skeleton.roots[0].get_extra_datas()
		if isinstance(extra, NifFormat.BSXFlags)]
	if len(proxy_bsx) != 1 or len(skeleton_bsx) != 1:
		raise ValueError(f"{vehicle} proxy/skeleton BSX flags are not singular")
	proxy_bsx[0].integer_data |= skeleton_bsx[0].integer_data
	root.add_extra_data(proxy_bsx[0])
	expected_body = body_summary(collision.body)
	if vehicle == "patrol_car":
		from prepare_deformation_trial import retain
		retain(root)
	with output_path.open("wb") as stream:
		visual.write(stream)
	check = load(output_path)
	check_root = check.roots[0]
	blocks = list(check.get_global_iterator())
	bodies = [block for block in blocks if type(block).__name__.startswith("bhkRigidBody")]
	geometries = [block for block in blocks if isinstance(block, NifFormat.NiGeometry)]
	if not isinstance(check_root, NifFormat.BSFadeNode) or len(bodies) != 1:
		raise ValueError(f"{vehicle} output is not one BSFadeNode and one rigid body")
	if body_summary(bodies[0]) != expected_body:
		raise ValueError(f"{vehicle} output body drifted during serialization")
	skinned = [geometry for geometry in geometries if geometry.skin_instance]
	if {geometry.name.decode() for geometry in skinned} != preserved:
		raise ValueError(f"{vehicle} output has unexpected skinned geometry")
	for geometry in skinned:
		skin = geometry.skin_instance
		if skin.skeleton_root is not check_root:
			raise ValueError(f"{vehicle} preserved skin root drifted")
		for bone in skin.bones:
			hits = named_nodes(check_root, bone.name.decode())
			if len(hits) != 1 or hits[0] is not bone:
				raise ValueError(f"{vehicle} preserved skin bone {bone.name.decode()} is not in the rig")
	for name in CORE_NODES:
		if len(named_nodes(check_root, name)) != 1:
			raise ValueError(f"{vehicle} output lookup for {name} is not unique")
	ignored = {"RearLampBrakeGlow", "RearLampReverseGlow"} \
		if vehicle in REAR_LAMP_SPECS else set()
	if not same_scene(scene_metrics(check_root, ignored), source_scene):
		raise ValueError(f"{vehicle} output triangles moved from the source rest pose")
	if vehicle in REAR_LAMP_SPECS:
		validate_rear_lamps(vehicle, check_root)
	if vehicle in AUTHORED_DOOR_VEHICLES:
		subprocess.run([sys.executable, str(ROOT / "tools" / "author_vehicle_doors.py"),
			vehicle], check=True)
	elif vehicle == "corvega":
		subprocess.run([sys.executable, str(ROOT / "tools" / "repair_car_doors.py"),
			vehicle], check=True)
		subprocess.run([sys.executable, str(ROOT / "tools" / "build_corvega_bonnet.py")],
			check=True)
	if vehicle in ("truck_flatbed", "truck_army", "truck_fire"):
		subprocess.run([sys.executable, str(ROOT / "tools" / "build_truck_puncture.py"),
			"--model", str(output_path)], check=True)
	if vehicle in {"buggy", "buggy_736", "corvega", "death_car", "hotrod",
			"old_rusty_car", "patrol_car", "truck_flatbed", "truck_army", "truck_fire"}:
		subprocess.run([sys.executable, str(ROOT / "tools" / "build_fleet_punctures.py"),
			vehicle], check=True)
	interiors = {"old_rusty_car": ["build_old_rusty_interior.py"],
		"patrol_car": ["build_patrol_interior.py"],
		"corvega": ["build_basic_car_interiors.py", "corvega"],
		"truck_flatbed": ["build_basic_car_interiors.py", "truck_flatbed"],
		"truck_army": ["build_basic_car_interiors.py", "truck_army"],
		"truck_fire": ["build_basic_car_interiors.py", "truck_fire"]}
	if vehicle in interiors:
		script, *arguments = interiors[vehicle]
		interior = [sys.executable, str(ROOT / "tools" / script), *arguments]
		subprocess.run([*interior, "--install"], check=True)
		subprocess.run([*interior, "--model",
			str(output_path.with_name(vehicle + "_hulk.nif")), "--install"], check=True)
	if vehicle in ("truck_flatbed", "truck_army", "truck_fire"):
		subprocess.run([*interior, "--model", str(directory / f"{vehicle}.nif"), "--install"], check=True)
		controls = {"truck_flatbed": "build_flatbed_controls.py", "truck_army": "build_truck_army_controls.py",
			"truck_fire": "build_truck_fire_controls.py"}[vehicle]
		for model in (directory / f"{vehicle}.nif", output_path, output_path.with_name(vehicle + "_hulk.nif")):
			subprocess.run([sys.executable, str(ROOT / "tools" / controls),
				"--model", str(model), "--install"], check=True)
	#the flatbed cab panes fit all three truck cabs, the fire engine's is the same cab inflated 1.6 units
	if vehicle in ("truck_flatbed", "truck_army", "truck_fire"):
		subprocess.run([sys.executable, str(ROOT / "tools/fit_flatbed_glass.py"),
			"--model", str(output_path), "--install"], check=True)
	if vehicle == "truck_fire":
		subprocess.run([sys.executable, str(ROOT / "tools/add_siren_lamps.py"), vehicle], check=True)
	if vehicle == "corvega":
		for model in (directory / "corvega.nif", output_path, output_path.with_name(vehicle + "_hulk.nif")):
			subprocess.run([sys.executable, str(ROOT / "tools/build_corvega_controls.py"),
				"--model", str(model), "--install"], check=True)
		subprocess.run([sys.executable, str(ROOT / "tools/repair_corvega_glass.py")], check=True)
	if vehicle == "old_rusty_car":
		subprocess.run([sys.executable, str(ROOT / "tools/fit_old_rusty_lower_hull.py")], check=True)
	if vehicle in ("desoto", "corvega"):
		subprocess.run([sys.executable, str(ROOT / "tools/fit_sedan_clearance.py"), vehicle], check=True)
	if vehicle in ("old_rusty_car", "corvega"):
		subprocess.run([sys.executable, str(ROOT / "tools/build_car_crush_assets.py"),
			fr"meshes\drivables\{vehicle}\{vehicle}_onebody.nif"], check=True)
	print(f"{vehicle}: {source_scene[0]} triangles, {converted} rigid shapes, "
		f"{len(preserved)} preserved skins, one {expected_mass:.0f} kg body -> {output_path.name}")


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("vehicles", nargs="+", choices=tuple(SPECS))
	args = parser.parse_args()
	for vehicle in args.vehicles:
		build(vehicle)


if __name__ == "__main__":
	main()
