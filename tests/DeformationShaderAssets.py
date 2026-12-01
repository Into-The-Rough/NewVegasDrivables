"""Check the native per-geometry shader ownership contract on converted shells."""

import argparse
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'tools'))
from prepare_deformation_fleet import N, ROOT, SHELLS, load, shell_shapes


def check(path, vehicle, before=None):
    root = load(path).roots[0]
    if before:
        old = load(before).roots[0]
        assert old.get_hash() == root.get_hash(), f'{vehicle}: scene content changed'
        def skin_targets(node):
            return [(s.name, s.skin_instance.skeleton_root.name,
                     tuple(b.name for b in s.skin_instance.bones))
                    for s in node.tree() if isinstance(s, N.NiGeometry) and s.skin_instance]
        assert skin_targets(old) == skin_targets(root), f'{vehicle}: skin bone links changed'
    selected = set(shell_shapes(root, vehicle))
    owners = {}
    for shape in root.tree():
        if isinstance(shape, N.NiGeometry):
            for shader in shape.properties:
                if isinstance(shader, N.BSShaderPPLightingProperty):
                    owners.setdefault(id(shader), []).append(shape)
    for shapes in owners.values():
        if any(shape in selected for shape in shapes):
            assert len(shapes) == 1, f'{vehicle}: shared render-pass cache: {[s.name.decode() for s in shapes]}'
    print(vehicle, len(selected), 'shell/door shapes: private shader ownership PASS', flush=True)


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--highwayman', type=Path)
    parser.add_argument('--baseline', type=Path)
    args = parser.parse_args()
    if args.highwayman:
        check(args.highwayman, 'highwayman')
    else:
        for vehicle in SHELLS:
            relative = Path(f'mod/meshes/drivables/{vehicle}/{vehicle}_onebody.nif')
            check(ROOT/relative, vehicle, args.baseline/relative if args.baseline else None)
        if args.baseline:
            print('PASS: all scene content, geometry, collision and skin bone links unchanged')
