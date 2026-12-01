import argparse
import hashlib
import json
import math
import os
import sys
from pathlib import Path

import bmesh
import bpy
from mathutils import Matrix, Vector

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from build_buggy_replacement import nif_geometry_counts, support_points
from build_old_rusty_car import (
	add_bound,
	add_hulk_collision,
	align_actor_skeleton,
	component_data,
	configure_preview,
	create_armature,
	flatten_body_nif,
	select_only,
	skin_mesh,
	world_bounds,
)
from build_golf_cart import subset_object
from build_patrol_car import (
	export_nif,
	harvest_canonical_textures,
	import_nif_shapes,
	patch_texture_paths,
)


SOURCE_SHAPES = (
	"Object22:0",
	"Cylinder13:0",
	"Sphere14:0",
	"DinerBooth06:0",
	"DinerBooth10:0",
	"deathcar:0",
)
SHAPE_NAMES = {
	"Object22:0": "DeathCarTrim",
	"Sphere14:0": "DeathCarChrome",
	"DinerBooth06:0": "DeathCarSeatFront",
	"DinerBooth10:0": "DeathCarSeatRear",
	"deathcar:0": "DeathCarBody",
}
DONOR_WHEELS = ("WheelFL", "WheelFR", "WheelRL", "WheelRR")


def parse_args():
	values = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
	parser = argparse.ArgumentParser()
	parser.add_argument("--input", required=True)
	parser.add_argument("--donor", required=True)
	parser.add_argument("--blend", required=True)
	parser.add_argument("--skeleton", required=True)
	parser.add_argument("--body", required=True)
	parser.add_argument("--hulk", required=True)
	parser.add_argument("--preview", required=True)
	parser.add_argument("--controls-preview", required=True)
	parser.add_argument("--report", required=True)
	return parser.parse_args(values)


def corner_bone(centre):
	return f"Wheel{'F' if centre.x > 0 else 'R'}{'L' if centre.y > 0 else 'R'}"


def split_wheels(tires, chrome):
	tire_islands = component_data(tires)
	if len(tire_islands) != 4:
		raise RuntimeError(f"tyre shape has {len(tire_islands)} islands, expected 4")
	mesh = tires.data
	wheels = {}
	centres = {}
	radii = {}
	for component in tire_islands:
		#contact-patch centroid gives the true axle x/y, the island bbox is skewed by mudguard geometry
		contact = [mesh.vertices[index].co for index in component["vertices"] if mesh.vertices[index].co.z < component["minimum"].z + 6.0]
		if not contact:
			raise RuntimeError("tyre island has no contact patch")
		axle = sum(contact, Vector()) / len(contact)
		radius = (component["maximum"].z - component["minimum"].z) * 0.5
		bone = corner_bone(component["centre"])
		if bone in wheels:
			raise RuntimeError(f"two tyre islands map to {bone}")
		wheels[bone] = subset_object(tires, set(component["vertices"]), f"{bone}_Tire")
		centres[bone] = Vector((axle.x, axle.y, component["minimum"].z + radius))
		radii[bone] = radius
	if len(tires.data.vertices) != sum(len(c["vertices"]) for c in tire_islands):
		raise RuntimeError("tyre shape has geometry outside its four islands")
	bpy.data.objects.remove(tires, do_unlink=True)

	hub_objects = {}
	hub_islands = []
	for component in component_data(chrome):
		centre = component["centre"]
		if abs(centre.y) < 70.0:
			continue
		near = min(centres.items(), key=lambda item: (Vector((item[1].x, item[1].y)) - Vector((centre.x, centre.y))).length)
		if (Vector((near[1].x, near[1].y)) - Vector((centre.x, centre.y))).length < 45.0:
			hub_islands.append((near[0], component))
	if len(hub_islands) != 4:
		raise RuntimeError(f"matched {len(hub_islands)} hubcap islands, expected 4")
	doomed = set()
	for bone, component in hub_islands:
		hub_objects[bone] = subset_object(chrome, set(component["vertices"]), f"{bone}_Hub")
		doomed.update(component["vertices"])
	mesh = bmesh.new()
	mesh.from_mesh(chrome.data)
	mesh.verts.ensure_lookup_table()
	bmesh.ops.delete(mesh, geom=[vertex for vertex in mesh.verts if vertex.index in doomed], context="VERTS")
	mesh.to_mesh(chrome.data)
	mesh.free()
	return wheels, hub_objects, centres, radii


def remove_wheel_cards(trim, centres):
	matches = []
	for component in component_data(trim):
		centre = component["centre"]
		dimensions = component["dimensions"]
		wheel = min(centres.values(), key=lambda point: (point - centre).length)
		offset = centre - wheel
		if (
			len(component["vertices"]) == 5
			and len(component["polygons"]) == 4
			and 47.0 < dimensions.x < 49.0
			and dimensions.y < 6.0
			and 47.0 < dimensions.z < 49.0
			and abs(offset.x) < 1.0
			and abs(offset.y) < 1.0
			and abs(offset.z) < 10.0
		):
			matches.append(component)
	if len(matches) != 6:
		raise RuntimeError(f"matched {len(matches)} native wheel cards, expected 6")
	doomed = {
		index
		for component in matches
		for index in component["vertices"]
	}
	mesh = bmesh.new()
	mesh.from_mesh(trim.data)
	mesh.verts.ensure_lookup_table()
	bmesh.ops.delete(mesh, geom=[vertex for vertex in mesh.verts if vertex.index in doomed], context="VERTS")
	mesh.to_mesh(trim.data)
	mesh.free()
	return len(matches)


def tread_envelope(obj, centre, radius):
	points = [obj.matrix_world @ vertex.co for vertex in obj.data.vertices]
	tread = [point for point in points
		if math.hypot(point.x - centre.x, point.z - centre.z) >= radius * 0.5]
	if not tread:
		raise RuntimeError(f"{obj.name} has no tyre envelope")
	minimum = min(point.y for point in tread)
	maximum = max(point.y for point in tread)
	return (minimum + maximum) * 0.5, (maximum - minimum) * 0.5


def replace_wheels(donor_path, native_wheels, native_hubs, centres, radii):
	half_widths = {}
	for bone in DONOR_WHEELS:
		_, half_widths[bone] = tread_envelope(
			native_wheels[bone], centres[bone], radii[bone])
	for obj in (*native_wheels.values(), *native_hubs.values()):
		bpy.data.objects.remove(obj, do_unlink=True)
	donors = import_nif_shapes(donor_path, DONOR_WHEELS)
	wheels = {}
	for bone in DONOR_WHEELS:
		obj = donors[bone]
		minimum, maximum = world_bounds([obj])
		donor_centre = (minimum + maximum) * 0.5
		donor_radius = (maximum.z - minimum.z) * 0.5
		donor_axial, donor_half_width = tread_envelope(
			obj, donor_centre, donor_radius)
		if donor_radius <= 0.0 or donor_half_width <= 0.0:
			raise RuntimeError(f"{bone} donor dimensions are {donor_radius}/{donor_half_width}")
		scale_xz = radii[bone] / donor_radius
		scale_y = half_widths[bone] / donor_half_width
		donor_centre.y = donor_axial
		obj.data.transform(
			Matrix.Translation(centres[bone])
			@ Matrix.Diagonal((scale_xz, scale_y, scale_xz, 1.0))
			@ Matrix.Translation(-donor_centre)
		)
		obj.name = f"DeathCar{bone}"
		obj.data.name = f"{obj.name}_Mesh"
		obj.nif_object.flags = 0x8000E
		wheels[bone] = obj
	return wheels, half_widths


def main():
	args = parse_args()
	for path in (args.blend, args.skeleton, args.body, args.hulk, args.preview, args.controls_preview, args.report):
		os.makedirs(os.path.dirname(path), exist_ok=True)
	canonical = harvest_canonical_textures(args.input, args.donor)
	bpy.ops.object.select_all(action="SELECT")
	bpy.ops.object.delete(use_global=False)
	scene = bpy.context.scene
	scene.niftools_scene.game = "FALLOUT_NV"
	scene.niftools_scene.scale_correction = 1.0

	shapes = import_nif_shapes(args.input, SOURCE_SHAPES)
	#vanilla static faces -x, the rig convention is x-forward
	face_x = Matrix.Rotation(math.pi, 4, "Z")
	for obj in shapes.values():
		obj.data.transform(face_x)

	native_wheels, native_hubs, centres, radii = split_wheels(
		shapes.pop("Cylinder13:0"), shapes["Sphere14:0"])
	removed_wheel_cards = remove_wheel_cards(shapes["Object22:0"], centres)
	wheels, half_widths = replace_wheels(
		args.donor, native_wheels, native_hubs, centres, radii)
	hubs = {}
	for source_name, obj in shapes.items():
		obj.name = SHAPE_NAMES[source_name]
		obj.data.name = f"{obj.name}_Mesh"
		obj.nif_object.flags = 0x8000E

	live_shapes = [*shapes.values(), *wheels.values(), *hubs.values()]
	ground = world_bounds(live_shapes)[0].z
	for obj in live_shapes:
		obj.data.transform(Matrix.Translation((0.0, 0.0, -ground)))
	for bone in centres:
		centres[bone].z -= ground

	for material in bpy.data.materials:
		material.use_backface_culling = False

	shape_bones = {}
	for obj in shapes.values():
		shape_bones[obj.name] = "Body"
	for bone, obj in wheels.items():
		shape_bones[obj.name] = bone
	for bone, obj in hubs.items():
		shape_bones[obj.name] = bone

	minimum, maximum = world_bounds(live_shapes)
	hull = support_points(live_shapes)

	ground_obj = configure_preview(minimum, maximum, args.preview)
	scene.camera.data.ortho_scale = (maximum.x - minimum.x) * 1.05
	scene.world.node_tree.nodes["Background"].inputs["Strength"].default_value = 1.25
	scene.render.filepath = args.preview
	bpy.ops.render.render(write_still=True)
	wheel_pairs = {bone: [wheels[bone]] + ([hubs[bone]] if bone in hubs else []) for bone in wheels}
	for bone, pair in wheel_pairs.items():
		centre = centres[bone]
		steer = math.radians(18.0) if bone[5] == "F" else 0.0
		spin = math.radians(24.0 if bone.endswith("L") else -24.0)
		pose = (
			Matrix.Translation(centre)
			@ Matrix.Rotation(steer, 4, "Z")
			@ Matrix.Rotation(spin, 4, "Y")
			@ Matrix.Translation(-centre)
		)
		for obj in pair:
			obj.matrix_world = pose
	scene.render.filepath = args.controls_preview
	bpy.ops.render.render(write_still=True)
	for pair in wheel_pairs.values():
		for obj in pair:
			obj.matrix_world = Matrix.Identity(4)
	ground_obj.hide_render = True

	hulk_root = bpy.data.objects.new("DeathCarHulk", None)
	scene.collection.objects.link(hulk_root)
	hulk_root.nif_object.nodetype = "BSFadeNode"
	hulk_root.nif_object.flags = 0x8000E
	hulk_root.nif_object.bsxflags = 130
	for obj in live_shapes:
		obj.parent = hulk_root
	collision = add_hulk_collision(hulk_root, minimum, maximum)
	collision.name = "DeathCarHulkCollision"
	export_nif(args.hulk, [hulk_root, *live_shapes, collision])
	patch_texture_paths(args.hulk, canonical)
	for obj in live_shapes:
		obj.parent = None
	bpy.data.objects.remove(collision, do_unlink=True)
	bpy.data.objects.remove(hulk_root, do_unlink=True)

	armature = create_armature(centres)
	armature.name = "skeleton"
	armature.data.name = "death_car_skeleton"
	for obj in live_shapes:
		skin_mesh(obj, armature, shape_bones[obj.name])
	bound = add_bound(armature, minimum, maximum)
	bound.name = "DeathCarBound"
	select_only([armature], armature)
	bpy.ops.wm.save_as_mainfile(filepath=args.blend)
	export_nif(args.skeleton, [armature, bound])
	align_actor_skeleton(args.skeleton)

	armature.name = "death_car"
	armature.nif_object.nodetype = "NiNode"
	armature.nif_object.bsxflags = 0
	for obj in live_shapes:
		obj.nif_object.skeleton_root = armature.name
	export_nif(args.body, [armature, *live_shapes])
	flatten_body_nif(args.body)
	patch_texture_paths(args.body, canonical)
	render_triangles, render_vertices = nif_geometry_counts(args.body)

	report = {
		"source_model": "vehicles\\DeathCar.NIF",
		"source_sha256": "633cb39e7150880afd0e10568c6a314ebc51a1e6d34439286ed8798a8f1fd12c",
		"wheel_source": "drivables\\hotrod\\hotrod.nif",
		"wheel_source_sha256": hashlib.sha256(Path(args.donor).read_bytes()).hexdigest(),
		"removed_native_wheel_cards": removed_wheel_cards,
		"game_bounds": {"minimum": list(minimum), "maximum": list(maximum)},
		"dimensions": list(maximum - minimum),
		"wheel_centres": {name: list(value) for name, value in centres.items()},
		"wheel_radii": radii,
		"wheel_half_widths": half_widths,
		"render_triangles": render_triangles,
		"render_vertices": render_vertices,
		"geometry_bones": shape_bones,
		"support_hull": hull,
		"support_hull_count": len(hull),
		"textures": sorted(set(canonical.values())),
	}
	with open(args.report, "w", encoding="utf-8", newline="\n") as stream:
		json.dump(report, stream, indent=2)
		stream.write("\n")
	print(json.dumps({key: report[key] for key in ("wheel_centres", "wheel_radii", "dimensions")}, indent=2))


if __name__ == "__main__":
	main()
