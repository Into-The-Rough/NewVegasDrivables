"""Pack native control UV islands, retaining their texel scale and orientation."""

import argparse
import hashlib
import json
from pathlib import Path
import struct
import subprocess

import numpy as np
from PIL import Image

from build_corvega_controls import PARTS, ROOT, load
from build_old_rusty_bonnet import components, cut_data
from control_atlas import uv_hash, topology_hash
from reduce_environment_masks import AUTHORING
from reduce_highwayman_normals import AUTHORING as NORMAL_AUTHORING
from highwayman_glass import AUTHORING as GLASS_AUTHORING

TEXCONV = Path('/mnt/d/plugins/concrete-barriers-fnv/tools/vendor/texconv.exe')
SIZE = 512
SOURCE_SIZE = 4096
ALIGNMENT = 8
PADDING = 8


def islands(data):
    parent = list(range(data.num_vertices))

    def find(i):
        while parent[i] != i:
            parent[i] = parent[parent[i]]
            i = parent[i]
        return i

    for a, b, c in data.get_triangles():
        parent[find(b)] = find(a)
        parent[find(c)] = find(a)
    groups = {}
    for i in range(len(parent)):
        groups.setdefault(find(i), []).append(i)
    uv = np.array([(v.u, v.v) for v in data.uv_sets[0]])*SOURCE_SIZE
    result = []
    for indices in groups.values():
        low = (np.floor(uv[indices].min(0)/ALIGNMENT)*ALIGNMENT-PADDING).astype(int)
        high = (np.ceil(uv[indices].max(0)/ALIGNMENT)*ALIGNMENT+PADDING).astype(int)
        assert np.all(low >= 0) and np.all(high <= SOURCE_SIZE)
        result.append({'indices': indices, 'source': [*low.tolist(), *(high-low).tolist()]})
    return result


def pack(rectangles):
    free = [(0, 0, SIZE, SIZE)]
    for rect in sorted(rectangles, key=lambda r: (-max(r['source'][2:]),
                                                 -r['source'][2]*r['source'][3])):
        w, h = rect['source'][2:]
        choices = [(min(fw-w, fh-h), max(fw-w, fh-h), y, x)
                   for x, y, fw, fh in free if w <= fw and h <= fh]
        if not choices:
            raise ValueError('padded control islands do not fit the atlas')
        _, _, y, x = min(choices)
        rect['target'] = [x, y]
        remaining = []
        for fx, fy, fw, fh in free:
            if x >= fx+fw or x+w <= fx or y >= fy+fh or y+h <= fy:
                remaining.append((fx, fy, fw, fh))
                continue
            if x > fx:
                remaining.append((fx, fy, x-fx, fh))
            if x+w < fx+fw:
                remaining.append((x+w, fy, fx+fw-x-w, fh))
            if y > fy:
                remaining.append((fx, fy, fw, y-fy))
            if y+h < fy+fh:
                remaining.append((fx, y+h, fw, fy+fh-y-h))
        free = [r for r in sorted(set(remaining)) if not any(
            r != q and r[0] >= q[0] and r[1] >= q[1] and
            r[0]+r[2] <= q[0]+q[2] and r[1]+r[3] <= q[1]+q[3] for q in remaining)]


def make_layout():
    donor = load(ROOT/'mod/meshes/drivables/highwayman/highwayman_onebody.nif')
    result = {'size': SIZE, 'source_size': SOURCE_SIZE, 'alignment': ALIGNMENT,
              'padding': PADDING, 'shapes': {}}
    data_by_key = {}
    for name, (_, mesh, groups, count, _) in list(PARTS.items())[:3]:
        source = next(n for n in donor.roots[0].tree() if getattr(n, 'name', b'').decode() == mesh)
        connected = components(source.data)
        triangles = [t for i in groups for t in connected[i]]
        assert len(triangles) == count
        data = cut_data(source.data, triangles)
        key = name.removeprefix('Corvega')
        data_by_key[key] = data
        result['shapes'][key] = {
            'atlas': {'Dashboard': 3, 'Instruments': 1, 'Steering': 2}[key],
            'vertices': data.num_vertices, 'triangles': count,
            'source_uv_sha256': uv_hash(data), 'topology_sha256': topology_hash(data),
            'islands': islands(data)}
    pack([r for s in result['shapes'].values() for r in s['islands']])
    for key, spec in result['shapes'].items():
        data = data_by_key[key]
        for rect in spec['islands']:
            sx, sy, _, _ = rect['source']
            x, y = rect['target']
            for index in rect['indices']:
                uv = data.uv_sets[0][index]
                uv.u = (uv.u*SOURCE_SIZE+x-sx)/SIZE
                uv.v = (uv.v*SOURCE_SIZE+y-sy)/SIZE
        spec['packed_uv_sha256'] = uv_hash(data)
    return result


def winpath(path):
    return subprocess.check_output(['wslpath', '-w', str(path.resolve())], text=True).strip()


def mip_offset(size, block_bytes, level):
    return 128+sum(max(1, (size >> i)//4)**2*block_bytes for i in range(level))


def copy_native_blocks(output, plan, suffix, sources):
    result = bytearray(output.read_bytes())
    target_bytes = 8 if suffix == 'm' else 16
    for spec in plan['shapes'].values():
        raw = sources[spec['atlas']]
        source_bytes = 8 if raw[84:88] == b'DXT1' else 16
        for level in (0, 1):
            source_offset = mip_offset(SOURCE_SIZE, source_bytes, level)
            target_offset = mip_offset(SIZE, target_bytes, level)
            source_pitch, target_pitch = (SOURCE_SIZE >> level)//4, (SIZE >> level)//4
            for rect in spec['islands']:
                sx, sy, w, h = [v >> level for v in rect['source']]
                x, y = [v >> level for v in rect['target']]
                assert all(v % 4 == 0 for v in (sx, sy, w, h, x, y))
                for row in range(h//4):
                    for col in range(w//4):
                        start = source_offset+((sy//4+row)*source_pitch+sx//4+col)*source_bytes
                        block = raw[start:start+source_bytes]
                        if source_bytes != target_bytes:
                            assert suffix == 'd' and source_bytes == 8 and target_bytes == 16
                            c0, c1, bits = struct.unpack('<HHI', block)
                            #bc1 three-colour blocks can only transfer if they use the endpoints
                            assert c0 > c1 or all(((bits >> (2*i)) & 3) < 2 for i in range(16))
                            block = b'\xff\xff'+bytes(6)+block
                        dest = target_offset+((y//4+row)*target_pitch+x//4+col)*target_bytes
                        result[dest:dest+target_bytes] = block
    output.write_bytes(result)


def build_textures(plan, output):
    plan['source_textures'] = {}
    for suffix, fmt, colour in (('d', 'BC3_UNORM', (0, 0, 0, 255)),
                                ('n', 'BC3_UNORM', (128, 128, 255, 0)),
                                ('m', 'BC1_UNORM', (0, 0, 0, 255))):
        atlas = Image.new('RGBA', (SIZE, SIZE), colour)
        sources = {}
        for spec in plan['shapes'].values():
            directory = (AUTHORING if suffix == 'm' else
                         NORMAL_AUTHORING if suffix == 'n' else
                         GLASS_AUTHORING if suffix == 'd' and spec['atlas'] == 2 else
                         ROOT/'mod/textures/drivables')
            path = directory/f'highwayman_{spec["atlas"]}_{suffix}.dds'
            raw = path.read_bytes()
            assert raw[:4] == b'DDS ' and raw[84:88] in (b'DXT1', b'DXT5')
            assert struct.unpack_from('<II', raw, 12) == (SOURCE_SIZE, SOURCE_SIZE)
            assert struct.unpack_from('<I', raw, 28)[0] == 13
            sources[spec['atlas']] = raw
            plan['source_textures'][str(path.relative_to(ROOT))] = hashlib.sha256(raw).hexdigest()
            image = Image.open(path).convert('RGBA')
            for rect in spec['islands']:
                x, y, w, h = rect['source']
                atlas.paste(image.crop((x, y, x+w, y+h)), tuple(rect['target']))
        png = output/f'controls_{suffix}.png'
        atlas.save(png)
        subprocess.run([str(TEXCONV), '-nologo', '-y', '-dx9', '-m', '0', '-f', fmt,
                        '-if', 'BOX', '-sepalpha', '-o', winpath(output), winpath(png)],
                       check=True, stdin=subprocess.DEVNULL)
        copy_native_blocks(png.with_suffix('.dds'), plan, suffix, sources)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    plan = make_layout()
    build_textures(plan, args.output)
    (args.output/'control_atlas_layout.json').write_text(json.dumps(plan, indent=2)+'\n')
    print('packed', sum(len(s['islands']) for s in plan['shapes'].values()), 'islands;',
          sum(r['source'][2]*r['source'][3] for s in plan['shapes'].values() for r in s['islands']),
          'padded texels')


if __name__ == '__main__':
    main()
