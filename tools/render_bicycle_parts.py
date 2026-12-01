import argparse
import colorsys
import json
import math
import sys

import bpy
from mathutils import Matrix, Vector


def parse_args():
    args = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    parser = argparse.ArgumentParser()
    parser.add_argument("--input", required=True)
    parser.add_argument("--output", required=True)
    parser.add_argument("--report", required=True)
    return parser.parse_args(args)


def look_at(obj, point):
    obj.rotation_euler = (Vector(point) - obj.location).to_track_quat("-Z", "Y").to_euler()


def flatten(obj):
    mesh = obj.data.copy()
    mesh.transform(obj.matrix_world)
    obj.data = mesh
    obj.parent = None
    obj.matrix_world = Matrix.Identity(4)


def bounds(obj):
    points = [obj.matrix_world @ Vector(corner) for corner in obj.bound_box]
    minimum = Vector(tuple(min(point[i] for point in points) for i in range(3)))
    maximum = Vector(tuple(max(point[i] for point in points) for i in range(3)))
    return minimum, maximum


def colour_material(name, index):
    hue = (index * 0.61803398875) % 1.0
    rgb = colorsys.hsv_to_rgb(hue, 0.72, 0.95)
    material = bpy.data.materials.new(name)
    material.diffuse_color = (*rgb, 1.0)
    material.use_nodes = True
    node = material.node_tree.nodes.get("Principled BSDF")
    node.inputs["Base Color"].default_value = (*rgb, 1.0)
    node.inputs["Roughness"].default_value = 0.75
    return material


def main():
    args = parse_args()
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.import_scene.gltf(filepath=args.input)
    meshes = [obj for obj in bpy.context.scene.objects if obj.type == "MESH"]
    for obj in meshes:
        flatten(obj)

    body = max(meshes, key=lambda obj: len(obj.data.vertices))
    front_wheel = min(meshes, key=lambda obj: len(obj.data.vertices))
    front_wheel.hide_render = True
    front_wheel.hide_viewport = True

    bpy.ops.object.select_all(action="DESELECT")
    body.select_set(True)
    bpy.context.view_layer.objects.active = body
    bpy.ops.object.mode_set(mode="EDIT")
    bpy.ops.mesh.separate(type="LOOSE")
    bpy.ops.object.mode_set(mode="OBJECT")

    parts = [obj for obj in bpy.context.selected_objects if obj.type == "MESH"]
    parts.sort(key=lambda obj: len(obj.data.vertices), reverse=True)
    report = []
    visible = []
    for index, part in enumerate(parts):
        part.name = f"P{index:02d}"
        minimum, maximum = bounds(part)
        centre = (minimum + maximum) * 0.5
        dimensions = maximum - minimum
        item = {
            "name": part.name,
            "vertices": len(part.data.vertices),
            "polygons": len(part.data.polygons),
            "centre": list(centre),
            "dimensions": list(dimensions),
        }
        report.append(item)
        if maximum.y < 0.25:
            part.hide_render = True
            part.hide_viewport = True
            continue
        visible.append((part, item))
        part.data.materials.clear()
        part.data.materials.append(colour_material(f"mat_{part.name}", index))

    text_material = bpy.data.materials.new("label")
    text_material.diffuse_color = (1.0, 1.0, 1.0, 1.0)
    text_material.use_nodes = True
    text_material.node_tree.nodes["Principled BSDF"].inputs["Emission Color"].default_value = (1, 1, 1, 1)
    text_material.node_tree.nodes["Principled BSDF"].inputs["Emission Strength"].default_value = 3.0
    for part, item in visible:
        centre = Vector(item["centre"])
        bpy.ops.object.text_add(location=(0.65, centre.y, centre.z))
        label = bpy.context.object
        label.data.body = part.name
        label.data.align_x = "CENTER"
        label.data.align_y = "CENTER"
        label.data.size = 0.18
        label.data.extrude = 0.004
        label.rotation_euler = (math.pi * 0.5, 0, math.pi * 0.5)
        label.data.materials.append(text_material)

    with open(args.report, "w", encoding="utf-8") as stream:
        json.dump(report, stream, indent=2)

    scene = bpy.context.scene
    scene.render.engine = "BLENDER_EEVEE"
    scene.render.resolution_x = 1400
    scene.render.resolution_y = 1100
    scene.render.resolution_percentage = 100
    scene.render.image_settings.file_format = "PNG"
    scene.render.filepath = args.output
    scene.world = bpy.data.worlds.new("world")
    scene.world.color = (0.015, 0.015, 0.015)

    light_data = bpy.data.lights.new("key", "AREA")
    light_data.energy = 1000
    light_data.size = 5.0
    light = bpy.data.objects.new("key", light_data)
    scene.collection.objects.link(light)
    light.location = (6.0, 1.8, 6.0)
    look_at(light, (0, 2.0, 2.0))

    camera_data = bpy.data.cameras.new("camera")
    camera = bpy.data.objects.new("camera", camera_data)
    scene.collection.objects.link(camera)
    scene.camera = camera
    camera.location = (10.0, 2.2, 2.4)
    camera.data.type = "ORTHO"
    camera.data.ortho_scale = 5.1
    look_at(camera, (0, 2.2, 2.4))
    scene.view_settings.look = "AgX - Medium High Contrast"
    bpy.ops.render.render(write_still=True)


if __name__ == "__main__":
    main()
