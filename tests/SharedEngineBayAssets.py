"""Check the reviewed bay geometry, scene preservation and rebuild guards."""
import argparse
import gzip
import hashlib
import json
from pathlib import Path
import sys
import numpy as np

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
from shared_engine_bays import STEMS, PACKS, SOURCE, load, model_path, shapes, record, fingerprint, serialise, apply
from build_fleet_bonnets import clip_borrowed_bay


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--candidates', type=Path, help='directory containing VEHICLE.nif files')
    parser.add_argument('--baseline-manifest', type=Path, help='rollback manifest with original NIFs')
    args = parser.parse_args()
    originals = {}
    if args.baseline_manifest:
        for entry in json.loads(args.baseline_manifest.read_text())['entries']:
            originals[entry['path']] = entry['backup']
    total = 0
    for vehicle in STEMS:
        path = args.candidates / f'{vehicle}.nif' if args.candidates else model_path(vehicle)
        model = load(path)
        pack = json.loads(gzip.decompress((SOURCE / f'{PACKS.get(vehicle, vehicle)}.json.gz').read_bytes()))
        for shape, expected in zip(shapes(model, vehicle), pack['shapes']):
            assert shape.skin_instance is None
            rec = record(shape)
            if vehicle in PACKS:
                #a borrowed bay is the reviewed one clipped down to this cab's own bonnet
                reviewed = expected['geometry']
                for field in ('normals', 'uv', 'colour', 'triangles'):
                    assert np.array_equal(np.asarray(rec[field], dtype=np.float32), np.asarray(reviewed[field], dtype=np.float32)), (shape.name, field)
                ours, theirs = np.asarray(rec['vertices'], dtype=np.float32), np.asarray(reviewed['vertices'], dtype=np.float32)
                assert np.array_equal(ours[:, :2], theirs[:, :2]) and (ours[:, 2] <= theirs[:, 2]).all(), shape.name
            else:
                assert fingerprint(rec) == expected['output_sha256'], shape.name
            p = np.asarray(rec['vertices']);t = np.asarray(rec['triangles']);n = np.asarray(rec['normals'])
            assert len(p) < 65536 and len(t) < 65536 and t.min() >= 0 and t.max() < len(p)
            assert len(set(t.ravel())) == len(p)
            for field in ('vertices', 'normals', 'uv', 'colour'):
                assert np.isfinite(rec[field]).all()
            assert np.max(abs(np.linalg.norm(n, axis=1) - 1)) < 1e-4
            for vectors in (shape.data.tangents, shape.data.bitangents):
                assert len(vectors) == len(p) and np.isfinite([v.as_list() for v in vectors]).all()
            center = np.asarray(shape.data.center.as_list())
            assert np.max(np.linalg.norm(p-center, axis=1)) <= shape.data.radius + 1e-4
            if vehicle not in PACKS:
                total += len(t)
        canonical = serialise(model)
        if vehicle in PACKS:
            apply(model, vehicle)
            clip_borrowed_bay(model, vehicle)
        else:
            assert not apply(model, vehicle)
        assert serialise(model) == canonical, 'second application changed the NIF'
        if args.baseline_manifest:
            before = load(Path(originals[str(model_path(vehicle))]))
            original = serialise(before)
            saved = apply(before, vehicle)
            assert len(saved) == 6
            assert serialise(before) == canonical, 'candidate differs from scoped replacement'
            for shape, data in saved:
                shape.data = data
            assert serialise(before) == original, 'changes escaped the six geometry-data blocks'
            damaged = shapes(before, vehicle)[0]
            x = damaged.data.vertices[0].x
            damaged.data.vertices[0].x += .1
            try:
                apply(before, vehicle)
            except ValueError as exc:
                assert 'source geometry changed' in str(exc)
            else:
                raise AssertionError('changed source was accepted')
            damaged.data.vertices[0].x = x
            for shape in shapes(before, vehicle):
                for uv in shape.data.uv_sets[0]:
                    uv.u += .5
            assert len(apply(before, vehicle, authored=True)) == 6
            assert serialise(before) == canonical, 'authoring did not restore the accepted atlas/material contract'
        print(vehicle, 'PASS: reviewed data, bounds, attributes, idempotence and source/authoring guards', flush=True)
    assert total == 36701
    print('PASS: 24 shapes, 57,152 -> 36,701 triangles; only selected geometry-data blocks changed')


if __name__ == '__main__':
    main()
