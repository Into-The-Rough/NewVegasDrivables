"""Read back cycling KFs and measure the shipped skeleton's contact reach throughout each loop."""
import argparse
import json
import math
from pathlib import Path

import numpy as np
from scipy.spatial.transform import Rotation

from cycle_polish_geometry import POSTURE, SPINE_SEGMENTS, apply_world_rotation, bind, posture, presentation, sample, segment_angles, world
from finalize_cyclist_shoulders import load


def measure(path):
    count = 481
    local = sample(path, count)
    original = world(local)
    chest, gaze = posture(local)
    segments = segment_angles(local)
    local = presentation(local)
    pose = world(local)
    sequence = load(path).roots[0]
    errors = []
    target = POSTURE[path.stem.removeprefix('SpecialIdle_DrvCy_')]
    if np.max(np.abs(chest - target)) > 2 or gaze.min() < -7 or gaze.max() > 3:
        errors.append('posture or gaze outside fitted range')
    spine = np.array([segments[start] for start, _ in SPINE_SEGMENTS])
    if np.any(np.diff(spine, axis=0) < 0) or np.any(np.diff(spine, axis=0) > 12):
        errors.append('arched or sharply folded spine')
    if segments['Neck1'].min() < 7 or segments['Neck1'].max() > 25:
        errors.append('neck outside relaxed forward range')
    if len(sequence.controlled_blocks) != 53 or sequence.cycle_type != 0 or sequence.frequency != 1:
        errors.append('sequence shape/rate/cycle')
    seam = 0
    for block in sequence.controlled_blocks:
        track = block.interpolator.data
        if track and track.num_rotation_keys:
            keys = track.quaternion_keys
            q = Rotation.from_quat([[k.value.x, k.value.y, k.value.z, k.value.w] for k in (keys[0], keys[-1])])
            seam = max(seam, math.degrees((q[0].inv() * q[1]).magnitude()))
        if block.get_node_name() not in (b'Bip01 Pelvis', b'Bip01 Spine'):
            name = block.get_node_name().decode()
            if np.max(np.abs(local[name][1] - bind[name][1])) > .001:
                errors.append('changed bind translation: ' + name)
    if seam > .001:
        errors.append('open loop seam')
    if np.mean(original['Bip01 Head'][1][:, 1]) < 0:
        errors.append('backwards facing')
    arms, legs = {}, {}
    offset = np.array([0, -26, 6])
    for side in ('L', 'R'):
        shoulder = pose['Bip01 ' + side + ' UpperArm'][1] + offset
        elbow = pose['Bip01 ' + side + ' Forearm'][1] + offset
        hand = pose['Bip01 ' + side + ' Hand'][1] + offset
        grip = np.array([-14.34731 if side == 'L' else 14.34731, -7.207295, 74.88167])
        direction = grip - elbow
        direction /= np.linalg.norm(direction, axis=1)[:, None]
        wrist = grip - direction * 5 + np.array([0, 0, 2.5])
        reach = np.linalg.norm(elbow - shoulder, axis=1) + np.linalg.norm(hand - elbow, axis=1)
        reserve = reach - np.linalg.norm(wrist - shoulder, axis=1)
        upper, lower = np.linalg.norm(elbow - shoulder, axis=1), np.linalg.norm(hand - elbow, axis=1)
        distance = np.linalg.norm(wrist - shoulder, axis=1)
        angle = np.rad2deg(np.arccos(np.clip((upper * upper + lower * lower - distance * distance)
                                           / (2 * upper * lower), -1, 1)))
        arms[side] = {'minimum_reserve_units': float(reserve.min()), 'chain_length_units': float(reach.mean()),
                      'elbow_angle_degrees': [float(angle.min()), float(angle.mean()), float(angle.max())]}
        if angle.min() < 80:
            errors.append('overfolded elbow: ' + side)
        if reserve.min() < 3:
            errors.append('arm near extension: ' + side)
        thigh = pose['Bip01 ' + side + ' Thigh'][1] + offset
        knee = pose['Bip01 ' + side + ' Calf'][1] + offset
        foot = pose['Bip01 ' + side + ' Foot'][1] + offset
        upper, lower = np.linalg.norm(knee - thigh, axis=1), np.linalg.norm(foot - knee, axis=1)
        #the rest pose must reach every possible held crank phase, not just the donor's rest feet
        worst = 1e6
        for phase in np.linspace(0, 1, 73):
            angles = np.full(count, phase * 2 * math.pi - 2.2769281638240604) if 'Rest' in path.name else np.linspace(0, 2 * math.pi, count) - 2.2769281638240604
            spindle = np.array([10.16700077, 6.99999905, -8.67067242]) if side == 'L' else np.array([-8.2831583, -7.00000191, 10.48756695])
            x = np.cos(angles) * spindle[0] + np.sin(angles) * spindle[2]
            z = -np.sin(angles) * spindle[0] + np.cos(angles) * spindle[2]
            stroke = np.maximum(0, -z / np.hypot(spindle[0], spindle[2]))
            pitch = np.deg2rad(25) * stroke * stroke * (3 - 2 * stroke)
            ankle_up = 1.8 + 6.8 * np.cos(pitch) + 4.5 * np.sin(pitch)
            ankle_back = 4.5 * np.cos(pitch) - 6.8 * np.sin(pitch)
            ankle = np.column_stack((np.full(count, -spindle[1]), x - 8.48044014 - ankle_back, z + 20.0797329 + ankle_up))
            distance = np.linalg.norm(ankle - thigh, axis=1)
            worst = min(worst, float(np.min(upper + lower - distance)))
            if 'Rest' not in path.name:
                break
        legs[side] = {'minimum_reserve_units': worst, 'chain_length_units': float((upper + lower).mean())}
        if worst < .5:
            errors.append('leg near extension: ' + side)
    return {'file': str(path), 'loop_gap_degrees': seam,
            'chest_forward_degrees': [float(chest.min()), float(chest.mean()), float(chest.max())],
            'gaze_up_degrees': [float(gaze.min()), float(gaze.mean()), float(gaze.max())],
            'segment_forward_degrees': {name: [float(angle.min()), float(angle.mean()), float(angle.max())]
                                        for name, angle in segments.items()},
            'arms': arms, 'legs': legs, 'errors': errors}


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('files', type=Path, nargs='+')
    parser.add_argument('--report', type=Path)
    args = parser.parse_args()
    reports = [measure(path) for path in args.files]
    if args.report:
        args.report.write_text(json.dumps(reports, indent=2))
    print(json.dumps(reports, indent=2))
    if any(report['errors'] for report in reports):
        raise SystemExit(1)


if __name__ == '__main__':
    main()
