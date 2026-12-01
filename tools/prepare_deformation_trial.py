#!/usr/bin/env python3
"""Retain the Patrol shell's CPU arrays and export geometry for the native math harness."""

import argparse
import hashlib
import io
import json
import os
from pathlib import Path
import struct
import sys

if os.environ.get('PYTHONHASHSEED') != '0':
    env = os.environ.copy()
    env['PYTHONHASHSEED'] = '0'
    os.execve(sys.executable, [sys.executable] + sys.argv, env)

from pyffi.formats.nif import NifFormat as N

ROOT = Path(__file__).resolve().parents[1]
MODEL = ROOT / 'mod/meshes/drivables/patrol_car/patrol_car_onebody.nif'
WORK = ROOT / 'build/deformation_trial_20260912'
KEEP = 0x1F


def retain(root):
    shapes = [b for b in root.tree() if isinstance(b, N.NiTriShape) and b.name == b'PatrolCarBody']
    if len(shapes) != 1 or shapes[0].skin_instance:
        raise ValueError('expected one rigid PatrolCarBody')
    shapes[0].data.keep_flags |= KEEP
    return shapes[0]


def serialized(data):
    stream = io.BytesIO()
    data.write(stream)
    return stream.getvalue()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--install', action='store_true')
    args = parser.parse_args()
    raw = MODEL.read_bytes()
    model = N.Data()
    model.read(io.BytesIO(raw))
    before = serialized(model)
    shape = next(b for b in model.get_global_iterator() if isinstance(b, N.NiTriShape) and b.name == b'PatrolCarBody')
    original_keep = int(shape.data.keep_flags)
    retain(model.roots[0])
    updated = serialized(model)
    check = N.Data()
    check.read(io.BytesIO(updated))
    checked = next(b for b in check.get_global_iterator() if isinstance(b, N.NiTriShape) and b.name == b'PatrolCarBody')
    assert int(checked.data.keep_flags) & KEEP == KEEP
    checked.data.keep_flags = original_keep
    assert serialized(check) == before, 'unexpected change outside keep flags'
    d = shape.data
    assert d.num_vertices == 10824 and d.num_triangles == 6369
    assert len(d.normals) == len(d.tangents) == len(d.bitangents) == d.num_vertices
    WORK.mkdir(parents=True, exist_ok=True)
    with (WORK / 'patrol-body.bin').open('wb') as stream:
        stream.write(struct.pack('<II4f', d.num_vertices, d.num_triangles, d.center.x, d.center.y, d.center.z, d.radius))
        for array in (d.vertices, d.normals, d.bitangents, d.tangents):
            for v in array:
                stream.write(struct.pack('<3f', v.x, v.y, v.z))
        for tri in d.get_triangles():
            stream.write(struct.pack('<3H', *tri))
    report = {'path': str(MODEL), 'before_sha256': hashlib.sha256(raw).hexdigest(),
              'after_sha256': hashlib.sha256(updated).hexdigest(), 'only_keep_flags_changed': True,
              'old_keep': original_keep, 'new_keep': int(d.keep_flags),
              'vertices': int(d.num_vertices), 'triangles': int(d.num_triangles),
              'installed': args.install}
    if args.install and updated != raw:
        temporary = MODEL.with_suffix('.deformation.tmp')
        temporary.write_bytes(updated)
        temporary.replace(MODEL)
    (WORK / 'asset-check.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report))


if __name__ == '__main__':
    main()
