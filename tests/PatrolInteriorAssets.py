"""Check cabin support, door clearance and preserved serialized patrol-car content."""

import argparse
from pathlib import Path
import sys
import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'tools'))
from build_patrol_interior import N, load, MODEL, SEATS, seats, without_seats
from OldRustyInteriorAssets import points, support_height


def check(path, baseline=None):
    root = load(path).roots[0]
    found = seats(root, SEATS)
    assert len(found) == 2 and {s.name.decode() for s in found} == set(SEATS)
    if baseline:
        assert without_seats(root, SEATS) == without_seats(load(baseline).roots[0], SEATS)
    body = next((n for n in root.tree() if isinstance(n, N.NiNode) and n.name == b'Body'), root)
    geometry = [n for n in root.tree() if isinstance(n, N.NiGeometry)]
    for seat in found:
        assert seat in body.children and not seat.skin_instance and not seat.controller and not seat.collision_object
        assert not seat.flags & 1
        data = seat.data
        shader = next(p for p in seat.properties if isinstance(p, N.BSShaderPPLightingProperty))
        assert not shader.shader_flags.sf_skinned
        assert sum(any(p is shader for p in s.properties) for s in geometry) == 1
        v = points(seat, root)
        assert np.isfinite(v).all() and v[:,2].min() >= 38.99 and v[:,2].max() < 90
        normals = np.array([n.as_list() for n in data.normals])
        assert np.isfinite(normals).all() and np.allclose(np.linalg.norm(normals, axis=1), 1, atol=1e-4)
        local = np.array([p.as_list() for p in data.vertices])
        assert np.linalg.norm(local-np.array(data.center.as_list()), axis=1).max() <= data.radius+1e-4
        targets = [(4.842763,32,56.8496),(-15.5,-32,56.8496)] if seat.name.endswith(b'Front') else [(-85.5,32,56.8496),(-85.5,-32,56.8496)]
        for point in targets:
            height = support_height(v, data.get_triangles(), point)
            assert 4 < point[2]-height < 9, (seat.name, point, height)
            print(seat.name.decode(), 'pelvis', point, 'cushion', round(height, 2))
        if seat.name.endswith(b'Rear'):
            assert v[:,0].min() > -104 and np.abs(v[:,1]).max() < 49
    door = next((n for n in geometry if n.name == b'PatrolDoorPanel'), None)
    if door:
        v = points(door, root)
        hinge_node = next(n for n in root.tree() if getattr(n,'name',b'') == b'DoorFL')
        hinge = np.array(hinge_node.get_transform(root).as_list()[3][:3])
        front = points(next(s for s in found if s.name.endswith(b'Front')), root)
        v = v[(v[:,2] >= front[:,2].min()) & (v[:,2] <= front[:,2].max())]
        assert len(v)
        margin = v[:,1].min()-front[:,1].max()
        assert margin > 1, margin
        for angle in range(0,91,5):
            a = np.deg2rad(-angle)
            rotation = np.array([[np.cos(a),-np.sin(a),0],[np.sin(a),np.cos(a),0],[0,0,1]])
            swung = (v-hinge)@rotation.T+hinge
            assert swung[:,1].min()-front[:,1].max() > 1, angle
        print('driver door 0..90 degrees clear; closed margin', round(margin,2))
    print(path.name, 'PASS: seat support, private shaders, rigid ownership, bounds and original content')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--model', type=Path, default=MODEL)
    parser.add_argument('--baseline', type=Path)
    args = parser.parse_args()
    check(args.model, args.baseline)
