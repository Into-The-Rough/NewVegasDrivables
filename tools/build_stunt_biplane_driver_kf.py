"""Fit the Rusty Biplane pilot low in the cockpit tub, hands on a centre stick."""
import argparse
import json
from pathlib import Path
from build_small_plane_driver_kf import build, install_idle, OUTPUT as SMALL_PLANE_CLIP

ROOT = Path(__file__).resolve().parents[1]
OUTPUT = SMALL_PLANE_CLIP.with_name('SpecialIdle_DrvStuntBiplanePilot.kf')
SEQUENCE = b'SpecialIdle_DrvStuntBiplanePilot'
FORM_ID = 0x0124BA70
EDITOR_ID = 'DrvStuntBiplanePilotIdle'
SEAT = tuple(json.loads((ROOT / 'mod/meshes/drivables/stunt_biplanes/build_report.json').read_text())['pilot_seat'])
GRIP = (44, 7, 10)
FOOT = (45, 12, -32)


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--install-idle', action='store_true')
    args = parser.parse_args()
    build(OUTPUT, SEQUENCE, GRIP, FOOT)
    if args.install_idle:
        install_idle(FORM_ID, EDITOR_ID, OUTPUT.name)
