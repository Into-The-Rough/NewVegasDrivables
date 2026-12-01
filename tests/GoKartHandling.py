import subprocess
import tempfile
from pathlib import Path

root = Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory(prefix='kart-handling-') as temporary:
    executable = Path(temporary) / 'handling'
    subprocess.run(['g++', '-std=c++17', '-O2', '-include', 'tests/msvc_compat.h',
                    'tests/GoKartHandlingHarness.cpp', 'drivables/VehicleAddonProfiles.cpp',
                    'drivables/ProfileConfig.cpp', 'drivables/ConfigKeys.cpp',
                    '-o', str(executable)], cwd=root, check=True)
    subprocess.run([str(executable)], cwd=root, check=True)
