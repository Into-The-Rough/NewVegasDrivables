"""Author or install the reviewed shared bay geometry and its crush sidecars."""
import argparse
import gzip
import json
from pathlib import Path
from shared_engine_bays import ROOT, SOURCE, STEMS, load, model_path, shapes, record, fingerprint, apply, serialise, refresh_crush, material_source

WORK = ROOT / 'build/shared-engine-bays'


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('vehicles', nargs='*', choices=list(STEMS))
    parser.add_argument('--prepare', action='store_true', help='export unreduced inputs; never writes game assets')
    parser.add_argument('--pack', type=Path, help='save reviewed Blender output for source-authoring builds')
    parser.add_argument('--install', action='store_true', help='write source NIFs and matching crush sidecars')
    args = parser.parse_args()
    vehicles = args.vehicles or list(STEMS)
    WORK.mkdir(parents=True, exist_ok=True)
    if args.prepare:
        records = {v: [record(s) for s in shapes(load(model_path(v)), v)] for v in vehicles}
        assert all(sum(len(r['triangles']) for r in value) == 14288 for value in records.values())
        (WORK / 'input.json').write_text(json.dumps(records))
        return
    if args.pack:
        inputs = json.loads((WORK / 'input.json').read_text())
        outputs = json.loads(args.pack.read_text())
        SOURCE.mkdir(parents=True, exist_ok=True)
        for vehicle in vehicles:
            entries = []
            assert len(inputs[vehicle]) == len(outputs[vehicle]) == 6
            for before, after in zip(inputs[vehicle], outputs[vehicle]):
                assert before['name'] == after['name']
                entries.append(dict(name=before['name'], input_sha256=fingerprint(before), input_geometry=before,
                                    output_sha256=fingerprint(after), geometry=after))
            assert len(entries) == 6
            pack = dict(format=1, vehicle=vehicle, shapes=entries,
                        materials_nif=material_source(load(model_path(vehicle)), vehicle))
            (SOURCE / f'{vehicle}.json.gz').write_bytes(gzip.compress(json.dumps(pack, separators=(',', ':')).encode(), mtime=0))
        return
    for vehicle in vehicles:
        model = load(model_path(vehicle))
        changed = apply(model, vehicle)
        output = model_path(vehicle) if args.install else WORK / (vehicle + '.nif')
        from make_esp import write_atomic
        write_atomic(output, serialise(model))
        if args.install:
            refresh_crush(vehicle)
        print(vehicle, len(changed), 'shapes replaced ->', output)


if __name__ == '__main__':
    main()
