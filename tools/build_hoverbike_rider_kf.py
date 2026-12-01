"""Fit the hoverbike saddle, instrument clearance and handlebar grips."""
import argparse
import json
from pathlib import Path
import struct

import numpy as np
from scipy.spatial.transform import Rotation

from add_hopper_records import (build_record, find_record, header_fields,
    record_count, replace_values, rewrite_record, subrecords)
from validate_motorcycle_rider_kf import animation_pose, check_structure, load_nif

ROOT = Path(__file__).resolve().parents[1]
DONOR = ROOT / 'mod/meshes/characters/_male/idleanims/drivables/SpecialIdle_DrvMotorcycleRider.kf'
OUTPUT = DONOR.with_name('SpecialIdle_DrvHoverBikeRider.kf')
SKELETON = ROOT / 'assets/work/wheelchair/rider_sources/vanilla_skeleton.nif'
SEQUENCE = b'SpecialIdle_DrvHoverBikeRider'
FORM_ID = 0x01000C3E
EDITOR_ID = b'DrvHoverBikeBodyIdle\0'
MODEL = b'Characters\\_male\\IdleAnims\\Drivables\\SpecialIdle_DrvHoverBikeRider.kf\0'


def set_rotation(link, matrix):
    x, y, z, w = Rotation.from_matrix(matrix).as_quat()
    values = [link.interpolator.rotation]
    values.extend(key.value for key in link.interpolator.data.quaternion_keys)
    for value in values:
        value.w, value.x, value.y, value.z = w, x, y, z


def fit_limb(sequence, skeleton, names, parent, target, pole):
    links = {link.get_node_name(): link for link in sequence.controlled_blocks}
    thigh, calf, foot = names
    pose = animation_pose(skeleton, sequence)
    hip, knee, ankle = [np.array(pose(name)[1]) for name in names]
    upper, lower = np.linalg.norm(knee - hip), np.linalg.norm(ankle - knee)
    direction = target - hip
    distance = np.linalg.norm(direction)
    assert abs(upper - lower) < distance < upper + lower
    direction /= distance
    bend = pole - hip
    bend -= direction * np.dot(bend, direction)
    bend /= np.linalg.norm(bend)
    along = (upper * upper - lower * lower + distance * distance) / (2 * distance)
    joint = hip + direction * along + bend * np.sqrt(upper * upper - along * along)
    for name, child, parent, wanted in [(thigh, calf, parent, joint),
                        (calf, foot, thigh, target)]:
        pose = animation_pose(skeleton, sequence)
        rotation, origin = pose(name)
        current = np.array(pose(child)[1]) - origin
        desired = wanted - origin
        current /= np.linalg.norm(current)
        desired /= np.linalg.norm(desired)
        axis = np.cross(current, desired)
        sine = np.linalg.norm(axis)
        delta = Rotation.from_rotvec(axis / sine * np.arctan2(sine, np.dot(current, desired))).as_matrix()
        parent_rotation = np.array(pose(parent)[0])
        set_rotation(links[name], parent_rotation.T @ delta @ rotation)
    pose = animation_pose(skeleton, sequence)
    assert np.linalg.norm(np.array(pose(foot)[1]) - target) < .001


def fit_upper_body(sequence, skeleton):
    links = {link.get_node_name(): link for link in sequence.controlled_blocks}
    original = animation_pose(skeleton, load_nif(DONOR).roots[0])
    pelvis = np.array(original(b'Bip01 Pelvis')[1])
    spine_rotation = np.array(original(b'Bip01 Spine')[0])
    parent_rotation = np.array(original(b'Bip01 NonAccum')[0])
    set_rotation(links[b'Bip01 Spine'], parent_rotation.T
                 @ Rotation.from_euler('x', 18, degrees=True).as_matrix() @ spine_rotation)
    for side, sign in [('L', 1), ('R', -1)]:
        clavicle, upper, forearm, hand, finger = [f'Bip01 {side} {part}'.encode()
            for part in ('Clavicle', 'UpperArm', 'Forearm', 'Hand', 'Finger1')]
        pose = animation_pose(skeleton, sequence)
        set_rotation(links[clavicle], np.array(pose(b'Bip01 Neck')[0]).T
            @ Rotation.from_euler('z', -sign * 28, degrees=True).as_matrix() @ pose(clavicle)[0])
        rotation = (Rotation.from_euler('z', sign * 25, degrees=True).as_matrix()
                    @ original(hand)[0])
        pose = animation_pose(skeleton, sequence)
        set_rotation(links[hand], np.array(pose(forearm)[0]).T @ rotation)
        pose = animation_pose(skeleton, sequence)
        offset = np.array(pose(finger)[1]) - pose(hand)[1]
        target = pelvis + (-sign * 38, 56.5, 24)
        fit_limb(sequence, skeleton, (upper, forearm, hand), clavicle,
                 target - offset, np.array(original(forearm)[1]))
        pose = animation_pose(skeleton, sequence)
        set_rotation(links[hand], np.array(pose(forearm)[0]).T @ rotation)
        pose = animation_pose(skeleton, sequence)
        assert np.linalg.norm(np.array(pose(finger)[1]) - target) < .001


def build_pose():
    data, skeleton = load_nif(DONOR), load_nif(SKELETON)
    sequence = data.roots[0]
    sequence.name = SEQUENCE
    links = {link.get_node_name(): link for link in sequence.controlled_blocks}
    original = animation_pose(skeleton, sequence)
    pelvis = np.array(original(b'Bip01 Pelvis')[1])
    report = {}
    for side, sign in [('L', -1), ('R', 1)]:
        thigh, calf, foot = [f'Bip01 {side} {part}'.encode() for part in ['Thigh', 'Calf', 'Foot']]
        foot_rotation = np.array(original(foot)[0])
        target = pelvis + np.array([sign * 40, 20, -35.5])
        pole = pelvis + np.array([sign * 44, 34, -3])
        fit_limb(sequence, skeleton, (thigh, calf, foot), b'Bip01 Pelvis', target, pole)
        pose = animation_pose(skeleton, sequence)
        set_rotation(links[foot], np.array(pose(calf)[0]).T @ foot_rotation)
        pose = animation_pose(skeleton, sequence)
        assert np.linalg.norm(np.array(pose(foot)[1]) - target) < .01
        report[side] = {part: (np.array(pose(name)[1]) - pelvis).tolist()
                        for part, name in [('hip', thigh), ('knee', calf), ('ankle', foot)]}
    fit_upper_body(sequence, skeleton)
    with OUTPUT.open('wb') as stream:
        data.write(stream)
    validate_pose()
    report_path = ROOT / 'assets/work/hoverbike/rider_stance.json'
    report_path.write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))


def validate_pose():
    donor, result = load_nif(DONOR).roots[0], load_nif(OUTPUT).roots[0]
    names = [link.get_node_name() for link in donor.controlled_blocks]
    check_structure(result, SEQUENCE, 600, names)
    changed = {f'Bip01 {side} {part}'.encode() for side in ['L', 'R']
               for part in ['Thigh', 'Calf', 'Foot']}
    changed.add(b'Bip01 Spine')
    changed.update(f'Bip01 {side} {part}'.encode() for side in ['L', 'R']
                   for part in ['Clavicle', 'UpperArm', 'Forearm', 'Hand'])
    for before, after in zip(donor.controlled_blocks, result.controlled_blocks):
        assert before.priority == after.priority
        if before.get_node_name() not in changed:
            assert before.interpolator.get_hash() == after.interpolator.get_hash()
        else:
            assert before.interpolator.translation.as_tuple() == after.interpolator.translation.as_tuple()
            assert before.interpolator.scale == after.interpolator.scale
    skeleton = load_nif(SKELETON)
    old, new = animation_pose(skeleton, donor), animation_pose(skeleton, result)
    for side in ['L', 'R']:
        names = [f'Bip01 {side} {part}'.encode() for part in ['Thigh', 'Calf', 'Foot']]
        for first, second in zip(names, names[1:]):
            old_length = np.linalg.norm(np.array(old(first)[1]) - old(second)[1])
            new_length = np.linalg.norm(np.array(new(first)[1]) - new(second)[1])
            assert abs(old_length - new_length) < .001
        assert abs(new(names[1])[1][0]) > 30
        assert abs(new(names[2])[1][0]) > 39.9
        assert np.allclose(old(names[2])[0], new(names[2])[0], atol=.0001)
    print('hoverbike pose: saddle/legs preserved, torso upright and hands fitted to bars')


def install_idle():
    path = ROOT / 'dist/New Vegas Drivables.esm'
    data = path.read_bytes()
    try:
        existing = find_record(data, b'IDLE', FORM_ID)
    except ValueError as error:
        if 'is missing' not in str(error):
            raise
    else:
        assert dict(subrecords(existing))[b'EDID'] == EDITOR_ID
    donor = find_record(data, b'IDLE', 0x01000B28)
    values = replace_values(subrecords(donor), {b'EDID': EDITOR_ID, b'MODL': MODEL})
    result, inserted = rewrite_record(data, b'IDLE', FORM_ID, build_record(b'IDLE', FORM_ID, values))
    assert find_record(result, b'IDLE', 0x01000B28) == donor
    result = bytearray(result)
    count_offset, next_offset = header_fields(result)
    assert record_count(result) == record_count(data) + int(inserted)
    struct.pack_into('<I', result, count_offset, record_count(result))
    next_id = struct.unpack_from('<I', result, next_offset)[0]
    struct.pack_into('<I', result, next_offset, max(next_id, (FORM_ID & 0xFFFFFF) + 1))
    path.write_bytes(result)


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--pose-only', action='store_true')
    args = parser.parse_args()
    build_pose()
    if not args.pose_only:
        install_idle()
