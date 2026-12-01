#!/usr/bin/env python3
"""Build direct one-body NIFs for the non-car ride fleet."""

import argparse
import os
import sys
from pathlib import Path

if os.environ.get("PYTHONHASHSEED") != "0":
	env = os.environ.copy()
	env["PYTHONHASHSEED"] = "0"
	os.execve(sys.executable, [sys.executable] + sys.argv, env)

import numpy as np
from pyffi.formats.nif import NifFormat

from build_phys_proxy import convex_shape
from build_vehicle_onebody import (body_summary, lamp_properties, load,
	parent_rigid_shapes, same_scene)
from author_motorcycle_mudguard import author as author_mudguard, validate as validate_mudguard
from author_motorcycle_headlight import author as author_headlight, validate as validate_headlight
from author_motorcycle_contact import author as author_contact, validate as validate_contact
from author_motorcycle_drama import author as author_drama, validate as validate_drama
from fit_motorcycle_collision import envelope as motorcycle_envelope, fit as fit_motorcycle_collision
from fit_cycle_collision import fit as fit_cycle_collision
from normalize_motorcycle_rig import normalize as normalize_motorcycle_rig


ROOT = Path(__file__).resolve().parents[1]
BASE_NODES = {"Bip01", "Base", "RotControl", "Body"}
SPECS = {
	"bicycle": {
		"mass": 30.0,
		"visual": ROOT / "assets/game/rusty-bicycle/meshes/drivables/bicycle/rusty_bicycle.nif",
		"skeleton": ROOT / "assets/game/rusty-bicycle/meshes/drivables/bicycle/skeleton.nif",
		"proxy": ROOT / "mod/meshes/drivables/bicycle/bicycle_physproxy.nif",
		"bounds": (-70.25, -15.0, 0.0, 67.4, 15.0, 79.7),
	},
	"motorcycle": {
		"mass": 300.0,
		"visual": ROOT / "mod/meshes/drivables/motorcycle/motorcycle.nif",
		"skeleton": ROOT / "mod/meshes/drivables/motorcycle/skeleton.nif",
		"proxy": ROOT / "mod/meshes/drivables/motorcycle/motorcycle_physproxy.nif",
		"bounds": (-139.3, -65.4, 3.8, 130.8, 35.4, 92.1),
		"embedded": True,
		"yaw_180": True,
	},
	"skateboard": {
		"mass": 20.0,
		"friction": 0.05,
		"visual": ROOT / "mod/meshes/drivables/skateboard/skateboard.nif",
		"skeleton": ROOT / "mod/meshes/drivables/skateboard/skeleton.nif",
		"bounds": (-28.5, -6.7, 0.0, 28.5, 6.7, 8.6),
	},
	"unicycle": {
		"mass": 25.0,
		"friction": 0.05,
		"visual": ROOT / "mod/meshes/drivables/unicycle/unicycle.nif",
		"skeleton": ROOT / "mod/meshes/drivables/unicycle/skeleton.nif",
		"bounds": (-29.1, -15.7, 18.0, 29.1, 16.4, 84.3),
	},
	"wheelchair": {
		"mass": 120.0,
		"friction": 0.05,
		"visual": ROOT / "mod/meshes/drivables/wheelchair/wheelchair.nif",
		"skeleton": ROOT / "mod/meshes/drivables/wheelchair/skeleton.nif",
		"bounds": (-51.8, -32.9, 12.8, 51.7, 32.9, 96.1),
	},
	"hopper": {
		"mass": 105.0,
		"visual": ROOT / "mod/meshes/drivables/hopper/hopper.nif",
		"skeleton": ROOT / "mod/meshes/drivables/hopper/skeleton.nif",
		"bounds": (-27.1, -27.7, 0.0, 27.1, 27.7, 72.1),
	},
	"pogo": {
		"mass": 88.0,
		"visual": ROOT / "mod/meshes/drivables/pogo/pogo.nif",
		"skeleton": ROOT / "mod/meshes/drivables/pogo/skeleton.nif",
		"bounds": (-4.6, -12.5, 0.0, 4.6, 12.5, 90.1),
	},
	"motor_chariot": {
		"mass": 850.0,
		"visual": ROOT / "mod/meshes/drivables/motor_chariot/motor_chariot.nif",
		"skeleton": ROOT / "mod/meshes/drivables/motor_chariot/skeleton.nif",
		#hull floor clears the ground like the motorcycle, the tyre model carries the body
		"bounds": (-308.5, -80.2, 20.0, 94.5, 80.3, 108.4),
	},
	"hoverbike": {
		"mass": 340.0,
		"visual": ROOT / "mod/meshes/drivables/hoverbike/hoverbike.nif",
		"skeleton": ROOT / "mod/meshes/drivables/hoverbike/skeleton.nif",
		"proxy": ROOT / "mod/meshes/drivables/hoverbike/hoverbike_physproxy.nif",
		"bounds": (-100.2, -48.5, 0.0, 100.1, 48.5, 101.2),
	},
}


def rig_nodes(bip):
	result = {}
	for node in bip.tree():
		if not isinstance(node, NifFormat.NiNode) or not node.name:
			continue
		name = node.name.decode()
		if name in result:
			raise ValueError(f"rig node {name} occurs more than once")
		result[name] = node
	return result


def add_motorcycle_rear_lights(root, rig):
	names = {
		"70_RearLights_Diffuser_L_Glow_Brake_":
			("BrakeLights", "RearLampBrakeGlow", (1.0, 0.01, 0.002)),
		"70_RearLights_Diffuser_R_Glow_Brake_":
			("ReverseLights", "RearLampReverseGlow", (1.0, 0.90, 0.72)),
	}
	shapes = [shape for shape in root.tree()
		if isinstance(shape, NifFormat.NiTriShape) and shape.name
		and shape.name.decode() in names]
	if {shape.name.decode() for shape in shapes} != set(names) or len(shapes) != 2:
		raise ValueError("motorcycle rear glow meshes are not unique")
	if any(node.name and node.name.decode() in {"BrakeLights", "ReverseLights"}
			for node in root.tree() if isinstance(node, NifFormat.NiNode)):
		raise ValueError("motorcycle already contains runtime light nodes")
	body = rig["Body"]
	if any(shape not in body.children for shape in shapes):
		raise ValueError("motorcycle rear glow meshes are not rigidly owned by Body")
	for shape in shapes:
		node_name, shape_name, colour = names[shape.name.decode()]
		body.remove_child(shape)
		shape.flags &= ~1
		shape.name = shape_name.encode()
		shape.data.has_vertex_colors = True
		shape.data.vertex_colors.update_size()
		for vertex_colour in shape.data.vertex_colors:
			vertex_colour.r = vertex_colour.g = vertex_colour.b = vertex_colour.a = 1.0
		properties = lamp_properties(colour)
		shape.num_properties = len(properties)
		shape.properties.update_size()
		for index, prop in enumerate(properties):
			shape.properties[index] = prop
		node = NifFormat.NiNode()
		node.name = node_name.encode()
		node.flags = 0xF
		node.rotation.set_identity()
		node.scale = 1.0
		node.add_child(shape)
		body.add_child(node)


def validate_motorcycle_rear_lights(root):
	body = [node for node in root.tree() if isinstance(node, NifFormat.NiNode)
		and node.name and node.name.decode() == "Body"]
	if len(body) != 1:
		raise ValueError("motorcycle light validation cannot find Body")
	expected = {
		"BrakeLights": ("RearLampBrakeGlow", 480, 476),
		"ReverseLights": ("RearLampReverseGlow", 246, 278),
	}
	for node_name, (shape_name, vertices, triangles) in expected.items():
		nodes = [node for node in root.tree() if isinstance(node, NifFormat.NiNode)
			and node.name and node.name.decode() == node_name]
		if len(nodes) != 1 or nodes[0] not in body[0].children or not (nodes[0].flags & 1):
			raise ValueError(f"motorcycle {node_name} hierarchy changed")
		shapes = [shape for shape in nodes[0].children
			if isinstance(shape, NifFormat.NiTriShape) and shape.name
			and shape.name.decode() == shape_name]
		if len(shapes) != 1 or shapes[0].flags & 1 \
				or (shapes[0].data.num_vertices, shapes[0].data.num_triangles) \
				!= (vertices, triangles):
			raise ValueError(f"motorcycle {shape_name} contract changed")
		shaders = [prop for prop in shapes[0].get_properties()
			if isinstance(prop, NifFormat.BSShaderNoLightingProperty)]
		if len(shaders) != 1 or shaders[0].file_name \
				!= b"textures\\drivables\\rear_lamp_glow.dds":
			raise ValueError(f"motorcycle {shape_name} glow material changed")


def rotate_yaw_180(node):
	rotation = node.rotation
	for field in ("m_11", "m_12", "m_13", "m_21", "m_22", "m_23"):
		setattr(rotation, field, -getattr(rotation, field))
	node.translation.x = -node.translation.x
	node.translation.y = -node.translation.y


def align_bind_pose(bip, targets):
	identity = NifFormat.Matrix44()
	identity.set_identity()

	def walk(node, parent_world):
		local = node.get_transform()
		if isinstance(node, NifFormat.NiNode) and node.name:
			name = node.name.decode()
			if name in targets:
				local = targets[name] * parent_world.get_inverse()
				node.set_transform(local)
		world = local * parent_world
		for child in getattr(node, "children", []):
			if child is not None:
				walk(child, world)

	walk(bip, identity)


def nif_scene_metrics(root):
	count = 0
	points = 0
	minimum = [float("inf")] * 3
	maximum = [float("-inf")] * 3
	total = [0.0] * 3
	total_sq = [0.0] * 3
	for shape in root.tree():
		if not isinstance(shape, NifFormat.NiTriShape):
			continue
		transform = shape.get_transform(root)
		for triangle in shape.data.get_triangles():
			count += 1
			for index in triangle:
				point = shape.data.vertices[index] * transform
				points += 1
				for axis, value in enumerate((point.x, point.y, point.z)):
					minimum[axis] = min(minimum[axis], value)
					maximum[axis] = max(maximum[axis], value)
					total[axis] += value
					total_sq[axis] += value * value
	return count, points, minimum, maximum, total, total_sq


def rigid_skin_scene_metrics(root, rig):
	count = 0
	points = 0
	minimum = [float("inf")] * 3
	maximum = [float("-inf")] * 3
	total = [0.0] * 3
	total_sq = [0.0] * 3
	for shape in root.children:
		if not isinstance(shape, NifFormat.NiTriShape):
			continue
		skin = shape.skin_instance
		bone_for_vertex = {}
		bone_transforms = {}
		for bone_index, bone_data in enumerate(skin.data.bone_list):
			bone = skin.bones[bone_index]
			bind = bone_data.skin_transform
			local = NifFormat.Matrix44()
			local.set_scale_rotation_translation(bind.scale, bind.rotation, bind.translation)
			bone_transforms[bone_index] = local * rig[bone.name.decode()].get_transform(root)
			for weight in bone_data.vertex_weights:
				if weight.weight > 0.999:
					if weight.index in bone_for_vertex:
						raise ValueError(f"{shape.name.decode()} has two rigid owners")
					bone_for_vertex[weight.index] = bone_index
				elif weight.weight > 0.001:
					raise ValueError(f"{shape.name.decode()} has deforming skin weights")
		for triangle in shape.data.get_triangles():
			owners = {bone_for_vertex.get(index) for index in triangle}
			if None in owners or len(owners) != 1:
				raise ValueError(f"{shape.name.decode()} has a cross-bone triangle")
			bone_index = owners.pop()
			transform = bone_transforms[bone_index]
			count += 1
			for index in triangle:
				point = shape.data.vertices[index] * transform
				points += 1
				for axis, value in enumerate((point.x, point.y, point.z)):
					minimum[axis] = min(minimum[axis], value)
					maximum[axis] = max(maximum[axis], value)
					total[axis] += value
					total_sq[axis] += value * value
	return count, points, minimum, maximum, total, total_sq


def generated_collision(mass, bounds):
	template = load(ROOT / "mod/meshes/drivables/bicycle/bicycle_physproxy.nif")
	root = template.roots[0]
	collision = root.collision_object
	body = collision.body
	x0, y0, z0, x1, y1, z1 = bounds
	points = np.array([[x, y, z] for x in (x0, x1)
		for y in (y0, y1) for z in (z0, z1)], dtype=float)
	material = body.shape.material.material
	body.shape, vertices, _ = convex_shape(points, material)
	body.translation.x = body.translation.y = body.translation.z = 0.0
	body.rotation.w = 1.0
	body.rotation.x = body.rotation.y = body.rotation.z = 0.0
	low, high = vertices.min(axis=0), vertices.max(axis=0)
	center = (low + high) * 0.5
	body.center.x, body.center.y, body.center.z = [float(value) for value in center]
	x, y, z = [float(value) for value in high - low]
	body.inertia.m_11 = mass / 12.0 * (y * y + z * z)
	body.inertia.m_22 = mass / 12.0 * (x * x + z * z)
	body.inertia.m_33 = mass / 12.0 * (x * x + y * y)
	for field in ("m_12", "m_13", "m_14", "m_21", "m_23", "m_24",
			"m_31", "m_32", "m_34"):
		setattr(body.inertia, field, 0.0)
	body.mass = mass
	body.motion_system = 3
	body.quality_type = 5
	body.linear_damping = 0.0
	body.angular_damping = 0.05
	return template, collision


def build(vehicle):
	spec = SPECS[vehicle]
	visual = load(spec["visual"])
	skeleton = load(spec["skeleton"])
	root = visual.roots[0]
	raw_source_scene = nif_scene_metrics(root)
	if root.collision_object is not None:
		raise ValueError(f"{vehicle} visual root already has collision")

	shapes = [shape for shape in root.children if isinstance(shape, NifFormat.NiTriShape)]
	if not shapes or any(not shape.skin_instance for shape in shapes):
		raise ValueError(f"{vehicle} root geometry is not wholly rigid-skinned")
	used_bones = {bone.name.decode() for shape in shapes for bone in shape.skin_instance.bones}

	if spec.get("embedded"):
		hits = [child for child in root.children if isinstance(child, NifFormat.NiNode)
			and child.name and child.name.decode() == "Bip01"]
		if len(hits) != 1:
			raise ValueError(f"{vehicle} does not have one embedded Bip01")
		bip = hits[0]
		if spec.get("yaw_180"):
			rotate_yaw_180(bip)
		rig = rig_nodes(bip)
		flat_names = set()
	else:
		if skeleton.roots[0].num_children != 1:
			raise ValueError(f"{vehicle} skeleton does not hold one Bip01 chain")
		bip = skeleton.roots[0].children[0]
		rig = rig_nodes(bip)
		base = rig.get("Base")
		if not base:
			raise ValueError(f"{vehicle} skeleton is missing Base")
		base.rotation.set_identity()
		flat = {child.name.decode(): child for child in root.children
			if isinstance(child, NifFormat.NiNode) and child.name}
		bind_names = used_bones & set(flat)
		if missing := used_bones - bind_names:
			raise ValueError(f"{vehicle} visual is missing flat bind nodes {sorted(missing)}")
		bind_pose = {name: flat[name].get_transform(root) for name in bind_names}
		flat_names = set(rig) & set(flat)
		root.add_child(bip)
		align_bind_pose(bip, bind_pose)

	if missing := (BASE_NODES | used_bones) - set(rig):
		raise ValueError(f"{vehicle} rig is missing {sorted(missing)}")
	source_scene = rigid_skin_scene_metrics(root, rig)
	if not spec.get("embedded") and not same_scene(source_scene, raw_source_scene):
		raise ValueError(f"{vehicle} skeleton does not reproduce the source bind pose")
	for node in bip.tree():
		if isinstance(node, NifFormat.NiAVObject):
			node.collision_object = None
	root.__class__ = NifFormat.BSFadeNode
	converted = parent_rigid_shapes(root, rig)
	for name in flat_names:
		node = next((child for child in list(root.children)
			if isinstance(child, NifFormat.NiNode) and child.name.decode() == name), None)
		if node is None:
			raise ValueError(f"{vehicle} cannot drop flat bone {name}")
		root.remove_child(node)
	if vehicle == "pogo":
		from pogo_hand_grip import author_sockets
		author_sockets(root)
	if vehicle == "motorcycle":
		add_motorcycle_rear_lights(root, rig)
		author_mudguard(root)

	proxy = None
	if spec.get("proxy"):
		proxy = load(spec["proxy"])
		collision = proxy.roots[0].collision_object
	else:
		proxy, collision = generated_collision(spec["mass"], spec["bounds"])
	if collision is None or type(collision).__name__ != "bhkCollisionObject":
		raise ValueError(f"{vehicle} proxy has no bhkCollisionObject")
	body = collision.body
	if abs(body.mass - spec["mass"]) > 0.01:
		raise ValueError(f"{vehicle} proxy mass {body.mass:.0f} != {spec['mass']:.0f}")
	if "friction" in spec:
		body.friction = spec["friction"]
	body.havok_col_filter.layer = 35
	body.havok_col_filter.flags_and_part_number = 0
	body.havok_col_filter_copy.layer = 35
	body.havok_col_filter_copy.flags_and_part_number = 0
	root.collision_object = collision
	collision.target = root
	proxy_bsx = [extra for extra in proxy.roots[0].get_extra_datas()
		if isinstance(extra, NifFormat.BSXFlags)]
	skeleton_bsx = [extra for extra in skeleton.roots[0].get_extra_datas()
		if isinstance(extra, NifFormat.BSXFlags)]
	if len(proxy_bsx) != 1 or len(skeleton_bsx) != 1:
		raise ValueError(f"{vehicle} proxy/skeleton BSX flags are not singular")
	proxy_bsx[0].integer_data |= skeleton_bsx[0].integer_data
	root.add_extra_data(proxy_bsx[0])

	output = ROOT / "mod/meshes/drivables" / vehicle / f"{vehicle}_onebody.nif"
	output.parent.mkdir(parents=True, exist_ok=True)
	try:
		expected_body = body_summary(body)
	except ValueError:
		expected_body = None
	with output.open("wb") as stream:
		visual.write(stream)
	check = load(output)
	blocks = list(check.get_global_iterator())
	bodies = [block for block in blocks if type(block).__name__.startswith("bhkRigidBody")]
	collisions = [block for block in blocks if type(block).__name__ == "bhkCollisionObject"]
	geometries = [block for block in blocks if isinstance(block, NifFormat.NiGeometry)]
	check_root = check.roots[0]
	if not isinstance(check_root, NifFormat.BSFadeNode) or len(bodies) != 1 \
			or len(collisions) != 1 or collisions[0].target is not check_root:
		raise ValueError(f"{vehicle} output does not have one root-owned collision body")
	check_rig = rig_nodes(check_root)
	if missing := (BASE_NODES | used_bones) - set(check_rig):
		raise ValueError(f"{vehicle} output rig is missing {sorted(missing)}")
	if spec.get("yaw_180"):
		front = check_rig["FrontAdjust"].get_transform(check_root).get_translation().x
		rear = check_rig["RearAdjust"].get_transform(check_root).get_translation().x
		if front <= rear:
			raise ValueError(f"{vehicle} output is not +X forward")
	bsx = [extra for extra in check_root.get_extra_datas()
		if isinstance(extra, NifFormat.BSXFlags)]
	if len(bsx) != 1:
		raise ValueError(f"{vehicle} output does not have one BSX flag")
	if expected_body is not None and spec.get("proxy"):
		if body_summary(bodies[0]) != expected_body:
			raise ValueError(f"{vehicle} output body drifted during serialization")
	if abs(bodies[0].mass - spec["mass"]) > 0.01 \
			or bodies[0].motion_system != 3 or bodies[0].quality_type != 5 \
			or bodies[0].havok_col_filter.layer != 35:
		raise ValueError(f"{vehicle} output body contract changed")
	if "friction" in spec and abs(bodies[0].friction - spec["friction"]) > 0.001:
		raise ValueError(f"{vehicle} output friction changed")
	if any(geometry.skin_instance for geometry in geometries):
		raise ValueError(f"{vehicle} output still contains skinned geometry")
	if vehicle == "motorcycle":
		validate_motorcycle_rear_lights(check_root)
		validate_mudguard(check_root)
	if not same_scene(nif_scene_metrics(check_root), source_scene):
		raise ValueError(f"{vehicle} output scene changed")
	if vehicle == "motorcycle":
		author_headlight(check_root)
		author_contact(check_root)
		validate_contact(check_root)
		author_drama(check_root)
		validate_drama(check_root)
		fit_motorcycle_collision(check_root.collision_object.body, motorcycle_envelope(check_root))
		normalize_motorcycle_rig(check_root)
		with output.open("wb") as stream:
			check.write(stream)
		validate_headlight(load(output).roots[0])
	if vehicle == "bicycle":
		fit_cycle_collision(check_root, vehicle)
		with output.open("wb") as stream:
			check.write(stream)
	print(f"{vehicle}: {source_scene[0]} triangles, {converted} rigid shapes, "
		f"one {spec['mass']:.0f} kg body -> {output.name}")


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("vehicles", nargs="+", choices=tuple(SPECS))
	args = parser.parse_args()
	for vehicle in args.vehicles:
		build(vehicle)


if __name__ == "__main__":
	main()
