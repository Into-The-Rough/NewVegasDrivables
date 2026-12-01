"""Read back sprint KF geometry, retained grip transforms and native track contracts."""
import argparse
import gzip
import hashlib
import json
from pathlib import Path

import numpy as np
from scipy.spatial.transform import Rotation

from polish_horse_sprint_arms import ARMS, BASELINE_SHA, RELATIVE, REVISION, ROOT, WORK, baseline, sample, unit, world
from validate_hap_rider_kf import load_nif
from validate_rider_weapon_tracks import exact, metadata


def angular_distance(first, second):
    return np.degrees(Rotation.from_matrix(np.swapaxes(first, 1, 2) @ second).magnitude())


def bends(pose):
    lateral = unit(pose['Bip01 R UpperArm'][1]-pose['Bip01 L UpperArm'][1])
    return {side: np.sum(np.cross(unit(pose['Bip01 '+side+' Forearm'][1]-pose['Bip01 '+side+' UpperArm'][1]),
        unit(pose['Bip01 '+side+' Hand'][1]-pose['Bip01 '+side+' Forearm'][1]))*lateral, axis=1) for side in ('L', 'R')}


def blend(first, second, weight):
    result = {}
    for name in first:
        a, b = Rotation.from_matrix(first[name][0]).as_quat(), Rotation.from_matrix(second[name][0]).as_quat()
        b[np.sum(a*b, axis=1) < 0] *= -1
        result[name] = (Rotation.from_quat((1-weight)*a+weight*b).as_matrix(),
                        (1-weight)*first[name][1]+weight*second[name][1])
    return result


def validate(path):
    original, exported = load_nif(baseline()), load_nif(path)
    old, new = original.roots[0], exported.roots[0]
    assert (exported.version, exported.user_version, exported.user_version_2) == (0x14020007, 11, 34)
    assert metadata(old, original) == metadata(new, exported)
    assert old.num_controlled_blocks == new.num_controlled_blocks
    changed = []
    for previous, current in zip(old.controlled_blocks, new.controlled_blocks):
        name = current.get_node_name().decode()
        assert previous.get_node_name() == current.get_node_name()
        if exact(previous, original) == exact(current, exported):
            continue
        changed.append(name)
        assert name in ARMS, name
        before, after = previous.interpolator.data, current.interpolator.data
        assert exact(before.translations, original) == exact(after.translations, exported)
        assert exact(before.scales, original) == exact(after.scales, exported)
        assert before.rotation_type == after.rotation_type == 1
        current.interpolator.data = before
        assert exact(previous, original) == exact(current, exported)
        current.interpolator.data = after
        quaternions = np.array([[key.value.x, key.value.y, key.value.z, key.value.w] for key in after.quaternion_keys])
        assert np.max(np.abs(np.linalg.norm(quaternions, axis=1)-1)) < 1e-6
        assert np.min(np.sum(quaternions[1:]*quaternions[:-1], axis=1)) > 0
    assert set(changed) == ARMS
    times = np.linspace(0, new.stop_time, round(new.stop_time*9600)+1)
    before, after = sample(old, times), sample(new, times)
    before_world, after_world = world(before), world(after)
    report = {'baseline_commit': REVISION, 'before_sha256': BASELINE_SHA,
              'after_sha256': hashlib.sha256(path.read_bytes()).hexdigest(),
              'changed_rotation_tracks': sorted(changed), 'dense_samples': len(times), 'arms': {}}
    bend_values = bends(after_world)
    for side in ('L', 'R'):
        upper, forearm, hand = ['Bip01 '+side+' '+part for part in ('UpperArm', 'Forearm', 'Hand')]
        hand_error = float(np.linalg.norm(after_world[hand][1]-before_world[hand][1], axis=1).max())
        orientation_error = float(angular_distance(after_world[hand][0], before_world[hand][0]).max())
        shoulder_change = float(np.linalg.norm(after_world[upper][1]-before_world[upper][1], axis=1).max())
        reach = np.linalg.norm(after_world[hand][1]-after_world[upper][1], axis=1)
        length = np.linalg.norm(after[forearm][1], axis=1)+np.linalg.norm(after[hand][1], axis=1)
        row = {'maximum_hand_error_units': hand_error, 'maximum_hand_orientation_error_degrees': orientation_error,
               'maximum_shoulder_change_units': shoulder_change, 'minimum_bend': float(bend_values[side].min()),
               'maximum_reach_fraction': float((reach/length).max()), 'maximum_forearm_step_degrees': {}}
        assert hand_error < .01 and orientation_error < .05
        assert shoulder_change < 1 and row['minimum_bend'] > 0 and row['maximum_reach_fraction'] < .981
        for hz in (30, 60, 75, 144):
            next_times = (times+1/hz) % new.stop_time
            old_next, new_next = sample(old, next_times), sample(new, next_times)
            a = float(angular_distance(before[forearm][0], old_next[forearm][0]).max())
            b = float(angular_distance(after[forearm][0], new_next[forearm][0]).max())
            row['maximum_forearm_step_degrees'][str(hz)] = {'before': a, 'after': b}
            assert b < a*.65, (side, hz, a, b)
        report['arms'][side] = row
    report['loop_rotation_error_degrees'] = max(float(angular_distance(after[name][0][:1], after[name][0][-1:])[0]) for name in ARMS)
    assert report['loop_rotation_error_degrees'] < 1e-5
    #sample across the loop boundary too; an exact endpoint alone can hide a velocity seam.
    epsilon = 1/9600
    seam_times = np.array([new.stop_time-epsilon, 0, epsilon])
    old_seam, seam = sample(old, seam_times), sample(new, seam_times)
    report['loop_velocity_difference_degrees_per_second'] = {}
    for name in sorted(ARMS):
        values = {}
        for label, pose in (('before', old_seam), ('after', seam)):
            rotations = pose[name][0]
            incoming = Rotation.from_matrix(rotations[0].T @ rotations[1]).as_rotvec()/epsilon
            outgoing = Rotation.from_matrix(rotations[1].T @ rotations[2]).as_rotvec()/epsilon
            values[label] = float(np.degrees(np.linalg.norm(incoming-outgoing)))
        report['loop_velocity_difference_degrees_per_second'][name] = values
    seams = report['loop_velocity_difference_degrees_per_second'].values()
    assert max(row['after'] for row in seams) < max(row['before'] for row in seams)
    phases = np.arange(128)/128
    sprint = sample(new, phases*new.stop_time)
    report['blend_minimum_bend'] = {}
    for gait in ('Gallop', 'SprintLeft', 'SprintRight'):
        sequence = load_nif(ROOT/'mod'/RELATIVE.parent/('SpecialIdle_DrvHorse_Rider_'+gait+'.kf')).roots[0]
        other = sample(sequence, phases*sequence.stop_time)
        minimum = 1
        for weight in np.linspace(0, 1, 33):
            minimum = min(minimum, *(float(values.min()) for values in bends(world(blend(sprint, other, weight))).values()))
        assert minimum > -.05, (gait, minimum)
        report['blend_minimum_bend'][gait] = minimum
    return report


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--candidate', type=Path, default=WORK/'candidate'/RELATIVE)
    parser.add_argument('--report', type=Path, default=WORK/'sprint-arms.json')
    parser.add_argument('--refresh-fixture', action='store_true')
    args = parser.parse_args()
    report = validate(args.candidate)
    args.report.parent.mkdir(parents=True, exist_ok=True)
    args.report.write_text(json.dumps(report, indent=2)+'\n')
    if args.refresh_fixture:
        path = ROOT/'tests/fixtures/horse-stance-native.json.gz'
        fixtures = json.loads(gzip.decompress(path.read_bytes()))
        sequence = load_nif(args.candidate).roots[0]
        for fixture in fixtures:
            if fixture['gait'] != 'Sprint':
                continue
            pose = sample(sequence, np.array([fixture['phase']*sequence.stop_time]))
            for name in ARMS:
                x, y, z, w = Rotation.from_matrix(pose[name][0][0]).as_quat()
                fixture['pose'][name]['q'] = [w, x, y, z]
            fixture['source_sha256'] = report['after_sha256']
        path.write_bytes(gzip.compress(json.dumps(fixtures, separators=(',', ':')).encode(), mtime=0))
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
