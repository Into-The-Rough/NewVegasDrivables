"""Check cockpit visibility, pilot contact and preservation in the exported NIFs."""
import argparse
from collections import Counter
import json
from pathlib import Path

import numpy as np
from build_vertibird_onebody import load, find
from build_hoverbike_rider_kf import SKELETON
from validate_motorcycle_rider_kf import animation_pose
from validate_fighter_jet import validate_cockpit
from view_audit_report import first_hit, nearest
from pyffi.formats.nif import NifFormat as N

ROOT = Path(__file__).resolve().parents[1]
MODELS = ROOT / 'mod/meshes/drivables/fighter_jet'


def triangles(shape, root):
    matrix = shape.get_transform(root)
    points = np.array([(p * matrix).as_list() for p in shape.data.vertices])
    return points[np.array(list(shape.data.get_triangles()))]


def ledger(tris):
    result = Counter()
    for tri in tris:
        points = [tuple(float(x) for x in p) for p in np.asarray(tri, dtype=np.float32)]
        result[min(tuple(points[i:] + points[:i]) for i in range(3))] += 1
    return result


def preserve(before, after):
    assert before.collision_object.get_hash() == after.collision_object.get_hash(), 'flight collision changed'
    for node in before.tree():
        if isinstance(node, N.NiTriBasedGeom) and node.name.startswith(b'PlaneMesh_'):
            current = find(after, node.name.decode())
            if node.name == b'PlaneMesh_cockpit':
                assert current.data.get_hash() == node.data.get_hash(), 'lining geometry changed'
            elif node.name != b'PlaneMesh_body':
                assert current.get_hash() == node.get_hash(), node.name
    from build_fighter_jet import SOURCE, LIFT
    from build_small_plane import components
    donor = load(SOURCE).roots[0].children[0]
    labels = components(donor)
    faces = np.array(list(donor.data.get_triangles()))
    selected = faces[np.array([labels[int(t[0])] in (11, 18) for t in faces])]
    points = np.array([p.as_list() for p in donor.data.vertices])
    points = points @ np.array([[0, -1, 0], [1, 0, 0], [0, 0, 1]]) + (0, 0, LIFT)
    old = ledger(triangles(find(before, 'PlaneMesh_body'), before))
    new = ledger(triangles(find(after, 'PlaneMesh_body'), after))
    removed = np.array(list((old - new).elements()))
    expected = points[selected]
    assert not new - old and len(removed) == len(expected) == 86, 'unexpected body surface change'
    distances = np.minimum.reduce([np.linalg.norm(removed[:, None] - np.roll(expected, i, axis=1)[None],
                                                  axis=3).max(axis=2) for i in range(3)])
    matches = distances.argmin(axis=1)
    assert len(set(matches)) == 86 and distances.min(axis=1).max() < .0001, (
        'removed surfaces do not match the donor panel and sight', distances.min(axis=1).max())
    for name in ('PlaneSeat', 'PlaneCamera', 'ProjectileNode', 'PlaneExit'):
        assert find(before, name).get_transform().get_hash() == find(after, name).get_transform().get_hash(), name


def validate(root):
    station = find(root, 'FighterCockpit')
    assert station is not None and find(root, 'PlaneYoke') is None
    eye = np.array(find(root, 'PlaneCamera').translation.as_list())
    validate_cockpit(root, eye)
    hidden = {id(s) for n in root.tree() if isinstance(n, N.NiNode) and n.flags & 1 for s in n.tree()}
    surfaces = []
    shaders = set()
    for shape in root.tree():
        if not isinstance(shape, N.NiTriBasedGeom):
            continue
        normals = np.array([n.as_list() for n in shape.data.normals])
        assert np.isfinite(normals).all() and np.allclose(np.linalg.norm(normals, axis=1), 1, atol=.02), shape.name
        tris = triangles(shape, root)
        assert np.isfinite(tris).all(), shape.name
        if shape in list(station.tree()):
            cross = np.cross(tris[:, 1] - tris[:, 0], tris[:, 2] - tris[:, 0])
            assert np.linalg.norm(cross, axis=1).min() > 1e-8, ('degenerate face', shape.name)
            assert shape.controller is None and shape.collision_object is None, shape.name
        for prop in shape.properties:
            if isinstance(prop, (N.BSShaderPPLightingProperty, N.BSShaderNoLightingProperty)):
                assert id(prop) not in shaders, ('shared render pass', shape.name)
                shaders.add(id(prop))
        if shape.flags & 1 or id(shape) in hidden or shape.name == b'PlaneMesh_glass':
            continue
        front = (np.cross(tris[:, 1] - tris[:, 0], tris[:, 2] - tris[:, 0]) * (eye - tris[:, 0])).sum(1) > 0
        surfaces.append((shape.name.decode(), tris[front]))
    samples = 0
    for name in ('Speed', 'Height', 'Heading', 'Climb'):
        face = find(root, 'PlaneFace' + name)
        matrix = face.get_transform(root)
        for y, z in [(0, 0), (3, .1), (-3, .1), (.1, 3), (.1, -3),
                     (3.1, 2.7), (-3.1, 2.7), (2.8, -3.2), (-2.8, -3.2)]:
            local = N.Vector3()
            local.y, local.z = y, z
            target = np.array((local * matrix).as_list())
            direction = target - eye
            direction /= np.linalg.norm(direction)
            hits = [(depth, label) for label, tris in surfaces
                    if (depth := first_hit(eye, direction, tris)) is not None]
            assert hits, ('unseen dial', name)
            closest = min(hits)[1]
            assert closest in ('PlaneFace' + name, 'PlaneNeedleDay' + name, 'PlaneDialHub' + name), (name, y, z, closest)
            samples += 1
        pivot = find(root, 'PlaneDial' + name)
        assert pivot.controller is None
        assert find(root, 'PlaneNeedleDay' + name) in list(pivot.children)
        assert find(root, 'PlaneNeedleNight' + name) in list(pivot.children)
        assert find(root, 'PlaneNeedleNight' + name).flags & 1
        assert not find(root, 'PlaneNeedleDay' + name).flags & 1
    pose = animation_pose(load(SKELETON), load(ROOT / 'mod/meshes/characters/_male/idleanims/drivables/SpecialIdle_DrvSmallPlanePilot.kf').roots[0])
    seat = np.array(find(root, 'PlaneSeat').translation.as_list())
    contacts = {}
    for side, grip in [('L', 'FighterThrottleGrip'), ('R', 'FighterStickGrip')]:
        finger = np.array(pose(f'Bip01 {side} Finger1'.encode())[1]) * [-1, -1, 1] + seat
        distance = nearest(finger, triangles(find(root, grip), root))
        assert distance < 2.3, (grip, distance)
        contacts[side] = distance
    count = sum(s.data.num_triangles for s in station.tree() if isinstance(s, N.NiTriBasedGeom))
    assert count < 12000, count
    return dict(instrument_sightlines=samples, grip_surface_distance=contacts, station_triangles=count)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--before', type=Path)
    args = parser.parse_args()
    reports = {}
    for filename in ('fighter_jet_onebody.nif', 'fighter_jet_wreck.nif'):
        root = load(MODELS / filename).roots[0]
        reports[filename] = validate(root)
        if args.before:
            preserve(load(args.before / filename).roots[0], root)
    print(json.dumps(reports, indent=2))
    print('PASS fighter cockpit: instrument visibility, look-around enclosure, native pilot contacts, lighting nodes and geometry')


if __name__ == '__main__':
    main()
