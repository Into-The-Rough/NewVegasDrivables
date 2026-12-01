import argparse
import json
import math
import os
import sys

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
from build_patrol_car import (
	export_nif,
	harvest_canonical_textures,
	import_nif_shapes,
	patch_texture_paths,
)


SOURCE_SHAPE = "NV_GolfCart_01:0"
HULK_SHAPE = "NV_GolfCart_03:0"


def parse_args():
	values = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
	parser = argparse.ArgumentParser()
	parser.add_argument("--input", required=True)
	parser.add_argument("--input-hulk", required=True)
	parser.add_argument("--blend", required=True)
	parser.add_argument("--skeleton", required=True)
	parser.add_argument("--body", required=True)
	parser.add_argument("--hulk", required=True)
	parser.add_argument("--preview", required=True)
	parser.add_argument("--controls-preview", required=True)
	parser.add_argument("--report", required=True)
	return parser.parse_args(values)


def is_wheel(component):
	size = component["dimensions"]
	centre = component["centre"]
	return (
		all(18.0 < value < 32.0 for value in (size.x, size.y, size.z))
		and centre.z < 20.0
	)


def subset_object(source, vertices, name):
	obj = source.copy()
	obj.data = source.data.copy()
	bpy.context.scene.collection.objects.link(obj)
	mesh = bmesh.new()
	mesh.from_mesh(obj.data)
	mesh.verts.ensure_lookup_table()
	bmesh.ops.delete(mesh, geom=[vertex for vertex in mesh.verts if vertex.index not in vertices], context="VERTS")
	mesh.to_mesh(obj.data)
	mesh.free()
	obj.name = name
	obj.data.name = f"{name}_Mesh"
	obj.nif_object.flags = 0x8000E
	return obj


def split_wheels(source):
	wheels = [component for component in component_data(source) if is_wheel(component)]
	if len(wheels) != 3:
		found = [(len(c["vertices"]), tuple(round(v, 1) for v in c["centre"]), tuple(round(v, 1) for v in c["dimensions"])) for c in wheels]
		raise RuntimeError(f"matched {len(wheels)} wheel islands, expected 3: {found}")
	#single steered front wheel on the centreline, two rears
	front = max(wheels, key=lambda c: c["centre"].x)
	rears = [c for c in wheels if c is not front]
	if abs(front["centre"].y) > 10.0 or len({c["centre"].y > 0 for c in rears}) != 2:
		raise RuntimeError(f"wheel layout unexpected: {[tuple(round(v, 1) for v in c['centre']) for c in wheels]}")
	named = {"WheelFL": front}
	for component in rears:
		named["WheelRL" if component["centre"].y > 0 else "WheelRR"] = component
	objects = {}
	doomed = set()
	for bone, component in named.items():
		objects[bone] = subset_object(source, set(component["vertices"]), bone)
		doomed.update(component["vertices"])
	mesh = bmesh.new()
	mesh.from_mesh(source.data)
	mesh.verts.ensure_lookup_table()
	bmesh.ops.delete(mesh, geom=[vertex for vertex in mesh.verts if vertex.index in doomed], context="VERTS")
	mesh.to_mesh(source.data)
	mesh.free()
	return objects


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

	body = import_nif_shapes(args.input, (SOURCE_SHAPE,))[SOURCE_SHAPE]
	#cart faces +y, the rig convention is x-forward
	face_x = Matrix.Rotation(math.radians(-90.0), 4, "Z")
	body.data.transform(face_x)

	wheels = split_wheels(body)
	body.name = "GolfCartBody"
	body.data.name = "GolfCartBody_Mesh"
	body.nif_object.flags = 0x8000E

	for material in bpy.data.materials:
		material.use_backface_culling = False

	centres = {}
	radii = {}
	half_widths = {}
	for bone, obj in wheels.items():
		minimum, maximum = world_bounds([obj])
		centres[bone] = (minimum + maximum) * 0.5
		radii[bone] = (maximum.z - minimum.z) * 0.5
		half_widths[bone] = (maximum.y - minimum.y) * 0.5
	#ghost bone, the trike has no front-right wheel but the rig wants the node
	centres["WheelFR"] = Vector((centres["WheelFL"].x, -centres["WheelFL"].y, centres["WheelFL"].z))
	radii["WheelFR"] = radii["WheelFL"]
	half_widths["WheelFR"] = half_widths["WheelFL"]

	live_shapes = [body, *wheels.values()]
	shape_bones = {body.name: "Body"}
	for bone, obj in wheels.items():
		shape_bones[obj.name] = bone

	minimum, maximum = world_bounds(live_shapes)
	hull = support_points(live_shapes)

	ground_obj = configure_preview(minimum, maximum, args.preview)
	scene.camera.data.ortho_scale = (maximum.x - minimum.x) * 1.4
	scene.world.node_tree.nodes["Background"].inputs["Strength"].default_value = 1.25
	scene.render.filepath = args.preview
	bpy.ops.render.render(write_still=True)
	for bone, obj in wheels.items():
		centre = centres[bone]
		steer = math.radians(20.0) if bone == "WheelFL" else 0.0
		spin = math.radians(24.0 if bone.endswith("L") else -24.0)
		obj.matrix_world = (
			Matrix.Translation(centre)
			@ Matrix.Rotation(steer, 4, "Z")
			@ Matrix.Rotation(spin, 4, "Y")
			@ Matrix.Translation(-centre)
		)
	scene.render.filepath = args.controls_preview
	bpy.ops.render.render(write_still=True)
	for obj in wheels.values():
		obj.matrix_world = Matrix.Identity(4)
	ground_obj.hide_render = True

	armature = create_armature(centres)
	armature.name = "skeleton"
	armature.data.name = "golf_cart_skeleton"
	for obj in live_shapes:
		skin_mesh(obj, armature, shape_bones[obj.name])
	bound = add_bound(armature, minimum, maximum)
	bound.name = "GolfCartBound"
	select_only([armature], armature)
	bpy.ops.wm.save_as_mainfile(filepath=args.blend)
	export_nif(args.skeleton, [armature, bound])
	align_actor_skeleton(args.skeleton)

	armature.name = "golf_cart"
	armature.nif_object.nodetype = "NiNode"
	armature.nif_object.bsxflags = 0
	for obj in live_shapes:
		obj.nif_object.skeleton_root = armature.name
	export_nif(args.body, [armature, *live_shapes])
	flatten_body_nif(args.body)
	patch_texture_paths(args.body, canonical)
	render_triangles, render_vertices = nif_geometry_counts(args.body)

	hulk_body = import_nif_shapes(args.input_hulk, (HULK_SHAPE,))[HULK_SHAPE]
	hulk_body.data.transform(face_x)
	hulk_minimum, hulk_maximum = world_bounds([hulk_body])
	hulk_body.data.transform(Matrix.Translation((0.0, 0.0, -hulk_minimum.z)))
	hulk_maximum.z -= hulk_minimum.z
	hulk_minimum.z = 0.0
	for material in bpy.data.materials:
		material.use_backface_culling = False
	hulk_root = bpy.data.objects.new("GolfCartHulk", None)
	scene.collection.objects.link(hulk_root)
	hulk_root.nif_object.nodetype = "BSFadeNode"
	hulk_root.nif_object.flags = 0x8000E
	hulk_root.nif_object.bsxflags = 130
	hulk_body.nif_object.flags = 0x8000E
	hulk_body.parent = hulk_root
	collision = add_hulk_collision(hulk_root, hulk_minimum, hulk_maximum)
	collision.name = "GolfCartHulkCollision"
	export_nif(args.hulk, [hulk_root, hulk_body, collision])
	patch_texture_paths(args.hulk, canonical)

	report = {
		"source_model": "vehicles\\NV_GolfCart_01.nif",
		"source_hulk_model": "vehicles\\NV_GolfCart_03.nif",
		"source_sha256": "4da4eade91e96209d53b124fdc75878c88107b622ffebd6d5f5a6a5491283a45",
		"source_hulk_sha256": "218d9c69523ed338e12a06610ec3b2667f17d89066a0c58e212e575e98d67d51",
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
	print(json.dumps({key: report[key] for key in ("wheel_centres", "wheel_radii", "dimensions")}, indent=2))


if __name__ == "__main__":
	main()
