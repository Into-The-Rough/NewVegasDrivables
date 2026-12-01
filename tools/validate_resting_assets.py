#!/usr/bin/env python3
"""Prove the rest metadata pass leaves all pre-existing NIF content unchanged."""
import argparse
import io
import os
from pathlib import Path
import subprocess
import sys

if os.environ.get('PYTHONHASHSEED') != '0':
    os.execve(sys.executable, [sys.executable] + sys.argv, dict(os.environ, PYTHONHASHSEED='0'))

from build_fleet_punctures import SPECS, selected, NifFormat, load


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--before', default='0608987')
    args = parser.parse_args()
    for car in SPECS:
        path = Path(f'mod/meshes/drivables/{car}/{car}_onebody.nif')
        old = NifFormat.Data()
        try:
            blob = subprocess.check_output(['git', 'show', f'{args.before}:{path}'], stderr=subprocess.DEVNULL)
        except subprocess.CalledProcessError:
            print(f'{car}: absent at {args.before}, skipped', flush=True)
            continue
        old.read(io.BytesIO(blob))
        new = load(path)
        count = 0
        old_wheels = list(selected(old.roots[0], car))
        new_wheels = list(selected(new.roots[0], car))
        assert len(old_wheels) == len(new_wheels)
        for (ow, *_), (nw, *_) in zip(old_wheels, new_wheels):
            before = [c for c in ow.children if getattr(c, 'name', None) == b'DrvWheelRest']
            after = [c for c in nw.children if getattr(c, 'name', None) == b'DrvWheelRest']
            assert len(after) == 1
            if not before:
                assert after[0].translation.as_tuple() == ow.translation.as_tuple()
                nw.remove_child(after[0])
                count += 1
        a, b = io.BytesIO(), io.BytesIO()
        old.write(a)
        new.write(b)
        assert a.getvalue() == b.getvalue(), f'{car}: non-metadata content changed'
        print(f'{car}: {count} rest markers added; all existing content unchanged', flush=True)


if __name__ == '__main__':
    main()
