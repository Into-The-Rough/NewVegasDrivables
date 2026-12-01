import argparse
import os
import sys

import bpy
from math import radians
from mathutils import Vector


def parse_args():
	args = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
	parser = argparse.ArgumentParser()
	parser.add_argument("--skeleton", required=True)
	parser.add_argument("--body", required=True)
	parser.add_argument("--kf", required=True)
	parser.add_argument("--bike")
	parser.add_argument("--actor-yaw", type=float, default=0.0)
	parser.add_argument("--actor-x", type=float, default=0.0)
	parser.add_argument("--actor-y", type=float, default=0.0)
	parser.add_argument("--actor-z", type=float, default=0.0)
	parser.add_argument("--output", required=True)
	parser.add_argument("--frame", type=int, default=0)
	parser.add_argument("--view", choices=("front", "side", "three-quarter"), default="three-quarter")
	return parser.parse_args(args)


def look_at(obj, point):
	obj.rotation_euler = (Vector(point) - obj.location).to_track_quat("-Z", "Y").to_euler()


def main():
	args = parse_args()
	scene = bpy.context.scene
	bpy.ops.object.select_all(action="SELECT")
	bpy.ops.object.delete(use_global=False)
	scene.niftools_scene.game = "FALLOUT_NV"
	scene.niftools_scene.scale_correction = 1.0
	bpy.ops.import_scene.nif(
		filepath=args.skeleton,
		process="SKELETON_ONLY",
		animation=False,
		scale_correction=1.0,
	)
	armature = next(obj for obj in scene.objects if obj.type == "ARMATURE")
	bpy.ops.object.select_all(action="DESELECT")
	armature.select_set(True)
	bpy.context.view_layer.objects.active = armature
	bpy.ops.import_scene.nif(
		filepath=args.body,
		process="GEOMETRY_ONLY",
		animation=False,
		scale_correction=1.0,
	)
	bpy.ops.object.select_all(action="DESELECT")
	armature.select_set(True)
	bpy.context.view_layer.objects.active = armature
	bpy.ops.import_scene.kf(
		filepath=args.kf,
		files=[{"name": os.path.basename(args.kf)}],
		scale_correction=1.0,
	)
	armature.rotation_euler.z = radians(args.actor_yaw)
	armature.location = (args.actor_x, args.actor_y, args.actor_z)
	if args.bike:
		bpy.ops.object.select_all(action="DESELECT")
		bpy.ops.import_scene.nif(
			filepath=args.bike,
			process="EVERYTHING",
			animation=False,
			scale_correction=1.0,
		)
	scene.frame_set(args.frame)
	bpy.context.view_layer.update()
	print("armature action", armature.animation_data.action.name if armature.animation_data and armature.animation_data.action else None)

	depsgraph = bpy.context.evaluated_depsgraph_get()
	bounds = []
	for obj in scene.objects:
		if obj.type != "MESH" or obj.hide_render:
			continue
		evaluated = obj.evaluated_get(depsgraph)
		bounds.extend(evaluated.matrix_world @ Vector(corner) for corner in evaluated.bound_box)
	minimum = Vector(tuple(min(value[i] for value in bounds) for i in range(3)))
	maximum = Vector(tuple(max(value[i] for value in bounds) for i in range(3)))
	centre = (minimum + maximum) * 0.5
	span = maximum - minimum

	scene.render.engine = "BLENDER_WORKBENCH"
	scene.display.shading.light = "STUDIO"
	scene.display.shading.show_shadows = True
	scene.display.shading.show_cavity = True
	scene.display.shading.cavity_type = "WORLD"
	scene.render.resolution_x = 900
	scene.render.resolution_y = 900
	scene.render.resolution_percentage = 100
	scene.render.image_settings.file_format = "PNG"
	scene.render.filepath = args.output
	scene.render.film_transparent = False

	camera_data = bpy.data.cameras.new("kf_camera")
	camera = bpy.data.objects.new("kf_camera", camera_data)
	scene.collection.objects.link(camera)
	scene.camera = camera
	camera.data.type = "ORTHO"
	camera.data.ortho_scale = max(span.x, span.y, span.z) * 1.2
	distance = max(span.x, span.y, span.z) * 3.0
	if args.view == "front":
		camera.location = centre + Vector((distance, 0.0, 0.0))
	elif args.view == "side":
		camera.location = centre + Vector((0.0, -distance, 0.0))
	else:
		camera.location = centre + Vector((distance, -distance, distance * 0.35))
	look_at(camera, centre)
	bpy.ops.render.render(write_still=True)


if __name__ == "__main__":
	main()
