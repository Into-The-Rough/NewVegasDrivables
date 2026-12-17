"""Fit the Flea driver's idle to the seat, yoke and footwell."""
from pathlib import Path
from tempfile import TemporaryDirectory

import numpy as np
from scipy.spatial.transform import Rotation

from author_kit.pyffi_compat import load_nif as load_format
load_format()
import build_small_plane_driver_kf as pilot
from build_hoverbike_rider_kf import set_rotation
from build_roadside_burst import BSA, BSAReader
from fit_boat_driver import relax
from validate_motorcycle_rider_kf import animation_pose, load_nif

NAME = 'SpecialIdle_DrvFusionFleaDriver'
OUTPUT = pilot.DONOR.with_name(NAME + '.kf')
SEAT_HEIGHT = 40.


def fit(skeleton_file):
    pilot.SKELETON = skeleton_file
    pilot.build(OUTPUT, NAME.encode(), (36, 13, 26), (57, 8, -8), prepare=relax)
    data = load_nif(OUTPUT)
    clip = data.roots[0]
    skeleton = load_nif(skeleton_file)
    link = next(b for b in clip.controlled_blocks if b.get_node_name() == b'Bip01 NonAccum')
    pose = animation_pose(skeleton, clip)
    set_rotation(link, Rotation.from_euler('z', -90, degrees=True).as_matrix() @ pose(b'Bip01 NonAccum')[0])
    pose = animation_pose(skeleton, clip)
    delta = -np.array(pose(b'Bip01 Pelvis')[1])
    for point in [link.interpolator.translation] + [k.value for k in link.interpolator.data.translations.keys]:
        point.x += delta[0]
        point.y += delta[1]
        point.z += delta[2]
    with OUTPUT.open('wb') as stream:
        data.write(stream)
    clip = load_nif(OUTPUT).roots[0]
    pose = animation_pose(skeleton, clip)
    for name, target in [('Pelvis', (0, 0, 40)), ('L Finger1', (36, 13, 66)),
                         ('R Finger1', (36, -13, 66)), ('L Foot', (57, 8, 32)), ('R Foot', (57, -8, 32))]:
        x, y, z = pose(('Bip01 ' + name).encode())[1]
        np.testing.assert_allclose((y, -x, z + SEAT_HEIGHT), target, atol=.05, err_msg=name)
    print(f'{NAME}: contacts fitted, head joint z={pose(b"Bip01 Head")[1][2] + SEAT_HEIGHT:.1f}, duration={clip.stop_time-clip.start_time:g}')


if __name__ == '__main__':
    with TemporaryDirectory() as tmp:
        skeleton = Path(tmp) / 'skeleton.nif'
        skeleton.write_bytes(BSAReader(BSA).extract('meshes/characters/_male/skeleton.nif'))
        fit(skeleton)
