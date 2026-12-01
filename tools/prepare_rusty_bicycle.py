import argparse
import json
import math
import os
import sys

import bpy
from mathutils import Matrix, Vector


REAR_WHEEL_PARTS = {
    "P01", "P04", "P12",
    *{f"P{index:02d}" for index in range(52, 59)},
    *{f"P{index:02d}" for index in range(68, 85)},
}

FRONT_WHEEL_PARTS = {
    "P40", "P51",
    *{f"P{index:02d}" for index in range(59, 68)},
    *{f"P{index:02d}" for index in range(85, 99)},
}

STEERING_PARTS = {
    "P03", "P10", "P16", "P21", "P27", "P28",
    "P29", "P31", "P37", "P47", "P48",
}

CRANK_PARTS = {"P05", "P14", "P15", "P24", "P25", "P34", "P35"}

FRONT_CENTRE_SOURCE = Vector((0.0, 2.7122606039, 1.5019190311))
REAR_CENTRE_SOURCE = Vector((0.0, -2.5633385777, 1.5019190311))
CRANK_CENTRE_SOURCE = Vector((0.0, -0.4454138875, 1.2309441566))
STEER_LOW_SOURCE = Vector((0.0, 1.7221641541, 2.8219728470))
STEER_HIGH_SOURCE = Vector((0.0, 1.2700595856, 3.8611984253))
WHEEL_RADIUS_SOURCE = 1.5019190311
WHEEL_RADIUS_TARGET = 24.5


def parse_args():
    args = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    parser = argparse.ArgumentParser()
    parser.add_argument("--input", required=True)
    parser.add_argument("--blend", required=True)
    parser.add_argument("--glb", required=True)
    parser.add_argument("--textures", required=True)
    parser.add_argument("--preview", required=True)
    parser.add_argument("--controls-preview", required=True)
    parser.add_argument("--report", required=True)
    return parser.parse_args(args)


def flatten(obj):
    mesh = obj.data.copy()
    mesh.transform(obj.matrix_world)
    obj.data = mesh
    obj.parent = None
    obj.matrix_world = Matrix.Identity(4)


def select_only(objects, active=None):
    bpy.ops.object.select_all(action="DESELECT")
    for obj in objects:
        obj.hide_set(False)
        obj.select_set(True)
    bpy.context.view_layer.objects.active = active or objects[0]


def join_parts(parts, name):
    if not parts:
        raise RuntimeError(f"no geometry selected for {name}")
    parts = sorted(parts, key=lambda obj: obj.name)
    select_only(parts, parts[0])
    bpy.ops.object.join()
    result = bpy.context.object
    result.name = name
    result.data.name = f"{name}_Mesh"
    return result


def add_empty(name, parent=None, matrix_local=None, size=5.0):
    obj = bpy.data.objects.new(name, None)
    bpy.context.scene.collection.objects.link(obj)
    obj.empty_display_type = "PLAIN_AXES"
    obj.empty_display_size = size
    obj.parent = parent
    obj.matrix_parent_inverse = Matrix.Identity(4)
    obj.matrix_basis = matrix_local or Matrix.Identity(4)
    return obj


def apply_to_mesh(obj, matrix):
    obj.data.transform(matrix)
    obj.data.update()


def parent_identity(obj, parent):
    obj.parent = parent
    obj.matrix_parent_inverse = Matrix.Identity(4)
    obj.matrix_basis = Matrix.Identity(4)


def save_image(image, filepath):
    image.filepath_raw = filepath
    image.file_format = "PNG"
    image.save()


def look_at(obj, point):
    obj.rotation_euler = (Vector(point) - obj.location).to_track_quat("-Z", "Y").to_euler()


def add_preview_scene(preview_path, asset_objects):
    scene = bpy.context.scene
    scene.render.engine = "BLENDER_EEVEE"
    scene.render.resolution_x = 1500
    scene.render.resolution_y = 950
    scene.render.resolution_percentage = 100
    scene.render.image_settings.file_format = "PNG"
    scene.render.filepath = preview_path
    scene.render.film_transparent = False
    scene.view_settings.look = "AgX - Medium High Contrast"
    scene.view_settings.exposure = 2.0
    scene.world = bpy.data.worlds.new("PreviewWorld")
    scene.world.color = (0.035, 0.035, 0.035)

    bounds = [obj.matrix_world @ Vector(corner) for obj in asset_objects for corner in obj.bound_box]
    minimum = Vector(tuple(min(point[i] for point in bounds) for i in range(3)))
    maximum = Vector(tuple(max(point[i] for point in bounds) for i in range(3)))
    centre = (minimum + maximum) * 0.5

    bpy.ops.mesh.primitive_plane_add(size=360, location=(centre.x, centre.y, minimum.z - 0.15))
    ground = bpy.context.object
    ground.name = "PreviewGround"
    material = bpy.data.materials.new("PreviewGroundMaterial")
    material.diffuse_color = (0.045, 0.05, 0.055, 1.0)
    material.use_nodes = True
    material.node_tree.nodes["Principled BSDF"].inputs["Roughness"].default_value = 0.82
    ground.data.materials.append(material)

    key_data = bpy.data.lights.new("PreviewKey", "AREA")
    key_data.energy = 1800
    key_data.shape = "DISK"
    key_data.size = 95.0
    key = bpy.data.objects.new("PreviewKey", key_data)
    scene.collection.objects.link(key)
    key.location = (95, -110, 145)
    look_at(key, centre)

    fill_data = bpy.data.lights.new("PreviewFill", "AREA")
    fill_data.energy = 950
    fill_data.size = 80.0
    fill = bpy.data.objects.new("PreviewFill", fill_data)
    scene.collection.objects.link(fill)
    fill.location = (-80, 85, 95)
    look_at(fill, centre)

    rim_data = bpy.data.lights.new("PreviewRim", "AREA")
    rim_data.energy = 1200
    rim_data.size = 65.0
    rim = bpy.data.objects.new("PreviewRim", rim_data)
    scene.collection.objects.link(rim)
    rim.location = (-60, -90, 80)
    look_at(rim, centre)

    camera_data = bpy.data.cameras.new("PreviewCamera")
    camera = bpy.data.objects.new("PreviewCamera", camera_data)
    scene.collection.objects.link(camera)
    scene.camera = camera
    camera.location = (centre.x + 118, centre.y - 132, centre.z + 70)
    camera.data.type = "ORTHO"
    camera.data.ortho_scale = 175
    look_at(camera, centre + Vector((0, 0, 4)))
    bpy.ops.render.render(write_still=True)


def object_report(obj):
    return {
        "name": obj.name,
        "type": obj.type,
        "parent": obj.parent.name if obj.parent else None,
        "location": list(obj.location),
        "rotation_euler": list(obj.rotation_euler),
        "scale": list(obj.scale),
        "vertices": len(obj.data.vertices) if obj.type == "MESH" else None,
        "polygons": len(obj.data.polygons) if obj.type == "MESH" else None,
    }


def main():
    args = parse_args()
    for path in (args.blend, args.glb, args.preview, args.controls_preview, args.report):
        os.makedirs(os.path.dirname(path), exist_ok=True)
    os.makedirs(args.textures, exist_ok=True)

    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.import_scene.gltf(filepath=args.input)
    source_objects = list(bpy.context.scene.objects)
    meshes = [obj for obj in source_objects if obj.type == "MESH"]
    if len(meshes) != 2:
        raise RuntimeError(f"expected two source meshes, got {len(meshes)}")
    for obj in meshes:
        flatten(obj)
    for obj in source_objects:
        if obj.type != "MESH":
            bpy.data.objects.remove(obj, do_unlink=True)

    body = max(meshes, key=lambda obj: len(obj.data.vertices))
    front_tire_and_rim = min(meshes, key=lambda obj: len(obj.data.vertices))

    select_only([body], body)
    bpy.ops.object.mode_set(mode="EDIT")
    bpy.ops.mesh.separate(type="LOOSE")
    bpy.ops.object.mode_set(mode="OBJECT")
    parts = [obj for obj in bpy.context.selected_objects if obj.type == "MESH"]
    parts.sort(key=lambda obj: len(obj.data.vertices), reverse=True)
    if len(parts) != 99:
        raise RuntimeError(f"expected 99 loose body parts, got {len(parts)}")
    for index, part in enumerate(parts):
        part.name = f"P{index:02d}"

    by_name = {obj.name: obj for obj in parts}
    used = REAR_WHEEL_PARTS | FRONT_WHEEL_PARTS | STEERING_PARTS | CRANK_PARTS
    missing = sorted(used - set(by_name))
    if missing:
        raise RuntimeError(f"missing expected parts: {', '.join(missing)}")

    rear_wheel = join_parts([by_name[name] for name in REAR_WHEEL_PARTS], "WheelRL_Geometry")
    front_wheel = join_parts(
        [front_tire_and_rim, *[by_name[name] for name in FRONT_WHEEL_PARTS]],
        "WheelFL_Geometry",
    )
    steering = join_parts([by_name[name] for name in STEERING_PARTS], "SteeringAssembly")
    crank_geometry = join_parts([by_name[name] for name in CRANK_PARTS], "Crank_Geometry")
    frame = join_parts(
        [obj for name, obj in by_name.items() if name not in used],
        "BicycleFrame",
    )

    all_geometry = [frame, steering, crank_geometry, front_wheel, rear_wheel]
    source_midpoint = (FRONT_CENTRE_SOURCE.y + REAR_CENTRE_SOURCE.y) * 0.5
    scale = WHEEL_RADIUS_TARGET / WHEEL_RADIUS_SOURCE
    target_matrix = (
        Matrix.Scale(scale, 4)
        @ Matrix.Rotation(-math.pi * 0.5, 4, "Z")
        @ Matrix.Translation((0, -source_midpoint, 0))
    )
    for obj in all_geometry:
        apply_to_mesh(obj, target_matrix)

    front_centre = target_matrix @ FRONT_CENTRE_SOURCE
    rear_centre = target_matrix @ REAR_CENTRE_SOURCE
    crank_centre = target_matrix @ CRANK_CENTRE_SOURCE
    steer_low = target_matrix @ STEER_LOW_SOURCE
    steer_high = target_matrix @ STEER_HIGH_SOURCE
    steer_axis = (steer_high - steer_low).normalized()
    steer_tilt = math.atan2(steer_axis.x, steer_axis.z)
    steer_align_matrix = Matrix.Translation(steer_low) @ Matrix.Rotation(steer_tilt, 4, "Y")

    base = add_empty("Base", size=9.0)
    rot_control = add_empty("RotControl", base, size=8.0)
    parent_identity(frame, rot_control)

    crank = add_empty("Crank", rot_control, Matrix.Translation(crank_centre), size=4.5)
    apply_to_mesh(crank_geometry, Matrix.Translation(-crank_centre))
    parent_identity(crank_geometry, crank)

    wheel_rl = add_empty("WheelRL", rot_control, Matrix.Translation(rear_centre), size=5.0)
    apply_to_mesh(rear_wheel, Matrix.Translation(-rear_centre))
    parent_identity(rear_wheel, wheel_rl)

    steer_align = add_empty("SteerAlign", rot_control, steer_align_matrix, size=5.0)
    steer_fl = add_empty("SteerFL", steer_align, size=4.5)
    apply_to_mesh(steering, steer_align_matrix.inverted())
    parent_identity(steering, steer_fl)

    front_local = steer_align_matrix.inverted() @ front_centre
    wheel_fl = add_empty("WheelFL", steer_fl, Matrix.Translation(front_local), size=5.0)
    front_wheel_matrix = steer_align_matrix @ Matrix.Translation(front_local)
    apply_to_mesh(front_wheel, front_wheel_matrix.inverted())
    parent_identity(front_wheel, wheel_fl)

    material = bpy.data.materials.get("initialShadingGroup")
    if material:
        material.name = "rusty_bicycle"
    texture_names = {
        "Image_0": "rusty_bicycle_basecolor.png",
        "Image_1": "rusty_bicycle_orm.png",
        "Image_2": "rusty_bicycle_normal.png",
    }
    saved_textures = []
    for image_name, filename in texture_names.items():
        image = bpy.data.images.get(image_name)
        if image is None:
            raise RuntimeError(f"missing source texture {image_name}")
        filepath = os.path.join(args.textures, filename)
        save_image(image, filepath)
        saved_textures.append(filepath)

    asset_objects = [
        base, rot_control, frame, crank, crank_geometry, steer_align, steer_fl,
        steering, wheel_fl, front_wheel, wheel_rl, rear_wheel,
    ]
    for obj in bpy.context.scene.objects:
        obj.select_set(False)
    base.select_set(True)
    bpy.context.view_layer.objects.active = base

    total_vertices = sum(len(obj.data.vertices) for obj in all_geometry)
    total_polygons = sum(len(obj.data.polygons) for obj in all_geometry)
    if total_vertices != 3561 or total_polygons != 4970:
        raise RuntimeError(
            f"geometry count changed: {total_vertices} vertices, {total_polygons} polygons"
        )

    bpy.ops.file.pack_all()
    bpy.ops.wm.save_as_mainfile(filepath=args.blend)
    bpy.ops.export_scene.gltf(
        filepath=args.glb,
        export_format="GLB",
        export_apply=False,
        export_yup=False,
    )

    report = {
        "source": args.input,
        "wheel_radius": WHEEL_RADIUS_TARGET,
        "scale": scale,
        "front_wheel_centre": list(front_centre),
        "rear_wheel_centre": list(rear_centre),
        "crank_centre": list(crank_centre),
        "steering_pivot": list(steer_low),
        "steering_axis": list(steer_axis),
        "steering_alignment_degrees": math.degrees(steer_tilt),
        "vertices": total_vertices,
        "polygons": total_polygons,
        "textures": saved_textures,
        "objects": [object_report(obj) for obj in asset_objects],
    }
    with open(args.report, "w", encoding="utf-8") as stream:
        json.dump(report, stream, indent=2)

    add_preview_scene(args.preview, all_geometry)
    steer_fl.rotation_euler.z = math.radians(18)
    wheel_fl.rotation_euler.y = math.radians(32)
    wheel_rl.rotation_euler.y = math.radians(-28)
    crank.rotation_euler.y = math.radians(38)
    bpy.context.scene.render.filepath = args.controls_preview
    bpy.ops.render.render(write_still=True)


if __name__ == "__main__":
    main()
