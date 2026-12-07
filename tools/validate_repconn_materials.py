"""Read back the shipped materials and optionally compare against an unmodified arena."""
import argparse
import hashlib
import json
from pathlib import Path
import struct

import numpy as np
from PIL import Image
from pyffi.formats.nif import NifFormat as N

from repconn_arena_geometry import tile_files

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT/'build/repconn_materials_apply'


def read(path):
    data = N.Data()
    with path.open('rb') as stream:
        data.read(stream)
    return data


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--baseline', type=Path, help='a folder of unmodified arena tiles')
    parser.add_argument('--render-data', action='store_true')
    args = parser.parse_args()
    WORK.mkdir(parents=True, exist_ok=True)
    shapes = []
    for path, _ in tile_files(ROOT/'mod/meshes/drivables/repconn_arena'):
        data = read(path)
        blocks = list(data.get_global_iterator())
        tile = [b for b in blocks if isinstance(b, N.NiTriShape)]
        shapes += tile
        if args.baseline:
            before = read(args.baseline/path.name)
            old = list(before.get_global_iterator())
            assert [type(b).__name__ for b in old] == [type(b).__name__ for b in blocks]
            for a, b in zip(old, blocks):
                if type(a).__name__.startswith('bhk'):
                    assert a.get_hash(before) == b.get_hash(data), type(a).__name__
            previous = [b for b in old if isinstance(b, N.NiTriShape)]
            for a, b in zip(previous, tile):
                assert a.name == b.name and a.flags == b.flags
                assert a.get_transform().as_list() == b.get_transform().as_list()
                for attribute in ('vertices', 'normals', 'triangles', 'center', 'radius', 'vertex_colors'):
                    av, bv = getattr(a.data, attribute), getattr(b.data, attribute)
                    assert (av.get_hash(before) == bv.get_hash(data)) if hasattr(av, 'get_hash') else av == bv, attribute
    assert shapes
    textures = {}
    render = []
    for shape in shapes:
        name = shape.name.decode().rstrip('0123456789')
        shader = next(p for p in shape.properties if isinstance(p, N.BSShaderPPLightingProperty))
        paths = [ROOT/'mod'/p.decode().replace('\\', '/') for p in list(shader.texture_set.textures)[:2]]
        assert paths[0].name == name+'.dds' and paths[1].name == name+'_n.dds'
        for index, path in enumerate(paths):
            raw = path.read_bytes()
            assert raw[:4] == b'DDS ' and raw[84:88] == (b'DXT1' if index == 0 else b'DXT5')
            height, width = struct.unpack_from('<2I', raw, 12)
            mips = struct.unpack_from('<I', raw, 28)[0]
            assert mips == max(width, height).bit_length(), (path, mips)
            size = sum(max(1, (max(1, width >> m)+3)//4)*max(1, (max(1, height >> m)+3)//4)*(8 if index == 0 else 16) for m in range(mips))
            assert len(raw) == 128+size, path
            pixels = np.asarray(Image.open(path).convert('RGBA'))
            if index == 1:
                normals = pixels[..., :3].astype(float)/127.5-1
                #allow rgb565 endpoint quantization in bc3 normal maps
                assert np.abs(np.linalg.norm(normals, axis=-1)-1).max() < .06
                assert pixels[..., 3].max() == 0
            textures[path.name] = dict(width=width, height=height, mips=mips, sha256=hashlib.sha256(raw).hexdigest())
            if args.render_data:
                Image.open(path).save(WORK/(path.stem+'.png'))
        mesh = shape.data
        uv = np.array([[v.u, v.v] for v in mesh.uv_sets[0]])
        assert np.isfinite(uv).all()
        if args.render_data:
            render.append(dict(name=shape.name.decode(), material=name,
                               vertices=[v.as_list() for v in mesh.vertices],
                               triangles=[list(t) for t in mesh.get_triangles()], uv=uv.tolist()))
    report = dict(shapes=len(shapes), textures=textures, unchanged_geometry_and_collision=bool(args.baseline))
    (WORK/'materials-validation.json').write_text(json.dumps(report, indent=2)+'\n')
    if args.render_data:
        (WORK/'render-mesh.json').write_text(json.dumps(render, separators=(',', ':')))
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
