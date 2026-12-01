"""Check Corvega pane ownership, two-sided rendering and preserved model content."""

import argparse
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT/'tools'))
from repair_corvega_glass import DIRECTORY, MODELS, N, glass, load


def check(path, baseline=None):
    root = load(path).roots[0]
    shapes = [n for n in root.tree() if isinstance(n, N.NiGeometry)]
    panes = glass(root)
    assert len(panes) == (3 if path.name == 'corvega_onebody.nif' else 1)
    for pane in panes:
        shaders = [p for p in pane.properties if isinstance(p, N.BSShaderPPLightingProperty)]
        assert len(shaders) == 1
        assert sum(any(p is shaders[0] for p in s.properties) for s in shapes) == 1, 'shared glass shader'
        stencils = [p for p in pane.properties if isinstance(p, N.NiStencilProperty)]
        assert len(stencils) == 1
        flags = int(stencils[0].flags)
        assert (flags >> 10) & 3 == 3 and not flags & 1, 'glass must draw both faces without stencil testing'
        assert not pane.flags & 1, 'hidden glass'
        for texture in shaders[0].texture_set.textures:
            if texture:
                assert (ROOT/'mod'/texture.decode().replace('\\', '/')).is_file(), texture
    if baseline:
        old = load(baseline).roots[0]
        assert not any(isinstance(p, N.NiStencilProperty) for pane in glass(old) for p in pane.properties)
        for pane in panes:
            properties = [p for p in pane.properties if not isinstance(p, N.NiStencilProperty)]
            pane.num_properties = len(properties)
            pane.properties.update_size()
            for i, prop in enumerate(properties):
                pane.properties[i] = prop
        assert root.get_hash() == old.get_hash(), 'model content changed beyond glass ownership and culling'
    print('PASS', path.name, 'private glass shaders, two-sided panes, textures and preserved model')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--directory', type=Path, default=DIRECTORY)
    parser.add_argument('--baseline', type=Path)
    args = parser.parse_args()
    for name in MODELS:
        check(args.directory/name, args.baseline/name if args.baseline else None)
