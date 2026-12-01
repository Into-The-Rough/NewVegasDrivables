import argparse
import json
import math
import os
import sys

import bpy
from mathutils import Matrix, Vector

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from build_buggy_replacement import (
	bake_world,
	configure_materials,
	nif_geometry_counts,
	patch_texture_paths,
	split_materials,
	support_points,
	triangulate,
)
from build_old_rusty_car import (
	add_bound,
	add_hulk_collision,
	align_actor_skeleton,
	component_data,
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


SCALE = 38.0
PLAYER_CAPSULE_ALLOWANCE = 18.0
MATERIALS = {
	"Material #185": "body",
	"Material #184": "glass",
}


def parse_args():
	values = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
	parser = argparse.ArgumentParser()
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


def wheel_components(obj):
	result = [component for component in component_data(obj)
		if len(component["vertices"]) == 98
		and 1.30 < component["dimensions"].x < 1.40
		and 1.15 < component["dimensions"].z < 1.25]
	if len(result) != 4:
		raise RuntimeError(f"found {len(result)} Corvega wheel components")
	return result


def wheel_name(centre):
	axle = "F" if centre.x < 0 else "R"
	side = "L" if centre.y < 0 else "R"
	return f"Wheel{axle}{side}"


def restore_round_wheel(obj):
	epsilon = max(obj.dimensions) * 0.0001
	vertices = sorted(obj.data.vertices, key=lambda vertex: vertex.co.y)
	planes = []
	for vertex in vertices:
		if not planes or abs(vertex.co.y - planes[-1][0].co.y) > epsilon:
			planes.append([vertex])
		else:
			planes[-1].append(vertex)
	if sorted(len(plane) for plane in planes) != [14, 14, 14, 14, 42]:
		raise RuntimeError(f"unexpected Corvega wheel planes in {obj.name}")

	#the two undamaged hub rings recover the shared axle centre
	centre_planes = []
	for plane in planes:
		if len(plane) != 14:
			continue
		minimum_x = min(vertex.co.x for vertex in plane)
		maximum_x = max(vertex.co.x for vertex in plane)
		minimum_z = min(vertex.co.z for vertex in plane)
		maximum_z = max(vertex.co.z for vertex in plane)
		centre = Vector(((minimum_x + maximum_x) * 0.5,
			(minimum_z + maximum_z) * 0.5))
		radii = [(Vector((vertex.co.x, vertex.co.z)) - centre).length
			for vertex in plane]
		if max(radii) - min(radii) <= epsilon * 4.0:
			centre_planes.append((float(plane[0].co.y), centre, plane))
	if len(centre_planes) != 2 \
			or (centre_planes[0][1] - centre_planes[1][1]).length > epsilon * 4.0:
		raise RuntimeError(f"could not recover Corvega wheel centre in {obj.name}")
	centre = (centre_planes[0][1] + centre_planes[1][1]) * 0.5
	#the dented tyre faces are the two planes with the largest radial extent
	planes_by_radius = sorted(((max(
		(Vector((vertex.co.x, vertex.co.z)) - centre).length for vertex in plane), plane)
		for plane in planes), key=lambda entry: entry[0], reverse=True)
	tire_planes = [entry[1] for entry in planes_by_radius[:2]]
	if any(len(plane) != 14 for plane in tire_planes) \
			or abs(planes_by_radius[0][0] - planes_by_radius[1][0]) > epsilon * 4.0 \
			or planes_by_radius[1][0] - planes_by_radius[2][0] <= epsilon * 4.0:
		raise RuntimeError(f"could not recover Corvega tyre faces in {obj.name}")

	rings = []
	for plane in planes:
		by_radius = sorted((
			(Vector((vertex.co.x, vertex.co.z)) - centre).length,
			vertex.index, vertex)
			for vertex in plane)
		clusters = []
		for radius, index, vertex in by_radius:
			if not clusters or abs(radius - clusters[-1][-1][0]) > epsilon * 4.0:
				clusters.append([])
			clusters[-1].append((radius, index, vertex))
		index = 0
		while index < len(clusters):
			cluster = clusters[index]
			if len(cluster) == 2 and index + 1 < len(clusters) and len(clusters[index + 1]) == 12:
				cluster = cluster + clusters[index + 1]
				index += 1
			if len(cluster) != 14:
				raise RuntimeError(f"unexpected Corvega wheel ring in {obj.name}")
			rings.append([entry[2] for entry in cluster])
			index += 1
	if len(rings) != 7:
		raise RuntimeError(f"found {len(rings)} Corvega wheel rings in {obj.name}")

	adjusted = 0
	step = math.tau / 14.0
	for ring in rings:
		ordered = sorted(ring, key=lambda vertex: math.atan2(
			vertex.co.z - centre.y, vertex.co.x - centre.x))
		radius = max((Vector((vertex.co.x, vertex.co.z)) - centre).length
			for vertex in ordered)
		intact = []
		for ordinal, vertex in enumerate(ordered):
			current_radius = (Vector((vertex.co.x, vertex.co.z)) - centre).length
			if radius - current_radius <= epsilon * 4.0:
				angle = math.atan2(vertex.co.z - centre.y, vertex.co.x - centre.x)
				intact.append(angle - ordinal * step)
		phase = math.atan2(sum(math.sin(angle) for angle in intact),
			sum(math.cos(angle) for angle in intact))
		for ordinal, vertex in enumerate(ordered):
			angle = phase + ordinal * step
			target = Vector((centre.x + math.cos(angle) * radius,
				centre.y + math.sin(angle) * radius))
			current = Vector((vertex.co.x, vertex.co.z))
			if (current - target).length > epsilon * 4.0:
				adjusted += 1
			vertex.co.x = target.x
			vertex.co.z = target.y
	if adjusted != 6:
		raise RuntimeError(f"adjusted {adjusted} Corvega wheel vertices in {obj.name}")
	tire_y = [float(plane[0].co.y) for plane in tire_planes]
	tire_radius = max((Vector((vertex.co.x, vertex.co.z)) - centre).length
		for plane in tire_planes for vertex in plane)
	return {
		"rings": len(rings),
		"vertices_adjusted": adjusted,
		"tire_center": [float(centre.x), sum(tire_y) * 0.5, float(centre.y)],
		"tire_radius": float(tire_radius),
		"tire_width": abs(tire_y[1] - tire_y[0]),
	}


def remap_materials(obj, materials):
	for index, material in enumerate(tuple(obj.data.materials)):
		key = MATERIALS.get(material.name)
		if key is None:
			raise RuntimeError(f"unmapped Corvega material {material.name}")
		obj.data.materials[index] = materials[key]


def prepare_meshes(input_path, materials):
	bpy.ops.wm.fbx_import(filepath=input_path)
	source = bpy.data.objects.get("Box003")
	if source is None or source.type != "MESH":
		raise RuntimeError("Corvega Box003 source mesh is missing")
	bake_world(source)
	for obj in tuple(bpy.context.scene.objects):
		if obj != source:
			bpy.data.objects.remove(obj, do_unlink=True)

	targets = {wheel_name(component["centre"]): component["centre"].copy()
		for component in wheel_components(source)}
	if set(targets) != {"WheelFL", "WheelFR", "WheelRL", "WheelRR"}:
		raise RuntimeError(f"Corvega wheel targets are {sorted(targets)}")
	wheels = {}
	for name in ("WheelFL", "WheelFR", "WheelRL", "WheelRR"):
		candidate = min(component_data(source),
			key=lambda component: (component["centre"] - targets[name]).length)
		if (candidate["centre"] - targets[name]).length > 0.001:
			raise RuntimeError(f"lost Corvega component for {name}")
		wheel = separate_selected(source, set(candidate["vertices"]))
		wheel.name = f"{name}Source"
		wheels[name] = wheel
	source.name = "CorvegaBodySource"
	wheel_repairs = {name: restore_round_wheel(wheel) for name, wheel in wheels.items()}

	front = (targets["WheelFL"].x + targets["WheelFR"].x) * 0.5
	rear = (targets["WheelRL"].x + targets["WheelRR"].x) * 0.5
	axle_midpoint = (front + rear) * 0.5
	objects = {"CorvegaBody": source, **wheels}
	ground = min(vertex.co.z for obj in objects.values() for vertex in obj.data.vertices)
	transform = (
		Matrix.Translation((axle_midpoint * SCALE, 0.0, -ground * SCALE))
		@ Matrix.Rotation(math.pi, 4, "Z")
		@ Matrix.Scale(SCALE, 4)
	)
	for obj in objects.values():
		obj.data.transform(transform)

	rows = []
	for base_name, obj in sorted(objects.items()):
		triangulate(obj)
		remap_materials(obj, materials)
		bone = base_name if base_name.startswith("Wheel") else "Body"
		rows.extend(split_materials(obj, base_name, bone,
			{material.name: key for key, material in materials.items()}))

	assembly_centres = {}
	for name in wheels:
		shapes = [shape for shape, bone, key in rows if bone == name]
		minimum, maximum = world_bounds(shapes)
		assembly_centres[name] = (minimum + maximum) * 0.5
	centres = {
		name: transform @ Vector(repair["tire_center"])
		for name, repair in wheel_repairs.items()
	}
	radii = {
		name: repair["tire_radius"] * SCALE
		for name, repair in wheel_repairs.items()
	}
	half_widths = {
		name: repair["tire_width"] * SCALE * 0.5
		for name, repair in wheel_repairs.items()
	}
	tire_dimensions = {
		name: Vector((radii[name] * 2.0, half_widths[name] * 2.0,
			radii[name] * 2.0))
		for name in wheels
	}
	report = {
		"source_triangles": 5106,
		"source_components": 46,
		"scale": SCALE,
		"source_ground": ground,
		"source_axle_midpoint": axle_midpoint,
		"wheel_repairs": wheel_repairs,
		"wheel_assembly_centres": {
			name: list(centre) for name, centre in assembly_centres.items()
		},
		"wheel_tire_centres": {name: list(centre) for name, centre in centres.items()},
		"wheel_tire_dimensions": {
			name: list(dimensions) for name, dimensions in tire_dimensions.items()
		},
		"wheel_tire_radii": radii,
		"wheel_half_widths": half_widths,
	}
	return rows, centres, radii, report


def render_controls(shapes, shape_bones, centres, filepath):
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
	bpy.context.scene.render.filepath = filepath
	bpy.ops.render.render(write_still=True)
	for shape in shapes:
		shape.matrix_world = Matrix.Identity(4)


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

	live_materials, hulk_materials = configure_materials(
		args.textures, "corvega", ("body", "glass"))
	rows, centres, radii, report = prepare_meshes(args.input, live_materials)
	shapes = [shape for shape, bone, key in rows]
	shape_bones = {shape.name: bone for shape, bone, key in rows}
	shape_materials = {shape.name: key for shape, bone, key in rows}
	minimum, maximum = world_bounds(shapes)
	hull = support_points(shapes)

	ground = configure_preview(minimum, maximum, args.preview)
	scene.camera.data.ortho_scale = (maximum.x - minimum.x) * 0.68
	scene.world.node_tree.nodes["Background"].inputs["Strength"].default_value = 1.05
	scene.render.filepath = args.preview
	bpy.ops.render.render(write_still=True)
	render_controls(shapes, shape_bones, centres, args.controls_preview)
	ground.hide_render = True

	for shape in shapes:
		shape.data.materials[0] = hulk_materials[shape_materials[shape.name]]
	hulk_root = bpy.data.objects.new("corvega_hulk", None)
	scene.collection.objects.link(hulk_root)
	hulk_root.nif_object.nodetype = "BSFadeNode"
	hulk_root.nif_object.flags = 0x8000E
	hulk_root.nif_object.bsxflags = 130
	for shape in shapes:
		shape.parent = hulk_root
	collision = add_hulk_collision(hulk_root, minimum, maximum)
	export_nif(args.hulk, [hulk_root, *shapes, collision])
	patch_texture_paths(args.hulk, "corvega")
	for shape in shapes:
		shape.parent = None
		shape.data.materials[0] = live_materials[shape_materials[shape.name]]
	bpy.data.objects.remove(collision, do_unlink=True)
	bpy.data.objects.remove(hulk_root, do_unlink=True)

	armature = create_armature(centres)
	armature.name = "skeleton"
	armature.data.name = "corvega_skeleton"
	for shape in shapes:
		skin_mesh(shape, armature, shape_bones[shape.name])
	controller_minimum = minimum.copy()
	controller_maximum = maximum.copy()
	controller_radius = (maximum.y - minimum.y) * 0.5 - PLAYER_CAPSULE_ALLOWANCE
	controller_maximum.z = max(controller_maximum.z, controller_minimum.z + controller_radius * 2.0)
	bound = add_bound(armature, controller_minimum, controller_maximum)
	select_only([armature], armature)
	bpy.ops.wm.save_as_mainfile(filepath=args.blend)
	export_nif(args.skeleton, [armature, bound])
	align_actor_skeleton(args.skeleton)

	armature.name = "corvega"
	armature.nif_object.nodetype = "NiNode"
	armature.nif_object.bsxflags = 0
	for shape in shapes:
		shape.nif_object.skeleton_root = armature.name
	export_nif(args.body, [armature, *shapes])
	flatten_body_nif(args.body)
	patch_texture_paths(args.body, "corvega")
	render_triangles, render_vertices = nif_geometry_counts(args.body)

	report.update({
		"prefix": "corvega",
		"game_bounds": {"minimum": list(minimum), "maximum": list(maximum)},
		"controller_bounds": {
			"minimum": list(controller_minimum),
			"maximum": list(controller_maximum),
		},
		"player_capsule_allowance": PLAYER_CAPSULE_ALLOWANCE,
		"dimensions": list(maximum - minimum),
		"wheel_centres": {name: list(centre) for name, centre in centres.items()},
		"wheel_radii": radii,
		"render_triangles": render_triangles,
		"render_vertices": render_vertices,
		"geometry_bones": shape_bones,
		"geometry_materials": shape_materials,
		"support_hull": hull,
		"support_hull_count": len(hull),
		"live_textures": sorted({
			f"textures\\drivables\\corvega_{name}_{kind}.dds"
			for name in ("body", "glass") for kind in ("d", "n")
		}),
		"hulk_textures": sorted({
			*(f"textures\\drivables\\corvega_{name}_hulk_d.dds"
				for name in ("body", "glass")),
			*(f"textures\\drivables\\corvega_{name}_n.dds"
				for name in ("body", "glass")),
		}),
		"materials": ["body", "glass"],
	})
	with open(args.report, "w", encoding="utf-8", newline="\n") as stream:
		json.dump(report, stream, indent=2)
		stream.write("\n")
	print(json.dumps(report, indent=2))


if __name__ == "__main__":
	main()
