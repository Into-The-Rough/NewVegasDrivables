"""Check the shipped hoverbike rider against its saddle, bars and instrument pod."""
from pathlib import Path
import json
import sys

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
from align_seat_idle_timing import stretch
from build_hoverbike_rider_kf import DONOR, OUTPUT, SKELETON, validate_pose
from validate_motorcycle_rider_kf import animation_pose, load_nif


def angle(a, b):
    return float(np.degrees(np.arccos(np.clip(np.dot(a, b)
        / (np.linalg.norm(a) * np.linalg.norm(b)), -1, 1))))


def main():
    validate_pose()
    skeleton = load_nif(SKELETON)
    clip = load_nif(OUTPUT).roots[0]
    pose = animation_pose(skeleton, clip)
    donor = animation_pose(skeleton, load_nif(DONOR).roots[0])
    pillion = load_nif(DONOR.with_name('SpecialIdle_DrvHoverBikePillion.kf')).roots[0]
    assert clip.start_time == pillion.start_time == 0
    assert clip.stop_time == pillion.stop_time == 600
    assert [k.time for k in clip.text_keys.text_keys if k.value == b'end'] == [clip.stop_time]
    passenger_end, = (k.time for k in pillion.text_keys.text_keys if k.value == b'end')
    assert passenger_end in (2, pillion.stop_time)
    tracks = {b.get_node_name(): b for b in clip.controlled_blocks}
    passenger = {b.get_node_name(): b for b in pillion.controlled_blocks}
    pelvis = np.array(pose(b'Bip01 Pelvis')[1])

    def point(name):
        raw = np.array(pose(name.encode())[1]) - pelvis
        return np.array((raw[1], -raw[0], raw[2])) + (-4, 0, 61)

    root = load_nif(ROOT / 'mod/meshes/drivables/hoverbike/hoverbike_onebody.nif').roots[0]
    seat = next(n for n in root.tree() if getattr(n, 'name', None) == b'HoverSeat')
    assert np.allclose(point('Bip01 Pelvis'), np.array(seat.translation.as_list()) + (0, 0, 3), atol=.001)
    body = next(n for n in root.tree() if getattr(n, 'name', None) == b'HoverBikeBody')
    matrix = body.get_transform(root)
    vertices = np.array([(v * matrix).as_list() for v in body.data.vertices])
    eye = point('Bip01 Head') + (14, 0, 6)
    assert eye[2] > vertices[:, 2].max() + 4
    panel = vertices[(vertices[:, 2] > 90) & (vertices[:, 0] > 40)]
    assert eye[0] < panel[:, 0].min() - 10
    report = {'eye': eye.tolist(), 'pod_top': float(vertices[:, 2].max()), 'limbs': {}}
    for side, sign in [('L', 1), ('R', -1)]:
        for part in ('Thigh', 'Calf', 'Foot'):
            name = f'Bip01 {side} {part}'.encode()
            #the driver holds until sequence stop, the passenger can loop the same pose sooner
            keys = passenger[name].interpolator.data.quaternion_keys
            assert [k.time for k in keys] == [pillion.start_time, passenger_end], name
            assert keys[0].value.get_hash() == keys[1].value.get_hash(), name
            stretch(keys, clip.start_time, clip.stop_time)
            assert tracks[name].interpolator.get_hash() == passenger[name].interpolator.get_hash()
        joints = {part: point(f'Bip01 {side} {part}') for part in
                  ('UpperArm', 'Forearm', 'Hand', 'Finger1', 'Thigh', 'Calf', 'Foot')}
        elbow = angle(joints['UpperArm'] - joints['Forearm'], joints['Hand'] - joints['Forearm'])
        knee = angle(joints['Thigh'] - joints['Calf'], joints['Foot'] - joints['Calf'])
        fingers = np.mean([point(f'Bip01 {side} Finger{i}') for i in range(1, 5)], axis=0)
        wrist = angle(fingers - joints['Hand'], joints['Hand'] - joints['Forearm'])
        assert 60 <= elbow <= 160, (side, elbow)
        assert 80 <= knee <= 155, (side, knee)
        assert wrist <= 25, (side, wrist)
        assert np.linalg.norm(joints['Finger1'] - (52.5, sign * 38, 85)) < .01
        grip = np.array((50.5, sign * 38, 82))
        assert np.linalg.norm(vertices - grip, axis=1).min() < 2
        for a, b in [('UpperArm', 'Forearm'), ('Forearm', 'Hand'), ('Thigh', 'Calf'), ('Calf', 'Foot')]:
            old = np.linalg.norm(np.array(donor(f'Bip01 {side} {a}'.encode())[1])
                                 - donor(f'Bip01 {side} {b}'.encode())[1])
            assert abs(np.linalg.norm(joints[a] - joints[b]) - old) < .001
        report['limbs'][side] = {'elbow': elbow, 'knee': knee, 'wrist': wrist}
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
