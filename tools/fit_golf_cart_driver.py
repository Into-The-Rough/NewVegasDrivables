"""Fit a dedicated Golf Cart idle without changing the shared relaxed pose."""
import argparse
import numpy as np
from build_small_plane_driver_kf import build, install_idle, OUTPUT as PLANE_CLIP
from validate_motorcycle_rider_kf import load_nif, animation_pose
from build_hoverbike_rider_kf import SKELETON

OUTPUT = PLANE_CLIP.with_name('SpecialIdle_DrvGolfCartFitted.kf')
SEQUENCE = b'SpecialIdle_DrvGolfCartFitted'
FORM_ID = 0x0124BA6F
SEAT = np.array((-63., 19., 7.))
PELVIS = np.array((-63., 15.696444, 66.1))
GRIP = (47.81080, 9.87269, 21.67853)
FOOT = (39., 12., -42.96)


def fit():
    build(OUTPUT, SEQUENCE, GRIP, FOOT)
    data, skeleton = load_nif(OUTPUT), load_nif(SKELETON)
    clip = data.roots[0]
    pose = animation_pose(skeleton, clip)
    target = (PELVIS-SEAT)*(-1,-1,1)
    shift = target-np.array(pose(b'Bip01 Pelvis')[1])
    root = next(b.interpolator for b in clip.controlled_blocks
                if b.get_node_name() == b'Bip01 NonAccum')
    for point in [root.translation]+[k.value for k in root.data.translations.keys]:
        point.x += shift[0]
        point.y += shift[1]
        point.z += shift[2]
    with OUTPUT.open('wb') as stream:
        data.write(stream)


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--install-idle', action='store_true')
    args = parser.parse_args()
    fit()
    if args.install_idle:
        install_idle(FORM_ID, 'DrvGolfCartFittedIdle', OUTPUT.name)
