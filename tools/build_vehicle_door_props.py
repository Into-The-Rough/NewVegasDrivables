#!/usr/bin/env python3
"""Build detached door props and generated hit metadata from one-body skins."""

import argparse
import math
import os
import sys
from pathlib import Path

if os.environ.get("PYTHONHASHSEED") != "0":
	env = os.environ.copy()
	env["PYTHONHASHSEED"] = "0"
	os.execve(sys.executable, [sys.executable] + sys.argv, env)

from pyffi.formats.nif import NifFormat

from build_vehicle_onebody import (clear_skinned_flag, copy_vertex_data, load, new_shape,
	set_bound, world_map, transform_point, mat3_vec)


ROOT = Path(__file__).resolve().parents[1]
OUTPUT_HEADER = ROOT / "drivables" / "GeneratedDoorProfiles.h"
UNITS_PER_HAVOK = 7.0
MOVABLE_STATIC_LAYER = 10
HIT_MARGIN = 6.0
COLLISION_SURFACE_MARGIN = 2.0
SIDES = (("DoorFL", "left"), ("DoorFR", "right"))
BODY_COPY = (
	"motion_system", "quality_type", "solver_deactivation", "deactivator_type",
	"linear_damping", "angular_damping", "restitution", "max_linear_velocity",
	"max_angular_velocity", "penetration_depth",
)
SPECS = {
	"hotrod": {"profile": 0x000ADF, "props": (0x000B3B, 0x000B3C), "mass": 45.0},
	"old_rusty_car": {"profile": 0x000AF3, "props": (0x000B3D, 0x000B3E), "mass": 45.0},
	"corvega": {"profile": 0x000AFB, "props": (0x000B3F, 0x000B40), "mass": 55.0},
	"truck_flatbed": {"profile": 0x000AFE, "props": (0x000B41, 0x000B42), "mass": 85.0},
	"truck_army": {"profile": 0x000CF7, "props": (0x000CF9, 0x000CFA), "mass": 85.0},
	"truck_fire": {"profile": 0x000CFC, "props": (0x000D16, 0x000D17), "mass": 85.0},
	"highwayman": {"profile": 0x000B03, "props": (0x000B43, 0x000B44), "mass": 50.0},
	"death_car": {"profile": 0x000B17, "props": (0x000B45, 0x000B46), "mass": 50.0},
	"patrol_car": {"profile": 0x000B10, "props": (0x000B9B, 0x000BAA), "mass": 45.0},
}


def name(block):
	return block.name.decode() if block.name else ""


def add_child(parent, child):
	parent.add_child(child)


def rigid_owner(shape):
	skin = shape.skin_instance
	owners = {}
	for bone_index, bone_data in enumerate(skin.data.bone_list):
		for weight in bone_data.vertex_weights:
			if weight.weight > 0.999:
				if weight.index in owners:
					raise ValueError(f"{name(shape)} vertex {weight.index} has two owners")
				owners[weight.index] = bone_index
			elif weight.weight > 0.001:
				raise ValueError(f"{name(shape)} has deforming door weights")
	return owners


def door_parts(model, door_name):
	parts = []
	points = []
	hinge = None
	worlds = world_map(model.roots[0])
	parents = {id(child): node for node in model.roots[0].tree()
		if isinstance(node, NifFormat.NiNode) for child in node.children if child}
	for node in model.roots[0].tree():
		if isinstance(node, NifFormat.NiNode) and name(node) == door_name:
			if hinge is not None:
				raise ValueError(f"{door_name} occurs more than once")
			hinge = (node.translation.x, node.translation.y, node.translation.z)
	for shape in model.roots[0].tree():
		#dust skins stay on the car, a torn-off door flies clean
		if not isinstance(shape, NifFormat.NiTriShape) or name(shape).startswith("DrvDirt"):
			continue
		if shape.skin_instance:
			bone_names = [name(bone) for bone in shape.skin_instance.bones]
			if door_name not in bone_names:
				continue
			bone_index = bone_names.index(door_name)
			owners = rigid_owner(shape)
			triangles = [triangle for triangle in shape.data.get_triangles()
				if all(owners.get(index) == bone_index for index in triangle)]
		else:
			parent = parents.get(id(shape))
			while parent is not None and name(parent) != door_name:
				parent = parents.get(id(parent))
			if parent is None:
				continue
			triangles = list(shape.data.get_triangles())
		if not triangles:
			continue
		used = sorted({index for triangle in triangles for index in triangle})
		remap = {old: new for new, old in enumerate(used)}
		mapped = [tuple(remap[index] for index in triangle) for triangle in triangles]
		data = copy_vertex_data(shape.data, used, mapped)
		if not shape.skin_instance:
			#rigid glass stores a cancelling local hinge translation; bake the closed pose
			world = worlds[id(shape)]
			for vertex in data.vertices:
				vertex.x, vertex.y, vertex.z = transform_point(world, vertex)
			for vectors in (data.normals, data.tangents, data.bitangents):
				for vector in vectors:
					vector.x, vector.y, vector.z = mat3_vec(world[0], (vector.x, vector.y, vector.z))
		part = new_shape(shape, f"{name(shape)}_{door_name}", data)
		clear_skinned_flag(part)
		parts.append(part)
		points.extend((vertex.x, vertex.y, vertex.z) for vertex in data.vertices)
	if hinge is None or not parts:
		raise ValueError(f"{door_name} has no hinge or owned geometry")
	return hinge, parts, points


def collision_lateral_bounds(model):
	body = model.roots[0].collision_object.body
	values = []
	for block in body.shape.get_global_iterator():
		if isinstance(block, NifFormat.bhkConvexVerticesShape):
			values.extend(vertex.y * UNITS_PER_HAVOK for vertex in block.vertices)
	if not values:
		raise ValueError("vehicle collision has no convex lateral bounds")
	return min(values), max(values)


def box_body(donor, mass, spans):
	body = NifFormat.bhkRigidBody()
	for field in BODY_COPY:
		setattr(body, field, getattr(donor, field))
	body.havok_col_filter.layer = MOVABLE_STATIC_LAYER
	body.havok_col_filter.flags_and_part_number = 0
	body.havok_col_filter_copy.layer = MOVABLE_STATIC_LAYER
	body.havok_col_filter_copy.flags_and_part_number = 0
	body.friction = 0.55
	body.restitution = 0.08
	body.mass = mass
	body.collision_response = donor.collision_response
	body.center.x = body.center.y = body.center.z = 0.0
	shape = NifFormat.bhkBoxShape()
	shape.material.material = 0
	shape.radius = 0.05
	shape.dimensions.x = max(spans[0] * 0.5 / UNITS_PER_HAVOK, 0.12)
	shape.dimensions.y = max(spans[1] * 0.5 / UNITS_PER_HAVOK, 0.12)
	shape.dimensions.z = max(spans[2] * 0.5 / UNITS_PER_HAVOK, 0.12)
	body.shape = shape
	x, y, z = shape.dimensions.x * 2, shape.dimensions.y * 2, shape.dimensions.z * 2
	body.inertia.m_11 = mass / 12.0 * (y * y + z * z)
	body.inertia.m_22 = mass / 12.0 * (x * x + z * z)
	body.inertia.m_33 = mass / 12.0 * (x * x + y * y)
	for field in ("m_12", "m_13", "m_14", "m_21", "m_23", "m_24",
			"m_31", "m_32", "m_34"):
		setattr(body.inertia, field, 0.0)
	return body


def make_prop(vehicle, side_index, donor):
	spec = SPECS[vehicle]
	door_name, suffix = SIDES[side_index]
	directory = ROOT / "mod" / "meshes" / "drivables" / vehicle
	model = load(directory / f"{vehicle}_onebody.nif")
	collision_min_y, collision_max_y = collision_lateral_bounds(model)
	hinge, parts, points = door_parts(model, door_name)
	from split_truck_doors import prop_name
	for part in parts:
		part.name = prop_name(vehicle, door_name, name(part)).encode()
	minimum = tuple(min(point[axis] for point in points) for axis in range(3))
	maximum = tuple(max(point[axis] for point in points) for axis in range(3))
	hit_minimum = [value - HIT_MARGIN for value in minimum]
	hit_maximum = [value + HIT_MARGIN for value in maximum]
	if side_index:
		hit_minimum[1] = min(hit_minimum[1], collision_min_y - COLLISION_SURFACE_MARGIN)
	else:
		hit_maximum[1] = max(hit_maximum[1], collision_max_y + COLLISION_SURFACE_MARGIN)
	center = tuple((minimum[axis] + maximum[axis]) * 0.5 for axis in range(3))
	spans = tuple(maximum[axis] - minimum[axis] for axis in range(3))
	for part in parts:
		for vertex in part.data.vertices:
			vertex.x -= center[0]
			vertex.y -= center[1]
			vertex.z -= center[2]
		set_bound(part.data)
	root = NifFormat.BSFadeNode()
	root.name = f"{vehicle}_{door_name}_prop".encode()
	root.flags = 14
	root.rotation.set_identity()
	root.scale = 1.0
	for part in parts:
		add_child(root, part)
	collision = NifFormat.bhkCollisionObject()
	collision.target = root
	collision.flags = 1
	collision.body = box_body(donor, spec["mass"], spans)
	root.collision_object = collision
	model.roots = [root]
	output = directory / f"{vehicle}_door_{suffix}.nif"
	with output.open("wb") as stream:
		model.write(stream)
	return {
		"door": door_name,
		"path": output,
		"prop": spec["props"][side_index],
		"minimum": minimum,
		"maximum": maximum,
		"hit_minimum": tuple(hit_minimum),
		"hit_maximum": tuple(hit_maximum),
		"collision_y": (collision_min_y, collision_max_y),
		"center_offset": tuple(center[axis] - hinge[axis] for axis in range(3)),
		"mass": spec["mass"],
		"shapes": len(parts),
	}


def validate_prop(result):
	model = load(result["path"])
	blocks = list(model.get_global_iterator())
	bodies = [block for block in blocks if type(block).__name__.startswith("bhkRigidBody")]
	shapes = [block for block in blocks if isinstance(block, NifFormat.NiTriShape)]
	if len(bodies) != 1 or len(shapes) != result["shapes"]:
		raise ValueError(f"{result['path'].name} body/shape count drifted")
	body = bodies[0]
	if not isinstance(model.roots[0], NifFormat.BSFadeNode) \
			or type(body) is not NifFormat.bhkRigidBody \
			or abs(body.mass - result["mass"]) > 0.01 \
			or body.motion_system != 4 or body.quality_type != 3 \
			or body.collision_response != 1 \
			or body.havok_col_filter.layer != MOVABLE_STATIC_LAYER \
			or body.havok_col_filter_copy.layer != MOVABLE_STATIC_LAYER \
			or not isinstance(body.shape, NifFormat.bhkBoxShape):
		raise ValueError(f"{result['path'].name} has invalid dynamic collision")
	if any(shape.skin_instance for shape in shapes):
		raise ValueError(f"{result['path'].name} retained skin data")
	if any(prop.shader_flags.sf_skinned for shape in shapes for prop in shape.get_properties()
			if isinstance(prop, NifFormat.BSShaderPPLightingProperty)):
		raise ValueError(f"{result['path'].name} retained a skinned shader flag")
	if any(not math.isfinite(value) for key in ("minimum", "maximum", "hit_minimum",
			"hit_maximum", "collision_y", "center_offset")
			for value in result[key]):
		raise ValueError(f"{result['path'].name} emitted non-finite metadata")
	if result["door"] == "DoorFL" \
			and result["hit_maximum"][1] < result["collision_y"][1] \
			or result["door"] == "DoorFR" \
			and result["hit_minimum"][1] > result["collision_y"][0]:
		raise ValueError(f"{result['path'].name} cannot receive hull-surface hits")


def fmt(value):
	return f"{value:.4f}f"


def profile_line(vehicle, sides):
	def region(value):
		if value is None:
			return "{}"
		minimum = ", ".join(fmt(v) for v in value["hit_minimum"])
		maximum = ", ".join(fmt(v) for v in value["hit_maximum"])
		offset = ", ".join(fmt(v) for v in value["center_offset"])
		return f"{{{{{minimum}}}, {{{maximum}}}, {{{offset}}}}}"
	mask = sum(1 << side for side, value in enumerate(sides) if value is not None)
	tail = f", {mask}" if mask != 3 else ""
	return f"\t\t\t{{0x{SPECS[vehicle]['profile']:06X}, {{{region(sides[0])}, {region(sides[1])}}}{tail}}},"


def write_header(results):
	if set(results) != set(SPECS):
		lines = OUTPUT_HEADER.read_text(encoding="ascii").splitlines()
		for vehicle, sides in results.items():
			prefix = f"{{0x{SPECS[vehicle]['profile']:06X},"
			hits = [i for i, line in enumerate(lines) if line.strip().startswith(prefix)]
			if not hits:
				end = lines.index("\t\t};", lines.index("\t\tstatic const Profile kProfiles[] = {"))
				lines.insert(end, profile_line(vehicle, sides))
				continue
			if len(hits) != 1:
				raise ValueError(f"generated header has {len(hits)} rows for {vehicle}")
			lines[hits[0]] = profile_line(vehicle, sides)
		OUTPUT_HEADER.write_text("\n".join(lines)+"\n", encoding="ascii")
		return
	lines = [
		"#pragma once",
		"",
		"namespace Drivables",
		"{",
		"\tnamespace GeneratedDoorProfiles",
		"\t{",
		"\t\tconstexpr unsigned char kBothSides = 3;",
		"\t\tstruct Region",
		"\t\t{",
		"\t\t\tfloat minimum[3];",
		"\t\t\tfloat maximum[3];",
		"\t\t\tfloat centerOffset[3];",
		"\t\t};",
		"",
		"\t\tstruct Profile",
		"\t\t{",
		"\t\t\tunsigned int formLow;",
		"\t\t\tRegion side[4];",
		"\t\t\tunsigned char presentMask = kBothSides;",
		"\t\t\tunsigned rearProps[2] = {};",
		"\t\t\tconst char* rearMarkers[2] = {};",
		"\t\t};",
		"",
		"\t\tstatic const Profile kProfiles[] = {",
	]
	for vehicle in SPECS:
		lines.append(profile_line(vehicle, results[vehicle]))
	lines += [
		"\t\t};",
		"",
		"\t\tinline const Profile* Find(unsigned int formLow)",
		"\t\t{",
		"\t\t\tfor (const Profile& profile : kProfiles)",
		"\t\t\t\tif (profile.formLow == formLow) return &profile;",
		"\t\t\treturn nullptr;",
		"\t\t}",
		"\t}",
		"}",
		"",
	]
	OUTPUT_HEADER.write_text("\n".join(lines), encoding="ascii")


def build(vehicles):
	donor_model = load(ROOT / "mod" / "meshes" / "drivables" / "clutter"
		/ "jerry_can.nif")
	donor = donor_model.roots[0].collision_object.body
	results = {}
	for vehicle in vehicles:
		results[vehicle] = []
		for side_index in range(2):
			if not SPECS[vehicle]["props"][side_index]:
				results[vehicle].append(None)
				continue
			result = make_prop(vehicle, side_index, donor)
			validate_prop(result)
			results[vehicle].append(result)
			print(f"{vehicle} {result['door']}: {result['shapes']} shapes, "
				f"{result['mass']:.0f} kg -> {result['path'].name}")
	write_header(results)
	print(f"metadata -> {OUTPUT_HEADER}")


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("vehicles", nargs="*", choices=tuple(SPECS))
	args = parser.parse_args()
	build(args.vehicles or tuple(SPECS))


if __name__ == "__main__":
	main()
