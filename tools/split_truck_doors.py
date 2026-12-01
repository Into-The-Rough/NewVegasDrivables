#!/usr/bin/env python3
"""Cut both flatbed cab doors through their outer panels and inner lining."""

import argparse
import math
from collections import Counter
from pathlib import Path

import numpy as np
from pyffi.formats.nif import NifFormat

from build_vehicle_onebody import load
from split_corvega_hood import build_partition, set_bound
from split_highwayman_door import append_interpolated_vertex, triangulate


ROOT = Path(__file__).resolve().parents[1]
DIRECTORY = ROOT / 'mod/meshes/drivables/truck_flatbed'
SOURCE = DIRECTORY / 'truck_flatbed.nif'
MODEL = DIRECTORY / 'truck_flatbed_onebody.nif'
#the army truck shares the cab and the fire engine's is the same cab inflated 1.6 units, so the same cut lines carve their doors
VEHICLE_PARTS = {'truck_flatbed': ('Body_Flatbed', 'Body_CabBed'), 'truck_army': ('Body_CabBed',), 'truck_fire': ('Body_CabBed',)}


def paths(vehicle):
    directory = ROOT / 'mod/meshes/drivables' / vehicle
    return directory / f'{vehicle}.nif', directory / f'{vehicle}_onebody.nif'
HINGES = {'DoorFL': (166.9, 106.3, 140.0), 'DoorFR': (166.9, -106.3, 140.0)}
PARTS = ('Body_Flatbed', 'Body_CabBed')
#the bottom follows the cab/fender join; the top leaves a fixed roof gutter
BOTTOM = ((62.0, 86.0), (98.0, 86.0), (104.0, 103.0), (115.0, 114.0),
          (132.0, 117.0), (147.0, 121.0), (167.0, 124.0))
TOP = ((62.0, 230.0), (145.0, 230.0), (167.0, 197.0))
INNER_SIDE = 83.0
EPSILON = 0.00001
SEAM_TOLERANCE = 0.0001


def name(block):
    return block.name.decode() if block.name else ''


def line(points, x):
    for (x0, z0), (x1, z1) in zip(points, points[1:]):
        if x <= x1 + EPSILON:
            slope = (z1 - z0) / (x1 - x0)
            return slope, z0 - slope * x0
    raise ValueError('point outside door outline')


def volumes(side):
    breaks = sorted({x for x, _ in BOTTOM + TOP})
    for left, right in zip(breaks, breaks[1:]):
        bottom, bz = line(BOTTOM, (left + right) * .5)
        top, tz = line(TOP, (left + right) * .5)
        yield ((1, 0, 0, -left), (-1, 0, 0, right), (0, side, 0, -INNER_SIDE),
               (-bottom, 0, 1, -bz), (top, 0, -1, tz))


def distance(vertex, plane):
    return vertex.x * plane[0] + vertex.y * plane[1] + vertex.z * plane[2] + plane[3]


def split(data, polygon, plane, cache):
    inside, outside = [], []
    for left, right in zip(polygon, polygon[1:] + polygon[:1]):
        dl, dr = distance(data.vertices[left], plane), distance(data.vertices[right], plane)
        il, ir = dl >= -EPSILON, dr >= -EPSILON
        (inside if il else outside).append(left)
        if il == ir:
            continue
        if abs(dl) <= EPSILON:
            index = left
        elif abs(dr) <= EPSILON:
            index = right
        else:
            key = (plane, min(left, right), max(left, right))
            if key not in cache:
                cache[key] = append_interpolated_vertex(data, left, right, dl / (dl - dr))
            index = cache[key]
        inside.append(index)
        outside.append(index)

    def clean(values):
        result = []
        for index in values:
            if not result or index != result[-1]:
                result.append(index)
        if len(result) > 1 and result[0] == result[-1]:
            result.pop()
        return result

    return clean(inside), clean(outside)


def roof_fittings(shape):
    from author_vehicle_doors import welded_components, component_bounds
    excluded = set()
    if name(shape).startswith('Body_CabBed'):
        #roof fittings are separate islands, not pieces of the window surround
        for group in welded_components(shape):
            lo, hi = component_bounds(shape, group)
            if lo[2] > 225:
                excluded.update(group)
    return excluded


def carve(shape):
    data = shape.data
    excluded = roof_fittings(shape)
    owned = {'Body': [], 'DoorFL': [], 'DoorFR': []}
    if name(shape) == 'Body_Flatbed':
        #the two inset panel overlays already lie wholly inside their doors
        for triangle in data.get_triangles():
            door = 'DoorFL' if sum(data.vertices[v].y for v in triangle) > 0 else 'DoorFR'
            owned[door].append(triangle)
        return owned
    cache = {}
    cutters = [(door, list(volumes(side))) for door, side in (('DoorFL', 1), ('DoorFR', -1))]
    for index, triangle in enumerate(list(data.get_triangles())):
        remaining = [list(triangle)]
        if index not in excluded:
            for door, slabs in cutters:
                for planes in slabs:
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


def bind(shape, doors, owned):
    from author_vehicle_doors import append_vertices, replace_weights, set_bone_data
    data = shape.data
    vertex_sets = {key: {v for tri in triangles for v in tri} for key, triangles in owned.items()}
    for door in HINGES:
        other = set().union(*(vertices for key, vertices in vertex_sets.items() if key != door))
        copies = append_vertices(data, sorted(vertex_sets[door] & other))
        owned[door] = [tuple(copies.get(v, v) for v in tri) for tri in owned[door]]
        vertex_sets[door] = {copies.get(v, v) for v in vertex_sets[door]}
    triangles = owned['Body'] + owned['DoorFL'] + owned['DoorFR']
    data.num_triangles = len(triangles)
    data.num_triangle_points = len(triangles) * 3
    data.triangles.update_size()
    for dest, triangle in zip(data.triangles, triangles):
        dest.v_1, dest.v_2, dest.v_3 = triangle
    skin = shape.skin_instance
    skin.num_bones = skin.data.num_bones = 3
    skin.bones.update_size()
    skin.data.bone_list.update_size()
    all_door_vertices = vertex_sets['DoorFL'] | vertex_sets['DoorFR']
    replace_weights(skin.data.bone_list[0], [(v, 1.0) for v in range(data.num_vertices)
                                           if v not in all_door_vertices])
    partition = build_partition(data.num_vertices, triangles)
    part = partition.skin_partition_blocks[0]
    part.num_bones = 3
    part.bones.update_size()
    part.bones[0] = 0
    for bone_index, door in enumerate(HINGES, 1):
        skin.bones[bone_index] = doors[door]
        set_bone_data(skin.data.bone_list[bone_index], HINGES[door], data.vertices, vertex_sets[door])
        part.bones[bone_index] = bone_index
        for vertex in vertex_sets[door]:
            part.bone_indices[vertex][0] = bone_index
    skin.skin_partition = skin.data.skin_partition = partition
    set_bound(data)


def area_moments(data):
    result = [0.0] * 4
    for triangle in data.get_triangles():
        a, b, c = [data.vertices[v] for v in triangle]
        ab = (b.x-a.x, b.y-a.y, b.z-a.z)
        ac = (c.x-a.x, c.y-a.y, c.z-a.z)
        cross = (ab[1]*ac[2]-ab[2]*ac[1], ab[2]*ac[0]-ab[0]*ac[2], ab[0]*ac[1]-ab[1]*ac[0])
        area = math.sqrt(sum(v*v for v in cross)) * .5
        result[0] += area
        for axis, field in enumerate('xyz', 1):
            result[axis] += area * (getattr(a, field)+getattr(b, field)+getattr(c, field)) / 3
    return result


def triangle_points(data, triangles=None):
    vertices = data.vertices
    return [tuple((vertices[v].x, vertices[v].y, vertices[v].z) for v in triangle)
            for triangle in (data.get_triangles() if triangles is None else triangles)]


def owned_triangles(shapes, key):
    #closed-pose triangles of a door-cut shape by owner, whether skinned or split into rigid parts
    shape = shapes.get(key)
    if shape is not None and shape.skin_instance:
        from build_vehicle_door_props import rigid_owner
        owners = rigid_owner(shape)
        bones = [name(b) for b in shape.skin_instance.bones]
        result = {}
        for triangle in shape.data.get_triangles():
            owned = {owners[v] for v in triangle}
            assert len(owned) == 1, (key, 'triangle crosses ownership boundary')
            result.setdefault(bones[owned.pop()], []).extend(triangle_points(shape.data, [triangle]))
        return result
    prefix = key + '_'
    return {k[len(prefix):]: triangle_points(s.data) for k, s in shapes.items() if k.startswith(prefix)}


def shader_users(root):
    users = Counter()
    for block in root.tree():
        if isinstance(block, NifFormat.NiGeometry):
            users.update(id(p) for p in block.properties if isinstance(p, NifFormat.BSShaderPPLightingProperty))
    return users


def rigid_part(part, parent, users, tolerance):
    #the part cancels its node's bind translation, so its vertex data stays in the closed pose
    data = part.data
    assert part.skin_instance is None and part.controller is None and part.collision_object is None
    assert part.rotation.is_identity() and part.scale == 1
    assert max(abs(getattr(part.translation, a)+getattr(parent.translation, a)) for a in 'xyz') < tolerance, \
        (name(part), 'does not cancel its node translation')
    assert 0 < data.num_vertices < 65536 and 0 < data.num_triangles < 65536
    for vectors in (data.vertices, data.normals, data.tangents, data.bitangents):
        assert len(vectors) == data.num_vertices
        assert all(math.isfinite(getattr(v, axis)) for v in vectors for axis in 'xyz')
    for uv_set in data.uv_sets:
        assert len(uv_set) == data.num_vertices
        assert all(math.isfinite(getattr(v, axis)) for v in uv_set for axis in 'uv')
    shaders = [p for p in part.properties if isinstance(p, NifFormat.BSShaderPPLightingProperty)]
    assert len(shaders) == 1 and not shaders[0].shader_flags.sf_skinned
    #native render passes cache the geometry in the shader, a shared one drops a part
    assert users[id(shaders[0])] == 1, (name(part), 'shares its shader')


def split_parts(model, key, owners, tolerance):
    from author_vehicle_doors import direct_parent
    root = model.roots[0]
    users = shader_users(root)
    shapes = [b for b in root.tree() if isinstance(b, NifFormat.NiTriShape)]
    assert not [b for b in shapes if name(b) == key], (key, 'left unsplit')
    found = {name(b)[len(key)+1:]: b for b in shapes if name(b).startswith(key + '_')}
    assert sorted(found) == sorted(owners), (key, sorted(found))
    for owner, part in found.items():
        parent = direct_parent(root, part)
        assert name(parent) == owner, (name(part), name(parent))
        rigid_part(part, parent, users, tolerance)
    return found


def edge_set(triangles):
    counts = Counter()
    for triangle in triangles:
        for a, b in zip(triangle, triangle[1:] + triangle[:1]):
            counts[(a, b) if a < b else (b, a)] += 1
    return counts


def open_edges(triangles):
    return [edge for edge, count in edge_set(triangles).items() if count == 1]


def seam_gaps(edges, fixed):
    #an open door edge must run along fixed edges, else the closed shell has a gap at the cut
    segments = np.array(list(fixed), dtype=float)
    p, q = segments[:, 0], segments[:, 1]
    span = q - p
    length = np.maximum(np.einsum('ij,ij->i', span, span), 1e-30)
    gaps = []
    for edge in edges:
        a, b = np.array(edge[0]), np.array(edge[1])
        d = b - a
        size = d @ d
        offsets = [np.linalg.norm(x - (p + (np.einsum('ij,ij->i', x - p, span) / length)[:, None] * span), axis=1)
                   for x in (a, b)]
        along = (offsets[0] < SEAM_TOLERANCE) & (offsets[1] < SEAM_TOLERANCE)
        spans = sorted(sorted(((p[i]-a) @ d / size, (q[i]-a) @ d / size)) for i in np.flatnonzero(along))
        reach, slack = 0.0, SEAM_TOLERANCE / math.sqrt(size)
        for lo, hi in spans:
            if lo > reach + slack:
                break
            reach = max(reach, hi)
        if reach < 1 - slack:
            gaps.append(edge)
    return gaps


def triangle_area(triangle):
    a, b, c = (np.array(v) for v in triangle)
    return float(np.linalg.norm(np.cross(b-a, c-a))) * .5


def same_triangles(expected, actual, tolerance=.0001):
    return len(expected) == len(actual) and all(
        abs(x-y) < tolerance for t, u in zip(expected, actual) for v, w in zip(t, u) for x, y in zip(v, w))


def closed_seam(key, door, owned, staged, original, shell=lambda owner, triangles: triangles):
    from prepare_deformation_fleet import MIN_FACE_AREA
    fixed = set(edge_set(owned['Body'])) | set(open_edges(original))
    gaps = seam_gaps(open_edges(shell(door, owned[door])), fixed)
    #deformation prep drops sub-MIN_FACE_AREA body slivers, the only faces the shell may lose at the seam
    dropped = [t for t in staged['Body'] if triangle_area(t) < MIN_FACE_AREA]
    remaining = seam_gaps(gaps, fixed | set(edge_set(dropped))) if gaps else []
    assert not remaining, (key, door, 'open seam', len(remaining),
                           [tuple(tuple(round(v, 4) for v in p) for p in e) for e in remaining[:8]])
    return len(gaps)


def prop_name(vehicle, door, part):
    from prepare_deformation_fleet import SHELLS
    #shells were still skinned when their props were cut, so a prop names their door part as the skin did
    base = part[:-len(door)-1]
    return base if base.endswith('_' + door) and base[:-len(door)-1] in SHELLS[vehicle] else part


def dust_twins(model, door):
    from build_vehicle_onebody import world_map, transform_point
    root = model.roots[0]
    worlds = world_map(root)
    node = next(b for b in root.tree() if isinstance(b, NifFormat.NiNode) and name(b) == door)
    return [(twin, [transform_point(worlds[id(twin)], v) for v in twin.data.vertices]) for twin in node.children
            if isinstance(twin, NifFormat.NiTriShape) and name(twin).startswith('DrvDirt')]


def stage(vehicle='truck_flatbed'):
    #the door cut replayed on the untouched source, the skinned form the shipped parts were taken from
    from author_vehicle_doors import make_node
    source = load(paths(vehicle)[0])
    root = source.roots[0]
    body = next(b for b in root.tree() if isinstance(b, NifFormat.NiNode) and name(b) == 'Body')
    doors = {door: make_node(door, hinge) for door, hinge in HINGES.items()}
    for node in doors.values():
        body.add_child(node)
    shapes = {name(b): b for b in root.tree() if isinstance(b, NifFormat.NiTriShape)}
    for key in VEHICLE_PARTS[vehicle]:
        bind(shapes[key], doors, carve(shapes[key]))
    return source


def swings_clear(door, vertices):
    rear = min(vertices, key=lambda p: p[0])
    side = 1 if door == 'DoorFL' else -1
    angle = math.radians(-65 * side)
    x, y = rear[0]-HINGES[door][0], rear[1]-HINGES[door][1]
    return side * (math.sin(angle)*x + math.cos(angle)*y-y) > 30


def skinned_cut(model, shape, original):
    from author_vehicle_doors import direct_parent
    from build_vehicle_door_props import rigid_owner
    key = name(shape)
    root = model.roots[0]
    skin, data = shape.skin_instance, shape.data
    assert direct_parent(root, shape) is root
    assert shape.rotation.is_identity() and shape.scale == 1
    assert all(abs(getattr(shape.translation, axis)) < .001 for axis in 'xyz')
    assert skin.data.skin_transform.rotation.is_identity() and skin.data.skin_transform.scale == 1
    assert all(abs(getattr(skin.data.skin_transform.translation, axis)) < .001 for axis in 'xyz')
    assert [name(b) for b in skin.bones] == ['Body', 'DoorFL', 'DoorFR']
    assert skin.skeleton_root is model.roots[0]
    owners = rigid_owner(shape)
    assert len(owners) == data.num_vertices
    assert data.num_vertices < 65536 and data.num_triangles < 65536
    for vectors in (data.vertices, data.normals, data.tangents, data.bitangents):
        assert len(vectors) == data.num_vertices
        assert all(math.isfinite(getattr(v, axis)) for v in vectors for axis in 'xyz')
    for uv_set in data.uv_sets:
        assert len(uv_set) == data.num_vertices
        assert all(math.isfinite(getattr(v, axis)) for v in uv_set for axis in 'uv')
    shaders = [p for p in shape.properties if isinstance(p, NifFormat.BSShaderPPLightingProperty)]
    assert len(shaders) == 1 and shaders[0].shader_flags.sf_skinned
    counts = [0, 0, 0]
    for triangle in data.get_triangles():
        owned = {owners[v] for v in triangle}
        assert len(owned) == 1, (key, 'triangle crosses ownership boundary')
        counts[owned.pop()] += 1
    assert min(counts[1:]) > 0
    part = skin.skin_partition.skin_partition_blocks[0]
    assert part.num_vertices == data.num_vertices and part.num_triangles == data.num_triangles
    assert list(part.vertex_map) == list(range(data.num_vertices))
    assert [(t.v_1, t.v_2, t.v_3) for t in part.triangles] == list(data.get_triangles())
    assert all(tuple(w) == (1.0, 0.0, 0.0, 0.0) for w in part.vertex_weights)
    assert [part.bone_indices[v][0] for v in range(data.num_vertices)] == [owners[v] for v in range(data.num_vertices)]
    for bone_index, door in enumerate(HINGES, 1):
        actual = skin.data.bone_list[bone_index].skin_transform.translation
        assert all(abs(getattr(actual, axis)+v) < .001 for axis, v in zip('xyz', HINGES[door]))
        transform = skin.data.bone_list[bone_index].skin_transform
        assert transform.rotation.is_identity() and transform.scale == 1
        assert swings_clear(door, [(data.vertices[v].x, data.vertices[v].y) for v in owners if owners[v] == bone_index])
    before, after = area_moments(original.data), area_moments(data)
    assert abs(before[0]-after[0]) / before[0] < .000001, (key, 'surface area changed', before, after)
    assert max(abs(before[i]/before[0]-after[i]/after[0]) for i in range(1, 4)) < .0001
    print(key, 'body/left/right triangles', counts, 'closed surface preserved')


def split_cut(model, key, original, staged):
    owners = ('Body', 'DoorFL', 'DoorFR')
    parts = split_parts(model, key, owners, .001)
    shapes = {name(b): b for b in model.roots[0].tree() if isinstance(b, NifFormat.NiTriShape)}
    owned = owned_triangles(shapes, key)
    expected = owned_triangles(staged, key)
    source = triangle_points(original.data)
    slivers = 0
    for door in owners[1:]:
        assert all(abs(getattr(parts[door].translation, axis)+v) < .001 for axis, v in zip('xyz', HINGES[door]))
        assert owned[door], (key, door, 'owns no triangles')
        assert same_triangles(expected[door], owned[door]), (key, door, 'door is not the cut of the source')
        assert swings_clear(door, [v for t in owned[door] for v in t])
        slivers += closed_seam(key, door, owned, expected, source)
    #nothing fixed may remain inside the doorway, except the roof fittings the cut leaves whole
    body = parts['Body']
    fittings = roof_fittings(body)
    slabs = {door: list(volumes(side)) for door, side in (('DoorFL', 1), ('DoorFR', -1))}
    for index, triangle in enumerate(owned['Body']):
        if index in fittings:
            continue
        centre = [sum(v[a] for v in triangle) / 3 for a in range(3)]
        for door, volume in slabs.items():
            assert not any(all(sum(c*k for c, k in zip(centre, plane[:3]))+plane[3] > EPSILON for plane in planes)
                           for planes in volume), (key, door, 'body triangle inside the doorway', triangle)
    counts = [len(owned[owner]) for owner in owners]
    print(key, 'body/left/right rigid parts', counts, 'doors match the source cut, seams closed',
          f'({slivers} seam edges along deformation slivers)' if slivers else '')


def validate(path=MODEL, vehicle='truck_flatbed'):
    from author_vehicle_doors import direct_parent
    source_path, default_model = paths(vehicle)
    if path is MODEL and vehicle != 'truck_flatbed':
        path = default_model
    parts = VEHICLE_PARTS[vehicle]
    model, source = load(path), load(source_path)
    shapes = {name(b): b for b in model.roots[0].tree() if isinstance(b, NifFormat.NiTriShape)}
    originals = {name(b): b for b in source.roots[0].tree() if isinstance(b, NifFormat.NiTriShape)}
    root = model.roots[0]
    nodes = [b for b in root.tree() if isinstance(b, NifFormat.NiNode)]
    for door, hinge in HINGES.items():
        hits = [b for b in nodes if name(b) == door]
        assert len(hits) == 1 and name(direct_parent(root, hits[0])) == 'Body'
        node = hits[0]
        assert node.rotation.is_identity() and node.scale == 1 and node.collision_object is None
        assert all(abs(getattr(node.translation, axis)-v) < .001 for axis, v in zip('xyz', hinge))
    staged = None
    for key in parts:
        if key in shapes and shapes[key].skin_instance:
            skinned_cut(model, shapes[key], originals[key])
            continue
        if staged is None:
            replay = stage(vehicle)
            staged = {name(b): b for b in replay.roots[0].tree() if isinstance(b, NifFormat.NiTriShape)}
        split_cut(model, key, originals[key], staged)
    assert len([b for b in model.get_global_iterator() if type(b).__name__.startswith('bhkRigidBody')]) == 1
    print('truck doors: rigid ownership, hinge binds, source cut and closed seams PASS')


def preserved_state(model):
    result = {}
    for block in model.roots[0].tree():
        key = name(block) if hasattr(block, 'name') else ''
        if isinstance(block, NifFormat.NiTriShape):
            result[key] = (block.rotation.get_hash(), block.translation.get_hash(), block.scale,
                           tuple(p.get_hash() for p in block.properties))
            if key not in PARTS and not key.startswith(tuple(part + '_' for part in PARTS)):
                result[key] += (block.data.get_hash(),)
        elif isinstance(block, NifFormat.NiNode):
            result[key] = (block.rotation.get_hash(), block.translation.get_hash(), block.scale)
    result['collision'] = model.roots[0].collision_object.get_hash()
    return result


def build(path=MODEL, vehicle='truck_flatbed'):
    from author_vehicle_doors import make_node
    source_path, default_model = paths(vehicle)
    if path is MODEL and vehicle != 'truck_flatbed':
        path = default_model
    parts = VEHICLE_PARTS[vehicle]
    model, source = load(path), load(source_path)
    before = preserved_state(model)
    root = model.roots[0]
    nodes = {name(b): b for b in root.tree() if isinstance(b, NifFormat.NiNode)}
    doors = {}
    for door, hinge in HINGES.items():
        doors[door] = nodes.get(door) or make_node(door, hinge)
        if door not in nodes:
            nodes['Body'].add_child(doors[door])
    shapes = {name(b): b for b in root.tree() if isinstance(b, NifFormat.NiTriShape)}
    originals = {name(b): b for b in source.roots[0].tree() if isinstance(b, NifFormat.NiTriShape)}
    for key in parts:
        shape = shapes[key]
        shape.data = originals[key].data
        bind(shape, doors, carve(shape))
    with path.open('wb') as stream:
        model.write(stream)
    after = preserved_state(load(path))
    assert all(after[key] == value for key, value in before.items()), 'unrelated truck data changed'
    validate(path, vehicle)


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--check', action='store_true')
    parser.add_argument('--model', type=Path, default=MODEL)
    parser.add_argument('--vehicle', default='truck_flatbed', choices=tuple(VEHICLE_PARTS))
    args = parser.parse_args()
    (validate if args.check else build)(args.model, args.vehicle)
