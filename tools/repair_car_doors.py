#!/usr/bin/env python3
"""Rebuild complete car-door cuts without rebuilding the vehicle presentation rig."""

import argparse
from pathlib import Path
from types import SimpleNamespace

from pyffi.formats.nif import NifFormat

from author_vehicle_doors import append_vertices, make_node, replace_weights, set_bone_data
from build_vehicle_door_props import rigid_owner
from build_vehicle_onebody import load
from split_corvega_hood import build_partition, set_bound
from split_highwayman_door import DOOR_PLANES, HINGES, attachment_groups, triangulate
from split_truck_doors import split, distance, EPSILON, area_moments


ROOT = Path(__file__).resolve().parents[1]
MESHES = ROOT / 'mod/meshes/drivables'


def name(block):
    return block.name.decode() if block.name else ''


def carve(shape, cutters, attachments=None, fixed=None):
    data = shape.data
    owned = {key: [] for key in ('Body', 'DoorFL', 'DoorFR', *cutters)}
    cache = {}
    for index, triangle in enumerate(list(data.get_triangles())):
        owner = (fixed or {}).get(index) or (attachments or {}).get(index)
        if owner:
            owned.setdefault(owner, []).append(triangle)
            continue
        remaining = [list(triangle)]
        for door, volumes in cutters.items():
            for planes in volumes:
                rest = []
                for polygon in remaining:
                    if any(all(distance(data.vertices[v], plane) < -EPSILON for v in polygon)
                           for plane in planes):
                        rest.append(polygon)
                        continue
                    inside = polygon
                    for plane in planes:
                        inside, outside = split(data, inside, plane, cache)
                        if len(outside) >= 3:
                            rest.append(outside)
                        if len(inside) < 3:
                            break
                    if len(inside) >= 3:
                        owned[door].extend(triangulate(data, inside))
                remaining = rest
        for polygon in remaining:
            owned['Body'].extend(triangulate(data, polygon))
    return owned


def bind(shape, nodes, owned):
    data, skin = shape.data, shape.skin_instance
    bone_names = [name(b) for b in skin.bones if not name(b).startswith('Door')]
    bone_names += ['DoorFL', 'DoorFR']
    vertex_sets = {key: {v for t in triangles for v in t} for key, triangles in owned.items()}
    for key in bone_names[1:]:
        other = set().union(*(vs for owner, vs in vertex_sets.items() if owner != key))
        copies = append_vertices(data, sorted(vertex_sets[key] & other))
        owned[key] = [tuple(copies.get(v, v) for v in t) for t in owned[key]]
        vertex_sets[key] = {copies.get(v, v) for v in vertex_sets[key]}
    triangles = [t for key in bone_names for t in owned[key]]
    data.num_triangles = len(triangles)
    data.num_triangle_points = len(triangles)*3
    data.triangles.update_size()
    for dest, triangle in zip(data.triangles, triangles):
        dest.v_1, dest.v_2, dest.v_3 = triangle
    skin.num_bones = skin.data.num_bones = len(bone_names)
    skin.bones.update_size()
    skin.data.bone_list.update_size()
    other = set().union(*(vs for key, vs in vertex_sets.items() if key != 'Body'))
    vertex_sets['Body'] = set(range(data.num_vertices)) - other
    partition = build_partition(data.num_vertices, triangles)
    part = partition.skin_partition_blocks[0]
    part.num_bones = len(bone_names)
    part.bones.update_size()
    for i, key in enumerate(bone_names):
        skin.bones[i] = nodes[key]
        part.bones[i] = i
        if vertex_sets[key]:
            hinge = tuple(getattr(nodes[key].translation, axis) for axis in 'xyz')
            set_bone_data(skin.data.bone_list[i], hinge, data.vertices, vertex_sets[key])
        else:
            replace_weights(skin.data.bone_list[i], [])
        for vertex in vertex_sets[key]:
            part.bone_indices[vertex][0] = i
    skin.skin_partition = skin.data.skin_partition = partition
    set_bound(data)


def highwayman(model):
    root = model.roots[0]
    bonnet = next((b for b in root.tree() if getattr(b, 'name', b'') == b'HighwaymanBonnet'), None)
    if bonnet:
        #body0 is replaced below; the separate panel must be recut from that fresh surface
        body = next(b for b in root.tree() if getattr(b, 'name', b'') == b'Body')
        body.remove_child(bonnet)
    source = load(MESHES / 'highwayman/highwayman.nif')
    nodes = {name(b): b for b in root.tree() if isinstance(b, NifFormat.NiNode)}
    for door, hinge in HINGES.items():
        if door not in nodes:
            nodes[door] = make_node(door, hinge)
            nodes['Body'].add_child(nodes[door])
    shapes = {name(b): b for b in root.tree() if isinstance(b, NifFormat.NiTriShape)}
    originals = {name(b): b for b in source.roots[0].tree() if isinstance(b, NifFormat.NiTriShape)}
    #the old beltline ended inside the inner trim, leaving its upper edge fixed
    planes = [p if i != 2 else (p[0], p[1], 7490.0) for i, p in enumerate(DOOR_PLANES)]
    cutters = {door: [[(a, 0, b, c) for a, b, c in planes] + [(0, side, 0, -60.0)]]
               for door, side in (('DoorFL', 1), ('DoorFR', -1))}
    for key in ('HighwaymanBody0', 'HighwaymanBody1'):
        shape = shapes[key]
        shape.data = originals[key].data
        before = area_moments(shape.data)
        attachments = {}
        if key == 'HighwaymanBody0':
            for door, side in (('DoorFL', 1), ('DoorFR', -1)):
                attachments.update({i: door for i in attachment_groups(shape, side)})
        owned = carve(shape, cutters, attachments)
        bind(shape, nodes, owned)
        after = area_moments(shape.data)
        assert abs(before[0]-after[0])/before[0] < 1e-6
        assert max(abs(before[i]/before[0]-after[i]/after[0]) for i in range(1, 4)) < .0001
        print(key, {k: len(v) for k, v in owned.items()}, 'closed surface preserved')
    #the source's three glass shapes partition one windscreen, a pane hung in a door sits behind the hinge line
    parents = {id(child): p for p in root.tree() if isinstance(p, NifFormat.NiNode)
               for child in p.children if child}
    for key in ('HighwaymanGlassFront', 'HighwaymanGlassLeft', 'HighwaymanGlassRight'):
        shape = shapes[key]
        if shape.skin_instance or shape.get_transform(root).m_41 + shape.data.center.x < HINGES['DoorFL'][0]:
            continue
        parents[id(shape)].remove_child(shape)
        nodes['Body'].add_child(shape)
        shape.translation.x = shape.translation.y = shape.translation.z = 0

    if bonnet:
        from build_highwayman_bonnet import author_panel, add_details, WORK
        author_panel(model)
        add_details(model, WORK / 'engine_geometry.json')


def corvega_front_surface(shape):
    data = shape.data
    owners = rigid_owner(shape)
    groups = {}
    for triangle in data.get_triangles():
        key = name(shape.skin_instance.bones[owners[triangle[0]]])
        assert all(owners[v] == owners[triangle[0]] for v in triangle)
        groups.setdefault(key, []).append(triangle)
    surface = []
    for key, triangles in groups.items():
        if not key.startswith('Door'):
            surface.extend(triangles)
            continue
        assert len(triangles) % 2 == 0
        half = len(triangles)//2
        #both authors emit front faces followed by their reversed, .7-unit inset copies
        for front, back in zip(triangles[:half], triangles[half:]):
            for i, j in zip(front, (back[0], back[2], back[1])):
                for axis in 'xyz':
                    assert abs(getattr(data.vertices[i], axis)-.7*getattr(data.normals[i], axis)
                               -getattr(data.vertices[j], axis)) < .0001
                    assert abs(getattr(data.normals[i], axis)+getattr(data.normals[j], axis)) < .0001
                for uv_set in data.uv_sets:
                    assert abs(uv_set[i].u-uv_set[j].u) < .000001
                    assert abs(uv_set[i].v-uv_set[j].v) < .000001
        surface.extend(triangles[:half])
    return surface


def surface_moments(data, triangles):
    return area_moments(SimpleNamespace(vertices=data.vertices, get_triangles=lambda: triangles))


def same_surface(before, after):
    assert abs(before[0]-after[0])/before[0] < 1e-6, ('surface area changed', before, after)
    assert max(abs(before[i]/before[0]-after[i]/after[0]) for i in range(1, 4)) < .0001


def corvega(model):
    from split_corvega_door import copy_vertex
    root = model.roots[0]
    source = load(MESHES / 'corvega/corvega.nif')
    original = next(b for b in source.roots[0].tree()
                    if isinstance(b, NifFormat.NiTriShape) and b.name == b'CorvegaBodyBody')
    shape = next(b for b in root.tree()
                 if isinstance(b, NifFormat.NiTriShape) and b.name == b'CorvegaBodyBody')
    nodes = {name(b): b for b in root.tree() if isinstance(b, NifFormat.NiNode)}
    shape.data = original.data
    data = shape.data
    owners = rigid_owner(original)
    old_triangles = list(data.get_triangles())
    triangles = corvega_front_surface(original)
    assert len(old_triangles)-len(triangles) == 104, 'source door backing changed'
    data.num_triangles = len(triangles)
    data.num_triangle_points = len(triangles)*3
    data.triangles.update_size()
    for dest, triangle in zip(data.triangles, triangles):
        dest.v_1, dest.v_2, dest.v_3 = triangle
    before = area_moments(data)
    fixed = {i: 'Hood' for i, t in enumerate(triangles)
             if all(name(original.skin_instance.bones[owners[v]]) == 'Hood' for v in t)}
    cutters = {}
    for door, side in (('DoorFL', 1), ('DoorFR', -1)):
        boundary = [(0, side, 0, -65), (0, 0, 1, -18),
                    (1, 0, 1.5/51, 46.5-18*1.5/51), (1, 0, -.8, 103.2),
                    (-1, 0, 2.5/57, 49.5-18*2.5/57)]
        cutters[door] = [boundary + [(-1, 0, 0, -22), (-2/9, 0, -1, 75-44/9)],
                        boundary + [(1, 0, 0, 22), (0, 0, -1, 75)]]
    owned = carve(shape, cutters, fixed=fixed)
    same_surface(before, surface_moments(data, [t for tris in owned.values() for t in tris]))
    #replace the incomplete old backing with one following the new whole panel
    for door in ('DoorFL', 'DoorFR'):
        used = sorted({v for t in owned[door] for v in t})
        copies = append_vertices(data, used)
        for source_index, dest in copies.items():
            copy_vertex(data, dest, source_index, True)
        owned[door] += [(copies[a], copies[c], copies[b]) for a, b, c in list(owned[door])]
    bind(shape, nodes, owned)
    print('CorvegaBodyBody', {k: len(v) for k, v in owned.items()}, 'hood retained')


def build(vehicle, path=None):
    path = path or MESHES / vehicle / f'{vehicle}_onebody.nif'
    model = load(path)
    {'highwayman': highwayman, 'corvega': corvega}[vehicle](model)
    if vehicle == 'corvega':
        from build_corvega_bonnet import promote_panel
        promote_panel(model)
    with path.open('wb') as stream:
        model.write(stream)
    print('written', path)


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('vehicle', choices=('highwayman', 'corvega'))
    parser.add_argument('--model', type=Path)
    args = parser.parse_args()
    build(args.vehicle, args.model)
