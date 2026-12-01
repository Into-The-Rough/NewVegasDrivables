"""Fit worn benches to the patrol car's existing driver and passenger rows."""

import argparse
import io
import json
from pathlib import Path

from build_old_rusty_interior import author, load, N, ROOT, without_seats, seats
from make_esp import write_atomic

WORK = ROOT/'build/patrol_interior_20260913'
MODEL = ROOT/'mod/meshes/drivables/patrol_car/patrol_car_onebody.nif'
SEATS = {'PatrolSeatFront': (1.45, 3.0, .88), 'PatrolSeatRear': (.95, -71.0, .80)}
FLOOR = 39.0
CUSHION_TOP = 51.0


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--model', type=Path, default=MODEL)
    parser.add_argument('--output', type=Path)
    parser.add_argument('--install', action='store_true')
    args = parser.parse_args()
    if args.output and args.install:
        parser.error('choose --output or --install')
    model = load(args.model)
    before = without_seats(model.roots[0], SEATS)
    report = author(model, SEATS, FLOOR, CUSHION_TOP)
    stream = io.BytesIO(); model.write(stream)
    payload = stream.getvalue()
    stream.seek(0); check = N.Data(); check.read(stream)
    assert without_seats(check.roots[0], SEATS) == before
    assert len(seats(check.roots[0], SEATS)) == 2
    author(check, SEATS, FLOOR, CUSHION_TOP)
    repeat = io.BytesIO(); check.write(repeat)
    assert payload == repeat.getvalue(), 'seat authoring is not byte-idempotent'
    path = args.model if args.install else args.output or WORK/'patrol_interior.nif'
    write_atomic(path, payload)
    write_atomic(WORK/(path.stem+'.seats.json'), (json.dumps(report, indent=2)+'\n').encode())
    print(path)
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
