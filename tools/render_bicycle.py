import argparse
import math
import sys

import bpy
from mathutils import Vector


def parse_args():
    args = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    parser = argparse.ArgumentParser()
    parser.add_argument("--input", required=True)
    parser.add_argument("--output", required=True)
    return parser.parse_args(args)


def look_at(obj, point):
    obj.rotation_euler = (Vector(point) - obj.location).to_track_quat("-Z", "Y").to_euler()


def main():
    args = parse_args()
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.import_scene.gltf(filepath=args.input)

    meshes = [obj for obj in bpy.context.scene.objects if obj.type == "MESH"]
    bounds = [obj.matrix_world @ Vector(corner) for obj in meshes for corner in obj.bound_box]
    minimum = Vector(tuple(min(value[i] for value in bounds) for i in range(3)))
    maximum = Vector(tuple(max(value[i] for value in bounds) for i in range(3)))
    centre = (minimum + maximum) * 0.5

    scene = bpy.context.scene
    scene.render.engine = "BLENDER_EEVEE"
    scene.render.resolution_x = 1400
    scene.render.resolution_y = 900
    scene.render.resolution_percentage = 100
    scene.render.image_settings.file_format = "PNG"
    scene.render.filepath = args.output
    scene.render.film_transparent = False
    scene.world = bpy.data.worlds.new("world")
    scene.world.color = (0.035, 0.035, 0.035)

    ground_size = max(maximum.y - minimum.y, maximum.x - minimum.x) * 2.0
    bpy.ops.mesh.primitive_plane_add(size=ground_size, location=(centre.x, centre.y, minimum.z - 0.01))
    ground = bpy.context.object
    material = bpy.data.materials.new("ground")
    material.diffuse_color = (0.08, 0.08, 0.08, 1.0)
    ground.data.materials.append(material)

    key_data = bpy.data.lights.new("key", "AREA")
    key_data.energy = 1200
    key_data.shape = "DISK"
    key_data.size = 5.0
    key = bpy.data.objects.new("key", key_data)
    scene.collection.objects.link(key)
    key.location = (4.5, -3.5, 7.0)
    look_at(key, centre)

    fill_data = bpy.data.lights.new("fill", "AREA")
    fill_data.energy = 700
    fill_data.size = 4.0
    fill = bpy.data.objects.new("fill", fill_data)
    scene.collection.objects.link(fill)
    fill.location = (-4.0, 2.0, 4.0)
    look_at(fill, centre)

    camera_data = bpy.data.cameras.new("camera")
    camera = bpy.data.objects.new("camera", camera_data)
    scene.collection.objects.link(camera)
    scene.camera = camera
    length = maximum.y - minimum.y
    camera.location = (length * 1.5, centre.y, minimum.z + (maximum.z - minimum.z) * 0.5)
    camera.data.type = "ORTHO"
    camera.data.ortho_scale = max(length * 1.08, (maximum.z - minimum.z) * 1.35)
    look_at(camera, (centre.x, centre.y, minimum.z + (maximum.z - minimum.z) * 0.5))

    scene.view_settings.look = "AgX - Medium High Contrast"
    bpy.ops.render.render(write_still=True)


if __name__ == "__main__":
    main()
