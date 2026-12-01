import argparse
import sys

import bpy
from mathutils import Vector


def parse_args():
    args = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", required=True)
    return parser.parse_args(args)


def look_at(obj, point):
    obj.rotation_euler = (Vector(point) - obj.location).to_track_quat("-Z", "Y").to_euler()


def main():
    args = parse_args()
    scene = bpy.context.scene
    bound = bpy.data.objects.get("BicycleBound")
    if bound:
        bound.hide_render = True
    rider = bpy.data.objects.get("RiderProxy")
    if rider:
        rider.hide_render = False

    scene.render.engine = "BLENDER_EEVEE"
    scene.render.resolution_x = 1200
    scene.render.resolution_y = 900
    scene.render.resolution_percentage = 100
    scene.render.image_settings.file_format = "PNG"
    scene.render.filepath = args.output
    if scene.world is None:
        scene.world = bpy.data.worlds.new("rig_world")
    scene.world.color = (0.025, 0.025, 0.025)

    light_data = bpy.data.lights.new("rig_key", "AREA")
    light_data.energy = 1500
    light_data.shape = "DISK"
    light_data.size = 120.0
    light = bpy.data.objects.new("rig_key", light_data)
    scene.collection.objects.link(light)
    light.location = (110.0, -130.0, 190.0)
    look_at(light, (0.0, 0.0, 58.0))

    camera_data = bpy.data.cameras.new("rig_camera")
    camera = bpy.data.objects.new("rig_camera", camera_data)
    scene.collection.objects.link(camera)
    scene.camera = camera
    camera.location = (150.0, -180.0, 100.0)
    camera.data.type = "ORTHO"
    camera.data.ortho_scale = 160.0
    look_at(camera, (0.0, 0.0, 58.0))
    scene.view_settings.look = "AgX - Medium High Contrast"
    bpy.ops.render.render(write_still=True)


if __name__ == "__main__":
    main()
