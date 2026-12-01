"""Check previews against decoded assets, deployed inputs and native limb lengths."""
import argparse
import configparser
import hashlib
import json
import math
from pathlib import Path

from validate_hap_rider_kf import animation_pose, load_nif

ROOT = Path(__file__).resolve().parents[1]
DEPLOY = Path('/mnt/d/Modding/VNV/mods/New Vegas Drivables')


def local(path):
    if len(path) > 2 and path[1] == ':':
        return Path('/mnt') / path[0].lower() / path[3:].replace('\\', '/')
    return Path(path)


def distance(a, b):
    return math.sqrt(sum((x - y) ** 2 for x, y in zip(a, b)))


def check(directory):
    report = json.loads((directory / 'report.json').read_text())
    deployed, inputs = [], []
    config_changes = []
    def horse_profile(path):
        config = configparser.ConfigParser(interpolation=None, strict=False)
        config.read(path)
        return dict(config['Vehicle21'])
    for entry in report['inputs']:
        path = local(entry['path'])
        is_config = path == ROOT / 'config/NewVegasDrivables.ini'
        if hashlib.sha256(path.read_bytes()).hexdigest() != entry['sha256']:
            if not is_config or horse_profile(path) != report['vehicle21_profile']:
                raise ValueError(f'preview input changed: {path}')
            config_changes.append('Repository configuration changed outside the captured Vehicle21 profile.')
        inputs.append(entry)
        relative = path.relative_to(ROOT) if path.is_relative_to(ROOT) else None
        if relative and relative.parts[0] in ('mod', 'config'):
            installed = DEPLOY / (relative.relative_to('mod') if relative.parts[0] == 'mod' else relative)
            matches = horse_profile(installed) == report['vehicle21_profile'] if is_config else installed.read_bytes() == path.read_bytes()
            if not matches:
                raise ValueError(f'installed input differs: {installed}')
            deployed.append(str(installed))
    horse = ROOT / 'mod/meshes/drivables/hap_horse'
    pose = animation_pose(load_nif(horse / 'skeleton.nif').roots[0], load_nif(horse / 'mtidle.kf').roots[0], .5)
    rotation, position = pose(b'DrvHorseSaddle')
    expected = [rotation[i] + [position[i]] for i in range(3)] + [[0, 0, 0, 1]]
    error = max(abs(a - b) for row, observed in zip(expected, report['idle_saddle_matrix']) for a, b in zip(row, observed))
    if error > .001 or not report['saddle_follow']:
        raise ValueError(f'Blender saddle differs from independently decoded NIF: {error}')
    result = {'gait': report['gait'], 'independent_nif_matrix_error': error,
              'deployed_inputs_verified': deployed, 'inputs': inputs, 'variants': {},
              'baked_max_landmark_error': report['baked_max_landmark_error'],
              'attachment_rotation_covariance_error': report['attachment_rotation_covariance_error'],
              'vehicle21_profile': report['vehicle21_profile'], 'unrelated_config_changes': config_changes}
    current = report['variants']['current']
    for variant, rows in report['variants'].items():
        length_error = max(abs(a - b) for row, original in zip(rows, current)
                           for key, values in row['limb_lengths'].items()
                           for a, b in zip(values, original['limb_lengths'][key]))
        wrist_error = max(distance(row['points']['Hand.' + side], original['points']['Hand.' + side])
                          for row, original in zip(rows, current) for side in ('L', 'R'))
        if length_error > .002:
            raise ValueError(f'{report["gait"]} {variant}: limb length changed {length_error}')
        knee = [row['knee_degrees']['L'] for row in rows[:-1]]
        torso = [row['torso_forward_degrees'] for row in rows[:-1]]
        contact = max(max(row['sole_tread_error'].values()) for row in rows)
        loop_error = max(distance(rows[0]['points'][name], rows[-1]['points'][name]) for name in rows[0]['points'])
        loop_velocity_jump = max(distance([(rows[1]['points'][name][a] - rows[0]['points'][name][a]) * 60 for a in range(3)],
                                          [(rows[-1]['points'][name][a] - rows[-2]['points'][name][a]) * 60 for a in range(3)])
                                 for name in rows[0]['points'])
        minimum_clearance = {name: min(row['horse_body_clearance'][name] for row in rows)
                             for name in rows[0]['horse_body_clearance']}
        if variant == 'study' and (contact > .01 or loop_error > .1 or min(minimum_clearance.values()) < 0):
            raise ValueError(f'{report["gait"]}: contact {contact}, loop {loop_error}, clearance {minimum_clearance}')
        result['variants'][variant] = {'torso_forward_mean_degrees': sum(torso) / len(torso),
            'left_knee_min_degrees': min(knee), 'left_knee_max_degrees': max(knee),
            'max_sole_tread_distance': contact, 'max_limb_length_change': length_error,
            'max_wrist_displacement': wrist_error,
            'hand_target_status': 'requires arm/rein fit; target exceeds reach' if wrist_error > .05 else 'within numerical tolerance',
            'max_loop_position_error': loop_error,
            'max_loop_velocity_jump_units_per_second': loop_velocity_jump, 'minimum_horse_body_clearance': minimum_clearance}
    return result


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--root', type=Path, default=ROOT / 'build/horse-riding-motion/studies')
    parser.add_argument('--output', type=Path, default=ROOT / 'docs/horse-riding-motion/study-validation.json')
    parser.add_argument('--gaits', nargs='+', default=['canter', 'gallop', 'sprint', 'canterleft', 'canterright'])
    args = parser.parse_args()
    result = {'checks': [check(args.root / gait) for gait in args.gaits],
              'limits': ['Mesh clearance covers pelvis/thigh/calf vertices against the horse body, not every mesh pair.',
                         'Two boot vertices define each ball contact. This is not a complete sole or tack collision test.',
                         'Position continuity is checked. Finite-difference velocity jumps are reported, not approved.',
                         'No game, runtime thread, native blend scheduler or GPU presentation timing was tested.']}
    args.output.write_text(json.dumps(result, indent=2) + '\n')
    print('Verified:', ', '.join(args.gaits))


if __name__ == '__main__':
    main()
