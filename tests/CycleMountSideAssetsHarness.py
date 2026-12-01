"""Validate the right-side mount against the accepted left clip and seated pose."""
from pathlib import Path
import os
import subprocess
import sys
import tempfile

import numpy as np

if os.environ.get('PYTHONHASHSEED') != '0':
    sys.exit(subprocess.call([sys.executable, *sys.argv], env={**os.environ, 'PYTHONHASHSEED': '0'}))

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
from build_cycle_transitions import PACK, mirror_mount, DONOR_SECONDS, SECONDS
from cycle_polish_geometry import sample, world
from finalize_cyclist_shoulders import load

source = PACK / 'SpecialIdle_DrvCy_Mount.kf'
right = PACK / 'SpecialIdle_DrvCy_MountRight.kf'
left_pose, right_pose, rest = [world(sample(p, 205)) for p in
                               (source, right, PACK / 'SpecialIdle_DrvCy_Rest.kf')]
sequence = load(right).roots[0]
assert sequence.name == b'SpecialIdle_DrvCy_MountRight'
assert len(sequence.controlled_blocks) == 53
assert abs(sequence.stop_time - SECONDS) < .00001 and sequence.cycle_type == 2
assert [k.value for k in sequence.text_keys.text_keys] == [b'start', b'end']
reflect = np.diag([-1., 1., 1.])
end = round(DONOR_SECONDS * 120) + 1
for name in ('Pelvis', 'Head', 'L Hand', 'R Hand', 'L Foot', 'R Foot'):
    other = name.replace('L ', 'R ') if name.startswith('L ') else name.replace('R ', 'L ')
    expected = left_pose['Bip01 ' + other][1][:end] @ reflect
    assert np.max(np.linalg.norm(right_pose['Bip01 ' + name][1][:end] - expected, axis=1)) < .002, name
for name, (rotation, position) in right_pose.items():
    assert np.isfinite(rotation).all() and np.isfinite(position).all(), name
    assert np.max(abs(np.linalg.det(rotation) - 1)) < .00001, name
    assert np.linalg.norm(position[-1] - rest[name][1][0]) < .0001, name
    assert np.max(abs(rotation[-1] - rest[name][0][0])) < .00001, name
with tempfile.TemporaryDirectory(prefix='cycle-mirror-') as directory:
    rebuilt = Path(directory) / right.name
    mirror_mount(source, rebuilt)
    assert rebuilt.read_bytes() == right.read_bytes()
print('PASS right mount: native controls/timing, reflected leg-over path, proper rotations, exact accepted seat endpoint and reproducible asset')
