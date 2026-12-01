import json
from pathlib import Path

import numpy as np
from scipy.spatial.transform import Rotation

import build_small_plane_driver_kf
from build_hoverbike_rider_kf import set_rotation
from validate_motorcycle_rider_kf import load_nif, animation_pose

ROOT = Path(__file__).resolve().parents[1]
SKELETON = ROOT / 'assets/work/street_cleaner/source/vanilla_skeleton.nif'
OUTPUT = ROOT / 'mod/meshes/drivables/street_cleaner/SpecialIdle_DrvStreetCleaner.kf'
SEAT = np.array((-125.3, 0.0, 0.0))
PELVIS = np.array((-125.3, 0.0, 56.0))
GRIP = (37.0, 12.0, 18.0)
FOOT = (47.3, 15.0, -27.0)


def main():
    build_small_plane_driver_kf.SKELETON = SKELETON
    build_small_plane_driver_kf.build(OUTPUT, b'SpecialIdle_DrvStreetCleaner', GRIP, FOOT)
    data, skeleton = load_nif(OUTPUT), load_nif(SKELETON)
    clip = data.roots[0]
    links = {b.get_node_name(): b for b in clip.controlled_blocks}
    root_link = links[b'Bip01 NonAccum']
    #0x4a0c90 stores [cos,sin;-sin,cos]: the road publisher turns clockwise
    pose = animation_pose(skeleton, clip)
    turn = Rotation.from_euler('z', -90, degrees=True).as_matrix()
    set_rotation(root_link, turn @ np.array(pose(b'Bip01 NonAccum')[0]))
    root = root_link.interpolator
    for point in [root.translation] + [k.value for k in root.data.translations.keys]:
        value = turn @ np.array((point.x, point.y, point.z))
        point.x, point.y, point.z = value
    pose = animation_pose(skeleton, clip)
    delta = PELVIS - SEAT
    target = np.array((-delta[1], delta[0], delta[2]))
    shift = target - np.array(pose(b'Bip01 Pelvis')[1])
    for point in [root.translation] + [k.value for k in root.data.translations.keys]:
        point.x += shift[0]
        point.y += shift[1]
        point.z += shift[2]
    with OUTPUT.open('wb') as stream:
        data.write(stream)
    pose = animation_pose(skeleton, load_nif(OUTPUT).roots[0])
    names = ['Bip01 Pelvis', 'Bip01 Spine', 'Bip01 Neck', 'Bip01 Head']
    names += [f'Bip01 {side} {part}' for side in ('L', 'R') for part in ('Clavicle', 'UpperArm', 'Forearm', 'Hand', 'Finger1', 'Thigh', 'Calf', 'Foot')]
    points = {}
    for name in names:
        value = pose(name.encode())[1]
        points[name] = list(SEAT + np.array((value[1], -value[0], value[2])))
    expected = {}
    for side, sign in [('L', 1), ('R', -1)]:
        expected[f'Bip01 {side} Finger1'] = PELVIS + np.array((GRIP[0], sign * GRIP[1], GRIP[2]))
        expected[f'Bip01 {side} Foot'] = PELVIS + np.array((FOOT[0], sign * FOOT[1], FOOT[2]))
    errors = {name: float(np.linalg.norm(np.array(points[name]) - wanted)) for name, wanted in expected.items()}
    assert max(errors.values()) < 0.1, errors
    report = {'idle_local_id': '000D4A', 'model': 'drivables\\street_cleaner\\SpecialIdle_DrvStreetCleaner.kf',
        'driver_root': list(SEAT), 'pelvis': list(PELVIS), 'contact_error_units': errors, 'pose_points': points,
        'seat_surface_z': 50.2, 'pelvis_above_seat': 5.8, 'runtime_axis_degrees': -90, 'runtime_tested': False}
    (ROOT / 'assets/work/street_cleaner/driver_report.json').write_text(json.dumps(report, indent=2) + '\n')


if __name__ == '__main__':
    main()
