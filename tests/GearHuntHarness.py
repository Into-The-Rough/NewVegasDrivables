"""Drive the geared fleet up hidden grades and at a light pedal, the gearbox must not hunt or strand."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]

# the stand-in body reports each interval before the next solver step, the game must read it at the same point
step = (ROOT / 'Drivables.cpp').read_text(encoding='utf-8', errors='replace')
step = step[step.index('static bool StepPatchDynamics('):]
reading = step.index('input.observedAccelerationLong = -HkDriveDrain(forward, left) / dt')
assert reading < step.index('DrivetrainRuntime::Step('), 'the load reading is taken after the solver step'

with tempfile.TemporaryDirectory(prefix='gear-hunt-') as directory:
    for mode, flags in (('release', ['-O2']),
                        ('sanitized', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie'])):
        exe = Path(directory) / mode
        subprocess.run(['g++', '-std=c++17', *flags, '-I', '.', '-include', 'tests/msvc_compat.h', '-include', 'cstdio',
                        'tests/GearHuntHarness.cpp', 'drivables/ProfileConfig.cpp', 'drivables/ConfigKeys.cpp',
                        '-o', str(exe)], cwd=ROOT, check=True)
        result = subprocess.run([str(exe)], cwd=ROOT, text=True, stdout=subprocess.PIPE)
        print(result.stdout, flush=True)
        result.check_returncode()
