#!/usr/bin/env python3
"""carve the corvega front doors onto visual hinge bones."""

import sys

from pyffi.formats.nif import NifFormat

from split_corvega_hood import add_child, build_partition, find_node, make_node, set_bound


BASE = "mod/meshes/drivables/corvega/"
MODEL = BASE + "corvega.nif"
SKEL = BASE + "skeleton.nif"


def copy_vertex(data, dst, src, flip=False):
    offset = 0.7 if flip else 0.0
    data.vertices[dst].x = data.vertices[src].x - data.normals[src].x * offset
    data.vertices[dst].y = data.vertices[src].y - data.normals[src].y * offset
    data.vertices[dst].z = data.vertices[src].z - data.normals[src].z * offset
    sign = -1.0 if flip else 1.0
    data.normals[dst].x = data.normals[src].x * sign
    data.normals[dst].y = data.normals[src].y * sign
    data.normals[dst].z = data.normals[src].z * sign
    data.tangents[dst].x = data.tangents[src].x
    data.tangents[dst].y = data.tangents[src].y
    data.tangents[dst].z = data.tangents[src].z
    data.bitangents[dst].x = data.bitangents[src].x * sign
    data.bitangents[dst].y = data.bitangents[src].y * sign
    data.bitangents[dst].z = data.bitangents[src].z * sign
    for uv_set in range(data.num_uv_sets & 0x3F):
        data.uv_sets[uv_set][dst].u = data.uv_sets[uv_set][src].u
        data.uv_sets[uv_set][dst].v = data.uv_sets[uv_set][src].v
    if data.has_vertex_colors:
        data.vertex_colors[dst].r = data.vertex_colors[src].r
        data.vertex_colors[dst].g = data.vertex_colors[src].g
        data.vertex_colors[dst].b = data.vertex_colors[src].b
        data.vertex_colors[dst].a = data.vertex_colors[src].a


def set_bone_data(bone_data, hinge, vertices, indices):
    bone_data.skin_transform.rotation.set_identity()
    bone_data.skin_transform.scale = 1.0
    bone_data.skin_transform.translation.x = -hinge[0]
    bone_data.skin_transform.translation.y = -hinge[1]
    bone_data.skin_transform.translation.z = -hinge[2]
    cx = sum(vertices[index].x for index in indices) / len(indices)
    cy = sum(vertices[index].y for index in indices) / len(indices)
    cz = sum(vertices[index].z for index in indices) / len(indices)
    bone_data.bounding_sphere_offset.x = cx - hinge[0]
    bone_data.bounding_sphere_offset.y = cy - hinge[1]
    bone_data.bounding_sphere_offset.z = cz - hinge[2]
    bone_data.bounding_sphere_radius = max(((vertices[index].x - cx) ** 2
        + (vertices[index].y - cy) ** 2 + (vertices[index].z - cz) ** 2) ** 0.5
        for index in indices) + 1.0
    bone_data.num_vertices = len(indices)
    bone_data.vertex_weights.update_size()
    for slot, index in enumerate(sorted(indices)):
        bone_data.vertex_weights[slot].index = index
        bone_data.vertex_weights[slot].weight = 1.0


def replace_weights(bone_data, weights):
    bone_data.num_vertices = len(weights)
    bone_data.vertex_weights.update_size()
    for slot, (index, weight) in enumerate(weights):
        bone_data.vertex_weights[slot].index = index
        bone_data.vertex_weights[slot].weight = weight


def body_door_point(point, side):
    lower = side * point.y > 87.0 and -47.0 < point.x < 50.0 \
        and 17.5 < point.z < 62.0
    belt = side * point.y > 80.0 and -47.5 < point.x < 51.0 \
        and 60.0 < point.z < 77.0
    return lower or belt


def split_body(body, marker, hinge, side):
    data = body.data
    vertices = data.vertices
    triangles = data.get_triangles()
    door, rest = [], []
    for triangle in triangles:
        points = [vertices[index] for index in triangle]
        selected = all(body_door_point(point, side) for point in points)
        (door if selected else rest).append(triangle)
    assert len(door) == 52, len(door)

    used = sorted({index for triangle in door for index in triangle})
    rest_used = {index for triangle in rest for index in triangle}
    boundary = sorted(set(used) & rest_used)
    interior = sorted(set(used) - rest_used)
    assert len(used) == 39 and len(boundary) == 16 and len(interior) == 23

    old_count = data.num_vertices
    front = {index: old_count + slot for slot, index in enumerate(boundary)}
    back_offset = old_count + len(boundary)
    back = {index: back_offset + slot for slot, index in enumerate(used)}
    data.num_vertices = old_count + len(boundary) + len(used)
    data.vertices.update_size()
    data.normals.update_size()
    data.tangents.update_size()
    data.bitangents.update_size()
    data.uv_sets.update_size()
    data.vertex_colors.update_size()
    for index, dst in front.items():
        copy_vertex(data, dst, index)
    for index, dst in back.items():
        copy_vertex(data, dst, index, True)

    def owned(index):
        return front.get(index, index)

    front_triangles = [tuple(owned(index) for index in triangle) for triangle in door]
    back_triangles = [(back[a], back[c], back[b]) for a, b, c in door]
    all_triangles = rest + front_triangles + back_triangles
    data.num_triangles = len(all_triangles)
    data.num_triangle_points = len(all_triangles) * 3
    data.triangles.update_size()
    for slot, triangle in enumerate(all_triangles):
        data.triangles[slot].v_1, data.triangles[slot].v_2, data.triangles[slot].v_3 = triangle

    skin = body.skin_instance
    skin_data = skin.data
    old_bone_count = skin.num_bones
    expected = ["Body", "Hood"]
    if marker.name == b"DoorFR":
        expected.append("DoorFL")
    assert [bone.name.decode() for bone in skin.bones] == expected
    old_weights = [[(weight.index, weight.weight) for weight in bone.vertex_weights]
        for bone in skin_data.bone_list]
    door_vertices = set(interior) | set(front.values()) | set(back.values())
    body_weights = [(index, weight) for index, weight in old_weights[0]
        if index not in interior]
    skin.num_bones = old_bone_count + 1
    skin.bones.update_size()
    skin.bones[old_bone_count] = marker
    skin_data.num_bones = old_bone_count + 1
    skin_data.bone_list.update_size()
    replace_weights(skin_data.bone_list[0], body_weights)
    for index in range(1, old_bone_count):
        replace_weights(skin_data.bone_list[index], old_weights[index])
    set_bone_data(skin_data.bone_list[old_bone_count],
        hinge, data.vertices, door_vertices)

    partition = build_partition(data.num_vertices, all_triangles)
    part = partition.skin_partition_blocks[0]
    part.num_bones = old_bone_count + 1
    part.bones.update_size()
    for index in range(old_bone_count + 1):
        part.bones[index] = index
    for bone_index in range(1, old_bone_count):
        for index, weight in old_weights[bone_index]:
            if weight > 0.999:
                part.bone_indices[index][0] = bone_index
    for index in door_vertices:
        part.bone_indices[index][0] = old_bone_count
    skin.skin_partition = partition
    skin_data.skin_partition = partition
    set_bound(data)
    return len(door), len(door_vertices)


def split_glass(glass, marker, hinge, side):
    data = glass.data
    triangles = data.get_triangles()
    selected = []
    for triangle in triangles:
        points = [data.vertices[index] for index in triangle]
        if all(side * point.y > 65.0 and point.x < 45.0
                and point.z > 72.0 for point in points):
            selected.append(triangle)
    assert len(selected) == 17, len(selected)
    door_vertices = sorted({index for triangle in selected for index in triangle})
    rest_vertices = {index for triangle in triangles if triangle not in selected for index in triangle}
    assert len(door_vertices) == 15 and not set(door_vertices) & rest_vertices

    skin = glass.skin_instance
    skin_data = skin.data
    old_bone_count = skin.num_bones
    expected = ["Body"]
    if marker.name == b"DoorFR":
        expected.append("DoorFL")
    assert [bone.name.decode() for bone in skin.bones] == expected
    old_weights = [[(weight.index, weight.weight) for weight in bone.vertex_weights]
        for bone in skin_data.bone_list]
    body_weights = [(index, weight) for index, weight in old_weights[0]
        if index not in door_vertices]
    skin.num_bones = old_bone_count + 1
    skin.bones.update_size()
    skin.bones[old_bone_count] = marker
    skin_data.num_bones = old_bone_count + 1
    skin_data.bone_list.update_size()
    replace_weights(skin_data.bone_list[0], body_weights)
    for index in range(1, old_bone_count):
        replace_weights(skin_data.bone_list[index], old_weights[index])
    set_bone_data(skin_data.bone_list[old_bone_count],
        hinge, data.vertices, door_vertices)

    partition = build_partition(data.num_vertices, triangles)
    part = partition.skin_partition_blocks[0]
    part.num_bones = old_bone_count + 1
    part.bones.update_size()
    for index in range(old_bone_count + 1):
        part.bones[index] = index
    for bone_index in range(1, old_bone_count):
        for index, weight in old_weights[bone_index]:
            if weight > 0.999:
                part.bone_indices[index][0] = bone_index
    for index in door_vertices:
        part.bone_indices[index][0] = old_bone_count
    skin.skin_partition = partition
    skin_data.skin_partition = partition
    return len(selected), len(door_vertices)


def main():
    model = NifFormat.Data()
    with open(MODEL, "rb") as stream:
        model.read(stream)
    root = model.roots[0]
    assert find_node(root, "DoorFL") is None and find_node(root, "DoorFR") is None
    body = next(block for block in model.blocks if isinstance(block, NifFormat.NiTriShape)
        and block.name == b"CorvegaBodyBody")
    glass = next(block for block in model.blocks if isinstance(block, NifFormat.NiTriShape)
        and block.name == b"CorvegaBodyGlass")

    results = []
    hinges = {}
    for name, side in (("DoorFL", 1), ("DoorFR", -1)):
        vertices = body.data.vertices
        door = [triangle for triangle in body.data.get_triangles()
            if all(body_door_point(vertices[index], side) for index in triangle)]
        used = sorted({index for triangle in door for index in triangle})
        front_edge = [index for index in used
            if vertices[index].x > 44.0 and vertices[index].z < 62.0]
        hinge = (
            sum(vertices[index].x for index in front_edge) / len(front_edge),
            sum(vertices[index].y for index in front_edge) / len(front_edge),
            sum(vertices[index].z for index in front_edge) / len(front_edge),
        )
        assert 47.0 < hinge[0] < 49.0 and 89.0 < side * hinge[1] < 92.0
        marker = make_node(name, hinge)
        add_child(root, marker)
        body_triangles, body_vertices = split_body(body, marker, hinge, side)
        glass_triangles, glass_vertices = split_glass(glass, marker, hinge, side)
        hinges[name] = hinge
        results.append((name, body_triangles, body_vertices,
            glass_triangles, glass_vertices, hinge))
    with open(MODEL, "wb") as stream:
        model.write(stream)

    skeleton = NifFormat.Data()
    with open(SKEL, "rb") as stream:
        skeleton.read(stream)
    body_bone = find_node(skeleton.roots[0], "Body")
    assert body_bone is not None
    for name in ("DoorFL", "DoorFR"):
        assert find_node(skeleton.roots[0], name) is None
        add_child(body_bone, make_node(name, hinges[name]))
    with open(SKEL, "wb") as stream:
        skeleton.write(stream)

    for name, body_triangles, body_vertices, glass_triangles, glass_vertices, hinge in results:
        print(f"{name} body {body_triangles} tris/{body_vertices} verts, "
            f"glass {glass_triangles} tris/{glass_vertices} verts, "
            f"hinge ({hinge[0]:.1f},{hinge[1]:.1f},{hinge[2]:.1f})")
    print("ok")
    return 0


if __name__ == "__main__":
    sys.exit(main())
