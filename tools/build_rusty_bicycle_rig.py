import argparse
import json
import math
import os
import sys

import bpy
from bpy_extras.io_utils import axis_conversion
from mathutils import Matrix, Vector


MESH_BONES = {
    "BicycleFrame": "Body",
    "Crank_Geometry": "Crank",
    "SteeringAssembly": "SteerFL",
    "WheelFL_Geometry": "WheelFL",
    "WheelRL_Geometry": "WheelRL",
    "RiderProxy": "Rider",
}


def parse_args():
    args = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    parser = argparse.ArgumentParser()
    parser.add_argument("--rigged", required=True)
    parser.add_argument("--skeleton", required=True)
    parser.add_argument("--body", required=True)
    parser.add_argument("--diffuse", required=True)
    parser.add_argument("--normal", required=True)
    parser.add_argument("--rider-diffuse", required=True)
    parser.add_argument("--rider-normal", required=True)
    parser.add_argument("--report", required=True)
    return parser.parse_args(args)


def select_only(objects, active=None):
    bpy.ops.object.select_all(action="DESELECT")
    for obj in objects:
        obj.hide_set(False)
        obj.select_set(True)
    bpy.context.view_layer.objects.active = active or objects[0]


def flatten_mesh(obj):
    mesh = obj.data.copy()
    mesh.transform(obj.matrix_world)
    mesh.update()
    obj.data = mesh
    obj.parent = None
    obj.matrix_world = Matrix.Identity(4)


def sweep_handlebars(obj):
    adjacency = [set() for _ in obj.data.vertices]
    for edge in obj.data.edges:
        left, right = edge.vertices
        adjacency[left].add(right)
        adjacency[right].add(left)

    components = []
    seen = set()
    for start in range(len(obj.data.vertices)):
        if start in seen:
            continue
        pending = [start]
        seen.add(start)
        component = []
        while pending:
            vertex = pending.pop()
            component.append(vertex)
            for neighbour in adjacency[vertex]:
                if neighbour not in seen:
                    seen.add(neighbour)
                    pending.append(neighbour)
        if len(component) == 132:
            components.append(component)

    if len(components) != 1:
        raise RuntimeError(f"found {len(components)} handlebar components, expected one")

    for index in components[0]:
        point = obj.data.vertices[index].co
        t = min(1.0, max(0.0, (abs(point.y) - 2.0) / 17.0))
        t = t * t * (3.0 - 2.0 * t)
        point.x -= 14.0 * t
        point.y -= math.copysign(4.0 * t, point.y)
        point.z += 9.0 * t
    obj.data.update()


def handlebar_grip_matrices(obj):
    points = [obj.matrix_world @ vertex.co for vertex in obj.data.vertices]
    result = {}
    for side, name in ((1.0, "BicycleGripL"), (-1.0, "BicycleGripR")):
        sections = []
        for outer in (True, False):
            selected = []
            for point in points:
                if side * point.y <= 12.0 or not 73.0 < point.z < 81.0:
                    continue
                if (outer and point.x < -3.0) or (not outer and -3.0 <= point.x < 2.0):
                    selected.append(point)
            unique = {
                tuple(round(float(value), 5) for value in point): point
                for point in selected
            }
            if len(unique) < 6:
                raise RuntimeError(f"{name} grip section has only {len(unique)} vertices")
            sections.append(sum(unique.values(), Vector()) / len(unique))

        axis = (sections[1] - sections[0]).normalized()
        centre = (sections[0] + sections[1]) * 0.5
        wrist = centre - axis * 4.5
        up = Vector((0.0, 0.0, 1.0))
        up = (up - axis * up.dot(axis)).normalized()
        lateral = up.cross(axis).normalized()
        matrix = Matrix.Identity(4)
        matrix.col[0].xyz = axis
        matrix.col[1].xyz = lateral
        matrix.col[2].xyz = up
        matrix.translation = wrist
        result[name] = matrix
    return result


def configure_material(diffuse_path, normal_path, material_name):
    material = bpy.data.materials.get(material_name)
    if material is None:
        material = bpy.data.materials.new(material_name)

    material.use_nodes = True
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
    shader.inputs["Specular IOR Level"].default_value = 0.32

    links = material.node_tree.links
    links.new(diffuse.outputs["Color"], shader.inputs["Base Color"])
    links.new(normal.outputs["Color"], normal_map.inputs["Color"])
    links.new(normal_map.outputs["Normal"], shader.inputs["Normal"])
    links.new(shader.outputs["BSDF"], output.inputs["Surface"])
    #niftools 1.0 still probes the blender 4.x normal socket index
    links.new(normal.outputs["Color"], shader.inputs[5])

    material.nif_shader.bs_shadertype = "BSShaderPPLightingProperty"
    material.nif_shader.specular = True
    material.nif_shader.remappable_textures = True
    material.nif_shader.z_buffer_test = True
    material.nif_shader.z_buffer_write = True
    return material


def create_armature(control_matrices):
    armature_data = bpy.data.armatures.new("rusty_bicycle_skeleton")
    armature = bpy.data.objects.new("skeleton", armature_data)
    bpy.context.scene.collection.objects.link(armature)
    armature.show_in_front = True
    armature.nif_object.nodetype = "BSFadeNode"
    armature.nif_object.flags = 0x8000E
    armature.nif_object.bsxflags = 16
    armature_data.nif_armature.axis_forward = "X"
    armature_data.nif_armature.axis_up = "Y"
    armature_data.nif_armature.skeleton_id = 0

    correction = axis_conversion(from_forward="X", from_up="Y").to_4x4()
    correction_inv = correction.inverted()
    identity = Matrix.Identity(4)
    bones = [
        ("Bip01", None, Matrix.Rotation(math.radians(-90.0), 4, "Z")),
        ("Base", "Bip01", identity),
        ("RotControl", "Base", identity),
        ("BodyAdjust", "RotControl", identity),
        ("Body", "BodyAdjust", identity),
        ("Crank", "RotControl", control_matrices["Crank"]),
        ("SteerAlign", "RotControl", control_matrices["SteerAlign"]),
        ("SteerFL", "SteerAlign", control_matrices["SteerFL"]),
        ("BicycleGripL", "SteerFL", control_matrices["BicycleGripL"]),
        ("BicycleGripR", "SteerFL", control_matrices["BicycleGripR"]),
        ("WheelFL", "SteerFL", control_matrices["WheelFL"]),
        ("WheelRL", "RotControl", control_matrices["WheelRL"]),
        ("Rider", "RotControl", identity),
    ]

    select_only([armature], armature)
    bpy.ops.object.mode_set(mode="EDIT")
    created = {}
    for name, parent_name, nif_matrix in bones:
        bone = armature_data.edit_bones.new(name)
        bone.tail = Vector((0.0, 0.0, 4.0))
        bone.matrix = nif_matrix @ correction_inv
        bone.length = 4.0
        if parent_name:
            bone.parent = created[parent_name]
            bone.use_connect = False
        created[name] = bone
    bpy.ops.object.mode_set(mode="OBJECT")
    return armature, correction


def skin_mesh(obj, armature, bone_name):
    obj.parent = armature
    obj.matrix_parent_inverse = Matrix.Identity(4)
    obj.matrix_basis = Matrix.Identity(4)
    obj.nif_object.flags = 0x8000E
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


def create_box(name, dimensions, location):
    half = Vector(dimensions) * 0.5
    vertices = [
        (x, y, z)
        for x in (-half.x, half.x)
        for y in (-half.y, half.y)
        for z in (-half.z, half.z)
    ]
    faces = [
        (0, 1, 3, 2),
        (4, 6, 7, 5),
        (0, 4, 5, 1),
        (2, 3, 7, 6),
        (0, 2, 6, 4),
        (1, 5, 7, 3),
    ]
    mesh = bpy.data.meshes.new(f"{name}_Mesh")
    mesh.from_pydata(vertices, [], faces)
    mesh.update()
    obj = bpy.data.objects.new(name, mesh)
    bpy.context.scene.collection.objects.link(obj)
    obj.location = location
    return obj


def create_segment(name, start, end, thickness):
    start = Vector(start)
    end = Vector(end)
    direction = end - start
    bpy.ops.mesh.primitive_cylinder_add(
        vertices=8,
        radius=thickness * 0.5,
        depth=direction.length,
        location=(0.0, 0.0, 0.0),
    )
    obj = bpy.context.object
    obj.name = name
    rotation = Vector((0.0, 0.0, 1.0)).rotation_difference(direction.normalized()).to_matrix().to_4x4()
    obj.matrix_world = Matrix.Translation((start + end) * 0.5) @ rotation
    return obj


def create_rider_proxy(material):
    parts = [
        create_box("RiderTorso", (17.0, 12.0, 29.0), (-7.0, 0.0, 80.0)),
        create_box("RiderPelvis", (16.0, 12.0, 10.0), (-17.0, 0.0, 62.0)),
        create_segment("RiderNeck", (-2.0, 0.0, 94.0), (0.0, 0.0, 97.0), 7.0),
    ]
    bpy.ops.mesh.primitive_ico_sphere_add(subdivisions=2, radius=7.0, location=(1.0, 0.0, 104.0))
    bpy.context.object.name = "RiderHead"
    parts.append(bpy.context.object)
    for side in (-1.0, 1.0):
        y = side * 5.0
        parts.extend((
            create_segment(f"RiderUpperLeg{side:+.0f}", (-15.0, y, 59.0), (-4.0, y, 40.0), 8.0),
            create_segment(f"RiderLowerLeg{side:+.0f}", (-4.0, y, 40.0), (-8.0, y, 22.0), 7.0),
            create_segment(f"RiderUpperArm{side:+.0f}", (-3.0, side * 7.0, 89.0), (12.0, side * 8.0, 81.0), 6.0),
            create_segment(f"RiderForearm{side:+.0f}", (12.0, side * 8.0, 81.0), (29.0, side * 10.0, 72.0), 5.5),
        ))
    select_only(parts, parts[0])
    bpy.ops.object.join()
    rider = bpy.context.view_layer.objects.active
    rider.name = "RiderProxy"
    rider.data.name = "RiderProxy_Mesh"
    rider.data.materials.clear()
    rider.data.materials.append(material)
    modifier = rider.modifiers.new("RiderTriangulate", "TRIANGULATE")
    modifier.quad_method = "BEAUTY"
    modifier.ngon_method = "BEAUTY"
    bpy.context.view_layer.objects.active = rider
    bpy.ops.object.modifier_apply(modifier=modifier.name)
    bpy.ops.object.mode_set(mode="EDIT")
    bpy.ops.mesh.select_all(action="SELECT")
    bpy.ops.uv.smart_project()
    bpy.ops.object.mode_set(mode="OBJECT")
    flatten_mesh(rider)
    return rider


def add_rigid_body(obj):
    select_only([obj], obj)
    bpy.ops.rigidbody.object_add()
    obj.rigid_body.type = "ACTIVE"
    obj.rigid_body.collision_shape = "BOX"
    obj.rigid_body.kinematic = True
    obj.rigid_body.mass = 25.0
    obj.rigid_body.friction = 0.3
    obj.rigid_body.restitution = 0.2
    obj.rigid_body.linear_damping = 0.1
    obj.rigid_body.angular_damping = 0.05


def add_bound(armature):
    bound = create_box("BicycleBound", (40.0, 140.0, 120.0), (0.0, 0.0, 60.0))
    add_rigid_body(bound)
    bound.parent = armature
    bound.matrix_parent_inverse = Matrix.Identity(4)
    bound.matrix_basis = Matrix.Translation((0.0, 0.0, 60.0))
    return bound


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


def flatten_body_nif(filepath):
    import nifgen.formats.nif as NifFormat
    from nifgen.formats.nif import classes as NifClasses

    with open(filepath, "rb") as stream:
        data = NifFormat.NifFile.from_stream(stream)

    affected_bones = []
    skeleton_roots = set()
    blocks = [block for root in data.roots for block in root.tree(unique=True)]
    for block in blocks:
        if isinstance(block, NifClasses.NiGeometry) and block.is_skin():
            affected_bones.extend(block.flatten_skin())
            skeleton_roots.add(block.skin_instance.skeleton_root)

    print(
        f"flattened {len(affected_bones)} skin bones across "
        f"{len(skeleton_roots)} skeleton roots"
    )

    affected_bones = set(affected_bones)
    for skeleton_root in skeleton_roots:
        children = [
            child
            for child in skeleton_root.children
            if not isinstance(child, NifClasses.NiNode) or child in affected_bones
        ]
        skeleton_root.num_children = len(children)
        skeleton_root.reset_field("children")
        for index, child in enumerate(children):
            skeleton_root.children[index] = child

    rider = next(
        (block for block in blocks if str(getattr(block, "name", "")) == "RiderProxy"),
        None,
    )
    if rider is None:
        raise RuntimeError("RiderProxy geometry is missing from the body NIF")
    removed = 0
    body_only_nodes = {"BicycleGripL", "BicycleGripR"}
    for block in blocks:
        if not isinstance(block, NifClasses.NiNode):
            continue
        children = [
            child for child in block.children
            if child is not rider and str(getattr(child, "name", "")) not in body_only_nodes
        ]
        if len(children) == len(block.children):
            continue
        removed += len(block.children) - len(children)
        block.num_children = len(children)
        block.reset_field("children")
        for index, child in enumerate(children):
            block.children[index] = child
    if removed != 3:
        raise RuntimeError(f"removed {removed} body-only child slots, expected three")

    for block in blocks:
        if not isinstance(block, NifClasses.BSShaderTextureSet):
            continue
        for index, texture in enumerate(block.textures):
            path = str(texture).lower()
            if path.endswith("rusty_bicycle_d.dds"):
                block.textures[index] = "textures\\drivables\\rusty_bicycle_d.dds"
            elif path.endswith("rusty_bicycle_n.dds"):
                block.textures[index] = "textures\\drivables\\rusty_bicycle_n.dds"

    data.validate()
    with open(filepath, "wb") as stream:
        data.write(stream)


def align_actor_skeleton(filepath):
    import nifgen.formats.nif as NifFormat

    with open(filepath, "rb") as stream:
        data = NifFormat.NifFile.from_stream(stream)

    bip01 = next(
        (block for root in data.roots for block in root.tree(unique=True)
         if str(getattr(block, "name", "")) == "Bip01"),
        None,
    )
    if bip01 is None:
        raise RuntimeError("Bip01 is missing from the skeleton NIF")
    rotation = bip01.rotation
    rotation.m_11 = rotation.m_22 = rotation.m_33 = 1.0
    rotation.m_12 = rotation.m_13 = rotation.m_21 = 0.0
    rotation.m_23 = rotation.m_31 = rotation.m_32 = 0.0

    data.validate()
    with open(filepath, "wb") as stream:
        data.write(stream)


def main():
    args = parse_args()
    for path in (args.rigged, args.skeleton, args.body, args.report):
        os.makedirs(os.path.dirname(path), exist_ok=True)

    scene = bpy.context.scene
    scene.niftools_scene.game = "FALLOUT_NV"
    scene.niftools_scene.scale_correction = 1.0
    configure_material(args.diffuse, args.normal, "rusty_bicycle")
    rider_material = configure_material(
        args.rider_diffuse, args.rider_normal, "bicycle_rider"
    )

    meshes = {}
    for name in MESH_BONES:
        if name == "RiderProxy":
            continue
        obj = bpy.data.objects.get(name)
        if obj is None or obj.type != "MESH":
            raise RuntimeError(f"prepared mesh {name} is missing")
        meshes[name] = obj

    control_matrices = {}
    for name in ("Crank", "SteerAlign", "SteerFL", "WheelFL", "WheelRL"):
        control = bpy.data.objects.get(name)
        if control is None:
            raise RuntimeError(f"prepared control {name} is missing")
        control_matrices[name] = control.matrix_world.copy()

    for obj in meshes.values():
        flatten_mesh(obj)
    sweep_handlebars(meshes["SteeringAssembly"])
    control_matrices.update(handlebar_grip_matrices(meshes["SteeringAssembly"]))
    for obj in list(bpy.context.scene.objects):
        if obj.type == "EMPTY":
            bpy.data.objects.remove(obj, do_unlink=True)

    rider = create_rider_proxy(rider_material)
    meshes["RiderProxy"] = rider
    armature, _ = create_armature(control_matrices)
    for name, bone_name in MESH_BONES.items():
        skin_mesh(meshes[name], armature, bone_name)
    bound = add_bound(armature)

    total_vertices = sum(len(obj.data.vertices) for obj in meshes.values())
    total_polygons = sum(len(obj.data.polygons) for obj in meshes.values())
    if total_vertices <= 3561 or total_polygons <= 4970:
        raise RuntimeError(
            f"geometry count changed: {total_vertices} vertices, {total_polygons} polygons"
        )

    select_only([armature], armature)
    bpy.ops.wm.save_as_mainfile(filepath=args.rigged)

    export_nif(args.skeleton, [armature, bound])

    old_name = armature.name
    old_node_type = armature.nif_object.nodetype
    old_bsx_flags = armature.nif_object.bsxflags
    armature.name = "rusty_bicycle"
    armature.nif_object.nodetype = "NiNode"
    armature.nif_object.bsxflags = 0
    for obj in meshes.values():
        obj.nif_object.skeleton_root = armature.name
    export_nif(args.body, [armature, *meshes.values()])
    flatten_body_nif(args.body)
    align_actor_skeleton(args.skeleton)
    armature.name = old_name
    armature.nif_object.nodetype = old_node_type
    armature.nif_object.bsxflags = old_bsx_flags

    report = {
        "rigged_blend": args.rigged,
        "skeleton_nif": args.skeleton,
        "body_nif": args.body,
        "vertices": total_vertices,
        "triangles": total_polygons,
        "bones": [bone.name for bone in armature.data.bones],
        "mesh_bones": MESH_BONES,
        "bound": {"center": [0.0, 0.0, 60.0], "dimensions": [20.0, 70.0, 60.0]},
        "forward_axis": "X",
        "ragdoll": False,
        "handlebar_sweep": {"rearward": 14.0, "inward": 4.0, "up": 9.0},
        "grip_nodes": {
            name: [float(value) for value in control_matrices[name].translation]
            for name in ("BicycleGripL", "BicycleGripR")
        },
    }
    with open(args.report, "w", encoding="utf-8") as stream:
        json.dump(report, stream, indent=2)


if __name__ == "__main__":
    main()
