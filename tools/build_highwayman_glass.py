"""Separate glass islands and retain exact opaque RGB blocks in BC1 atlas 2."""

import argparse
import io
from pathlib import Path
import struct
import subprocess

import numpy as np
from PIL import Image

from build_vehicle_onebody import load
from build_control_atlas import TEXCONV, winpath, mip_offset
from highwayman_glass import AUTHORING, MODELS, ROOT, layout, remap
from reduce_engine_bay_textures import reduce
from reduce_environment_masks import write
from pyffi.formats.nif import NifFormat as N

DIFFUSES = ('highwayman_2_d.dds', 'highwayman_2_hulk_d.dds')


def opaque_bc1(raw):
    reduce(raw, 'n')
    if struct.unpack_from('<I', raw, 16)[0] != 4096:
        raise ValueError('atlas 2 must remain 4K')
    colour = np.frombuffer(raw, dtype=np.uint8, offset=128).reshape(-1, 16)[:, 8:].copy()
    words = colour.view('<u2').reshape(-1, 4)
    swap = words[:, 0] < words[:, 1]
    first = words[swap, 0].copy()
    words[swap, 0] = words[swap, 1]
    words[swap, 1] = first
    #bc3 always uses four colours; swap endpoints and selectors for bc1's ordering
    colour[swap, 4:] ^= 0x55
    equal = words[:, 0] == words[:, 1]
    colour[equal, 4:] = 0
    header = bytearray(raw[:128])
    header[84:88] = b'DXT1'
    struct.pack_into('<I', header, 20, 4096*4096//2)
    return bytes(header)+colour.tobytes()


def source_diffuses(source):
    result = {}
    for name in DIFFUSES:
        raw = (source/name).read_bytes()
        if raw[84:88] == b'DXT5':
            opaque_bc1(raw)
        elif raw[84:88] == b'DXT1':
            retained = (AUTHORING/name).read_bytes()
            if opaque_bc1(retained) != raw:
                raise ValueError(f'original atlas source mismatched: {name}')
            raw = retained
        else:
            raise ValueError(f'unexpected atlas format: {name}')
        result[name] = raw
    return result


def pack_texture(raw, plan, suffix, output):
    source_size = struct.unpack_from('<I', raw, 16)[0]
    mask = suffix == 'm'
    assert source_size == (2048 if mask else 4096)
    scale, size, block_bytes = (2, 256, 8) if mask else (1, 512, 16)
    assert raw[84:88] == (b'DXT1' if mask else b'DXT5')
    reduce(raw, 'd' if mask else 'n', 2048 if mask else 1024)
    colour = (0, 0, 0, 255) if mask else ((128, 128, 255, 0) if suffix == 'n' else (0, 0, 0, 0))
    atlas = Image.new('RGBA', (size, size), colour)
    source = Image.open(io.BytesIO(raw)).convert('RGBA')
    for spec in plan['shapes'].values():
        for rect in spec['islands']:
            sx, sy, w, h = [v//scale for v in rect['source']]
            x, y = [v//scale for v in rect['target']]
            atlas.paste(source.crop((sx, sy, sx+w, sy+h)), (x, y))
    output.mkdir(parents=True, exist_ok=True)
    png = output/f'highwayman_glass_{suffix}.png'
    atlas.save(png)
    subprocess.run([str(TEXCONV), '-nologo', '-y', '-dx9', '-m', '0', '-f',
                    'BC1_UNORM' if mask else 'BC3_UNORM', '-if', 'BOX', '-sepalpha',
                    '-o', winpath(output), winpath(png)], check=True, stdin=subprocess.DEVNULL)
    dds = png.with_suffix('.dds')
    result = bytearray(dds.read_bytes())
    #keep the aligned native mip blocks; only the smaller tail is regenerated
    for level in range(1 if mask else 2):
        source_pitch, target_pitch = (source_size >> level)//4, (size >> level)//4
        for spec in plan['shapes'].values():
            for rect in spec['islands']:
                sx, sy, w, h = [v//scale >> level for v in rect['source']]
                x, y = [v//scale >> level for v in rect['target']]
                assert all(v % 4 == 0 for v in (sx, sy, w, h, x, y))
                for row in range(h//4):
                    start = mip_offset(source_size, block_bytes, level)+((sy//4+row)*source_pitch+sx//4)*block_bytes
                    dest = mip_offset(size, block_bytes, level)+((y//4+row)*target_pitch+x//4)*block_bytes
                    result[dest:dest+w//4*block_bytes] = raw[start:start+w//4*block_bytes]
    write(dds, bytes(result))
    png.unlink()


def build(source, output, textures_only=False):
    tex_source, tex_output = source/'textures/drivables', output/'textures/drivables'
    originals = source_diffuses(tex_source)
    plan = layout()
    for name, raw in originals.items():
        write(AUTHORING/name, raw)
        suffix = 'hulk_d' if '_hulk_' in name else 'd'
        pack_texture(raw, plan, suffix, tex_output)
    for suffix in ('n', 'm'):
        pack_texture((tex_source/f'highwayman_2_{suffix}.dds').read_bytes(), plan, suffix, tex_output)
    if not textures_only:
        for name in MODELS:
            path = Path('meshes/drivables/highwayman')/name
            model = load(source/path)
            shapes = [s for s in model.roots[0].tree() if isinstance(s, N.NiTriShape)]
            glass = [s for s in shapes if s.name.decode() in plan['shapes']]
            assert len(glass) == 3, name
            for shape in glass:
                shader, = [p for p in shape.properties if isinstance(p, N.BSShaderPPLightingProperty)]
                assert sum(p.texture_set is shader.texture_set for s in shapes for p in s.properties
                           if isinstance(p, N.BSShaderPPLightingProperty)) == 1, shape.name
                remap(shape, plan)
            stream = io.BytesIO()
            model.write(stream)
            write(output/path, stream.getvalue())
    for name, raw in originals.items():
        write(tex_output/name, opaque_bc1(raw))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', type=Path, default=ROOT/'mod')
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--textures-only', action='store_true')
    args = parser.parse_args()
    build(args.source, args.output, args.textures_only)


if __name__ == '__main__':
    main()
