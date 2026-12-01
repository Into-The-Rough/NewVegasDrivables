"""Fit the B-29 pilot to the native seat and control wheel."""
import argparse
from build_small_plane_driver_kf import build, install_idle, OUTPUT as SMALL_PLANE_CLIP

OUTPUT = SMALL_PLANE_CLIP.with_name('SpecialIdle_DrvB29Pilot.kf')
SEQUENCE = b'SpecialIdle_DrvB29Pilot'
FORM_ID = 0x0124BA6E
SEAT = (660, 56.535, 167.28)
GRIP = (53.75, 21.5, 36.02)
FOOT = (35, 12, -23)


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--install-idle', action='store_true')
    args = parser.parse_args()
    build(OUTPUT, SEQUENCE, GRIP, FOOT)
    if args.install_idle:
        install_idle(FORM_ID, 'DrvB29PilotIdle', OUTPUT.name)
