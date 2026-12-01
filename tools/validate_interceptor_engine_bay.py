"""Check exposed-bay coverage, bonnet clearance and wheel/pedal clearance."""
import json
from pathlib import Path

import numpy as np
from pyffi.formats.nif import NifFormat as N
from build_vehicle_onebody import load
from validate_desoto import ray_hits
from author_vehicle_doors import welded_components, component_bounds

ROOT = Path(__file__).resolve().parents[1]


def coordinates(shape, root):
    return np.array([(v * shape.get_transform(root)).as_tuple() for v in shape.data.vertices])


def validate():
    model = load(ROOT / 'mod/meshes/drivables/interceptor/interceptor_onebody.nif')
    root = model.roots[0]
    nodes = {n.name: n for n in root.tree() if getattr(n, 'name', b'')}
    shape = nodes[b'InterceptorBayShell']
    assert shape in nodes[b'Body'].children and shape.skin_instance is None
    assert not shape.flags & 1 and shape.controller is None
    assert not any(isinstance(p, N.NiAlphaProperty) for p in shape.properties)
    v = coordinates(shape, root)
    faces = v[np.array(list(shape.data.get_triangles()))]
    cross = np.cross(faces[:, 1] - faces[:, 0], faces[:, 2] - faces[:, 0])
    assert np.isfinite(v).all() and np.linalg.norm(cross, axis=1).min() > 1e-5
    normals = np.array([n.as_tuple() for n in shape.data.normals])
    for i, t in enumerate(shape.data.get_triangles()):
        assert (normals[list(t)] @ cross[i]).min() > 0, 'bay normal/winding mismatch'
    assert np.max(np.linalg.norm(v - np.array(shape.data.center.as_tuple()), axis=1)) <= shape.data.radius + .001
    counts = dict(floor=0, firewall=0, wings=0, bonnet=0)
    for x in np.linspace(70, 189, 32):
        for y in np.linspace(-57, 57, 25):
            hits = ray_hits(faces, np.array((x, y, 100)), np.array((0, 0, -1)))
            assert len(hits) and hits.min() < 71, ('gap to ground', x, y)
            counts['floor'] += 1
    for z in np.linspace(35, 80, 10):
        for y in np.linspace(-43, 43, 13):
            hits = ray_hits(faces, np.array((95, y, z)), np.array((-1, 0, 0)))
            assert len(hits) and hits.min() < 29, ('gap towards cabin', y, z)
            counts['firewall'] += 1
    for side in (-1, 1):
        for x in np.linspace(90, 185, 20):
            for z in np.linspace(49, 66, 8):
                hits = ray_hits(faces, np.array((x, 0, z)), np.array((0, side, 0)))
                assert len(hits) and hits.min() < 47, ('inner wing gap', x, z, side)
                counts['wings'] += 1
    exterior = []
    for name in (b'InterceptorExterior', b'InterceptorExterior_Hood'):
        s = nodes[name]; points = coordinates(s, root)
        exterior.extend(points[np.array(list(s.data.get_triangles()))])
    exterior = np.array(exterior)
    exterior = exterior[(exterior[:, :, 0].max(axis=1) >= 67) & (exterior[:, :, 0].min(axis=1) <= 193)]
    samples = np.unique(np.concatenate((v, faces.mean(axis=1))), axis=0)
    for vertex in samples:
        heights = 150 - ray_hits(exterior, np.array((vertex[0], vertex[1], 150)), np.array((0, 0, -1)))
        heights = heights[(heights > 65) & (heights < 95)]
        if len(heights):
            assert vertex[2] < heights.max() - .15, ('bay through bonnet/fender', vertex, heights.max())
            counts['bonnet'] += 1
    wheel_clearance = 1000
    for side in ('FL', 'FR'):
        wheel = nodes[('Wheel' + side).encode()]
        pivot = np.array(wheel.get_transform(root).get_scale_rotation_translation()[2].as_tuple())
        points = coordinates(nodes[('Wheel' + side + 'Tyres').encode()], root) - pivot
        for angle in np.linspace(-40, 40, 17):
            a = np.deg2rad(angle)
            rotated = points @ np.array(((np.cos(a), np.sin(a), 0), (-np.sin(a), np.cos(a), 0), (0, 0, 1))) + pivot
            clearance = np.abs(rotated[:, 1]).min() - 45.8
            assert clearance > 0, ('wheel cuts inner wing', side, angle, clearance)
            wheel_clearance = min(wheel_clearance, float(clearance))
    interior = nodes[b'InterceptorInterior']; pedal_clearance = 1000; pedals = 0
    for indices in welded_components(interior):
        low, high = component_bounds(interior, indices)
        if low[0] > 60 and high[0] < 83 and high[2] < 45:
            indices = {i for j in indices for i in list(interior.data.get_triangles())[j]}
            for index in indices:
                point = np.array(interior.data.vertices[index].as_tuple())
                hits = ray_hits(faces, point, np.array((1, 0, 0)))
                assert len(hits) and hits.min() > .5, ('firewall clips pedal', point)
                pedal_clearance = min(pedal_clearance, float(hits.min())); pedals += 1
    assert pedals > 0
    report = dict(passed=True, triangles=len(faces), probes=counts,
                  wheel_clearance_at_40_degrees=wheel_clearance, pedal_clearance=pedal_clearance,
                  pedal_vertices=pedals, minimum=v.min(axis=0).tolist(), maximum=v.max(axis=0).tolist())
    (ROOT / 'assets/work/interceptor/engine_bay_validation.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    validate()
