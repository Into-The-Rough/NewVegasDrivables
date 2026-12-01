import argparse
import json
import math
import os
import sys

import bmesh
import bpy
from mathutils import Matrix, Vector
from mathutils.bvhtree import BVHTree

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from build_buggy_replacement import bake_world, nif_geometry_counts, support_points, triangulate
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


def export_nif(filepath, objects):
	#epsilon 0 skips the exporter's inexact vertex merge, its chain merging desyncs
	#triangle indices from the vertex array on vanilla nif imports and shreds the mesh
	os.makedirs(os.path.dirname(filepath), exist_ok=True)
	select_only(objects, objects[0])
	result = bpy.ops.export_scene.nif(
		filepath=filepath,
		animation="GEOM_NIF",
		stripify=False,
		scale_correction=1.0,
		force_dds=True,
		use_selected=True,
		use_visible=False,
		use_renderable=False,
		use_active_collection=False,
		skin_partition=True,
		max_bones_per_partition=18,
		max_bones_per_vertex=4,
		pad_bones=False,
		epsilon=0.0,
		plugin_log_level="INFO",
		pyffi_log_level="WARNING",
	)
	if "FINISHED" not in result:
		raise RuntimeError(f"NIF export failed for {filepath}: {result}")


SOURCE_SHAPES = ("NV_NHP-Patrol-Car:1", "NV_NHP-Patrol-Car:2", "NV_NHP-Patrol-Car:4")
HULK_SHAPES = ("NV_NHP-Patrol-CarAltC:1", "NV_NHP-Patrol-CarAltC:2", "NV_NHP-Patrol-CarAltC:4")
SHAPE_NAMES = {
	"NV_NHP-Patrol-Car:1": "PatrolCarChassis",
	"NV_NHP-Patrol-Car:2": "PatrolCarBody",
	"NV_NHP-Patrol-Car:4": "PatrolCarBadge",
}
DONOR_WHEELS = {
	"WheelFL": ("WheelFL_Geometry", "WheelFL_Detail"),
	"WheelFR": ("WheelFR_Geometry", "WheelFR_Detail"),
	"WheelRL": ("WheelRL_Geometry", "WheelRL_Detail"),
	"WheelRR": ("WheelRR_Geometry", "WheelRR_Detail"),
}
DONOR_TEXTURES = {
	"old_rusty_car_d.dds": "textures\\drivables\\old_rusty_car_d.dds",
	"old_rusty_car_n.dds": "textures\\drivables\\old_rusty_car_n.dds",
	"old_rusty_car_detail_d.dds": "textures\\drivables\\old_rusty_car_detail_d.dds",
	"old_rusty_car_detail_n.dds": "textures\\drivables\\old_rusty_car_detail_n.dds",
}
ARCH_CLEARANCE = 6.0


def parse_args():
	values = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
	parser = argparse.ArgumentParser()
	parser.add_argument("--input", required=True)
	parser.add_argument("--input-hulk", required=True)
	parser.add_argument("--donor-blend", required=True)
	parser.add_argument("--blend", required=True)
	parser.add_argument("--skeleton", required=True)
	parser.add_argument("--body", required=True)
	parser.add_argument("--hulk", required=True)
	parser.add_argument("--preview", required=True)
	parser.add_argument("--controls-preview", required=True)
	parser.add_argument("--report", required=True)
	return parser.parse_args(values)


def harvest_canonical_textures(*nif_paths):
	import nifgen.formats.nif as NifFormat
	from nifgen.formats.nif import classes as NifClasses

	canonical = dict(DONOR_TEXTURES)
	for path in nif_paths:
		with open(path, "rb") as stream:
			data = NifFormat.NifFile.from_stream(stream)
		for block in [item for root in data.roots for item in root.tree(unique=True)]:
			if not isinstance(block, NifClasses.BSShaderTextureSet):
				continue
			for texture in block.textures:
				full = str(texture)
				if not full:
					continue
				name = os.path.basename(full.replace("\\", "/")).lower()
				canonical.setdefault(name, full)
	return canonical


def patch_texture_paths(filepath, canonical):
	import nifgen.formats.nif as NifFormat
	from nifgen.formats.nif import classes as NifClasses

	with open(filepath, "rb") as stream:
		data = NifFormat.NifFile.from_stream(stream)
	for block in [item for root in data.roots for item in root.tree(unique=True)]:
		if not isinstance(block, NifClasses.BSShaderTextureSet):
			continue
		for index, texture in enumerate(block.textures):
			name = os.path.basename(str(texture).replace("\\", "/")).lower()
			if name in canonical:
				block.textures[index] = canonical[name]
	data.validate()
	with open(filepath, "wb") as stream:
		data.write(stream)


def clean_mesh(obj):
	#vanilla strip imports carry loose verts and degenerate tris, the exporter writes them
	#into the shape data but the skin partitioner drops them, and the engine shreds the
	#mesh on any partition/data mismatch
	mesh = bmesh.new()
	mesh.from_mesh(obj.data)
	#dist must exceed the exporter's vertex weld epsilon or slivers strand split verts
	bmesh.ops.dissolve_degenerate(mesh, dist=0.01, edges=mesh.edges[:])
	loose = [vertex for vertex in mesh.verts if not vertex.link_faces]
	if loose:
		bmesh.ops.delete(mesh, geom=loose, context="VERTS")
	mesh.to_mesh(obj.data)
	mesh.free()


def import_nif_shapes(filepath, wanted):
	before = set(bpy.data.objects)
	result = bpy.ops.import_scene.nif(filepath=filepath, scale_correction=1.0, override_scene_info=True)
	if "FINISHED" not in result:
		raise RuntimeError(f"NIF import failed: {result}")
	imported = [obj for obj in bpy.data.objects if obj not in before]
	shapes = {}
	for obj in imported:
		if obj.type == "MESH" and obj.name in wanted:
			shapes[obj.name] = obj
	missing = [name for name in wanted if name not in shapes]
	if missing:
		raise RuntimeError(f"source shapes missing after import: {missing}")
	for obj in shapes.values():
		bake_world(obj)
		triangulate(obj)
		clean_mesh(obj)
		obj.parent = None
		obj.matrix_world = Matrix.Identity(4)
	for obj in imported:
		if obj.name not in shapes:
			bpy.data.objects.remove(obj, do_unlink=True)
	return shapes


def delete_islands(obj, predicate, expected, label):
	matches = [component for component in component_data(obj) if predicate(component)]
	if len(matches) != expected:
		found = [(len(c["vertices"]), tuple(round(v, 1) for v in c["centre"]), tuple(round(v, 1) for v in c["dimensions"])) for c in matches]
		raise RuntimeError(f"{label}: matched {len(matches)} islands, expected {expected}: {found}")
	doomed = set()
	for component in matches:
		doomed.update(component["vertices"])
	mesh = bmesh.new()
	mesh.from_mesh(obj.data)
	mesh.verts.ensure_lookup_table()
	bmesh.ops.delete(mesh, geom=[vertex for vertex in mesh.verts if vertex.index in doomed], context="VERTS")
	mesh.to_mesh(obj.data)
	mesh.free()
	return [component["centre"].copy() for component in matches]


def is_wheel_stub(component):
	size = component["dimensions"]
	centre = component["centre"]
	return (
		25.0 < size.x < 34.0
		and size.y < 13.0
		and 25.0 < size.z < 32.0
		and 50.0 < abs(centre.y) < 75.0
	)


def is_flat_tire(component):
	size = component["dimensions"]
	centre = component["centre"]
	return (
		45.0 < size.x < 60.0
		and 45.0 < size.y < 60.0
		and size.z < 30.0
		and centre.z < 30.0
		and abs(centre.y) > 40.0
	)


def level_transform(points):
	#least squares plane through the four hub stubs, wreck is posed with about 7deg of roll
	centroid = sum(points, Vector()) / len(points)
	xx = xy = yy = xz = yz = 0.0
	for point in points:
		d = point - centroid
		xx += d.x * d.x
		xy += d.x * d.y
		yy += d.y * d.y
		xz += d.x * d.z
		yz += d.y * d.z
	det = xx * yy - xy * xy
	if abs(det) < 1e-6:
		raise RuntimeError("hub stubs are degenerate, cannot fit a plane")
	a = (yz * xy - xz * yy) / det
	b = (xz * xy - yz * xx) / det
	normal = Vector((a, b, 1.0)).normalized()
	rotation = normal.rotation_difference(Vector((0.0, 0.0, 1.0))).to_matrix().to_4x4()
	return Matrix.Translation(centroid) @ rotation @ Matrix.Translation(-centroid)


def body_bvh(shapes):
	combined = bmesh.new()
	for obj in shapes:
		part = bmesh.new()
		part.from_mesh(obj.data)
		part.transform(obj.matrix_world)
		mesh = bpy.data.meshes.new("bvh_tmp")
		part.to_mesh(mesh)
		combined.from_mesh(mesh)
		part.free()
		bpy.data.meshes.remove(mesh)
	tree = BVHTree.FromBMesh(combined)
	combined.free()
	return tree


def append_donor_wheels(donor_blend):
	wanted = [name for pair in DONOR_WHEELS.values() for name in pair]
	with bpy.data.libraries.load(donor_blend) as (source, target):
		missing = [name for name in wanted if name not in source.objects]
		if missing:
			raise RuntimeError(f"donor wheels missing from blend: {missing}")
		target.objects = list(wanted)
	wheels = {}
	for obj in target.objects:
		bpy.context.scene.collection.objects.link(obj)
		world = obj.matrix_world.copy()
		obj.parent = None
		obj.matrix_world = world
		obj.modifiers.clear()
		obj.vertex_groups.clear()
		bake_world(obj)
		obj.nif_object.flags = 0x8000E
		wheels[obj.name] = obj
	for obj in list(bpy.data.objects):
		if obj.type == "ARMATURE":
			bpy.data.objects.remove(obj, do_unlink=True)
	return wheels


def translate_mesh(obj, offset):
	obj.data.transform(Matrix.Translation(offset))


def main():
	args = parse_args()
	for path in (args.blend, args.skeleton, args.body, args.hulk, args.preview, args.controls_preview, args.report):
		os.makedirs(os.path.dirname(path), exist_ok=True)
	canonical = harvest_canonical_textures(args.input, args.input_hulk)
	bpy.ops.object.select_all(action="SELECT")
	bpy.ops.object.delete(use_global=False)
	scene = bpy.context.scene
	scene.niftools_scene.game = "FALLOUT_NV"
	scene.niftools_scene.scale_correction = 1.0

	shapes = import_nif_shapes(args.input, SOURCE_SHAPES)
	#vanilla static faces -y, the rig convention is x-forward
	face_x = Matrix.Rotation(math.radians(90.0), 4, "Z")
	for obj in shapes.values():
		obj.data.transform(face_x)

	chassis = shapes["NV_NHP-Patrol-Car:1"]
	body = shapes["NV_NHP-Patrol-Car:2"]
	stub_centres = delete_islands(chassis, is_wheel_stub, 4, "hub stubs")
	tire_centres = delete_islands(body, is_flat_tire, 1, "flat tyre")

	level = level_transform(stub_centres)
	for obj in shapes.values():
		obj.data.transform(level)
	stub_centres = [level @ point for point in stub_centres]
	track = abs((level @ tire_centres[0]).y)

	front_x = sum(p.x for p in stub_centres if p.x > 0) / 2.0
	rear_x = sum(p.x for p in stub_centres if p.x < 0) / 2.0
	if sum(1 for p in stub_centres if p.x > 0) != 2:
		raise RuntimeError(f"hub stubs are not two per axle: {[tuple(round(v, 1) for v in p) for p in stub_centres]}")

	wheels = append_donor_wheels(args.donor_blend)
	wheel_groups = {}
	for bone, names in DONOR_WHEELS.items():
		pair = [wheels[name] for name in names]
		minimum, maximum = world_bounds([wheels[names[1]]])
		centre = (minimum + maximum) * 0.5
		radius = (maximum.z - minimum.z) * 0.5
		target = Vector((
			front_x if bone[5] == "F" else rear_x,
			track if bone.endswith("L") else -track,
			radius,
		))
		offset = target - Vector((centre.x, centre.y, radius))
		offset.z = radius - centre.z
		for obj in pair:
			translate_mesh(obj, offset)
		wheel_groups[bone] = pair

	tree = body_bvh([chassis, body])
	lift = 0.0
	apexes = {}
	for bone, pair in wheel_groups.items():
		minimum, maximum = world_bounds([wheels[DONOR_WHEELS[bone][1]]])
		centre = (minimum + maximum) * 0.5
		radius = (maximum.z - minimum.z) * 0.5
		hit = tree.ray_cast(Vector((centre.x, centre.y, centre.z)), Vector((0.0, 0.0, 1.0)), 300.0)
		if not hit[0]:
			raise RuntimeError(f"{bone}: no arch above wheel centre ({centre.x:.1f},{centre.y:.1f},{centre.z:.1f})")
		apex = hit[0].z
		apexes[bone] = apex
		lift = max(lift, radius * 2.0 + ARCH_CLEARANCE - apex)
	for obj in shapes.values():
		translate_mesh(obj, Vector((0.0, 0.0, lift)))

	for source_name, obj in shapes.items():
		obj.name = SHAPE_NAMES[source_name]
		obj.data.name = f"{obj.name}_Mesh"
		obj.nif_object.flags = 0x8000E

	for material in bpy.data.materials:
		material.use_backface_culling = False

	live_shapes = list(shapes.values()) + [obj for pair in wheel_groups.values() for obj in pair]
	shape_bones = {}
	for obj in shapes.values():
		shape_bones[obj.name] = "Body"
	for bone, pair in wheel_groups.items():
		for obj in pair:
			shape_bones[obj.name] = bone

	centres = {}
	radii = {}
	half_widths = {}
	for bone, pair in wheel_groups.items():
		minimum, maximum = world_bounds([wheels[DONOR_WHEELS[bone][1]]])
		centres[bone] = (minimum + maximum) * 0.5
		radii[bone] = (maximum.z - minimum.z) * 0.5
		half_widths[bone] = (maximum.y - minimum.y) * 0.5

	minimum, maximum = world_bounds(live_shapes)
	hull = support_points(live_shapes)

	ground_obj = configure_preview(minimum, maximum, args.preview)
	scene.camera.data.ortho_scale = (maximum.x - minimum.x) * 1.05
	scene.world.node_tree.nodes["Background"].inputs["Strength"].default_value = 1.25
	scene.render.filepath = args.preview
	bpy.ops.render.render(write_still=True)
	for bone, pair in wheel_groups.items():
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
	for pair in wheel_groups.values():
		for obj in pair:
			obj.matrix_world = Matrix.Identity(4)
	ground_obj.hide_render = True

	armature = create_armature(centres)
	armature.name = "skeleton"
	armature.data.name = "patrol_car_skeleton"
	for obj in live_shapes:
		skin_mesh(obj, armature, shape_bones[obj.name])
	bound = add_bound(armature, minimum, maximum)
	bound.name = "PatrolCarBound"
	select_only([armature], armature)
	bpy.ops.wm.save_as_mainfile(filepath=args.blend)
	export_nif(args.skeleton, [armature, bound])
	align_actor_skeleton(args.skeleton)

	armature.name = "patrol_car"
	armature.nif_object.nodetype = "NiNode"
	armature.nif_object.bsxflags = 0
	for obj in live_shapes:
		obj.nif_object.skeleton_root = armature.name
	export_nif(args.body, [armature, *live_shapes])
	flatten_body_nif(args.body)
	patch_texture_paths(args.body, canonical)
	render_triangles, render_vertices = nif_geometry_counts(args.body)

	hulk_shapes = import_nif_shapes(args.input_hulk, HULK_SHAPES)
	for obj in hulk_shapes.values():
		obj.data.transform(face_x)
	hulk_minimum, hulk_maximum = world_bounds(list(hulk_shapes.values()))
	for obj in hulk_shapes.values():
		translate_mesh(obj, Vector((0.0, 0.0, -hulk_minimum.z)))
	hulk_maximum.z -= hulk_minimum.z
	hulk_minimum.z = 0.0
	for material in bpy.data.materials:
		material.use_backface_culling = False
	hulk_root = bpy.data.objects.new("PatrolCarHulk", None)
	scene.collection.objects.link(hulk_root)
	hulk_root.nif_object.nodetype = "BSFadeNode"
	hulk_root.nif_object.flags = 0x8000E
	hulk_root.nif_object.bsxflags = 130
	for obj in hulk_shapes.values():
		obj.nif_object.flags = 0x8000E
		obj.parent = hulk_root
	collision = add_hulk_collision(hulk_root, hulk_minimum, hulk_maximum)
	collision.name = "PatrolCarHulkCollision"
	export_nif(args.hulk, [hulk_root, *hulk_shapes.values(), collision])
	patch_texture_paths(args.hulk, canonical)

	report = {
		"source_model": "vehicles\\NV_NHP-Patrol-Car.NIF",
		"source_hulk_model": "vehicles\\NV_NHP-Patrol-CarAltC.NIF",
		"source_sha256": "1ce84c0a581ab3384caa9663e2bc98e3f1176a13d60b6f316445d227af86aac5",
		"source_hulk_sha256": "2dcf305f4955ea3d5a0b3619d6a73722428660b636f9bcd07d8a00b53a72bd25",
		"body_lift": lift,
		"track": track,
		"arch_apexes": apexes,
		"game_bounds": {"minimum": list(minimum), "maximum": list(maximum)},
		"hulk_bounds": {"minimum": list(hulk_minimum), "maximum": list(hulk_maximum)},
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
	with open(args.report, "w", encoding="utf-8") as stream:
		json.dump(report, stream, indent=2)
		stream.write("\n")
	print(json.dumps({key: report[key] for key in ("body_lift", "track", "arch_apexes", "wheel_centres", "wheel_radii", "dimensions")}, indent=2))


if __name__ == "__main__":
	main()
