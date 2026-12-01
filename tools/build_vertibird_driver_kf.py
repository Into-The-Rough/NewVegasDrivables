"""Author the cockpit pilot with an owned root and native curled fingers."""
import argparse
import math
import struct
from pathlib import Path
import numpy as np
from scipy.spatial.transform import Rotation
from build_hoverbike_rider_kf import DONOR, SKELETON, set_rotation, fit_limb
from validate_motorcycle_rider_kf import load_nif, animation_pose

ROOT = Path(__file__).resolve().parents[1]
OUTPUT = DONOR.with_name('SpecialIdle_DrvVertibirdPilot.kf')
SEQUENCE = b'SpecialIdle_DrvVertibirdPilot'
FORM_ID = 0x0124BA6C


def build():
    data, skeleton = load_nif(DONOR), load_nif(SKELETON)
    sequence = data.roots[0]
    sequence.name = SEQUENCE
    links = {link.get_node_name(): link for link in sequence.controlled_blocks}
    links[b'Bip01 NonAccum'].priority = 90
    original = animation_pose(skeleton, load_nif(DONOR).roots[0])
    pelvis = np.array(original(b'Bip01 Pelvis')[1])
    set_rotation(links[b'Bip01 Spine'], np.array(original(b'Bip01 NonAccum')[0]).T
        @ Rotation.from_euler('x', 18, degrees=True).as_matrix() @ original(b'Bip01 Spine')[0])
    for side, sign in [('L', 1), ('R', -1)]:
        upper, forearm, hand, finger = [f'Bip01 {side} {part}'.encode()
            for part in ('UpperArm', 'Forearm', 'Hand', 'Finger1')]
        clavicle = f'Bip01 {side} Clavicle'.encode()
        pose = animation_pose(skeleton, sequence)
        set_rotation(links[clavicle], np.array(pose(b'Bip01 Neck')[0]).T
            @ Rotation.from_euler('z', -sign*22, degrees=True).as_matrix() @ pose(clavicle)[0])
        rotation = np.array(original(hand)[0])
        target = pelvis + (-sign*26, 59, 18)
        for _ in range(40):
            pose = animation_pose(skeleton, sequence)
            set_rotation(links[hand], np.array(pose(forearm)[0]).T @ rotation)
            pose = animation_pose(skeleton, sequence)
            offset = np.array(pose(finger)[1])-pose(hand)[1]
            fit_limb(sequence, skeleton, (upper, forearm, hand),
                f'Bip01 {side} Clavicle'.encode(), target-offset, np.array(original(forearm)[1]))
            pose = animation_pose(skeleton, sequence)
            set_rotation(links[hand], np.array(pose(forearm)[0]).T @ rotation)
            pose = animation_pose(skeleton, sequence)
            wrist = np.array(pose(hand)[1])
            axis = np.mean([pose(f'Bip01 {side} Finger{i}'.encode())[1] for i in range(1,5)], axis=0)-wrist
            forward = wrist-pose(forearm)[1]
            axis /= np.linalg.norm(axis)
            forward /= np.linalg.norm(forward)
            bend = math.acos(float(np.clip(np.dot(axis, forward), -1, 1)))
            if bend <= math.radians(23):
                break
            cross = np.cross(axis, forward)
            rotation = Rotation.from_rotvec(cross/np.linalg.norm(cross)
                * .8*(bend-math.radians(22.5))).as_matrix() @ rotation
        else:
            raise RuntimeError('wrist fit did not converge')
    for side in 'LR':
        foot, toe, calf = [f'Bip01 {side} {part}'.encode() for part in ('Foot', 'Toe0', 'Calf')]
        pose = animation_pose(skeleton, sequence)
        direction = np.array(pose(toe)[1])-pose(foot)[1]
        direction /= np.linalg.norm(direction)
        level = direction.copy()
        level[2] = 0
        level /= np.linalg.norm(level)
        axis = np.cross(direction, level)
        turn = Rotation.from_rotvec(axis/np.linalg.norm(axis)
            * math.acos(float(np.clip(np.dot(direction, level), -1, 1)))).as_matrix()
        set_rotation(links[foot], np.array(pose(calf)[0]).T @ turn @ pose(foot)[0])
    with OUTPUT.open('wb') as stream:
        data.write(stream)


def install_idle():
    from add_hopper_records import (build_record, find_record, header_fields,
        record_count, replace_values, rewrite_record, subrecords)
    from make_esp import write_atomic
    path = ROOT/'dist/New Vegas Drivables.esm'
    source = path.read_bytes()
    editor = b'DrvVertibirdPilotIdle\0'
    try:
        existing = find_record(source, b'IDLE', FORM_ID)
    except ValueError as error:
        if 'is missing' not in str(error):
            raise
    else:
        assert dict(subrecords(existing))[b'EDID'] == editor
    donor = find_record(source, b'IDLE', 0x01000B28)
    model = b'Characters\\_male\\IdleAnims\\Drivables\\SpecialIdle_DrvVertibirdPilot.kf\0'
    values = replace_values(subrecords(donor), {b'EDID': editor, b'MODL': model})
    result, inserted = rewrite_record(source, b'IDLE', FORM_ID, build_record(b'IDLE', FORM_ID, values))
    result = bytearray(result)
    count_offset, next_offset = header_fields(result)
    assert record_count(result) == record_count(source) + int(inserted)
    struct.pack_into('<I', result, count_offset, record_count(result))
    next_id = struct.unpack_from('<I', result, next_offset)[0]
    struct.pack_into('<I', result, next_offset, max(next_id, (FORM_ID & 0xFFFFFF)+1))
    assert path.read_bytes() == source
    write_atomic(path, bytes(result))


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--install-idle', action='store_true')
    args = parser.parse_args()
    build()
    if args.install_idle:
        install_idle()
