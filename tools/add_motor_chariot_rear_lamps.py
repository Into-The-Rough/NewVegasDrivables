#!/usr/bin/env python3
"""Brake and reverse glows on the motor chariot's cart tail lamps.

The cart ships four rear lamp faces in one shape. The two tall lower lamps become
the brake glow and the two small upper lamps the reverse glow, each copied 0.72
units off its face as a hidden glow pass the runtime shows by node name."""

import argparse
import os
import sys
from pathlib import Path

if os.environ.get("PYTHONHASHSEED") != "0":
	env = os.environ.copy()
	env["PYTHONHASHSEED"] = "0"
	os.execve(sys.executable, [sys.executable] + sys.argv, env)

from pyffi.formats.nif import NifFormat

from build_vehicle_onebody import copy_vertex_data, lamp_properties, load, set_bound


ROOT = Path(__file__).resolve().parents[1]
ONEBODY = ROOT / "mod/meshes/drivables/motor_chariot/motor_chariot_onebody.nif"
LAMP_SHAPE = "Body_cart_13"
LAMP_SPLIT_Z = 60.0
GLOW_LIFT = 0.72
CONTRACT = {"RearLampBrakeGlow": (28, 24), "RearLampReverseGlow": (24, 20)}


def named(root, name, kind=NifFormat.NiAVObject):
	return [block for block in root.tree()
		if isinstance(block, kind) and block.name and block.name.decode() == name]


def components(shape):
	parent = list(range(shape.data.num_vertices))

	def find(index):
		while parent[index] != index:
			parent[index] = parent[parent[index]]
			index = parent[index]
		return index

	triangles = list(shape.data.get_triangles())
	for a, b, c in triangles:
		for left, right in ((a, b), (b, c)):
			ra, rb = find(left), find(right)
			if ra != rb:
				parent[ra] = rb
	groups = {}
	for triangle in triangles:
		groups.setdefault(find(triangle[0]), []).append(triangle)
	return list(groups.values())


def glow_shape(source, name, triangles, colour):
	used = sorted({index for triangle in triangles for index in triangle})
	remap = {old: new for new, old in enumerate(used)}
	mapped = [tuple(remap[index] for index in triangle) for triangle in triangles]
	data = copy_vertex_data(source.data, used, mapped)
	data.has_vertex_colors = True
	data.vertex_colors.update_size()
	for index, vertex in enumerate(data.vertices):
		normal = data.normals[index]
		vertex.x += normal.x * GLOW_LIFT
		vertex.y += normal.y * GLOW_LIFT
		vertex.z += normal.z * GLOW_LIFT
		vertex_colour = data.vertex_colors[index]
		vertex_colour.r = vertex_colour.g = vertex_colour.b = vertex_colour.a = 1.0
	set_bound(data)
	shape = NifFormat.NiTriShape()
	shape.name = name.encode()
	shape.flags = source.flags & ~1
	shape.rotation = source.rotation
	shape.translation.x = source.translation.x
	shape.translation.y = source.translation.y
	shape.translation.z = source.translation.z
	shape.scale = source.scale
	shape.data = data
	properties = lamp_properties(colour)
	shape.num_properties = len(properties)
	shape.properties.update_size()
	for index, prop in enumerate(properties):
		shape.properties[index] = prop
	return shape


def add_lamps(root):
	lamps = named(root, LAMP_SHAPE, NifFormat.NiTriShape)
	if len(lamps) != 1:
		raise ValueError(f"{LAMP_SHAPE} is not unique")
	body = named(root, "Body", NifFormat.NiNode)
	if len(body) != 1 or lamps[0] not in body[0].children:
		raise ValueError("cart lamps are not owned by Body")
	for name in ("BrakeLights", "ReverseLights"):
		if named(root, name):
			raise ValueError(f"already contains {name}")
	source = lamps[0]
	parts = components(source)
	if len(parts) != 4:
		raise ValueError(f"cart lamp shape has {len(parts)} faces, expected 4")
	lower, upper = [], []
	for part in parts:
		centre = sum(source.data.vertices[index].z for triangle in part for index in triangle) \
			/ (3 * len(part))
		(lower if centre < LAMP_SPLIT_Z else upper).extend(part)
	for node_name, shape_name, triangles, colour in (
			("BrakeLights", "RearLampBrakeGlow", lower, (1.0, 0.01, 0.002)),
			("ReverseLights", "RearLampReverseGlow", upper, (1.0, 0.90, 0.72))):
		node = NifFormat.NiNode()
		node.name = node_name.encode()
		node.flags = 0xF
		node.rotation.set_identity()
		node.scale = 1.0
		node.add_child(glow_shape(source, shape_name, triangles, colour))
		body[0].add_child(node)


def validate(root):
	body = named(root, "Body", NifFormat.NiNode)[0]
	for node_name, shape_name in (("BrakeLights", "RearLampBrakeGlow"),
			("ReverseLights", "RearLampReverseGlow")):
		nodes = named(root, node_name, NifFormat.NiNode)
		if len(nodes) != 1 or nodes[0] not in body.children or not (nodes[0].flags & 1):
			raise ValueError(f"{node_name} is not authored hidden under Body")
		shapes = [block for block in nodes[0].children if isinstance(block, NifFormat.NiTriShape)
			and block.name.decode() == shape_name]
		if len(shapes) != 1 or shapes[0].flags & 1:
			raise ValueError(f"{shape_name} is not a visible child of {node_name}")
		expected = CONTRACT[shape_name]
		if (shapes[0].data.num_vertices, shapes[0].data.num_triangles) != expected:
			raise ValueError(f"{shape_name} is {shapes[0].data.num_vertices}v/"
				f"{shapes[0].data.num_triangles}t, expected {expected}")
		shaders = [prop for prop in shapes[0].get_properties()
			if isinstance(prop, NifFormat.BSShaderNoLightingProperty)]
		if len(shaders) != 1 or shaders[0].file_name != b"textures\\drivables\\rear_lamp_glow.dds":
			raise ValueError(f"{shape_name} has the wrong glow material")


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--check", action="store_true")
	args = parser.parse_args()
	data = load(ONEBODY)
	root = data.roots[0]
	if args.check:
		validate(root)
		print(f"{ONEBODY.name}: rear lamp glows valid")
		return
	add_lamps(root)
	validate(root)
	with ONEBODY.open("wb") as stream:
		data.write(stream)
	check = load(ONEBODY)
	validate(check.roots[0])
	print(f"{ONEBODY.name}: BrakeLights and ReverseLights authored on the cart lamps")


if __name__ == "__main__":
	main()
