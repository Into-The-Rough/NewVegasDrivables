import argparse
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT.parent / 'MorbidMotionsFNV/tools'))
from validate_fnv_kf_pack import validate, _load


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--deployed', action='store_true')
    args = parser.parse_args()
    root = ROOT / 'mod/meshes/characters/_male/idleanims/drivables/chute'
    deploy = Path('/mnt/d/Modding/VNV/mods/New Vegas Drivables/meshes/characters/_male/idleanims/drivables/chute')
    groups = {'JumpLand', 'JumpLandForward', 'JumpLandBackward', 'JumpLandLeft', 'JumpLandRight'}
    for folder in ('land1', 'land2', 'land3', 'crash1', 'crash2', 'crash3'):
        paths = sorted((root / folder).glob('*.kf'))
        assert {path.stem for path in paths} == groups, folder
        for path in paths:
            report = validate(path, 53)
            assert not report['errors'], report
            sequence = _load(path).roots[0]
            assert sequence.cycle_type == 2, (path, 'not a one-shot')
            assert sequence.stop_time > sequence.start_time, path
            if args.deployed:
                assert path.read_bytes() == (deploy / folder / path.name).read_bytes(), path
        print(f'PASS {folder}: five directional one-shot landing KFs' +
              (' and exact deployment match' if args.deployed else ''))


if __name__ == '__main__':
    main()
