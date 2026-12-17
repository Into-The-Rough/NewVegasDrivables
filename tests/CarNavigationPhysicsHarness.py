"""Replay Ivanpah with production navigation and the recorded obstruction fixtures."""
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
TRACK = 'mod/config/drivables/races/ivanpah_buggy.txt'
FLEET = 'config/NewVegasDrivables.ini'


def run(exe, args, seed):
    env = os.environ.copy()
    for key in ('CORNER', 'LAPS', 'TRACE'):
        env.pop(key, None)
    env['SEED'] = str(seed)
    print(exe.name, 'seed', seed, flush=True)
    subprocess.run([str(exe), *args], cwd=ROOT, check=True, env=env)


with tempfile.TemporaryDirectory(prefix='ivanpah-replay-') as directory:
    for name, args in (
        ('CarNavigationHarness', ()),
        ('RecordedRaceNavigationHarness', ()),
        ('CarStalledObstacleHarness', (TRACK,)),
        ('CarRaceRecoveryHarness', (TRACK, FLEET)),
        ('CarNavigationPhysicsHarness', (TRACK, FLEET)),
    ):
        exe = Path(directory) / name
        subprocess.run(['g++', '-std=c++17', '-O1', '-I.', '-include', 'tests/msvc_compat.h',
                        f'tests/{name}.cpp', '-o', str(exe)], cwd=ROOT, check=True)
        #seed 1 at 100 ms brings a moving car and fixed scenery into the same sweep
        for seed in range(8 if name == 'CarNavigationPhysicsHarness' else 1):
            run(exe, args, seed)
