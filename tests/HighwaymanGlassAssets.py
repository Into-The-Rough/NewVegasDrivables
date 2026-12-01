"""Verify native glass samples, opaque RGB preservation and NIF edit boundaries."""

import argparse
import hashlib
import json
from pathlib import Path
import struct
import sys

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT/'tools'))
from build_vehicle_onebody import load
from build_highwayman_glass import opaque_bc1
from highwayman_glass import AUTHORING, MODELS, layout, remap
from ControlAtlasAssets import decode_mip, payload
from pyffi.formats.nif import NifFormat as N


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def check_dds(path, size, fourcc):
    raw = path.read_bytes()
    assert raw[:4] == b'DDS ' and raw[84:88] == fourcc
    assert struct.unpack_from('<II', raw, 12) == (size, size)
    levels = size.bit_length()
    assert struct.unpack_from('<I', raw, 28)[0] == levels
    block_bytes = 8 if fourcc == b'DXT1' else 16
    assert len(raw) == 128+sum(max(1, size >> i >> 2)**2*block_bytes for i in range(levels))
    for i in range(levels):
        assert decode_mip(raw, i).shape == (max(1, size >> i), max(1, size >> i), 4)
    return raw


def check_textures(candidate, plan):
    source = ROOT/'mod/textures/drivables'
    output = candidate/'textures/drivables'
    occupied = np.zeros((512, 512), dtype=bool)
    for spec in plan['shapes'].values():
        assert sorted(i for r in spec['islands'] for i in r['indices']) == list(range(spec['vertices']))
        for r in spec['islands']:
            _, _, w, h = r['source']
            x, y = r['target']
            assert 0 <= x < x+w <= 512 and 0 <= y < y+h <= 512
            assert not occupied[y:y+h, x:x+w].any()
            occupied[y:y+h, x:x+w] = True
    report = {'padded_texels': int(occupied.sum()), 'opaque': {}, 'glass': {}}
    for name in ('highwayman_2_d.dds', 'highwayman_2_hulk_d.dds'):
        old = check_dds(AUTHORING/name, 4096, b'DXT5')
        new = check_dds(output/name, 4096, b'DXT1')
        assert opaque_bc1(old) == new
        checked = 0
        for level in range(13):
            before, after = decode_mip(old, level), decode_mip(new, level)
            assert np.array_equal(before[:, :, :3], after[:, :, :3]), (name, level)
            assert np.all(after[:, :, 3] == 255)
            checked += after.shape[0]*after.shape[1]
        report['opaque'][name] = dict(before_bytes=len(old), after_bytes=len(new),
                                     exact_rgb_texels=checked, sha256=digest(output/name))
    for suffix in ('d', 'hulk_d', 'n', 'm'):
        mask = suffix == 'm'
        scale, size = (2, 256) if mask else (1, 512)
        name = f'highwayman_glass_{suffix}.dds'
        old_path = (AUTHORING if suffix in ('d', 'hulk_d') else source)/f'highwayman_2_{suffix}.dds'
        old = old_path.read_bytes()
        new = check_dds(output/name, size, b'DXT1' if mask else b'DXT5')
        checked = 0
        for level in range(1 if mask else 2):
            before, after = decode_mip(old, level), decode_mip(new, level)
            for spec in plan['shapes'].values():
                for rect in spec['islands']:
                    sx, sy, w, h = [v//scale >> level for v in rect['source']]
                    x, y = [v//scale >> level for v in rect['target']]
                    assert np.array_equal(before[sy:sy+h, sx:sx+w], after[y:y+h, x:x+w]), (suffix, rect)
                    checked += w*h
        report['glass'][name] = dict(bytes=len(new), exact_rgba_texels=checked,
                                    native_mips=1 if mask else 2, sha256=digest(output/name))
    report['live_saved_bytes'] = (report['opaque']['highwayman_2_d.dds']['before_bytes']
                                 -report['opaque']['highwayman_2_d.dds']['after_bytes']
                                 -sum(r['bytes'] for name, r in report['glass'].items() if 'hulk' not in name))
    report['package_saved_bytes'] = (sum(r['before_bytes']-r['after_bytes'] for r in report['opaque'].values())
                                    -sum(r['bytes'] for r in report['glass'].values()))
    return report


def glass(model):
    return {s.name.decode(): s for s in model.roots[0].tree()
            if isinstance(s, N.NiTriShape) and s.name.startswith(b'HighwaymanGlass')}


def check_model(candidate, baseline, plan):
    old, new = load(baseline), load(candidate)
    original, packed = payload(old), payload(new)
    before, after = glass(old), glass(new)
    assert set(before) == set(after) == set(plan['shapes'])
    error = 0.0
    for name, shape in after.items():
        assert not remap(shape, plan)
        spec = plan['shapes'][name]
        prior_uv = np.array([(v.u, v.v) for v in before[name].data.uv_sets[0]])*4096
        new_uv = np.array([(v.u, v.v) for v in shape.data.uv_sets[0]])*512
        for rect in spec['islands']:
            sx, sy, w, h = rect['source']
            x, y = rect['target']
            indices = rect['indices']
            delta = float(np.abs(new_uv[indices]-prior_uv[indices]-(x-sx, y-sy)).max())
            error = max(error, delta)
            assert delta <= 1/32768
            local = prior_uv[indices]-(sx, sy)
            assert np.all(local >= 8) and np.all(local <= (w-8, h-8))
        prior_shader, = [p for p in before[name].properties if isinstance(p, N.BSShaderPPLightingProperty)]
        shader, = [p for p in shape.properties if isinstance(p, N.BSShaderPPLightingProperty)]
        for slot in (0, 1, 5):
            shader.texture_set.textures[slot] = prior_shader.texture_set.textures[slot]
        for current, prior in zip(shape.data.uv_sets[0], before[name].data.uv_sets[0]):
            current.u, current.v = prior.u, prior.v
    assert payload(new) == original, f'non-glass change: {candidate}'
    for shape in glass(new).values():
        assert remap(shape, plan)
    assert payload(new) == packed
    return dict(file=candidate.name, sha256=digest(candidate), glass_shapes=3,
                max_uv_error_source_texels=error, only_glass_uv_and_slots_changed=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--candidate', type=Path, required=True)
    parser.add_argument('--manifest', type=Path, required=True)
    parser.add_argument('--report', type=Path, required=True)
    args = parser.parse_args()
    plan = layout()
    entries = json.loads(args.manifest.read_text())['entries']
    backups = {e['path']: e['backup'] for e in entries}
    result = dict(textures=check_textures(args.candidate, plan), models=[], game_tested=False)
    for name in MODELS:
        rel = Path('meshes/drivables/highwayman')/name
        result['models'].append(check_model(args.candidate/rel, Path(backups[str(ROOT/'mod'/rel)]), plan))
    args.report.write_text(json.dumps(result, indent=2)+'\n')
    print('PASS: exact opaque RGB at all mips; native glass RGBA; only glass UVs and slots changed')
    print('live saved bytes:', result['textures']['live_saved_bytes'])
    print('package saved bytes:', result['textures']['package_saved_bytes'])


if __name__ == '__main__':
    main()
