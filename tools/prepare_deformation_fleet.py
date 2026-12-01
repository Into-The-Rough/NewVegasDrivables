#!/usr/bin/env python3
"""Prepare fixed car shells for native deformation and emit their mesh contracts."""

import argparse
import hashlib
import io
import json
import os
from pathlib import Path
import struct
import sys

if os.environ.get('PYTHONHASHSEED') != '0':
    env = os.environ.copy()
    env['PYTHONHASHSEED'] = '0'
    os.execve(sys.executable, [sys.executable] + sys.argv, env)

import numpy as np
from pyffi.formats.nif import NifFormat as N
from build_vehicle_onebody import load, parent_rigid_shapes, same_scene, scene_metrics, copy_vertex_data
from build_highwayman_bonnet import copy_properties
from car_driver_profiles import CAR_DRIVER_PROFILES
from build_vehicle_door_props import SPECS as DOORS

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT/'build/deformation_fleet_20260912'
SHELLS = {
    'patrol_car': ('PatrolCarBody', 'DrvDirtPatrolCarBody'),
    'highwayman': ('HighwaymanBody0', 'HighwaymanBody1', 'HighwaymanBody2', 'HighwaymanBody3', 'DrvDirtBody'),
    'corvega': ('CorvegaBodyBody', 'DrvDirtCorvegaBodyBody_Body'),
    'old_rusty_car': ('OldRustyCarBody', 'OldRustyCarDetail', 'DrvDirtOldRustyCarBody', 'DrvDirtOldRustyCarDetail'),
    'hotrod': ('HotrodPrimary', 'HotrodSecondary', 'DrvDirtHotrodPrimary_Body', 'DrvDirtHotrodSecondary_Body'),
    'death_car': ('DeathCarBody', 'DeathCarChrome', 'DeathCarTrim', 'DrvDirtDeathCarBody_Body'),
    'buggy': ('BuggyBodyFrame', 'BuggyBodyBase', 'DrvDirtBuggyBodyFrame', 'DrvDirtBuggyBodyBase'),
    'buggy_736': ('Type73607Body', 'Type73602Body', 'Type73603Chassis', 'Type73604Chassis', 'Type73605Chassis',
                  'DrvDirtType73607Body', 'DrvDirtType73602Body'),
    'formula': ('FormulaBody', 'DrvDirtFormulaBody'),
    'truck_flatbed': ('Body_CabBed', 'Body_Chassis', 'TruckFrontFenderInner', 'DrvDirtBody_CabBed_Body', 'DrvDirtBody_Chassis'),
    'truck_army': ('Body_CabBed', 'Body_Chassis', 'TruckArmyFrontFenderInner', 'DrvDirtBody_CabBed_Body', 'DrvDirtBody_Chassis'),
    'truck_fire': ('Body_CabBed', 'Body_Chassis', 'TruckFireFrontFenderInner', 'DrvDirtBody_CabBed_Body', 'DrvDirtBody_Chassis'),
    'golf_cart': ('GolfCartBody', 'DrvDirtGolfCartBody'),
}
MIN_FACE_AREA = .005


def usable_triangles(data, triangles):
    points = np.array([v.as_list() for v in data.vertices])
    indices = np.array(triangles)
    cross = np.cross(points[indices[:,1]]-points[indices[:,0]], points[indices[:,2]]-points[indices[:,0]])
    return [triangle for triangle, area in zip(triangles, np.linalg.norm(cross, axis=1)*.5) if area >= MIN_FACE_AREA]


def named(root):
    result = {}
    for block in root.tree():
        if isinstance(block, N.NiAVObject) and block.name:
            result.setdefault(block.name.decode(), []).append(block)
    return result


def one(names, name):
    values = names.get(name, [])
    if len(values) != 1:
        raise ValueError(f'{name}: expected one object, got {len(values)}')
    return values[0]


def shell_keys(names, vehicle):
    #dust twins join the shells once the dust pass has laid them
    return [key for key in SHELLS[vehicle]
            if not key.startswith('DrvDirt') or key in names or key+'_Body' in names]


def shell_shapes(root, vehicle):
    keys = tuple(key.encode() for key in SHELLS[vehicle])
    return [s for s in root.tree() if isinstance(s, N.NiTriShape)
            and any(s.name == key or s.name.startswith(key+b'_') for key in keys)]


def isolate_shell_shaders(model, vehicle):
    root = model.roots[0]
    owners = {}
    for shape in root.tree():
        if isinstance(shape, N.NiGeometry):
            for prop in shape.properties:
                if isinstance(prop, N.BSShaderPPLightingProperty):
                    owners.setdefault(id(prop), []).append(shape.name.decode())
    repaired = []
    for shape in shell_shapes(root, vehicle):
        if any(len(owners[id(p)]) > 1 for p in shape.properties if isinstance(p, N.BSShaderPPLightingProperty)):
            assert not shape.skin_instance
            before = shape.get_hash()
            #native render passes cache the geometry pointer in the shader; each split part needs its own
            copy_properties(shape, shape, model)
            assert shape.get_hash() == before
            repaired.append(shape.name.decode())
    if repaired:
        print(vehicle, 'private shaders', repaired, flush=True)


def prepare(model, vehicle):
    root = model.roots[0]
    names = named(root)
    source = [one(names, key if key in names else key+'_Body') for key in shell_keys(names, vehicle)]
    separating = any(s.skin_instance for s in source)
    before = scene_metrics(root) if separating else None
    untouched = [(s, s.get_hash()) for s in root.tree() if isinstance(s, N.NiTriShape) and s not in source] if separating else []
    collision = root.collision_object.get_hash()
    nodes = {name: values[0] for name, values in names.items() if isinstance(values[0], N.NiNode)}
    stage = N.NiNode()
    converted = []
    for shape in source:
        if not shape.skin_instance:
            continue
        if shape not in root.children or shape.controller or shape.collision_object:
            raise ValueError(f'{shape.name!r}: unsupported skin owner')
        converted.append(shape.name.decode())
        copy_properties(shape, shape, model)
        root.remove_child(shape)
        stage.add_child(shape)
    if converted:
        parent_rigid_shapes(stage, nodes)
    assert root.collision_object.get_hash() == collision
    assert all(s.get_hash() == previous for s, previous in untouched), 'unrelated geometry/property changed'
    if separating:
        assert same_scene(before, scene_metrics(root)), 'closed surface changed during rigid separation'
    names = named(root)
    parts = [one(names, key+'_Body' if key+'_Body' in names else key) for key in shell_keys(names, vehicle)]
    assert 0 < len(parts) <= 8
    for part in parts:
        assert not part.skin_instance and not part.controller and not part.collision_object
        assert part in nodes['Body'].children
        d = part.data
        if vehicle != 'patrol_car':
            triangles = list(d.get_triangles())
            kept = usable_triangles(d, triangles)
            if len(kept) != len(triangles):
                used = sorted({v for triangle in kept for v in triangle})
                remap = {old: new for new, old in enumerate(used)}
                part.data = copy_vertex_data(d, used, [tuple(remap[v] for v in triangle) for triangle in kept])
                part.data.center.x, part.data.center.y, part.data.center.z = d.center.x, d.center.y, d.center.z
                part.data.radius = d.radius
                print(vehicle, part.name.decode(), 'removed sliver faces', len(triangles)-len(kept), flush=True)
                d = part.data
        assert 0 < d.num_vertices <= 32768 and 0 < d.num_triangles <= 65535
        assert d.num_uv_sets & 63 == 1
        assert len(d.normals) == len(d.bitangents) == len(d.tangents) == d.num_vertices
        d.keep_flags |= 0x1F
    isolate_shell_shaders(model, vehicle)
    return parts, converted


def export_part(part, path):
    d = part.data
    with path.open('wb') as stream:
        stream.write(struct.pack('<II4f', d.num_vertices, d.num_triangles, d.center.x, d.center.y, d.center.z, d.radius))
        for array in (d.vertices, d.normals, d.bitangents, d.tangents):
            for v in array:
                stream.write(struct.pack('<3f', v.x, v.y, v.z))
        for tri in d.get_triangles():
            stream.write(struct.pack('<3H', *tri))


def vec(value):
    return '{'+','.join(f'{x:.6f}f' for x in value)+'}'


def dent_row(r):
    parts = ','.join('{"'+p['name']+'",'+str(p['vertices'])+','+str(p['triangles'])+'}' for p in r['parts'])
    return '\t\t{0x%06X,"%s",%s,%s,{%s,%s},%u,%u,{%s}},' % (
        r['profile'], r['vehicle'], vec(r['offset']), vec(r['scale']), vec(r['lamps'][0]), vec(r['lamps'][1]),
        r['lamp_mask'], len(r['parts']), parts)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--install', action='store_true')
    parser.add_argument('vehicles', nargs='*', choices=tuple(SHELLS))
    args = parser.parse_args()
    WORK.mkdir(parents=True, exist_ok=True)
    reports = []
    for vehicle in args.vehicles or SHELLS:
        path = ROOT/f'mod/meshes/drivables/{vehicle}/{vehicle}_onebody.nif'
        raw = path.read_bytes()
        backup = WORK/'before'/path.relative_to(ROOT)
        backup.parent.mkdir(parents=True, exist_ok=True)
        if not backup.exists():
            backup.write_bytes(raw)
        model = load(path)
        present = named(model.roots[0])
        missing = [key for key in shell_keys(present, vehicle) if key not in present and key+'_Body' not in present]
        if missing:
            print(vehicle, 'shells not built yet, skipped:', missing, flush=True)
            continue
        parts, converted = prepare(model, vehicle)
        stream = io.BytesIO()
        model.write(stream)
        output = stream.getvalue()
        checked = N.Data()
        checked.read(io.BytesIO(output))
        again, conversions = prepare(checked, vehicle)
        assert not conversions
        repeat = io.BytesIO()
        checked.write(repeat)
        assert repeat.getvalue() == output, 'preparation must be idempotent'
        root = model.roots[0]
        transformed = []
        for part in parts:
            matrix = part.get_transform(root)
            transformed.append(np.array([(v*matrix).as_list() for v in part.data.vertices]))
        points = np.concatenate(transformed)
        lo, hi = points.min(axis=0), points.max(axis=0)
        ref_lo = np.array([-185.7, -91.6, 24.5])
        ref_hi = np.array([186.1, 83.5, 144.0])
        scale = (hi-lo)/(ref_hi-ref_lo)
        offset = (hi+lo)/2-(ref_hi+ref_lo)/2*scale
        if vehicle == 'patrol_car':
            offset, scale = np.zeros(3), np.ones(3)
        assert np.isfinite(scale).all() and (scale > .2).all() and (scale < 4).all()
        names = named(root)
        lamps, mask = [], 0
        for i, key in enumerate(('HeadlightL', 'HeadlightR')):
            if key in names:
                lamps.append(one(names, key).get_transform(root).get_translation().as_list())
                mask |= 1 << i
            else:
                lamps.append([0, 0, 0])
        profile = CAR_DRIVER_PROFILES[vehicle]['base_low'] if vehicle in CAR_DRIVER_PROFILES else (
            DOORS[vehicle]['profile'] if vehicle in DOORS else 0x000B14)
        records = []
        for index, part in enumerate(parts):
            binary = WORK/f'{vehicle}-{index}.bin'
            export_part(part, binary)
            records.append(dict(name=part.name.decode(), vertices=int(part.data.num_vertices), triangles=int(part.data.num_triangles),
                                binary=binary.name, transform=part.get_transform(root).as_list()))
        record = dict(vehicle=vehicle, profile=profile, parts=records, converted=converted,
                      offset=offset.tolist(), scale=scale.tolist(), minimum=lo.tolist(), maximum=hi.tolist(), lamps=lamps, lamp_mask=mask,
                      before_sha256=hashlib.sha256(raw).hexdigest(), after_sha256=hashlib.sha256(output).hexdigest())
        reports.append(record)
        if args.install and output != raw:
            temporary = path.with_suffix('.deformation.tmp')
            temporary.write_bytes(output)
            temporary.replace(path)
        print(vehicle, len(parts), 'parts;', sum(p['vertices'] for p in records), 'vertices;', 'split', converted, flush=True)
    (WORK/'profiles.json').write_text(json.dumps(reports, indent=2)+'\n')
    header_path = ROOT/'dynamics/GeneratedBodyDentProfiles.h'
    if args.vehicles and header_path.exists():
        #named vehicles refresh only their own rows of the shared header
        existing = header_path.read_text().split('\n')
        for r in reports:
            row = dent_row(r)
            prefix = '{0x%06X,' % r['profile']
            hits = [i for i, line in enumerate(existing) if line.lstrip().startswith(prefix)]
            if hits:
                existing[hits[0]] = row
            else:
                close = next(i for i, line in enumerate(existing) if line.strip() == '};')
                existing.insert(close, row)
        if args.install:
            header_path.write_text('\n'.join(existing))
        else:
            (WORK/'GeneratedBodyDentProfiles.h').write_text('\n'.join(existing))
        return
    lines = ['#pragma once', '', 'namespace BodyDent', '{', '\tinline constexpr Profile kProfiles[] = {']
    lines += [dent_row(r) for r in reports]
    lines += ['\t};', '}', '']
    header = '\n'.join(lines)
    (WORK/'GeneratedBodyDentProfiles.h').write_text(header)
    if args.install:
        (ROOT/'dynamics/GeneratedBodyDentProfiles.h').write_text(header)


if __name__ == '__main__':
    main()
