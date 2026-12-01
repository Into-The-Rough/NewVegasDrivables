"""Give each Corvega glass section its own shader and draw both faces."""

import argparse
import io
from pathlib import Path

from build_vehicle_onebody import load
from build_highwayman_bonnet import copy_properties
from make_esp import write_atomic
from pyffi.formats.nif import NifFormat as N

ROOT = Path(__file__).resolve().parents[1]
DIRECTORY = ROOT/'mod/meshes/drivables/corvega'
MODELS = ('corvega.nif', 'corvega_onebody.nif', 'corvega_hulk.nif',
          'corvega_door_left.nif', 'corvega_door_right.nif')
DRAW_BOTH_STENCIL = 19840


def glass(root):
    return [s for s in root.tree() if isinstance(s, N.NiGeometry)
            and s.name.startswith(b'CorvegaBodyGlass')]


def author(model):
    shapes = glass(model.roots[0])
    assert shapes, 'no Corvega glass'
    for shape in shapes:
        before = [p.get_hash() for p in shape.properties if not isinstance(p, N.NiStencilProperty)]
        shader = next(p for p in shape.properties if isinstance(p, N.BSShaderPPLightingProperty))
        skinned = shader.shader_flags.sf_skinned
        copy_properties(shape, shape, model)
        shader = next(p for p in shape.properties if isinstance(p, N.BSShaderPPLightingProperty))
        shader.shader_flags.sf_skinned = skinned
        properties = [p for p in shape.properties if not isinstance(p, N.NiStencilProperty)]
        assert [p.get_hash() for p in properties] == before
        stencil = N.NiStencilProperty()
        stencil.flags = DRAW_BOTH_STENCIL
        stencil.stencil_mask = 0xFFFFFFFF
        shape.num_properties = len(properties)+1
        shape.properties.update_size()
        for i, prop in enumerate(properties+[stencil]):
            shape.properties[i] = prop


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--model', type=Path, action='append')
    args = parser.parse_args()
    for path in args.model or [DIRECTORY/name for name in MODELS]:
        model = load(path)
        author(model)
        stream = io.BytesIO()
        model.write(stream)
        payload = stream.getvalue()
        stream.seek(0)
        check = N.Data()
        check.read(stream)
        author(check)
        repeat = io.BytesIO()
        check.write(repeat)
        assert payload == repeat.getvalue(), 'glass repair is not byte-idempotent'
        write_atomic(path, payload)
        print(path.name, len(glass(check.roots[0])), 'glass sections repaired', flush=True)


if __name__ == '__main__':
    main()
