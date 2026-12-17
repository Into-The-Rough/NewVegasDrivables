#!/usr/bin/env python3
"""Offline skin, surface and aperture checks for the repaired car doors."""

import argparse
import math
from pathlib import Path

from pyffi.formats.nif import NifFormat

from build_vehicle_door_props import rigid_owner
from build_vehicle_onebody import load, world_map
import repair_car_doors
from repair_car_doors import MESHES, name, corvega_front_surface, surface_moments, same_surface
from split_truck_doors import (area_moments, owned_triangles, split_parts, same_triangles, closed_seam,
                               triangle_points)
from build_basic_car_interiors import SHELL, deck_lining
from build_corvega_sills import NAME


SILLS = NAME.decode()
PARTS = {'highwayman': ('HighwaymanBody0', 'HighwaymanBody1'), 'corvega': ('CorvegaBodyBody',)}


def crossings(owned, x, z, side, minimum_y):
    found = []
    for owner, triangles in owned.items():
        for a, b, c in triangles:
            d = (b[2]-c[2])*(a[0]-c[0])+(c[0]-b[0])*(a[2]-c[2])
            if abs(d) < 1e-7:
                continue
            u = ((b[2]-c[2])*(x-c[0])+(c[0]-b[0])*(z-c[2]))/d
            v = ((c[2]-a[2])*(x-c[0])+(a[0]-c[0])*(z-c[2]))/d
            if min(u, v, 1-u-v) < -1e-5:
                continue
            y = u*a[1]+v*b[1]+(1-u-v)*c[1]
            if side*y > minimum_y:
                found.append((y, owner))
    return found


def aperture(vehicle, shapes):
    probes = ((-40, 40), (0, 40), (20, 40), (0, 75), (0, 80), (0, 81.75)) \
        if vehicle == 'highwayman' else ((0, 70.3), (0, 73.5), (-42, 40), (-38, 77), (48, 71.6))
    owned = [owned_triangles(shapes, key) for key in PARTS[vehicle]]
    for side, owner in ((1, 'DoorFL'), (-1, 'DoorFR')):
        for x, z in probes:
            hits = [hit for groups in owned
                    for hit in crossings(groups, x, z, side, 60 if vehicle == 'highwayman' else 65)]
            assert hits and all(o == owner for _, o in hits), (vehicle, x, z, side, hits)
    print(vehicle, 'both apertures and formerly fixed window trim PASS')


def skin_contract(shape, root):
    data, skin = shape.data, shape.skin_instance
    assert skin.skeleton_root is root and shape in root.children
    assert shape.rotation.is_identity() and shape.scale == 1
    assert max(abs(getattr(shape.translation, a)) for a in 'xyz') < .0001
    assert skin.data.skin_transform.rotation.is_identity() and skin.data.skin_transform.scale == 1
    assert max(abs(getattr(skin.data.skin_transform.translation, a)) for a in 'xyz') < .0001
    owners = rigid_owner(shape)
    assert len(owners) == data.num_vertices and max(owners) < 65536 and data.num_triangles < 65536
    for triangle in data.get_triangles():
        assert len({owners[v] for v in triangle}) == 1
    partition = skin.skin_partition
    #fnv serializes the partition on NiSkinInstance, not the legacy NiSkinData field
    assert partition is not None and partition.num_skin_partition_blocks == 1
    part = partition.skin_partition_blocks[0]
    assert part.num_vertices == data.num_vertices and part.num_triangles == data.num_triangles
    assert list(part.vertex_map) == list(range(data.num_vertices))
    assert list(part.bones) == list(range(skin.num_bones))
    assert [(t.v_1, t.v_2, t.v_3) for t in part.triangles] == list(data.get_triangles())
    assert all(tuple(w) == (1, 0, 0, 0) for w in part.vertex_weights)
    assert all(part.bone_indices[v][0] == owners[v] for v in owners)
    for bone, weights in zip(skin.bones, skin.data.bone_list):
        transform = weights.skin_transform
        assert transform.rotation.is_identity() and transform.scale == 1
        assert max(abs(getattr(transform.translation, a)+getattr(bone.translation, a)) for a in 'xyz') < .0001
    for vectors in (data.vertices, data.normals, data.tangents, data.bitangents):
        assert len(vectors) == data.num_vertices
        assert all(math.isfinite(getattr(v, a)) for v in vectors for a in 'xyz')
    for uv_set in data.uv_sets:
        assert len(uv_set) == data.num_vertices
        assert all(math.isfinite(getattr(v, a)) for v in uv_set for a in 'uv')
    shaders = [p for p in shape.properties if isinstance(p, NifFormat.BSShaderPPLightingProperty)]
    assert len(shaders) == 1 and shaders[0].shader_flags.sf_skinned


def hood_triangles(shape):
    owners = rigid_owner(shape)
    return [tuple(tuple(getattr(shape.data.vertices[v], a) for a in 'xyz') for v in t)
            for t in shape.data.get_triangles()
            if name(shape.skin_instance.bones[owners[t[0]]]) == 'Hood']


def unchanged(vehicle, model, baseline):
    worlds = [world_map(m.roots[0]) for m in (baseline, model)]
    named = [{name(b): b for b in m.roots[0].tree() if isinstance(b, NifFormat.NiAVObject)}
             for m in (baseline, model)]
    assert named[0].keys() == named[1].keys()
    for key in named[0]:
        a, b = named[0][key], named[1][key]
        for i in range(3):
            assert abs(getattr(a.translation, 'xyz'[i])-getattr(b.translation, 'xyz'[i])) < .0001 \
                or (vehicle == 'highwayman' and key.startswith('HighwaymanGlass'))
        assert a.rotation.get_hash() == b.rotation.get_hash() and a.scale == b.scale and a.flags == b.flags
        wa, wb = worlds[0][id(a)], worlds[1][id(b)]
        assert max(abs(x-y) for x, y in zip(wa[1], wb[1])) < .0001
        if isinstance(a, NifFormat.NiTriShape):
            assert tuple(p.get_hash() for p in a.properties) == tuple(p.get_hash() for p in b.properties)
            if key not in (*PARTS[vehicle], SILLS) and not key.startswith(tuple(p + '_' for p in PARTS[vehicle])):
                assert a.data.get_hash() == b.data.get_hash(), key
    assert baseline.roots[0].collision_object.get_hash() == model.roots[0].collision_object.get_hash()
    print(vehicle, 'unrelated geometry, materials, closed transforms and collision unchanged PASS')


def skinned_cut(vehicle, key, shapes, original, root):
    skin_contract(shapes[key], root)
    if vehicle == 'corvega':
        before = surface_moments(original[key].data, corvega_front_surface(original[key]))
        after = surface_moments(shapes[key].data, corvega_front_surface(shapes[key]))
        if 'CorvegaBonnetPanel' in shapes:
            bonnet = shapes['CorvegaBonnetPanel']
            assert not bonnet.skin_instance and not hood_triangles(shapes[key])
            transform = bonnet.get_transform(root)
            triangles = [tuple((bonnet.data.vertices[v]*transform).as_tuple() for v in t)
                         for t in bonnet.data.get_triangles()]
            expected = hood_triangles(original[key])
            assert len(triangles) == len(expected) == 656
            assert max(abs(a-b) for t,u in zip(triangles,expected)
                       for v,w in zip(t,u) for a,b in zip(v,w)) < .00003
            extra = area_moments(bonnet.data)
            assert transform.get_matrix_33().is_identity()
            translation = transform.get_translation()
            for axis,field in enumerate('xyz',1):
                extra[axis] += extra[0]*getattr(translation,field)
            after = [a+b for a,b in zip(after,extra)]
        else:
            assert hood_triangles(original[key]) == hood_triangles(shapes[key]), 'hood geometry changed'
    else:
        before, after = area_moments(original[key].data), area_moments(shapes[key].data)
        if key == 'HighwaymanBody0' and 'HighwaymanBonnetOuter' in shapes:
            from build_highwayman_bonnet import carve, planes, OUTLINE, INTAKE
            from build_vehicle_onebody import copy_vertex_data
            src = original[key].data
            data = copy_vertex_data(src, list(range(src.num_vertices)), list(src.get_triangles()))
            panel, _ = carve(data, list(data.get_triangles()), planes(OUTLINE))
            opening, _ = carve(data, panel, planes(INTAKE))
            removed = surface_moments(data, opening)
            before = [a-b for a,b in zip(before, removed)]
            bonnet = shapes['HighwaymanBonnetOuter']
            extra = area_moments(bonnet.data)
            transform = bonnet.get_transform(root)
            assert transform.get_matrix_33().is_identity()
            translation = transform.get_translation()
            for axis,field in enumerate('xyz',1):
                extra[axis] += extra[0]*getattr(translation,field)
            after = [a+b for a,b in zip(after,extra)]
    same_surface(before, after)


def bonnet_panel(shapes, root, expected):
    bonnet = shapes['CorvegaBonnetPanel']
    transform = bonnet.get_transform(root)
    triangles = [tuple((bonnet.data.vertices[v]*transform).as_tuple() for v in t)
                 for t in bonnet.data.get_triangles()]
    assert not bonnet.skin_instance and len(triangles) == len(expected) == 656
    assert max(abs(a-b) for t,u in zip(triangles,expected)
               for v,w in zip(t,u) for a,b in zip(v,w)) < .00003
    assert transform.get_matrix_33().is_identity()


def stage(vehicle):
    #the door repair replayed on the untouched source, the skinned form the shipped parts were taken from
    model = load(MESHES / vehicle / f'{vehicle}.nif')
    getattr(repair_car_doors, vehicle)(model)
    return model


def door_shell(vehicle):
    #corvega doors carry reversed inset backing after their front faces, not part of the closed shell
    if vehicle == 'corvega':
        return lambda owner, triangles: triangles[:len(triangles)//2]
    return lambda owner, triangles: triangles


def split_cut(vehicle, key, model, original, staged):
    root = model.roots[0]
    shapes = {name(b): b for b in root.tree() if isinstance(b, NifFormat.NiTriShape)}
    expected = owned_triangles(staged, key)
    if key.encode() == SHELL:
        #the interior pass drops the deck lining from the doors once the deck beneath it is recessed
        for door in ('DoorFL', 'DoorFR'):
            drop = set(deck_lining(expected[door]))
            expected[door] = [t for i, t in enumerate(expected[door]) if i not in drop]
    owners = ('Body', 'DoorFL', 'DoorFR')
    if vehicle == 'corvega' and 'CorvegaBonnetPanel' not in shapes:
        owners += ('Hood',)
    split_parts(model, key, owners, .0001)
    owned = owned_triangles(shapes, key)
    if vehicle == 'corvega':
        if 'CorvegaBonnetPanel' in shapes:
            bonnet_panel(shapes, root, hood_triangles(original))
        else:
            assert same_triangles(hood_triangles(original), owned['Hood']), 'hood geometry changed'
        source = triangle_points(original.data, corvega_front_surface(original))
    else:
        source = triangle_points(original.data)
    #the cabin sills are fixed body the doors close against
    sills = [triangle_points(s.data) for k, s in shapes.items() if k == SILLS]
    seamed = dict(owned, Body=owned['Body']+sum(sills, []))
    slivers = 0
    for door in ('DoorFL', 'DoorFR'):
        assert owned[door], (key, door, 'owns no triangles')
        assert same_triangles(expected[door], owned[door]), (key, door, 'door is not the repair cut of the source')
        slivers += closed_seam(key, door, seamed, expected, source, door_shell(vehicle))
    print(key, 'body/left/right rigid parts', [len(owned[o]) for o in owners[:3]],
          'doors match the source cut, seams closed',
          f'({slivers} seam edges along deformation slivers)' if slivers else '')


def validate(vehicle, path=None, baseline=None):
    model = load(path or MESHES / vehicle / f'{vehicle}_onebody.nif')
    source = load(MESHES / vehicle / f'{vehicle}.nif')
    root = model.roots[0]
    shapes = {name(b): b for b in root.tree() if isinstance(b, NifFormat.NiTriShape)}
    original = {name(b): b for b in source.roots[0].tree() if isinstance(b, NifFormat.NiTriShape)}
    nodes = [b for b in root.tree() if isinstance(b, NifFormat.NiNode)]
    parents = {id(c): n for n in nodes for c in n.children if c}
    for door in ('DoorFL', 'DoorFR'):
        hits = [n for n in nodes if name(n) == door]
        assert len(hits) == 1 and name(parents[id(hits[0])]) == 'Body'
        node = hits[0]
        assert node.rotation.is_identity() and node.scale == 1 and node.collision_object is None
        if vehicle == 'highwayman':
            expected = (25, 69 if door == 'DoorFL' else -69, 55)
        else:
            src = next(n for n in source.roots[0].tree() if isinstance(n, NifFormat.NiNode) and name(n) == door)
            expected = tuple(getattr(src.translation, a) for a in 'xyz')
        assert max(abs(getattr(node.translation, a)-v) for a, v in zip('xyz', expected)) < .0001
    aperture(vehicle, shapes)
    staged = None
    for key in PARTS[vehicle]:
        if key in shapes and shapes[key].skin_instance:
            skinned_cut(vehicle, key, shapes, original, root)
            continue
        if staged is None:
            replay = stage(vehicle)
            staged = {name(b): b for b in replay.roots[0].tree() if isinstance(b, NifFormat.NiTriShape)}
        split_cut(vehicle, key, model, original[key], staged)
    if vehicle == 'highwayman':
        #the windscreen stays with the body, each door carries its own pane
        for key, parent in (('HighwaymanGlassFront', 'Body'), ('HighwaymanGlassLeft', 'DoorFL'),
                            ('HighwaymanGlassRight', 'DoorFR')):
            glass = shapes[key]
            assert name(parents[id(glass)]) == parent and glass.skin_instance is None
    else:
        for door in ('DoorFL', 'DoorFR'):
            glass = shapes[f'CorvegaBodyGlass_{door}']
            assert name(parents[id(glass)]) == door and glass.skin_instance is None
            assert glass.data.num_triangles == 17
    assert len([b for b in model.get_global_iterator() if type(b).__name__.startswith('bhkRigidBody')]) == 1
    if baseline:
        unchanged(vehicle, model, load(baseline))
    print(vehicle, 'rigid door parts, hinges, source cut, closed seams and glass attachment PASS')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('vehicle', choices=tuple(PARTS))
    parser.add_argument('--model', type=Path)
    parser.add_argument('--baseline', type=Path)
    args = parser.parse_args()
    validate(args.vehicle, args.model, args.baseline)
