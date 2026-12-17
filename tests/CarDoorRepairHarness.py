#!/usr/bin/env python3
"""Check repaired car doors, detached geometry and scoped metadata generation."""

import re
import shutil
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))

from pyffi.formats.nif import NifFormat
import build_vehicle_door_props as props
from build_vehicle_onebody import load
from validate_car_door_repairs import validate
from fit_stock_glass import CARS
from split_truck_doors import prop_name, dust_twins


def check_props(vehicle):
    directory = ROOT / 'mod/meshes/drivables' / vehicle
    model = load(directory / f'{vehicle}_onebody.nif')
    collision_y = props.collision_lateral_bounds(model)
    metadata = []
    for side, (door, suffix) in enumerate(props.SIDES):
        hinge, pieces, points = props.door_parts(model, door)
        minimum = [min(p[a] for p in points) for a in range(3)]
        maximum = [max(p[a] for p in points) for a in range(3)]
        center = [(a+b)*.5 for a, b in zip(minimum, maximum)]
        hit_lo, hit_hi = [v-6 for v in minimum], [v+6 for v in maximum]
        if side:
            hit_lo[1] = min(hit_lo[1], collision_y[0]-2)
        else:
            hit_hi[1] = max(hit_hi[1], collision_y[1]+2)
        metadata.append(dict(hit_minimum=hit_lo, hit_maximum=hit_hi,
                             center_offset=[c-h for c, h in zip(center, hinge)]))
        prop = load(directory / f'{vehicle}_door_{suffix}.nif')
        actual = {s.name.decode(): s for s in prop.roots[0].tree() if isinstance(s, NifFormat.NiTriShape)}
        twins = dust_twins(model, door)
        names = {prop_name(vehicle, door, s.name.decode()): s for s in pieces}
        assert set(actual) == set(names) | {t.name.decode() for t, _ in twins}, (vehicle, door, sorted(actual))
        glass = [s for s in actual.values() if b'Glass' in s.name]
        assert len(glass) == 1, (vehicle, door, 'detached window count')
        if vehicle == 'highwayman':
            pane = 'HighwaymanGlassRight' if side else 'HighwaymanGlassLeft'
            assert glass[0].name.decode() == f'{pane}_{door}'
        if vehicle in CARS:
            pane = 'KitGlass_Right' if side else 'KitGlass_Left'
            assert glass[0].name.decode() == f'{pane}_{door}'
        else:
            assert glass[0].data.num_triangles == {'corvega': 17, 'highwayman': 408}[vehicle], 'detached window incomplete'
        for key, expected in names.items():
            found = actual[key]
            assert found.skin_instance is None and found.flags == expected.flags
            assert found.data.num_vertices == expected.data.num_vertices
            assert list(found.data.get_triangles()) == list(expected.data.get_triangles())
            assert tuple(p.get_hash() for p in found.properties) == tuple(p.get_hash() for p in expected.properties)
            for a, b in zip(expected.data.vertices, found.data.vertices):
                assert max(abs(getattr(a, axis)-center[i]-getattr(b, axis))
                           for i, axis in enumerate('xyz')) < .0001
            for a_set, b_set in zip(expected.data.uv_sets, found.data.uv_sets):
                assert [(v.u, v.v) for v in a_set] == [(v.u, v.v) for v in b_set]
        for twin, closed in twins:
            #dust rides the torn-off door, hidden until the car hands it its dust amount
            found = actual[twin.name.decode()]
            assert found.skin_instance is None and found.flags & 1
            assert list(found.data.get_triangles()) == list(twin.data.get_triangles())
            assert found.data.num_vertices == len(closed)
            assert max(abs(a[i]-center[i]-getattr(b, axis)) for a, b in zip(closed, found.data.vertices)
                       for i, axis in enumerate('xyz')) < .0001, (vehicle, twin.name, 'dust is not where it sits on the car')
            for a_set, b_set in zip(twin.data.uv_sets, found.data.uv_sets):
                assert [(v.u, v.v) for v in a_set] == [(v.u, v.v) for v in b_set]
        body = prop.roots[0].collision_object.body
        assert type(body) is NifFormat.bhkRigidBody and isinstance(body.shape, NifFormat.bhkBoxShape)
        assert body.mass == props.SPECS[vehicle]['mass']
        assert body.motion_system == 4 and body.quality_type == 3 and body.havok_col_filter.layer == 10
        for axis, a, b in zip('xyz', minimum, maximum):
            assert abs(getattr(body.shape.dimensions, axis)-(b-a)/14) < .0001
    row = next(line for line in props.OUTPUT_HEADER.read_text().splitlines()
               if f"{{0x{props.SPECS[vehicle]['profile']:06X}," in line)
    expected_row = props.profile_line(vehicle, metadata)
    actual_numbers = [float(v) for v in re.findall(r'(-?\d+\.\d+)f', row)]
    expected_numbers = [float(v) for v in re.findall(r'(-?\d+\.\d+)f', expected_row)]
    assert len(actual_numbers) == len(expected_numbers) == 18
    assert max(abs(a-b) for a, b in zip(actual_numbers, expected_numbers)) < .00011
    print(vehicle, 'detached panels/glass/dust, UVs, materials, collision and metadata PASS')
    return metadata


def scoped_header(metadata):
    original = props.OUTPUT_HEADER
    before = original.read_text()
    with tempfile.TemporaryDirectory(prefix='car-door-header-') as directory:
        try:
            props.OUTPUT_HEADER = Path(directory) / 'GeneratedDoorProfiles.h'
            shutil.copyfile(original, props.OUTPUT_HEADER)
            props.write_header({'highwayman': metadata['highwayman']})
            assert props.OUTPUT_HEADER.read_text() == before
            metadata['highwayman'][0]['hit_minimum'][0] -= 1
            props.write_header({'highwayman': metadata['highwayman']})
            after = props.OUTPUT_HEADER.read_text()
            changed = [(a, b) for a, b in zip(before.splitlines(), after.splitlines()) if a != b]
            assert len(changed) == 1 and all('{0x000B03,' in line for line in changed[0])
        finally:
            props.OUTPUT_HEADER = original
    print('partial metadata rebuild preserves every other fleet row PASS')


if __name__ == '__main__':
    metadata = {}
    for vehicle in ('highwayman', 'corvega'):
        validate(vehicle)
        metadata[vehicle] = check_props(vehicle)
    for vehicle in CARS:
        check_props(vehicle)
    scoped_header(metadata)
