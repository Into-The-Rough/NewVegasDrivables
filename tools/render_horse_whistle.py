"""render an exported whistle preview in Blender without starting the game."""
import argparse
import json
import math
from pathlib import Path
import sys

import bpy
from mathutils import Vector


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--input", required=True)
	parser.add_argument("--output", required=True)
	parser.add_argument("--frame", type=int)
	parser.add_argument("--detail", action="store_true")
	args = parser.parse_args(sys.argv[sys.argv.index("--") + 1:])
	data = json.loads(Path(args.input).read_text())
	for obj in list(bpy.data.objects):
		bpy.data.objects.remove(obj, do_unlink=True)
	scene = bpy.context.scene
	scene.render.engine = "BLENDER_WORKBENCH"
	scene.display.shading.light = "STUDIO"
	scene.display.shading.studiolight_rotate_z = 0.4
	scene.display.shading.color_type = "OBJECT"
	scene.display.shading.show_shadows = True
	scene.display.shading.show_cavity = True
	scene.display.shading.cavity_type = "BOTH"
	scene.display.shading.background_type = "WORLD"
	scene.world.color = (0.025, 0.034, 0.046)
	scene.view_settings.view_transform = "Standard"
	scene.render.resolution_x, scene.render.resolution_y = 960, 540
	scene.render.resolution_percentage = 100
	scene.render.image_settings.file_format = "PNG"
	objects = []
	for mesh, vertices in zip(data["meshes"], data["frames"][0]["vertices"]):
		geometry = bpy.data.meshes.new(mesh["name"])
		geometry.from_pydata(vertices, [], mesh["faces"])
		geometry.update()
		obj = bpy.data.objects.new(mesh["name"], geometry)
		scene.collection.objects.link(obj)
		obj.color = (0.63, 0.43, 0.3, 1) if mesh["hand"] else (0.13, 0.26, 0.4, 1)
		for face in geometry.polygons:
			face.use_smooth = True
		objects.append(obj)
	camera_data = bpy.data.cameras.new("whistle camera")
	camera = bpy.data.objects.new("whistle camera", camera_data)
	scene.collection.objects.link(camera)
	scene.camera = camera
	camera.location = data["camera"]
	camera.rotation_euler = Vector((0, 1, 0)).to_track_quat("-Z", "Y").to_euler()
	camera.data.type = "PERSP"
	camera.data.angle = math.radians(data["fov"])
	camera.data.clip_start, camera.data.clip_end = data["near"], 1000
	if "camera_target" in data:
		camera.rotation_euler = (Vector(data["camera_target"]) - camera.location).to_track_quat("-Z", "Y").to_euler()
		camera.data.type = "ORTHO"
		camera.data.ortho_scale = data["ortho_scale"]
	if args.detail:
		camera.location = (24, -5, 119)
		camera.rotation_euler = (Vector((4, 12, 105)) - camera.location).to_track_quat("-Z", "Y").to_euler()
		camera.data.type = "ORTHO"
		camera.data.ortho_scale = 27
	output = Path(args.output)
	output.mkdir(parents=True, exist_ok=True)
	indices = [args.frame] if args.frame is not None else range(len(data["frames"]))
	for index in indices:
		frame = data["frames"][index]
		for obj, vertices in zip(objects, frame["vertices"]):
			obj.data.vertices.foreach_set("co", [coordinate for vertex in vertices for coordinate in vertex])
			obj.data.update()
		bpy.context.view_layer.update()
		scene.render.filepath = str(output / f"{index:03}.png")
		bpy.ops.render.render(write_still=True)
	print(f"rendered {len(indices)} whistle frames")


if __name__ == "__main__":
	main()
