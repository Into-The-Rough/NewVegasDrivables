#!/usr/bin/env python3
"""Offline regression checks for the flatbed's complete cab-door cut."""

import argparse
import math
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))

from pyffi.formats.nif import NifFormat
from build_vehicle_door_props import door_parts, collision_lateral_bounds
from build_vehicle_onebody import load
from prepare_deformation_fleet import SHELLS
from split_truck_doors import MODEL, VEHICLE_PARTS, preserved_state, validate, owned_triangles, prop_name, dust_twins


def crossings(owned, x, z, side):
    found = []
    for owner, triangles in owned.items():
        for a, b, c in triangles:
            d = (b[2]-c[2])*(a[0]-c[0]) + (c[0]-b[0])*(a[2]-c[2])
            if abs(d) < 1e-7:
                continue
            u = ((b[2]-c[2])*(x-c[0]) + (c[0]-b[0])*(z-c[2])) / d
            v = ((c[2]-a[2])*(x-c[0]) + (a[0]-c[0])*(z-c[2])) / d
            if min(u, v, 1-u-v) < -1e-5:
                continue
            y = u*a[1] + v*b[1] + (1-u-v)*c[1]
            if side*y > 80:
                found.append((y, owner))
    return found


def shipped_form(model):
    #the deformation shells ship as rigid parts under their door nodes, the rest stay skinned
    shapes = {s.name.decode(): s for s in model.roots[0].tree() if isinstance(s, NifFormat.NiTriShape)}
    for key in VEHICLE_PARTS['truck_flatbed']:
        if key in SHELLS['truck_flatbed']:
            assert key not in shapes and all(f'{key}_{o}' in shapes for o in ('Body', 'DoorFL', 'DoorFR')), key
        else:
            assert shapes[key].skin_instance, key
    print('shells ship as rigid door parts, other cut shapes stay skinned PASS')


def aperture(model):
    shapes = {s.name.decode(): s for s in model.roots[0].tree() if isinstance(s, NifFormat.NiTriShape)}
    owned = owned_triangles(shapes, 'Body_CabBed')
    for side, owner in ((1, 'DoorFL'), (-1, 'DoorFR')):
        #rear sliver, outer panel, inner lining and upper window rail
        for x, z in ((65, 150), (80, 150), (100, 150), (130, 150), (100, 225)):
            hits = crossings(owned, x, z, side)
            assert hits and all(o == owner for _, o in hits), (x, z, side, hits)
            if z == 150:
                assert any(90 < abs(y) < 100 for y, _ in hits), 'missing inner lining'
                assert any(abs(y) > 103 for y, _ in hits), 'missing outer panel'
        for x, z in ((57, 150), (100, 234), (140, 100)):
            hits = crossings(owned, x, z, side)
            assert hits and all(o == 'Body' for _, o in hits), ('fixed cab/fender', x, z, side, hits)
    print('both apertures: rear edge, inner/outer skins and window rails move; cab and fender stay fixed PASS')


def props(model):
    header = (ROOT / 'drivables/GeneratedDoorProfiles.h').read_text()
    record = next(line for line in header.splitlines() if '{0x000AFE,' in line)
    values = [float(v) for v in re.findall(r'(-?\d+\.\d+)f', record)]
    assert len(values) == 18
    collision_y = collision_lateral_bounds(model)
    for index, (door, suffix) in enumerate((('DoorFL', 'left'), ('DoorFR', 'right'))):
        hinge, expected, points = door_parts(model, door)
        minimum = [min(p[a] for p in points) for a in range(3)]
        maximum = [max(p[a] for p in points) for a in range(3)]
        center = [(lo+hi)*.5 for lo, hi in zip(minimum, maximum)]
        hit_lo, hit_hi = [v-6 for v in minimum], [v+6 for v in maximum]
        if index:
            hit_lo[1] = min(hit_lo[1], collision_y[0]-2)
        else:
            hit_hi[1] = max(hit_hi[1], collision_y[1]+2)
        wanted = hit_lo + hit_hi + [c-h for c, h in zip(center, hinge)]
        assert max(abs(a-b) for a, b in zip(wanted, values[index*9:index*9+9])) < .00011
        prop = load(MODEL.parent / f'truck_flatbed_door_{suffix}.nif')
        actual = {s.name.decode(): s for s in prop.roots[0].tree() if isinstance(s, NifFormat.NiTriShape)}
        twins = dust_twins(model, door)
        names = {prop_name('truck_flatbed', door, s.name.decode()): s for s in expected}
        assert set(actual) == set(names) | {t.name.decode() for t, _ in twins}, (door, sorted(actual))
        for key, source in names.items():
            target = actual[key]
            assert target.data.num_vertices == source.data.num_vertices and target.skin_instance is None
            assert list(target.data.get_triangles()) == list(source.data.get_triangles())
            for a, b in zip(source.data.vertices, target.data.vertices):
                assert max(abs(getattr(a, axis)-getattr(b, axis)-center[i])
                           for i, axis in enumerate('xyz')) < .0001
        for twin, closed in twins:
            #dust rides the torn-off door, hidden until the car hands it its dust amount
            target = actual[twin.name.decode()]
            assert target.skin_instance is None and target.flags & 1
            assert list(target.data.get_triangles()) == list(twin.data.get_triangles())
            assert target.data.num_vertices == len(closed)
            for a, b in zip(closed, target.data.vertices):
                assert max(abs(a[i]-getattr(b, axis)-center[i]) for i, axis in enumerate('xyz')) < .0001, \
                    (twin.name, 'dust is not where it sits on the car')
        body = prop.roots[0].collision_object.body
        assert type(body) is NifFormat.bhkRigidBody and isinstance(body.shape, NifFormat.bhkBoxShape)
        assert body.motion_system == 4 and body.quality_type == 3 and body.havok_col_filter.layer == 10
        assert body.mass == 85
        for axis, lo, hi in zip('xyz', minimum, maximum):
            assert math.isclose(getattr(body.shape.dimensions, axis), (hi-lo)/14, abs_tol=.0001)
    print('both break-off props: exact moving geometry and dust, hit regions, recentering and collision bounds PASS')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--onebody', type=Path, default=MODEL)
    parser.add_argument('--baseline', type=Path)
    parser.add_argument('--props', action='store_true')
    args = parser.parse_args()
    model = load(args.onebody)
    if args.onebody == MODEL:
        shipped_form(model)
    aperture(model)
    validate(args.onebody)
    if args.baseline:
        before, after = preserved_state(load(args.baseline)), preserved_state(model)
        assert before == after, 'unrelated truck state changed'
        print('all other geometry, materials, node transforms and hull collision unchanged PASS')
    if args.props:
        props(model)
