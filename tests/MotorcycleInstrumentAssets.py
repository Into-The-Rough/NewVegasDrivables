"""Check the original needles against printed ticks and preserve the riding assets."""
import argparse
import hashlib
import io
import json
import math
from pathlib import Path
import sys

import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT/'tools'))
import build_motorcycle_instruments as builder
from build_motorcycle_instruments import N, load, find


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--before', type=Path, required=True)
    parser.add_argument('--samples', type=Path, required=True)
    parser.add_argument('--protected', type=Path, required=True)
    args = parser.parse_args()
    samples = [line.split()[1:] for line in args.samples.read_text().splitlines()
               if line.startswith('motorcycle ')]
    assert len(samples) == 28
    texture = np.array(Image.open(ROOT/'mod/textures/drivables/motorcycle/interior_lod0.dds').convert('RGB'))
    path = ROOT/'mod/meshes/drivables/motorcycle/motorcycle_onebody.nif'
    data = load(path)
    root = data.roots[0]
    old = load(args.before/path.name)
    assert builder.header(builder.calibration(root)) == (ROOT/'drivables/MotorcycleInstrumentRig.inl').read_text()
    for index, name in enumerate(builder.TICKS):
        gauge = find(root, 'Gauge'+name)
        pivot = find(root, builder.PREFIX+name)
        assert list(gauge.children) == [pivot]
        assert pivot.rotation.is_identity() and pivot.translation.as_list() == [0, 0, 0]
        assert pivot.flags & 1 and pivot.scale == 1
        for node in pivot.tree():
            if isinstance(node, N.NiAVObject):
                assert not node.controller and not node.collision_object
            if isinstance(node, N.NiTriBasedGeom):
                assert not node.skin_instance
        needle = builder.tip(root, name)
        for dial, value, radians in samples:
            if int(dial) != index:
                continue
            pixel = builder.TICKS[name][round(float(value)/builder.STEP[name])]
            x, y = map(round, pixel)
            assert texture[y-2:y+3, x-2:x+3].max() > 150, (name, value, 'printed tick')
            target = builder.tick_point(root, name, pixel)
            a = float(radians)
            c, s = math.cos(-a), math.sin(-a)
            native = np.array([[1, 0, 0], [0, c, s], [0, -s, c]])
            rotated = needle@native.T
            actual = math.atan2(-rotated[1], rotated[2])
            expected = math.atan2(-target[1], target[2])
            assert abs(math.remainder(actual-expected, math.tau)) < 2e-6, (name, value)
            assert rotated[0] < target[0], (name, value, 'needle behind face')
        original = find(old.roots[0], 'Gauge'+name)
        assert len(pivot.children) == len(original.children)
        assert [n.name for n in pivot.children] == [n.name for n in original.children]
    builder.install(root)
    stream = io.BytesIO()
    data.write(stream)
    assert stream.getvalue() == path.read_bytes(), 'idempotence'
    builder.install(old.roots[0])
    stream = io.BytesIO()
    old.write(stream)
    assert stream.getvalue() == path.read_bytes(), 'reproducibility'
    for name in builder.TICKS:
        gauge = find(root, 'Gauge'+name)
        pivot = find(root, builder.PREFIX+name)
        children = list(pivot.children)
        gauge.remove_child(pivot)
        for child in children:
            pivot.remove_child(child)
            gauge.add_child(child)
    restored, baseline = io.BytesIO(), io.BytesIO()
    data.write(restored)
    load(args.before/path.name).write(baseline)
    assert restored.getvalue() == baseline.getvalue(), 'original scene changed'
    protected = json.loads(args.protected.read_text())
    for file, digest in protected.items():
        if ROOT/file != path:
            assert hashlib.sha256((ROOT/file).read_bytes()).hexdigest() == digest, file
    print('motorcycle: 28 printed ticks, native rotation, original needles/faces/collision/steering preserved, '
          'protected assets unchanged, exports reproducible')


if __name__ == '__main__':
    main()
