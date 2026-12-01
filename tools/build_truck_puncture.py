#!/usr/bin/env python3
"""Add a native skinning rig to the flatbed's front-left rubber only."""

import argparse
import json
import math
from pathlib import Path

from pyffi.formats.nif import NifFormat
from build_vehicle_onebody import load, world_map, transform_point
from split_corvega_hood import build_partition, make_node, set_bound
from author_vehicle_doors import set_bone_data, replace_weights


ROOT = Path(__file__).resolve().parents[1]
MODEL = ROOT / 'mod/meshes/drivables/truck_flatbed/truck_flatbed_onebody.nif'
SEGMENTS = 16
RIG = b'DrvTyreFLv1'
AXLE_WHEELS = ('WheelFL', 'WheelFR', 'WheelRL', 'WheelRR')
TANDEM_WHEELS = ('WheelR2L', 'WheelR2R')


def unique(root, name):
    found = [b for b in root.tree() if getattr(b, 'name', None) == name]
    if len(found) != 1:
        raise ValueError(f'{name!r}: expected one object, got {len(found)}')
    return found[0]


def local_points(shape, wheel, worlds):
    rotation, translation, scale = worlds[id(wheel)]
    result = []
    for vertex in shape.data.vertices:
        point = transform_point(worlds[id(shape)], vertex)
        delta = [(point[i] - translation[i]) / scale for i in range(3)]
        result.append(tuple(sum(rotation[row][col] * delta[row] for row in range(3))
                            for col in range(3)))
    return result


def local_vectors(vectors, shape, wheel, worlds):
    source = worlds[id(shape)][0]
    target = worlds[id(wheel)][0]
    result = []
    for vector in vectors:
        value = vector.as_tuple()
        world = [sum(source[row][col] * value[col] for col in range(3)) for row in range(3)]
        result.append(tuple(sum(target[row][col] * world[row] for row in range(3)) for col in range(3)))
    return result


def wheel_names(root):
    present = {getattr(b, 'name', None) for b in root.tree()}
    tandem = tuple(name for name in TANDEM_WHEELS if name.encode() in present)
    if len(tandem) not in (0, 2):
        raise ValueError(f'tandem axle incomplete: {tandem}')
    return AXLE_WHEELS + tandem


def add_rig(root):
    for name in wheel_names(root):
        wheel = unique(root, name.encode())
        if not any(getattr(child, 'name', None) == b'DrvWheelRest' for child in wheel.children):
            wheel.add_child(make_node('DrvWheelRest', wheel.translation.as_tuple()))
    if any(getattr(b, 'name', None) == RIG for b in root.tree()):
        rig = unique(root, RIG)
        if not any(getattr(child, 'name', None) == b'DrvTyreFLState' for child in rig.children):
            rig.add_child(make_node('DrvTyreFLState'))
        return validate(root)
    wheel = unique(root, b'WheelFL')
    shape = unique(root, b'WheelFL_Tire')
    rim = unique(root, b'WheelFL_Chassis')
    if shape not in wheel.children or rim not in wheel.children or shape.skin_instance:
        raise ValueError('front-left wheel is not the accepted rigid two-piece asset')
    worlds = world_map(root)
    rim_vertices = local_points(rim, wheel, worlds)
    bead = max(math.hypot(v[0], v[2]) for v in rim_vertices)
    rig_wheel(root, wheel, shape, bead, 'DrvTyreFL')
    return validate(root)


def rig_wheel(root, wheel, shape, bead, prefix='DrvTyre', flat_shape=None):
    if shape.skin_instance or shape not in wheel.children:
        raise ValueError('expected rigid wheel-local geometry')
    if sum(getattr(b, 'data', None) is shape.data for b in root.tree()) != 1:
        raise ValueError('wheel vertex data is shared; split before rigging')
    worlds = world_map(root)
    vertices = local_points(shape, wheel, worlds)
    radius = max(math.hypot(v[0], v[2]) for v in vertices)
    width = max(abs(v[1]) for v in vertices)
    if not 0.25 * radius < bead < 0.97 * radius:
        raise ValueError('invalid rim/rubber radial separation')
    rig = make_node(prefix + 'v1')
    wheel.add_child(rig)
    bones = [rig]
    for i in range(SEGMENTS):
        angle = 2 * math.pi * i / SEGMENTS
        bone = make_node(f'{prefix}{i:02}', (radius * math.cos(angle), 0,
                                             radius * math.sin(angle)))
        rig.add_child(bone)
        bones.append(bone)
    rig.add_child(make_node(prefix + 'Rest', (radius, bead, width)))
    rig.add_child(make_node(prefix + 'State'))
    #bulge, pinch and flop, then droop, for this tyre, the runtime keeps its global values without them
    if flat_shape:
        rig.add_child(make_node(prefix + 'Shape', tuple(float(v) for v in flat_shape[:3])))
        if len(flat_shape) > 3:
            rig.add_child(make_node(prefix + 'Droop', (float(flat_shape[3]), 0, 0)))
    wheel.remove_child(shape)
    rig.add_child(shape)
    for vertex, point in zip(shape.data.vertices, vertices):
        vertex.x, vertex.y, vertex.z = point
    for attribute in ('normals', 'tangents', 'bitangents'):
        vectors = getattr(shape.data, attribute)
        for vector, value in zip(vectors, local_vectors(vectors, shape, wheel, worlds)):
            vector.x, vector.y, vector.z = value
    shape.translation.x = shape.translation.y = shape.translation.z = 0
    shape.rotation.set_identity()
    shape.scale = 1
    #the original shader may be shared by the five untouched tyres
    for i, prop in enumerate(list(shape.properties)):
        if isinstance(prop, NifFormat.BSShaderPPLightingProperty):
            assert prop.controller is None and prop.num_extra_data_list == 0 and prop.extra_data is None
            shader = NifFormat.BSShaderPPLightingProperty()
            for field in ('name', 'smooth', 'shader_type', 'environment_map_scale',
                          'texture_clamp_mode', 'texture_set', 'refraction_strength',
                          'refraction_fire_period', 'unknown_float_4', 'unknown_float_5'):
                setattr(shader, field, getattr(prop, field))
            shader.shader_flags.deepcopy(prop.shader_flags)
            shader.shader_flags_2.deepcopy(prop.shader_flags_2)
            shader.emissive_color.deepcopy(prop.emissive_color)
            shader.shader_flags.sf_skinned = 1
            shape.properties[i] = shader
    skin = NifFormat.NiSkinInstance()
    skin.data = NifFormat.NiSkinData()
    skin.skeleton_root = wheel
    skin.num_bones = skin.data.num_bones = len(bones)
    skin.bones.update_size()
    skin.data.bone_list.update_size()
    skin.data.skin_transform.rotation.set_identity()
    skin.data.skin_transform.scale = 1
    shape.skin_instance = skin
    weights = []
    for x, y, z in vertices:
        radial = math.hypot(x, z)
        flex = min(1.0, max(0.0, (radial - bead) / (radius - bead)))
        #keep the bead pinned to the unchanged metal rim
        flex = flex * flex * (3 - 2 * flex)
        segment = (math.atan2(z, x) % (2 * math.pi)) * SEGMENTS / (2 * math.pi)
        first = int(segment) % SEGMENTS
        fraction = segment - int(segment)
        row = [(0, 1 - flex), (1 + first, flex * (1 - fraction)),
               (1 + (first + 1) % SEGMENTS, flex * fraction)]
        weights.append([(bone, weight) for bone, weight in row if weight > 0])
    for i, bone in enumerate(bones):
        skin.bones[i] = bone
        entries = [(vertex, weight) for vertex, row in enumerate(weights)
                   for owner, weight in row if owner == i]
        if not entries:
            raise ValueError(f'unused deformation bone {i}')
        hinge = tuple(getattr(bone.translation, axis) for axis in 'xyz')
        set_bone_data(skin.data.bone_list[i], hinge, shape.data.vertices,
                      {vertex for vertex, weight in entries})
        replace_weights(skin.data.bone_list[i], entries)
    partition = build_partition(len(vertices), list(shape.data.get_triangles()))
    part = partition.skin_partition_blocks[0]
    part.num_bones = len(bones)
    part.bones.update_size()
    for i in range(len(bones)):
        part.bones[i] = i
    for i, row in enumerate(weights):
        for slot in range(4):
            bone, weight = row[slot] if slot < len(row) else (0, 0)
            part.bone_indices[i][slot] = bone
            part.vertex_weights[i][slot] = weight
    skin.skin_partition = skin.data.skin_partition = partition
    set_bound(shape.data)
    return validate_wheel(wheel, shape, prefix)


def validate(root):
    for name in wheel_names(root):
        owner = unique(root, name.encode())
        metadata = [child for child in owner.children
                    if getattr(child, 'name', None) == b'DrvWheelRest']
        assert len(metadata) == 1
        assert metadata[0].translation.as_tuple() == owner.translation.as_tuple()
    wheel = unique(root, b'WheelFL')
    return validate_wheel(wheel, unique(wheel, b'WheelFL_Tire'), 'DrvTyreFL')


def validate_wheel(wheel, shape, prefix='DrvTyre'):
    rig = unique(wheel, (prefix + 'v1').encode())
    rest = unique(rig, (prefix + 'Rest').encode())
    state = unique(rig, (prefix + 'State').encode())
    assert state in rig.children and state.translation.as_tuple() == (0, 0, 0)
    skin = shape.skin_instance
    assert rig in wheel.children and shape in rig.children and rest in rig.children
    assert skin.skeleton_root is wheel and skin.num_bones == SEGMENTS + 1
    assert skin.bones[0] is rig
    assert skin.skin_partition.num_skin_partition_blocks == 1
    part = skin.skin_partition.skin_partition_blocks[0]
    assert part.num_bones == SEGMENTS + 1 and part.num_weights_per_vertex == 4
    assert list(part.vertex_map) == list(range(shape.data.num_vertices))
    assert tuple(part.get_triangles()) == tuple(shape.data.get_triangles())
    cpu = [dict() for _ in range(shape.data.num_vertices)]
    for i, bone in enumerate(skin.bones):
        if i:
            assert bone.name == f'{prefix}{i-1:02}'.encode() and bone in rig.children
        for weight in skin.data.bone_list[i].vertex_weights:
            cpu[weight.index][i] = float(weight.weight)
    for vertex, row in enumerate(cpu):
        assert abs(sum(row.values()) - 1) < 1e-5 and len(row) <= 3
        gpu = {int(part.bones[part.bone_indices[vertex][slot]]): float(weight)
               for slot, weight in enumerate(part.vertex_weights[vertex]) if weight > 0}
        assert row.keys() == gpu.keys()
        assert all(abs(row[key] - gpu[key]) < 1e-5 for key in row)
    return {'wheel': wheel.name.decode(), 'shape': shape.name.decode(), 'vertices': shape.data.num_vertices,
            'triangles': shape.data.num_triangles, 'bones': int(skin.num_bones),
            'radius': float(rest.translation.x), 'bead': float(rest.translation.y),
            'half_width': float(rest.translation.z)}


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--model', type=Path, default=MODEL)
    parser.add_argument('--check', action='store_true')
    args = parser.parse_args()
    data = load(args.model)
    report = validate(data.roots[0]) if args.check else add_rig(data.roots[0])
    if not args.check:
        with args.model.open('wb') as stream:
            data.write(stream)
        report = validate(load(args.model).roots[0])
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
