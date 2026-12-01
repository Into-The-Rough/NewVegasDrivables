import argparse
import math
import sys

import bpy
from mathutils import Vector


def parse_args():
	args = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
	parser = argparse.ArgumentParser()
	parser.add_argument("--output", required=True)
	parser.add_argument("--frame", type=int, default=0)
	parser.add_argument("--view", choices=("side", "three-quarter"), default="side")
	parser.add_argument("--body")
	return parser.parse_args(args)


def material(name, colour):
	value = bpy.data.materials.get(name) or bpy.data.materials.new(name)
	value.diffuse_color = (*colour, 1.0)
	return value


def cylinder_between(start, end, radius, surface):
	direction = end - start
	if direction.length < 0.001:
		return
	bpy.ops.mesh.primitive_cylinder_add(
		vertices=12,
		radius=radius,
		depth=direction.length,
		location=(start + end) * 0.5,
	)
	obj = bpy.context.object
	obj.rotation_euler = direction.to_track_quat("Z", "Y").to_euler()
	obj.data.materials.append(surface)


def look_at(obj, point):
	obj.rotation_euler = (Vector(point) - obj.location).to_track_quat("-Z", "Y").to_euler()


def main():
	args = parse_args()
	scene = bpy.context.scene
	scene.frame_set(args.frame)
	bpy.context.view_layer.update()

	for name in ("Armature", "Bike", "Cyclist_Mesh", "Cycle_1", "Helmet", "Cyclist_body", "goggles", "Back_Wheel1", "Back_Wheel", "Peddle", "Cycle_body"):
		obj = bpy.data.objects.get(name)
		if obj:
			obj.hide_render = True

	rider = bpy.data.objects["RiderConstraintPreview"]
	rider.hide_render = True
	if args.body:
		bpy.ops.object.select_all(action="DESELECT")
		rider.select_set(True)
		bpy.context.view_layer.objects.active = rider
		bpy.context.scene.niftools_scene.game = "FALLOUT_NV"
		bpy.context.scene.niftools_scene.scale_correction = 1.0
		bpy.ops.import_scene.nif(
			filepath=args.body,
			process="GEOMETRY_ONLY",
			animation=False,
			scale_correction=1.0,
		)
		print("body modifiers", [
			(obj.name, [(mod.type, mod.object.name if mod.type == "ARMATURE" and mod.object else None) for mod in obj.modifiers])
			for obj in scene.objects if obj.type == "MESH"
		])
		print("rider action", rider.animation_data.action.name if rider.animation_data and rider.animation_data.action else None)
		scene.frame_set(args.frame)
		bpy.context.view_layer.update()
	else:
		surfaces = {
			"body": material("mocap_body", (0.06, 0.28, 0.8)),
			"arm": material("mocap_arm", (0.95, 0.42, 0.05)),
			"leg": material("mocap_leg", (0.1, 0.65, 0.18)),
		}
		for bone in rider.pose.bones:
			if not bone.bone.use_deform:
				continue
			start = rider.matrix_world @ bone.head
			end = rider.matrix_world @ bone.tail
			if "Arm" in bone.name or "Forearm" in bone.name or "Hand" in bone.name or "Clavicle" in bone.name:
				kind = "arm"
			elif "Thigh" in bone.name or "Calf" in bone.name or "Foot" in bone.name or "Toe" in bone.name:
				kind = "leg"
			else:
				kind = "body"
			cylinder_between(start, end, 0.75 if kind == "body" else 1.0, surfaces[kind])

	scene.render.engine = "BLENDER_WORKBENCH"
	scene.display.shading.light = "STUDIO"
	scene.display.shading.show_shadows = True
	scene.display.shading.show_cavity = True
	scene.display.shading.cavity_type = "WORLD"
	scene.render.resolution_x = 1200
	scene.render.resolution_y = 900
	scene.render.resolution_percentage = 100
	scene.render.image_settings.file_format = "PNG"
	scene.render.filepath = args.output
	scene.render.film_transparent = False

	camera_data = bpy.data.cameras.new("mocap_camera")
	camera = bpy.data.objects.new("mocap_camera", camera_data)
	scene.collection.objects.link(camera)
	scene.camera = camera
	camera.data.type = "ORTHO"
	camera.data.ortho_scale = 145.0
	if args.view == "side":
		camera.location = (0.0, -220.0, 72.0)
	else:
		camera.location = (150.0, -190.0, 105.0)
	look_at(camera, (-8.0, 0.0, 55.0))
	bpy.ops.render.render(write_still=True)


if __name__ == "__main__":
	main()
