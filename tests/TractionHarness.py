"""Drive the heavy trucks up slopes and broken ground: tyres sized for the weight, a rear axle that keeps driving with a wheel in the air."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]

with tempfile.TemporaryDirectory(prefix='traction-') as directory:
    for mode, flags in (('release', ['-O2']),
                        ('sanitized', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie'])):
        exe = Path(directory) / mode
        subprocess.run(['g++', '-std=c++17', *flags, '-I', '.', '-include', 'tests/msvc_compat.h', '-include', 'cstdio',
                        'tests/TractionHarness.cpp', 'drivables/ProfileConfig.cpp', 'drivables/ConfigKeys.cpp',
                        '-o', str(exe)], cwd=ROOT, check=True)
        result = subprocess.run([str(exe)], cwd=ROOT, text=True, stdout=subprocess.PIPE)
        print(result.stdout, flush=True)
        result.check_returncode()
