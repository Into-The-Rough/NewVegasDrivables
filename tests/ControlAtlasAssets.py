"""Check sampled texture preservation and the scope of the control-only NIF edit."""

import argparse
import hashlib
import io
import json
from pathlib import Path
import struct
import sys

import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT/'tools'))
from build_vehicle_onebody import load
from control_atlas import layout, remap, SLOTS, TEXTURE_ROOT
from reduce_environment_masks import AUTHORING
from reduce_highwayman_normals import AUTHORING as NORMAL_AUTHORING
from highwayman_glass import AUTHORING as GLASS_AUTHORING
from pyffi.formats.nif import NifFormat as N


def payload(model):
    stream = io.BytesIO()
    model.write(stream)
    return stream.getvalue()


def decode_mip(raw, level):
    height, width = struct.unpack_from('<II', raw, 12)
    assert width == height
    block_bytes = 8 if raw[84:88] == b'DXT1' else 16
    offset = 128+sum(max(1, width >> i >> 2)**2*block_bytes for i in range(level))
    size = max(1, width >> level)
    length = max(1, size//4)**2*block_bytes
    header = bytearray(raw[:128])
    struct.pack_into('<IIII', header, 12, size, size, length, 0)
    struct.pack_into('<I', header, 28, 1)
    return np.array(Image.open(io.BytesIO(header+raw[offset:offset+length])).convert('RGBA'))


def check_textures(plan, directory):
    occupied = np.zeros((plan['size'], plan['size']), dtype=bool)
    for spec in plan['shapes'].values():
        indices = [i for r in spec['islands'] for i in r['indices']]
        assert sorted(indices) == list(range(spec['vertices']))
        for rect in spec['islands']:
            _, _, w, h = rect['source']
            x, y = rect['target']
            assert x >= 0 and y >= 0 and x+w <= plan['size'] and y+h <= plan['size']
            assert not occupied[y:y+h, x:x+w].any(), 'padded islands overlap'
            occupied[y:y+h, x:x+w] = True
    report = {}
    for suffix in ('d', 'n', 'm'):
        path = directory/f'controls_{suffix}.dds'
        raw = path.read_bytes()
        assert raw[:4] == b'DDS '
        assert raw[84:88] == (b'DXT1' if suffix == 'm' else b'DXT5')
        assert struct.unpack_from('<II', raw, 12) == (512, 512)
        assert struct.unpack_from('<I', raw, 28)[0] == 10
        block_bytes = 8 if suffix == 'm' else 16
        assert len(raw) == 128+sum(max(1, 512 >> i >> 2)**2*block_bytes for i in range(10))
        decoded = [decode_mip(raw, i) for i in range(10)]
        checked = 0
        for spec in plan['shapes'].values():
            source_directory = (AUTHORING if suffix == 'm' else
                                NORMAL_AUTHORING if suffix == 'n' else
                                GLASS_AUTHORING if suffix == 'd' and spec['atlas'] == 2 else
                                ROOT/'mod/textures/drivables')
            source_path = source_directory/f'highwayman_{spec["atlas"]}_{suffix}.dds'
            source_raw = source_path.read_bytes()
            assert hashlib.sha256(source_raw).hexdigest() == plan['source_textures'][str(source_path.relative_to(ROOT))]
            for level in (0, 1):
                source = decode_mip(source_raw, level)
                for rect in spec['islands']:
                    sx, sy, w, h = [v >> level for v in rect['source']]
                    x, y = [v >> level for v in rect['target']]
                    assert np.array_equal(decoded[level][y:y+h, x:x+w], source[sy:sy+h, sx:sx+w]), (
                        suffix, level, spec['atlas'], rect['source'])
                    checked += w*h
        report[suffix] = {'bytes': len(raw), 'sha256': hashlib.sha256(raw).hexdigest(),
                          'exact_rgba_texels_checked': checked, 'mips_decoded': len(decoded)}
    return report


def controls(model):
    return {s.name.decode(): s for s in model.roots[0].tree()
            if getattr(s, 'name', b'').decode() in {
                prefix+key for prefix in ('Corvega', 'Truck')
                for key in ('Dashboard', 'Instruments', 'Steering')}}


def check_model(path, baseline):
    old, model = load(baseline), load(path)
    original = payload(old)
    before, after = controls(old), controls(model)
    assert set(before) == set(after) and len(after) == 3
    packed_payload = payload(model)
    max_uv_error = 0.0
    for name, shape in after.items():
        assert not remap(shape), 'remapping must be idempotent'
        spec = layout()['shapes'][name.removeprefix('Corvega').removeprefix('Truck')]
        assert shape.data.num_triangles == spec['triangles']
        uv = np.array([(v.u, v.v) for v in before[name].data.uv_sets[0]])*4096
        packed = np.array([(v.u, v.v) for v in shape.data.uv_sets[0]])*512
        for rect in spec['islands']:
            indices = rect['indices']
            sx, sy, w, h = rect['source']
            x, y = rect['target']
            error = float(np.abs(packed[indices]-uv[indices]-(x-sx, y-sy)).max())
            max_uv_error = max(max_uv_error, error)
            assert error <= 1/32768, (name, error)
            local = uv[indices]-(sx, sy)
            assert np.all(local >= 8) and np.all(local <= (w-8, h-8)), name
        shaders = [p for p in shape.properties if isinstance(p, N.BSShaderPPLightingProperty)]
        shader, = shaders
        assert sum(p is shader for s in model.roots[0].tree()
                   for p in getattr(s, 'properties', [])) == 1
        prior_shader, = [p for p in before[name].properties if isinstance(p, N.BSShaderPPLightingProperty)]
        for slot, suffix in SLOTS.items():
            assert shader.texture_set.textures[slot] == (TEXTURE_ROOT+f'controls_{suffix}.dds').encode()
            shader.texture_set.textures[slot] = prior_shader.texture_set.textures[slot]
        for current, prior in zip(shape.data.uv_sets[0], before[name].data.uv_sets[0]):
            current.u, current.v = prior.u, prior.v
    #undoing only uv and three texture slots must recover the entire original nif
    assert payload(model) == original, f'unexpected non-atlas change: {path}'
    for shape in controls(model).values():
        assert remap(shape)
    assert payload(model) == packed_payload
    #no remaining shape in this model may keep the nine large atlas dependencies
    dependencies = {str(t).lower() for b in model.blocks if isinstance(b, N.BSShaderTextureSet)
                    for t in b.textures}
    assert not any(f'highwayman_{i}_{s}.dds' in t for t in dependencies
                   for i in (1, 2, 3) for s in ('d', 'n', 'm'))
    return {'file': str(path.resolve().relative_to(ROOT)), 'shapes': len(after),
            'vertices': sum(s.data.num_vertices for s in after.values()),
            'triangles': sum(s.data.num_triangles for s in after.values()),
            'sha256': hashlib.sha256(path.read_bytes()).hexdigest(),
            'max_uv_rounding_source_texels': max_uv_error,
            'only_uv_and_texture_slots_changed': True}


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--manifest', type=Path, required=True)
    parser.add_argument('--models', type=Path, required=True)
    parser.add_argument('--textures', type=Path, required=True)
    parser.add_argument('--report', type=Path, required=True)
    args = parser.parse_args()
    plan = layout()
    report = {'atlas_size': plan['size'], 'padding': plan['padding'],
              'islands': sum(len(s['islands']) for s in plan['shapes'].values()),
              'textures': check_textures(plan, args.textures), 'models': []}
    for entry in json.loads(args.manifest.read_text())['entries']:
        source = Path(entry['path'])
        if source.suffix == '.nif' and source.is_relative_to(ROOT/'mod'):
            candidate = args.models/source.relative_to(ROOT/'mod')
            report['models'].append(check_model(candidate, Path(entry['backup'])))
    assert len(report['models']) == 6
    report['old_texture_bytes'] = sum((ROOT/p).stat().st_size for p in plan['source_textures'])
    report['new_texture_bytes'] = sum(t['bytes'] for t in report['textures'].values())
    report['saved_texture_bytes'] = report['old_texture_bytes']-report['new_texture_bytes']
    report['game_tested'] = False
    report['lower_mips'] = 'levels 2 through 9 regenerated; appearance requires in-game review'
    args.report.parent.mkdir(parents=True, exist_ok=True)
    args.report.write_text(json.dumps(report, indent=2)+'\n')
    print('PASS: 6 NIFs; only UVs/texture slots changed; all mip levels decode; mip 0/1 RGBA exact')
    print('texture dependencies:', report['old_texture_bytes'], '->', report['new_texture_bytes'], 'bytes')


if __name__ == '__main__':
    main()
