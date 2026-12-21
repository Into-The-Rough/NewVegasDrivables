"""Run the road fleet against the shipped driving profiles."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]

with tempfile.TemporaryDirectory(prefix='fleet-calibration-') as directory:
    for mode, flags in (('release', ['-O2']),
                        ('sanitized', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie'])):
        exe = Path(directory) / mode
        subprocess.run(['g++', '-std=c++17', *flags, '-DFLEET_PRODUCTION_CONFIG', '-I', '.',
                        '-include', 'tests/msvc_compat.h', '-include', 'cstdio',
                        'tests/FleetCalibration.cpp', 'drivables/ConfigDocument.cpp',
                        'drivables/ConfigKeys.cpp', 'drivables/ProfileConfig.cpp',
                        '-o', str(exe)], cwd=ROOT, check=True)
        result = subprocess.run([str(exe), 'config/NewVegasDrivables.ini'], cwd=ROOT, text=True, stdout=subprocess.PIPE)
        print(result.stdout, flush=True)
        result.check_returncode()
        rows = {line.split('\t')[0] for line in result.stdout.splitlines()}
        assert {'Vehicle33', 'Vehicle39', 'Vehicle41', 'Vehicle42', 'Vehicle52', 'Vehicle53'} <= rows
        assert not rows.intersection({'Vehicle35', 'Vehicle36', 'Vehicle40', 'Vehicle47', 'Vehicle48', 'Vehicle65'})
