"""Check Corvega controls, native render properties and preserved cabin content."""

import argparse
from pathlib import Path
import sys

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT/'tools'))
from build_corvega_controls import PARTS
from build_old_rusty_interior import N, load, without_seats
from car_driver_profiles import CAR_DRIVER_PROFILES
from OldRustyInteriorAssets import points, support_height


def check(path, baseline):
    root = load(path).roots[0]
    old = load(baseline).roots[0] if baseline else None
    if old:
        assert without_seats(root, PARTS) == without_seats(old, PARTS), 'car geometry, rig or collision changed'
    shapes = [n for n in root.tree() if isinstance(n, N.NiGeometry)]
    controls = [n for n in shapes if n.name.decode() in PARTS]
    assert len(controls) == len(PARTS) and {n.name.decode() for n in controls} == set(PARTS)
    body = next((n for n in root.tree() if isinstance(n, N.NiNode) and n.name == b'Body'), root)
    for shape in controls:
        assert shape in body.children and not shape.skin_instance and not shape.controller and not shape.collision_object
        assert not shape.flags & 1
        shader = next(p for p in shape.properties if isinstance(p, N.BSShaderPPLightingProperty))
        assert not shader.shader_flags.sf_skinned
        assert sum(any(p is shader for p in s.properties) for s in shapes) == 1
        for texture in shader.texture_set.textures:
            if texture:
                assert (ROOT/'mod'/texture.decode().replace('\\', '/')).is_file(), texture
        data = shape.data
        assert data.num_triangles == PARTS[shape.name.decode()][3]
        v = points(shape, root)
        assert np.isfinite(v).all()
        assert np.all(v.min(0) >= (40, -65, 20)) and np.all(v.max(0) <= (85, 65, 84)), (shape.name, v.min(0), v.max(0))
        normals = np.array([n.as_list() for n in data.normals])
        assert np.isfinite(normals).all() and np.allclose(np.linalg.norm(normals, axis=1), 1, atol=1e-4)
        local = np.array([p.as_list() for p in data.vertices])
        assert np.linalg.norm(local-np.array(data.center.as_list()), axis=1).max() <= data.radius+1e-4
    pedals = next(n for n in controls if n.name == b'CorvegaPedals')
    v, t = points(pedals, root), list(pedals.data.get_triangles())
    for point in CAR_DRIVER_PROFILES['corvega']['pedals'].values():
        height = support_height(v, t, np.array(point)+(0, 0, 5))
        assert 0 <= point[2]-height < 1, (point, height)
    print('PASS', path.name, 'rigid controls, private shaders, textures, cabin bounds, pedal contacts and preserved car')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--baseline', type=Path)
    args = parser.parse_args()
    for name in ('corvega.nif', 'corvega_onebody.nif', 'corvega_hulk.nif'):
        check(ROOT/'mod/meshes/drivables/corvega'/name, args.baseline/name if args.baseline else None)
