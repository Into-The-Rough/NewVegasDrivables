import argparse
import json
import math
import os
import sys

import bpy
from mathutils import Matrix, Vector

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from build_old_rusty_car import (
	add_bound,
	add_hulk_collision,
	align_actor_skeleton,
	component_data,
	configure_material,
	configure_preview,
	count_triangles,
	create_armature,
	export_nif,
	flatten_body_nif,
	select_only,
	separate_selected,
	skin_mesh,
	world_bounds,
)


APOCALYPTIC_BODY_TARGET = 22000
TYPE736_SCALE = 100.0
TYPE736_TARGETS = {
	"steering wheel_Low": 1400,
	"interior and seats_Low": 4800,
	"cabin_Low": 6800,
	"spare wheel_Low": 1700,
	"suspension_Low": 5600,
	"chasis_Low": 2200,
	"window_Low": 158,
	"metal parts_Low": 4200,
}


def parse_args():
	values = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
	parser = argparse.ArgumentParser()
	parser.add_argument("--variant", choices=("apocalyptic", "type736"), required=True)
	parser.add_argument("--input", required=True)
	parser.add_argument("--textures", required=True)
	parser.add_argument("--blend", required=True)
	parser.add_argument("--skeleton", required=True)
	parser.add_argument("--body", required=True)
	parser.add_argument("--hulk", required=True)
	parser.add_argument("--preview", required=True)
	parser.add_argument("--controls-preview", required=True)
	parser.add_argument("--report", required=True)
	return parser.parse_args(values)


def object_bounds(obj):
	points = [obj.matrix_world @ vertex.co for vertex in obj.data.vertices]
	minimum = Vector(tuple(min(point[axis] for point in points) for axis in range(3)))
	maximum = Vector(tuple(max(point[axis] for point in points) for axis in range(3)))
	return minimum, maximum


def bake_world(obj):
	matrix = obj.matrix_world.copy()
	obj.data.transform(matrix)
	obj.parent = None
	obj.matrix_world = Matrix.Identity(4)
	for modifier in tuple(obj.modifiers):
		obj.modifiers.remove(modifier)


def optimize(obj, target):
	before = count_triangles(obj)
	if before <= target:
		return before, before
	select_only([obj], obj)
	modifier = obj.modifiers.new("FNV optimization", "DECIMATE")
	modifier.ratio = target / before
	modifier.use_collapse_triangulate = True
	bpy.ops.object.modifier_apply(modifier=modifier.name)
	return before, count_triangles(obj)


def triangulate(obj):
	layers = obj.data.uv_layers
	if len(layers) > 1:
		keep = next((layer for layer in layers if layer.active_render), layers[0])
		for layer in tuple(layers):
			if layer != keep:
				layers.remove(layer)
	select_only([obj], obj)
	modifier = obj.modifiers.new("Triangulate", "TRIANGULATE")
	modifier.keep_custom_normals = True
	bpy.ops.object.modifier_apply(modifier=modifier.name)


def consolidate_slots(obj):
	old_slots = list(obj.data.materials)
	used = []
	lookup = {}
	remap = {}
	for polygon in obj.data.polygons:
		index = polygon.material_index
		if index in remap:
			continue
		material = old_slots[index]
		if material.name not in lookup:
			lookup[material.name] = len(used)
			used.append(material)
		remap[index] = lookup[material.name]
	assignments = [remap[polygon.material_index] for polygon in obj.data.polygons]
	obj.data.materials.clear()
	for material in used:
		obj.data.materials.append(material)
	for polygon, assignment in zip(obj.data.polygons, assignments):
		polygon.material_index = assignment


def split_materials(obj, base_name, bone_name, material_keys):
	before = set(bpy.context.scene.objects)
	select_only([obj], obj)
	bpy.ops.object.mode_set(mode="EDIT")
	bpy.ops.mesh.separate(type="MATERIAL")
	bpy.ops.object.mode_set(mode="OBJECT")
	shapes = [obj] + [candidate for candidate in set(bpy.context.scene.objects) - before
		if candidate.type == "MESH"]
	output = []
	for shape in shapes:
		consolidate_slots(shape)
		if len(shape.data.materials) != 1:
			raise RuntimeError(f"{base_name} retained {len(shape.data.materials)} materials")
		material_name = shape.data.materials[0].name
		key = material_keys[material_name]
		shape_name = f"{base_name}{key.title().replace('_', '')}"
		mesh = shape.data.copy()
		bpy.data.objects.remove(shape, do_unlink=True)
		mesh.name = f"{shape_name}_Mesh"
		clean = bpy.data.objects.new(shape_name, mesh)
		bpy.context.scene.collection.objects.link(clean)
		clean.nif_object.flags = 0x8000E
		output.append((clean, bone_name, key))
	return sorted(output, key=lambda item: item[0].name)


def remap_materials(obj, mapping, live_materials):
	for index, material in enumerate(tuple(obj.data.materials)):
		if material.name not in mapping:
			raise RuntimeError(f"unmapped material {material.name} on {obj.name}")
		obj.data.materials[index] = live_materials[mapping[material.name]]


def apocalyptic_wheel_vertices(obj, suffix):
	group_indices = {group.name: group.index for group in obj.vertex_groups}
	names = (f"wheel_tire_{suffix}", f"wheel_rim_{suffix}", f"disc_{suffix}")
	wanted = {group_indices[name] for name in names}
	return {vertex.index for vertex in obj.data.vertices
		if any(group.group in wanted and group.weight > 0.01 for group in vertex.groups)}


def prepare_apocalyptic(input_path, live_materials):
	bpy.ops.wm.fbx_import(filepath=input_path)
	body = bpy.data.objects.get("Buggy_Mesh")
	if body is None or body.type != "MESH":
		raise RuntimeError("Buggy_Mesh is missing")
	wheels = {}
	for suffix in ("FL", "FR", "RL", "RR"):
		selected = apocalyptic_wheel_vertices(body, suffix)
		if not selected:
			raise RuntimeError(f"wheel group {suffix} is empty")
		wheel = separate_selected(body, selected)
		wheel.name = f"Wheel{suffix}Source"
		wheels[f"Wheel{suffix}"] = wheel
	base_objects = {"BuggyBody": body, **wheels}
	for obj in base_objects.values():
		bake_world(obj)
	for obj in tuple(bpy.context.scene.objects):
		if obj not in base_objects.values():
			bpy.data.objects.remove(obj, do_unlink=True)

	source_centres = {}
	for name, wheel in wheels.items():
		minimum, maximum = object_bounds(wheel)
		source_centres[name] = (minimum + maximum) * 0.5
	front = (source_centres["WheelFL"].x + source_centres["WheelFR"].x) * 0.5
	rear = (source_centres["WheelRL"].x + source_centres["WheelRR"].x) * 0.5
	half_track = sum(abs(source_centres[name].y) for name in source_centres) * 0.25
	scale_xz = (127.75 + 80.0) / (front - rear)
	scale_y = 73.0 / half_track
	origin_x = 127.75 - front * scale_xz
	ground = min(vertex.co.z for obj in base_objects.values() for vertex in obj.data.vertices)
	transform = Matrix.Translation((origin_x, 0.0, -ground * scale_xz)) @ Matrix.Diagonal(
		(scale_xz, scale_y, scale_xz, 1.0))
	for obj in base_objects.values():
		obj.data.transform(transform)
	#each wheel stands on its own tyre bottom
	for wheel in wheels.values():
		seat = min(vertex.co.z for vertex in wheel.data.vertices)
		wheel.data.transform(Matrix.Translation((0.0, 0.0, -seat)))

	source_triangles = sum(count_triangles(obj) for obj in base_objects.values())
	body_before, body_after = optimize(body, APOCALYPTIC_BODY_TARGET)
	mapping = {
		"Mat": "frame",
		"Mat.1": "base",
		"Mat.2": "lights",
		"Mat.3": "fabric",
		"Mat.4": "wheels",
	}
	output = []
	for base_name, obj in sorted(base_objects.items()):
		triangulate(obj)
		remap_materials(obj, mapping, live_materials)
		bone = base_name if base_name.startswith("Wheel") else "Body"
		output.extend(split_materials(obj, base_name, bone,
			{material.name: key for key, material in live_materials.items()}))

	centres = {}
	radii = {}
	for name in wheels:
		shapes = [shape for shape, bone, key in output if bone == name]
		minimum, maximum = world_bounds(shapes)
		centres[name] = (minimum + maximum) * 0.5
		radii[name] = max(maximum.x - minimum.x, maximum.z - minimum.z) * 0.5
	report = {
		"variant": "apocalyptic",
		"source_triangles": source_triangles,
		"body_triangles_before": body_before,
		"body_triangles_after": body_after,
		"scale_xz": scale_xz,
		"scale_y": scale_y,
		"origin_x": origin_x,
		"source_ground": ground,
	}
	return output, centres, radii, report


def type736_targets(wheel_source):
	components = component_data(wheel_source)
	tires = [component for component in components
		if len(component["vertices"]) == 416 and len(component["polygons"]) == 768]
	if len(tires) != 4:
		raise RuntimeError(f"found {len(tires)} Type 736 tyres")
	targets = {}
	for tire in tires:
		centre = tire["centre"]
		axle = "F" if centre.y < 0 else "R"
		side = "L" if centre.x > 0 else "R"
		targets[f"Wheel{axle}{side}"] = centre
	return targets


def component_near(component, target):
	delta = component["centre"] - target
	return delta.length < 0.42


def prepare_type736(input_path, live_materials):
	bpy.ops.wm.fbx_import(filepath=input_path)
	wheel_source = bpy.data.objects.get("wheels_Low")
	if wheel_source is None:
		raise RuntimeError("wheels_Low is missing")
	targets = type736_targets(wheel_source)
	wheels = {}
	remaining = wheel_source
	for name in ("WheelFL", "WheelFR", "WheelRL"):
		selected = {index for component in component_data(remaining)
			if component_near(component, targets[name]) for index in component["vertices"]}
		wheel = separate_selected(remaining, selected)
		wheel.name = f"{name}Source"
		wheels[name] = wheel
	remaining.name = "WheelRRSource"
	wheels["WheelRR"] = remaining

	body_sources = [name for name in TYPE736_TARGETS if bpy.data.objects.get(name)]
	if set(body_sources) != set(TYPE736_TARGETS):
		raise RuntimeError(f"Type 736 body objects are {body_sources}")
	base_objects = {f"Type736{index:02d}": bpy.data.objects[name]
		for index, name in enumerate(body_sources)}
	base_names = {f"Type736{index:02d}": name for index, name in enumerate(body_sources)}
	base_objects.update(wheels)
	for obj in base_objects.values():
		bake_world(obj)
	for obj in tuple(bpy.context.scene.objects):
		if obj not in base_objects.values():
			bpy.data.objects.remove(obj, do_unlink=True)

	front_y = (targets["WheelFL"].y + targets["WheelFR"].y) * 0.5
	rear_y = (targets["WheelRL"].y + targets["WheelRR"].y) * 0.5
	axle_midpoint = (front_y + rear_y) * 0.5
	ground = min(vertex.co.z for obj in base_objects.values() for vertex in obj.data.vertices)
	transform = (
		Matrix.Translation((axle_midpoint * TYPE736_SCALE, 0.0, -ground * TYPE736_SCALE))
		@ Matrix.Rotation(math.radians(90.0), 4, "Z")
		@ Matrix.Scale(TYPE736_SCALE, 4)
	)
	for obj in base_objects.values():
		obj.data.transform(transform)
	tire_centres = {}
	tire_dimensions = {}
	for name, wheel in wheels.items():
		tires = [component for component in component_data(wheel)
			if len(component["vertices"]) == 416 and len(component["polygons"]) == 768]
		if len(tires) != 1:
			raise RuntimeError(f"{name} contains {len(tires)} Type 736 tyres")
		tire_centres[name] = tires[0]["centre"]
		tire_dimensions[name] = tires[0]["dimensions"]

	source_triangles = sum(count_triangles(obj) for obj in base_objects.values())
	optimization = {}
	for base_name, source_name in base_names.items():
		optimization[source_name] = optimize(base_objects[base_name], TYPE736_TARGETS[source_name])
	mapping = {"Body": "body", "Chasis": "chassis", "interior": "interior", "Glass": "glass"}
	output = []
	for base_name, obj in sorted(base_objects.items()):
		triangulate(obj)
		remap_materials(obj, mapping, live_materials)
		bone = base_name if base_name.startswith("Wheel") else "Body"
		output.extend(split_materials(obj, base_name, bone,
			{material.name: key for key, material in live_materials.items()}))

	centres = {}
	radii = {}
	for name in wheels:
		shapes = [shape for shape, bone, key in output if bone == name]
		minimum, maximum = world_bounds(shapes)
		centres[name] = (minimum + maximum) * 0.5
		radii[name] = max(maximum.x - minimum.x, maximum.z - minimum.z) * 0.5
	report = {
		"variant": "type736",
		"source_triangles": source_triangles,
		"scale": TYPE736_SCALE,
		"source_ground": ground,
		"source_axle_midpoint": axle_midpoint,
		"wheel_tire_centres": {name: list(value) for name, value in tire_centres.items()},
		"wheel_tire_dimensions": {name: list(value) for name, value in tire_dimensions.items()},
		"wheel_tire_radii": {name: max(value.x, value.z) * 0.5
			for name, value in tire_dimensions.items()},
		"wheel_half_widths": {name: value.y * 0.5
			for name, value in tire_dimensions.items()},
		"optimization": {name: {"before": values[0], "after": values[1]}
			for name, values in optimization.items()},
	}
	return output, centres, radii, report


def support_points(objects):
	points = sorted(
		(obj.matrix_world @ vertex.co for obj in objects for vertex in obj.data.vertices),
		key=lambda point: (point.x, point.y, point.z),
	)
	directions = [
		Vector((1, 0, 0)), Vector((0, 1, 0)), Vector((0, 0, 1)),
		Vector((-1, 0, 0)), Vector((0, -1, 0)), Vector((0, 0, -1)),
	]
	count = 28
	golden = math.pi * (3.0 - math.sqrt(5.0))
	for index in range(count):
		z = 1.0 - 2.0 * (index + 0.5) / count
		radius = math.sqrt(max(0.0, 1.0 - z * z))
		directions.append(Vector((radius * math.cos(index * golden), radius * math.sin(index * golden), z)))
	chosen = {}
	for direction in directions:
		for point in (min(points, key=lambda value: value.dot(direction)),
				max(points, key=lambda value: value.dot(direction))):
			key = tuple(round(value, 2) for value in point)
			chosen[key] = point
	return [list(chosen[key]) for key in sorted(chosen)]


def patch_texture_paths(filepath, prefix):
	import nifgen.formats.nif as NifFormat
	from nifgen.formats.nif import classes as NifClasses

	with open(filepath, "rb") as stream:
		data = NifFormat.NifFile.from_stream(stream)
	for block in [item for root in data.roots for item in root.tree(unique=True)]:
		if not isinstance(block, NifClasses.BSShaderTextureSet):
			continue
		for index, texture in enumerate(block.textures):
			name = os.path.basename(str(texture).replace("\\", "/")).lower()
			if name.startswith(prefix + "_"):
				block.textures[index] = f"textures\\drivables\\{name.replace('.png', '.dds')}"
	data.validate()
	with open(filepath, "wb") as stream:
		data.write(stream)


def nif_geometry_counts(filepath):
	import nifgen.formats.nif as NifFormat
	from nifgen.formats.nif import classes as NifClasses

	with open(filepath, "rb") as stream:
		data = NifFormat.NifFile.from_stream(stream)
	geometries = [item for root in data.roots for item in root.tree(unique=True)
		if isinstance(item, NifClasses.NiGeometry)]
	return (
		sum(int(geometry.data.num_triangles) for geometry in geometries),
		sum(int(geometry.data.num_vertices) for geometry in geometries),
	)


def configure_materials(texture_dir, prefix, names):
	live = {}
	hulk = {}
	for name in names:
		live[name] = configure_material(
			f"{prefix}_{name}",
			os.path.join(texture_dir, f"{prefix}_{name}_d.png"),
			os.path.join(texture_dir, f"{prefix}_{name}_n.png"),
		)
		hulk[name] = configure_material(
			f"{prefix}_{name}_hulk",
			os.path.join(texture_dir, f"{prefix}_{name}_hulk_d.png"),
			os.path.join(texture_dir, f"{prefix}_{name}_n.png"),
		)
		if name == "glass":
			live[name].nif_alpha.use_alpha = True
			live[name].nif_alpha.enable_blending = True
			live[name].nif_alpha.enable_testing = False
	return live, hulk


def main():
	args = parse_args()
	for path in (args.blend, args.skeleton, args.body, args.hulk, args.preview,
			args.controls_preview, args.report):
		os.makedirs(os.path.dirname(path), exist_ok=True)
	bpy.ops.object.select_all(action="SELECT")
	bpy.ops.object.delete(use_global=False)
	scene = bpy.context.scene
	scene.niftools_scene.game = "FALLOUT_NV"
	scene.niftools_scene.scale_correction = 1.0

	if args.variant == "apocalyptic":
		prefix = "buggy"
		material_names = ("frame", "base", "lights", "fabric", "wheels")
		root_name = "buggy"
	else:
		prefix = "buggy736"
		material_names = ("body", "chassis", "interior", "glass")
		root_name = "buggy_736"
	live_materials, hulk_materials = configure_materials(args.textures, prefix, material_names)
	if args.variant == "apocalyptic":
		shape_rows, centres, radii, report = prepare_apocalyptic(args.input, live_materials)
	else:
		shape_rows, centres, radii, report = prepare_type736(args.input, live_materials)
	shapes = [shape for shape, bone, key in shape_rows]
	shape_bones = {shape.name: bone for shape, bone, key in shape_rows}
	shape_materials = {shape.name: key for shape, bone, key in shape_rows}
	minimum, maximum = world_bounds(shapes)
	hull = support_points(shapes)

	ground = configure_preview(minimum, maximum, args.preview)
	scene.camera.data.ortho_scale = (maximum.x - minimum.x) * 0.82
	scene.world.node_tree.nodes["Background"].inputs["Strength"].default_value = 1.05
	scene.render.filepath = args.preview
	bpy.ops.render.render(write_still=True)
	for shape in shapes:
		bone = shape_bones[shape.name]
		if not bone.startswith("Wheel"):
			continue
		centre = centres[bone]
		steer = math.radians(18.0) if bone[5] == "F" else 0.0
		spin = math.radians(24.0 if bone.endswith("L") else -24.0)
		shape.matrix_world = (
			Matrix.Translation(centre)
			@ Matrix.Rotation(steer, 4, "Z")
			@ Matrix.Rotation(spin, 4, "Y")
			@ Matrix.Translation(-centre)
		)
	scene.render.filepath = args.controls_preview
	bpy.ops.render.render(write_still=True)
	for shape in shapes:
		shape.matrix_world = Matrix.Identity(4)
	ground.hide_render = True

	for shape in shapes:
		shape.data.materials[0] = hulk_materials[shape_materials[shape.name]]
	hulk_root = bpy.data.objects.new(f"{root_name}_hulk", None)
	scene.collection.objects.link(hulk_root)
	hulk_root.nif_object.nodetype = "BSFadeNode"
	hulk_root.nif_object.flags = 0x8000E
	hulk_root.nif_object.bsxflags = 130
	for shape in shapes:
		shape.parent = hulk_root
	collision = add_hulk_collision(hulk_root, minimum, maximum)
	export_nif(args.hulk, [hulk_root, *shapes, collision])
	patch_texture_paths(args.hulk, prefix)
	for shape in shapes:
		shape.parent = None
		shape.data.materials[0] = live_materials[shape_materials[shape.name]]
	bpy.data.objects.remove(collision, do_unlink=True)
	bpy.data.objects.remove(hulk_root, do_unlink=True)

	armature = create_armature(centres)
	armature.name = "skeleton"
	armature.data.name = f"{root_name}_skeleton"
	for shape in shapes:
		skin_mesh(shape, armature, shape_bones[shape.name])
	bound = add_bound(armature, minimum, maximum)
	select_only([armature], armature)
	bpy.ops.wm.save_as_mainfile(filepath=args.blend)
	export_nif(args.skeleton, [armature, bound])
	align_actor_skeleton(args.skeleton)

	armature.name = root_name
	armature.nif_object.nodetype = "NiNode"
	armature.nif_object.bsxflags = 0
	for shape in shapes:
		shape.nif_object.skeleton_root = armature.name
	export_nif(args.body, [armature, *shapes])
	flatten_body_nif(args.body)
	patch_texture_paths(args.body, prefix)
	render_triangles, render_vertices = nif_geometry_counts(args.body)

	live_textures = sorted({
		f"textures\\drivables\\{prefix}_{name}_{kind}.dds"
		for name in material_names for kind in ("d", "n")
	})
	hulk_textures = sorted({
		*(f"textures\\drivables\\{prefix}_{name}_hulk_d.dds" for name in material_names),
		*(f"textures\\drivables\\{prefix}_{name}_n.dds" for name in material_names),
	})
	report.update({
		"prefix": prefix,
		"game_bounds": {"minimum": list(minimum), "maximum": list(maximum)},
		"dimensions": list(maximum - minimum),
		"wheel_centres": {name: list(centre) for name, centre in centres.items()},
		"wheel_radii": radii,
		"render_triangles": render_triangles,
		"render_vertices": render_vertices,
		"geometry_bones": shape_bones,
		"geometry_materials": shape_materials,
		"support_hull": hull,
		"support_hull_count": len(hull),
		"live_textures": live_textures,
		"hulk_textures": hulk_textures,
		"materials": list(material_names),
	})
	with open(args.report, "w", encoding="utf-8", newline="\n") as stream:
		json.dump(report, stream, indent=2)
		stream.write("\n")
	print(json.dumps(report, indent=2))


if __name__ == "__main__":
	main()
