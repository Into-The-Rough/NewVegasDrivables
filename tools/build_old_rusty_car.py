import argparse
import json
import math
import os
import sys

import bpy
from bpy_extras.io_utils import axis_conversion
from mathutils import Matrix, Vector


SCALE = 70.0
BODY_TARGET_TRIANGLES = 10000
FRONT_ARCH_CLEARANCE = 6.0
FRONT_ARCH_LATERAL_BAND = 18.0


def parse_args():
    values = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    parser = argparse.ArgumentParser()
    parser.add_argument("--input", required=True)
    parser.add_argument("--diffuse", required=True)
    parser.add_argument("--normal", required=True)
    parser.add_argument("--detail-diffuse", required=True)
    parser.add_argument("--detail-normal", required=True)
    parser.add_argument("--blend", required=True)
    parser.add_argument("--skeleton", required=True)
    parser.add_argument("--preserve-skeleton", action="store_true")
    parser.add_argument("--body", required=True)
    parser.add_argument("--hulk", required=True)
    parser.add_argument("--preview", required=True)
    parser.add_argument("--controls-preview", required=True)
    parser.add_argument("--report", required=True)
    return parser.parse_args(values)


def select_only(objects, active=None):
    bpy.ops.object.select_all(action="DESELECT")
    for obj in objects:
        obj.hide_set(False)
        obj.select_set(True)
    bpy.context.view_layer.objects.active = active or objects[0]


def count_triangles(obj):
    obj.data.calc_loop_triangles()
    return len(obj.data.loop_triangles)


def component_data(obj):
    mesh = obj.data
    parent = list(range(len(mesh.vertices)))

    def find(index):
        while parent[index] != index:
            parent[index] = parent[parent[index]]
            index = parent[index]
        return index

    def union(left, right):
        left, right = find(left), find(right)
        if left != right:
            parent[right] = left

    for edge in mesh.edges:
        union(*edge.vertices)

    groups = {}
    for vertex in mesh.vertices:
        groups.setdefault(find(vertex.index), {"vertices": [], "polygons": []})["vertices"].append(vertex.index)
    for polygon in mesh.polygons:
        groups[find(polygon.vertices[0])]["polygons"].append(polygon.index)

    components = []
    for group in groups.values():
        if not group["polygons"]:
            continue
        points = [mesh.vertices[index].co for index in group["vertices"]]
        minimum = Vector(tuple(min(point[axis] for point in points) for axis in range(3)))
        maximum = Vector(tuple(max(point[axis] for point in points) for axis in range(3)))
        components.append({
            **group,
            "minimum": minimum,
            "maximum": maximum,
            "centre": (minimum + maximum) * 0.5,
            "dimensions": maximum - minimum,
        })
    return components


def separate_selected(obj, selected_vertices):
    select_only([obj], obj)
    for vertex in obj.data.vertices:
        vertex.select = vertex.index in selected_vertices
    bpy.ops.object.mode_set(mode="EDIT")
    bpy.ops.mesh.select_mode(type="VERT")
    bpy.ops.mesh.separate(type="SELECTED")
    bpy.ops.object.mode_set(mode="OBJECT")
    selected = [candidate for candidate in bpy.context.selected_objects if candidate.type == "MESH"]
    if len(selected) != 2:
        raise RuntimeError(f"wheel separation made {len(selected)} objects, expected two")
    return next(candidate for candidate in selected if candidate != obj)


def identify_tires(components):
    tires = [component for component in components
        if len(component["vertices"]) == 376
        and len(component["polygons"]) == 736
        and 0.20 < component["dimensions"].x < 0.24
        and 0.74 < component["dimensions"].y < 0.77
        and 0.74 < component["dimensions"].z < 0.77]
    if len(tires) != 4:
        raise RuntimeError(f"found {len(tires)} tyre components, expected four")
    return tires


def wheel_part(component, centre):
    size = component["dimensions"]
    point = component["centre"]
    return (
        abs(point.x - centre.x) <= 0.24
        and abs(point.y - centre.y) <= 0.48
        and abs(point.z - centre.z) <= 0.48
        and size.x <= 0.31
        and size.y <= 0.91
        and size.z <= 0.91
    )


def configure_material(name, diffuse_path, normal_path):
    material = bpy.data.materials.new(name)
    material.use_nodes = True
    material.use_backface_culling = True
    nodes = material.node_tree.nodes
    nodes.clear()
    output = nodes.new("ShaderNodeOutputMaterial")
    shader = nodes.new("ShaderNodeBsdfPrincipled")
    diffuse = nodes.new("ShaderNodeTexImage")
    normal = nodes.new("ShaderNodeTexImage")
    normal_map = nodes.new("ShaderNodeNormalMap")

    diffuse.name = "Diffuse"
    diffuse.image = bpy.data.images.load(diffuse_path, check_existing=False)
    normal.name = "Normal"
    normal.image = bpy.data.images.load(normal_path, check_existing=False)
    normal.image.colorspace_settings.name = "Non-Color"
    shader.inputs["Roughness"].default_value = 0.72
    shader.inputs["Specular IOR Level"].default_value = 0.24

    links = material.node_tree.links
    links.new(diffuse.outputs["Color"], shader.inputs["Base Color"])
    links.new(normal.outputs["Color"], normal_map.inputs["Color"])
    links.new(normal_map.outputs["Normal"], shader.inputs["Normal"])
    links.new(shader.outputs["BSDF"], output.inputs["Surface"])
    links.new(normal.outputs["Color"], shader.inputs[5])

    material.nif_shader.bs_shadertype = "BSShaderPPLightingProperty"
    material.nif_shader.specular = True
    material.nif_shader.remappable_textures = True
    material.nif_shader.z_buffer_test = True
    material.nif_shader.z_buffer_write = True
    return material


def remove_loose_vertices(obj):
    select_only([obj], obj)
    bpy.ops.object.mode_set(mode="EDIT")
    bpy.ops.mesh.select_all(action="DESELECT")
    bpy.ops.mesh.select_loose()
    bpy.ops.mesh.delete(type="VERT")
    bpy.ops.object.mode_set(mode="OBJECT")


def clean_imported_source(input_path):
    bpy.ops.wm.fbx_import(filepath=input_path)
    sources = [obj for obj in bpy.context.scene.objects if obj.type == "MESH"]
    if len(sources) != 1:
        raise RuntimeError(f"source has {len(sources)} mesh objects, expected one")
    imported = sources[0]
    mesh = imported.data.copy()
    mesh.transform(imported.matrix_world)
    clean = bpy.data.objects.new("OldRustyCarSource", mesh)
    bpy.context.scene.collection.objects.link(clean)
    for obj in tuple(bpy.context.scene.objects):
        if obj != clean:
            bpy.data.objects.remove(obj, do_unlink=True)
    remove_loose_vertices(clean)
    active_uv = clean.data.uv_layers.active
    for uv_layer in tuple(clean.data.uv_layers):
        if uv_layer != active_uv:
            clean.data.uv_layers.remove(uv_layer)
    return clean


def remap_materials(obj, primary, detail):
    old_slots = list(obj.data.materials)
    assignments = []
    for polygon in obj.data.polygons:
        source = old_slots[polygon.material_index] if polygon.material_index < len(old_slots) else None
        assignments.append(1 if source and source.name == "Material #108" else 0)
    obj.data.materials.clear()
    obj.data.materials.append(primary)
    obj.data.materials.append(detail)
    for polygon, assignment in zip(obj.data.polygons, assignments):
        polygon.material_index = assignment


def relieve_front_arches(body, centres, wheel_radius):
    inner_radius = wheel_radius + FRONT_ARCH_CLEARANCE
    affected = 0
    maximum_move = 0.0
    for vertex in body.data.vertices:
        point = vertex.co
        for centre in centres:
            if abs(point.y - centre.y) > FRONT_ARCH_LATERAL_BAND:
                continue
            dx = point.x - centre.x
            dz = point.z - centre.z
            radius = math.hypot(dx, dz)
            if dz < 0 or radius <= 0.001 or radius >= inner_radius:
                continue
            scale = inner_radius / radius
            old = point.copy()
            point.x = centre.x + dx * scale
            point.z = centre.z + dz * scale
            affected += 1
            move = (point - old).length
            if move > maximum_move:
                maximum_move = move
            break
    body.data.update()
    if affected == 0:
        raise RuntimeError("front arch relief did not find body vertices")
    return {
        "clearance": FRONT_ARCH_CLEARANCE,
        "inner_radius": inner_radius,
        "lateral_band": FRONT_ARCH_LATERAL_BAND,
        "affected_vertices": affected,
        "maximum_vertex_move": maximum_move,
    }


def consolidate_slots(obj):
    old_slots = list(obj.data.materials)
    used = []
    lookup = {}
    remap = {}
    for polygon in obj.data.polygons:
        index = polygon.material_index
        if index in remap:
            continue
        material = old_slots[index]
        if material.name not in lookup:
            lookup[material.name] = len(used)
            used.append(material)
        remap[index] = lookup[material.name]
    assignments = [remap[polygon.material_index] for polygon in obj.data.polygons]
    obj.data.materials.clear()
    for material in used:
        obj.data.materials.append(material)
    for polygon, assignment in zip(obj.data.polygons, assignments):
        polygon.material_index = assignment


def split_materials(obj, base_name, bone_name):
    before = set(bpy.context.scene.objects)
    select_only([obj], obj)
    bpy.ops.object.mode_set(mode="EDIT")
    bpy.ops.mesh.separate(type="MATERIAL")
    bpy.ops.object.mode_set(mode="OBJECT")
    shapes = [obj] + [candidate for candidate in set(bpy.context.scene.objects) - before if candidate.type == "MESH"]
    output = []
    for shape in shapes:
        consolidate_slots(shape)
        if len(shape.data.materials) != 1:
            raise RuntimeError(f"{base_name} retained {len(shape.data.materials)} materials")
        detail = shape.data.materials[0].name == "old_rusty_car_detail"
        if base_name == "Body":
            shape_name = "OldRustyCarDetail" if detail else "OldRustyCarBody"
        else:
            shape_name = f"{base_name}_Detail" if detail else f"{base_name}_Geometry"
        mesh = shape.data.copy()
        bpy.data.objects.remove(shape, do_unlink=True)
        mesh.name = f"{shape_name}_Mesh"
        clean = bpy.data.objects.new(shape_name, mesh)
        bpy.context.scene.collection.objects.link(clean)
        clean.nif_object.flags = 0x8000E
        output.append((clean, bone_name))
    return output


def prepare_meshes(input_path, primary, detail):
    body = clean_imported_source(input_path)
    source_triangles = count_triangles(body)
    components = component_data(body)
    tires = identify_tires(components)
    front_source = sum((component["centre"].y for component in tires if component["centre"].y < 0), 0.0) * 0.5
    rear_source = sum((component["centre"].y for component in tires if component["centre"].y > 0), 0.0) * 0.5
    axle_midpoint = (front_source + rear_source) * 0.5
    ground_source = min(vertex.co.z for vertex in body.data.vertices)
    game_matrix = (
        Matrix.Translation((axle_midpoint * SCALE, 0.0, -ground_source * SCALE))
        @ Matrix.Rotation(math.radians(90.0), 4, "Z")
        @ Matrix.Scale(SCALE, 4)
    )

    wheel_objects = {}
    wheel_report = []
    for tire in sorted(tires, key=lambda item: (item["centre"].y, -item["centre"].x)):
        centre = tire["centre"]
        parts = [component for component in component_data(body) if wheel_part(component, centre)]
        selected_vertices = {index for component in parts for index in component["vertices"]}
        wheel = separate_selected(body, selected_vertices)
        game_centre = game_matrix @ centre
        axle = "F" if game_centre.x > 0 else "R"
        side = "L" if game_centre.y > 0 else "R"
        name = f"Wheel{axle}{side}"
        if name in wheel_objects:
            raise RuntimeError(f"duplicate wheel classification: {name}")
        wheel_objects[name] = wheel
        wheel_report.append({
            "name": name,
            "source_centre": list(centre),
            "game_centre": list(game_centre),
            "components": len(parts),
            "triangles": count_triangles(wheel),
        })
    if set(wheel_objects) != {"WheelFL", "WheelFR", "WheelRL", "WheelRR"}:
        raise RuntimeError(f"unexpected wheel set: {sorted(wheel_objects)}")

    base_objects = {"Body": body, **wheel_objects}
    for obj in base_objects.values():
        obj.data.transform(game_matrix)
        obj.matrix_world = Matrix.Identity(4)

    centres = {
        item["name"]: Vector(item["game_centre"])
        for item in wheel_report
    }
    front_radius = sum(max(component["dimensions"].y, component["dimensions"].z)
        * SCALE * 0.5 for component in tires if component["centre"].y < 0) * 0.5
    arch_relief = relieve_front_arches(body,
        [centres["WheelFL"], centres["WheelFR"]], front_radius)

    before_body = count_triangles(body)
    select_only([body], body)
    modifier = body.modifiers.new("FNV optimization", "DECIMATE")
    modifier.ratio = min(1.0, BODY_TARGET_TRIANGLES / before_body)
    modifier.use_collapse_triangulate = True
    bpy.ops.object.modifier_apply(modifier=modifier.name)

    for obj in base_objects.values():
        select_only([obj], obj)
        triangulate = obj.modifiers.new("Triangulate", "TRIANGULATE")
        triangulate.keep_custom_normals = True
        bpy.ops.object.modifier_apply(modifier=triangulate.name)
        remap_materials(obj, primary, detail)

    render_shapes = []
    shape_bones = {}
    for base_name, obj in base_objects.items():
        bone_name = "Body" if base_name == "Body" else base_name
        for shape, bone in split_materials(obj, base_name, bone_name):
            render_shapes.append(shape)
            shape_bones[shape.name] = bone

    report = {
        "source_triangles": source_triangles,
        "source_components": len(components),
        "body_triangles_before": before_body,
        "body_triangles_after": sum(count_triangles(shape) for shape in render_shapes if shape_bones[shape.name] == "Body"),
        "wheel_parts": wheel_report,
        "front_source": front_source,
        "rear_source": rear_source,
        "axle_midpoint": axle_midpoint,
        "ground_source": ground_source,
        "front_arch_relief": arch_relief,
    }
    return render_shapes, shape_bones, centres, report


def world_bounds(objects):
    points = [obj.matrix_world @ vertex.co for obj in objects for vertex in obj.data.vertices]
    minimum = Vector(tuple(min(point[axis] for point in points) for axis in range(3)))
    maximum = Vector(tuple(max(point[axis] for point in points) for axis in range(3)))
    return minimum, maximum


def create_box(name, dimensions, location):
    half = Vector(dimensions) * 0.5
    vertices = [(x, y, z) for x in (-half.x, half.x) for y in (-half.y, half.y)
        for z in (-half.z, half.z)]
    faces = [
        (0, 1, 3, 2), (4, 6, 7, 5), (0, 4, 5, 1),
        (2, 3, 7, 6), (0, 2, 6, 4), (1, 5, 7, 3),
    ]
    mesh = bpy.data.meshes.new(f"{name}_Mesh")
    mesh.from_pydata(vertices, [], faces)
    mesh.update()
    obj = bpy.data.objects.new(name, mesh)
    bpy.context.scene.collection.objects.link(obj)
    obj.location = location
    return obj


def add_bound(armature, minimum, maximum):
    actor_minimum = Vector((minimum.y, minimum.x, minimum.z))
    actor_maximum = Vector((maximum.y, maximum.x, maximum.z))
    dimensions = actor_maximum - actor_minimum
    centre = (actor_minimum + actor_maximum) * 0.5
    bound = create_box("OldRustyCarBound", dimensions, centre)
    select_only([bound], bound)
    bpy.ops.rigidbody.object_add()
    bound.rigid_body.type = "ACTIVE"
    bound.rigid_body.collision_shape = "BOX"
    bound.rigid_body.kinematic = True
    bound.rigid_body.mass = 25.0
    bound.hide_render = True
    bound.parent = armature
    bound.matrix_parent_inverse = Matrix.Identity(4)
    bound.matrix_basis = Matrix.Translation(centre)
    return bound


def add_hulk_collision(root, minimum, maximum):
    dimensions = maximum - minimum
    centre = (minimum + maximum) * 0.5
    collision = create_box("OldRustyCarHulkCollision", dimensions, centre)
    collision.parent = root
    collision.display_type = "WIRE"
    collision.hide_render = True
    material = bpy.data.materials.get("FO_HAV_MAT_SHEET_METAL") or bpy.data.materials.new("FO_HAV_MAT_SHEET_METAL")
    collision.data.materials.append(material)
    select_only([collision], collision)
    bpy.ops.rigidbody.object_add()
    collision.rigid_body.type = "PASSIVE"
    collision.rigid_body.collision_shape = "BOX"
    collision.rigid_body.friction = 0.80
    collision.rigid_body.restitution = 0.04
    collision.nif_collision.body_type = "bhkRigidBody"
    collision.nif_collision.collision_layer = "1"
    collision.nif_collision.motion_system = "MO_SYS_FIXED"
    collision.nif_collision.deactivator_type = "DEACTIVATOR_NEVER"
    collision.nif_collision.solver_deactivation = "SOLVER_DEACTIVATION_OFF"
    collision.nif_collision.quality_type = "MO_QUAL_FIXED"
    collision.nif_collision.mass = 0.0
    collision.nif_collision.penetration_depth = 0.15
    collision.nif_collision.use_blender_properties = False
    return collision


def export_nif(filepath, objects):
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
        plugin_log_level="INFO",
        pyffi_log_level="WARNING",
    )
    if "FINISHED" not in result:
        raise RuntimeError(f"NIF export failed for {filepath}: {result}")


def patch_texture_paths(filepath):
    import nifgen.formats.nif as NifFormat
    from nifgen.formats.nif import classes as NifClasses

    replacements = {
        "old_rusty_car_d.dds": "textures\\drivables\\old_rusty_car_d.dds",
        "old_rusty_car_n.dds": "textures\\drivables\\old_rusty_car_n.dds",
        "old_rusty_car_detail_d.dds": "textures\\drivables\\old_rusty_car_detail_d.dds",
        "old_rusty_car_detail_n.dds": "textures\\drivables\\old_rusty_car_detail_n.dds",
    }
    with open(filepath, "rb") as stream:
        data = NifFormat.NifFile.from_stream(stream)
    for block in [item for root in data.roots for item in root.tree(unique=True)]:
        if not isinstance(block, NifClasses.BSShaderTextureSet):
            continue
        for index, texture in enumerate(block.textures):
            path = str(texture).lower()
            for filename, replacement in replacements.items():
                if path.endswith(filename):
                    block.textures[index] = replacement
                    break
    data.validate()
    with open(filepath, "wb") as stream:
        data.write(stream)


def flatten_body_nif(filepath):
    import nifgen.formats.nif as NifFormat
    from nifgen.formats.nif import classes as NifClasses

    with open(filepath, "rb") as stream:
        data = NifFormat.NifFile.from_stream(stream)
    blocks = [block for root in data.roots for block in root.tree(unique=True)]
    affected_bones = []
    skeleton_roots = set()
    for block in blocks:
        if isinstance(block, NifClasses.NiGeometry) and block.is_skin():
            affected_bones.extend(block.flatten_skin())
            skeleton_roots.add(block.skin_instance.skeleton_root)
    affected_bones = set(affected_bones)
    for skeleton_root in skeleton_roots:
        children = [child for child in skeleton_root.children
            if not isinstance(child, NifClasses.NiNode) or child in affected_bones]
        skeleton_root.num_children = len(children)
        skeleton_root.reset_field("children")
        for index, child in enumerate(children):
            skeleton_root.children[index] = child
    data.validate()
    with open(filepath, "wb") as stream:
        data.write(stream)
    patch_texture_paths(filepath)


def align_actor_skeleton(filepath):
    import nifgen.formats.nif as NifFormat

    with open(filepath, "rb") as stream:
        data = NifFormat.NifFile.from_stream(stream)
    bip01 = next((block for root in data.roots for block in root.tree(unique=True)
        if str(getattr(block, "name", "")) == "Bip01"), None)
    if bip01 is None:
        raise RuntimeError("Bip01 is missing from the skeleton NIF")
    rotation = bip01.rotation
    rotation.m_11 = rotation.m_22 = rotation.m_33 = 1.0
    rotation.m_12 = rotation.m_13 = rotation.m_21 = 0.0
    rotation.m_23 = rotation.m_31 = rotation.m_32 = 0.0
    data.validate()
    with open(filepath, "wb") as stream:
        data.write(stream)


def create_armature(centres):
    armature_data = bpy.data.armatures.new("old_rusty_car_skeleton")
    armature = bpy.data.objects.new("skeleton", armature_data)
    bpy.context.scene.collection.objects.link(armature)
    armature.show_in_front = True
    armature.nif_object.nodetype = "BSFadeNode"
    armature.nif_object.flags = 0x8000E
    armature.nif_object.bsxflags = 16
    armature_data.nif_armature.axis_forward = "X"
    armature_data.nif_armature.axis_up = "Y"
    armature_data.nif_armature.skeleton_id = 0

    correction_inv = axis_conversion(from_forward="X", from_up="Y").to_4x4().inverted()
    identity = Matrix.Identity(4)
    bones = [
        ("Bip01", None, Matrix.Rotation(math.radians(-90.0), 4, "Z")),
        ("Base", "Bip01", identity),
        ("RotControl", "Base", identity),
        ("Body", "RotControl", identity),
        ("SteerFL", "RotControl", Matrix.Translation(centres["WheelFL"])),
        ("WheelFL", "SteerFL", Matrix.Translation(centres["WheelFL"])),
        ("SteerFR", "RotControl", Matrix.Translation(centres["WheelFR"])),
        ("WheelFR", "SteerFR", Matrix.Translation(centres["WheelFR"])),
        ("WheelRL", "RotControl", Matrix.Translation(centres["WheelRL"])),
        ("WheelRR", "RotControl", Matrix.Translation(centres["WheelRR"])),
    ]
    select_only([armature], armature)
    bpy.ops.object.mode_set(mode="EDIT")
    created = {}
    for name, parent_name, nif_matrix in bones:
        bone = armature_data.edit_bones.new(name)
        bone.tail = Vector((0.0, 0.0, 10.0))
        bone.matrix = nif_matrix @ correction_inv
        bone.length = 10.0
        if parent_name:
            bone.parent = created[parent_name]
            bone.use_connect = False
        created[name] = bone
    bpy.ops.object.mode_set(mode="OBJECT")
    return armature


def skin_mesh(obj, armature, bone_name):
    obj.parent = armature
    obj.matrix_parent_inverse = Matrix.Identity(4)
    obj.matrix_basis = Matrix.Identity(4)
    obj.nif_object.skeleton_root = armature.name
    obj.vertex_groups.clear()
    group = obj.vertex_groups.new(name=bone_name)
    group.add(range(len(obj.data.vertices)), 1.0, "REPLACE")
    body_part = obj.data.attributes.get("BP_TORSO")
    if body_part is None:
        body_part = obj.data.attributes.new("BP_TORSO", "BOOLEAN", "FACE")
    for polygon in body_part.data:
        polygon.value = True
    modifier = obj.modifiers.new("Armature", "ARMATURE")
    modifier.object = armature
    modifier.use_vertex_groups = True
    modifier.use_bone_envelopes = False


def look_at(obj, point):
    obj.rotation_euler = (Vector(point) - obj.location).to_track_quat("-Z", "Y").to_euler()


def configure_preview(minimum, maximum, output):
    scene = bpy.context.scene
    scene.render.engine = "BLENDER_EEVEE"
    scene.render.resolution_x = 1400
    scene.render.resolution_y = 900
    scene.render.resolution_percentage = 100
    scene.render.image_settings.file_format = "PNG"
    scene.render.filepath = output
    scene.render.film_transparent = False
    scene.world = bpy.data.worlds.new("OldRustyCarWorld")
    scene.world.use_nodes = True
    scene.world.node_tree.nodes["Background"].inputs["Color"].default_value = (0.045, 0.045, 0.045, 1.0)
    scene.world.node_tree.nodes["Background"].inputs["Strength"].default_value = 0.55
    centre = (minimum + maximum) * 0.5

    bpy.ops.mesh.primitive_plane_add(size=(maximum.x - minimum.x) * 2.2, location=(centre.x, centre.y, minimum.z - 0.1))
    ground = bpy.context.object
    ground.name = "PreviewGround"
    material = bpy.data.materials.new("PreviewGroundMaterial")
    material.diffuse_color = (0.07, 0.07, 0.07, 1.0)
    ground.data.materials.append(material)

    for name, energy, size, location in (
        ("Key", 170000, 260, (maximum.x * 0.65, minimum.y - 260, maximum.z * 1.55)),
        ("Fill", 100000, 220, (minimum.x * 0.55, maximum.y + 230, maximum.z * 1.10)),
    ):
        light_data = bpy.data.lights.new(name, "AREA")
        light_data.energy = energy
        light_data.shape = "DISK"
        light_data.size = size
        light = bpy.data.objects.new(name, light_data)
        scene.collection.objects.link(light)
        light.location = location
        look_at(light, centre)

    camera_data = bpy.data.cameras.new("OldRustyCarCamera")
    camera = bpy.data.objects.new("OldRustyCarCamera", camera_data)
    scene.collection.objects.link(camera)
    scene.camera = camera
    length = maximum.x - minimum.x
    camera.location = (centre.x + length, centre.y - length, centre.z + length * 0.52)
    camera.data.type = "ORTHO"
    camera.data.ortho_scale = length * 0.70
    camera.data.clip_end = 5000.0
    look_at(camera, Vector((centre.x, centre.y, maximum.z * 0.43)))
    scene.view_settings.look = "AgX - Medium High Contrast"
    bpy.ops.render.render(write_still=True)
    return ground


def main():
    args = parse_args()
    if args.preserve_skeleton and not os.path.isfile(args.skeleton):
        raise RuntimeError("preserved skeleton does not exist")
    for path in (args.blend, args.skeleton, args.body, args.hulk, args.preview, args.controls_preview, args.report):
        os.makedirs(os.path.dirname(path), exist_ok=True)

    bpy.ops.object.select_all(action="SELECT")
    bpy.ops.object.delete(use_global=False)
    scene = bpy.context.scene
    scene.niftools_scene.game = "FALLOUT_NV"
    scene.niftools_scene.scale_correction = 1.0

    primary = configure_material("old_rusty_car", args.diffuse, args.normal)
    detail = configure_material("old_rusty_car_detail", args.detail_diffuse, args.detail_normal)
    render_shapes, shape_bones, centres, report = prepare_meshes(args.input, primary, detail)
    minimum, maximum = world_bounds(render_shapes)

    ground = configure_preview(minimum, maximum, args.preview)
    wheel_angles = {"WheelFL": 24.0, "WheelFR": 24.0, "WheelRL": -31.0, "WheelRR": -31.0}
    for shape in render_shapes:
        bone = shape_bones[shape.name]
        if not bone.startswith("Wheel"):
            continue
        centre = centres[bone]
        steer = math.radians(16.0) if bone[5] == "F" else 0.0
        shape.matrix_world = (
            Matrix.Translation(centre)
            @ Matrix.Rotation(steer, 4, "Z")
            @ Matrix.Rotation(math.radians(wheel_angles[bone]), 4, "Y")
            @ Matrix.Translation(-centre)
        )
    scene.render.filepath = args.controls_preview
    bpy.ops.render.render(write_still=True)
    for shape in render_shapes:
        shape.matrix_world = Matrix.Identity(4)
    ground.hide_render = True

    hulk_root = bpy.data.objects.new("OldRustyCarHulk", None)
    scene.collection.objects.link(hulk_root)
    hulk_root.nif_object.nodetype = "BSFadeNode"
    hulk_root.nif_object.flags = 0x8000E
    hulk_root.nif_object.bsxflags = 130
    for shape in render_shapes:
        shape.parent = hulk_root
    collision = add_hulk_collision(hulk_root, minimum, maximum)
    export_nif(args.hulk, [hulk_root, *render_shapes, collision])
    patch_texture_paths(args.hulk)
    for shape in render_shapes:
        shape.parent = None
    bpy.data.objects.remove(collision, do_unlink=True)
    bpy.data.objects.remove(hulk_root, do_unlink=True)

    armature = create_armature(centres)
    for shape in render_shapes:
        skin_mesh(shape, armature, shape_bones[shape.name])
    bound = add_bound(armature, minimum, maximum)

    select_only([armature], armature)
    bpy.ops.wm.save_as_mainfile(filepath=args.blend)
    skeleton_output = args.skeleton + ".generated.nif" if args.preserve_skeleton else args.skeleton
    export_nif(skeleton_output, [armature, bound])

    old_name = armature.name
    old_node_type = armature.nif_object.nodetype
    old_bsx_flags = armature.nif_object.bsxflags
    armature.name = "old_rusty_car"
    armature.nif_object.nodetype = "NiNode"
    armature.nif_object.bsxflags = 0
    for shape in render_shapes:
        shape.nif_object.skeleton_root = armature.name
    export_nif(args.body, [armature, *render_shapes])
    flatten_body_nif(args.body)
    align_actor_skeleton(skeleton_output)
    if args.preserve_skeleton:
        os.remove(skeleton_output)
    armature.name = old_name
    armature.nif_object.nodetype = old_node_type
    armature.nif_object.bsxflags = old_bsx_flags

    report.update({
        "scale": SCALE,
        "game_bounds": {"minimum": list(minimum), "maximum": list(maximum)},
        "dimensions": list(maximum - minimum),
        "wheel_centres": {name: list(centre) for name, centre in centres.items()},
        "wheel_radius": 0.754 * SCALE * 0.5,
        "render_triangles": sum(count_triangles(shape) for shape in render_shapes),
        "render_vertices": sum(len(shape.data.vertices) for shape in render_shapes),
        "geometry_bones": shape_bones,
        "bones": [bone.name for bone in armature.data.bones],
        "skeleton": args.skeleton,
        "skeleton_preserved": args.preserve_skeleton,
        "body": args.body,
        "hulk": args.hulk,
    })
    with open(args.report, "w", encoding="utf-8") as stream:
        json.dump(report, stream, indent=2)
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
