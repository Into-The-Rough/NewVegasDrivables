"""Check the Flatbed cab fit and preserve its original bodywork and rig."""

import argparse
from pathlib import Path
import sys

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT/'tools'))
from build_flatbed_controls import PARTS
from build_old_rusty_interior import N, load, without_seats
from car_driver_profiles import CAR_DRIVER_PROFILES
from OldRustyInteriorAssets import points, support_height


def check(path, baseline):
    root, old = load(path).roots[0], load(baseline).roots[0]
    names = set(PARTS) | {'TruckSeatFront'}
    assert without_seats(root, names) == without_seats(old, names), 'original truck changed'
    shapes = [n for n in root.tree() if isinstance(n, N.NiGeometry)]
    cabin = [n for n in shapes if n.name.decode() in names]
    assert len(cabin) == len(names)
    owner = next((n for n in root.tree() if isinstance(n, N.NiNode) and n.name == b'Body'), root)
    for shape in cabin:
        assert shape in owner.children and not shape.skin_instance and not shape.controller
        assert not shape.collision_object and not shape.flags & 1
        shader = next(p for p in shape.properties if isinstance(p, N.BSShaderPPLightingProperty))
        assert not shader.shader_flags.sf_skinned
        assert sum(any(p is shader for p in s.properties) for s in shapes) == 1
        for texture in shader.texture_set.textures:
            if texture and shape.name.decode() in PARTS:
                assert (ROOT/'mod'/texture.decode().replace('\\', '/')).is_file(), texture
        data = shape.data
        vertices = points(shape, root)
        assert np.isfinite(vertices).all()
        assert np.all(vertices.min(0) >= (65, -83, 137))
        assert np.all(vertices.max(0) <= (191, 83, 204))
        normals = np.array([n.as_list() for n in data.normals])
        assert np.allclose(np.linalg.norm(normals, axis=1), 1, atol=1e-4)
        local = np.array([v.as_list() for v in data.vertices])
        assert np.linalg.norm(local-np.array(data.center.as_list()), axis=1).max() <= data.radius+1e-4
        if shape.name.decode() in PARTS:
            assert data.num_triangles == PARTS[shape.name.decode()][3]
    seat = next(n for n in cabin if n.name == b'TruckSeatFront')
    v, t = points(seat, root), list(seat.data.get_triangles())
    assert abs(v[:, 2].min()-137.3) < .001
    for x, y in ((109.343, 55), (105, -55)):
        height = support_height(v, t, (x, y, 166.85))
        assert 4 < 166.85-height < 10, (x, y, height)
    pedals = next(n for n in cabin if n.name == b'TruckPedals')
    v, t = points(pedals, root), list(pedals.data.get_triangles())
    for point in CAR_DRIVER_PROFILES['truck_flatbed']['pedals'].values():
        height = support_height(v, t, np.array(point)+(0, 0, 5))
        assert 0 <= point[2]-height < 1, (point, height)
    print('PASS', path.name, 'supported bench, controls, private shaders and preserved original truck')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--baseline', type=Path, required=True)
    args = parser.parse_args()
    folder = ROOT/'mod/meshes/drivables/truck_flatbed'
    for name in ('truck_flatbed.nif', 'truck_flatbed_onebody.nif', 'truck_flatbed_hulk.nif'):
        check(folder/name, args.baseline/name)
