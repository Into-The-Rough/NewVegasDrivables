"""Exercise both authored Highwayman profiles through production config and parts."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
sources = ['tests/SuperchargedHighwaymanHarness.cpp', 'tests/VehicleAddonPartsLegacyFixtures.cpp',
           'drivables/VehicleAddonParts.cpp', 'drivables/ConfigDocument.cpp',
           'drivables/ConfigKeys.cpp', 'drivables/ProfileConfig.cpp']
with tempfile.TemporaryDirectory(prefix='supercharged-highwayman-') as temporary:
    for flags in (['-O2'], ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie']):
        executable = Path(temporary) / 'highwayman'
        subprocess.run(['g++', '-std=c++17', *flags, '-I', str(ROOT), '-include',
                        str(ROOT / 'tests/msvc_compat.h'), *[str(ROOT / s) for s in sources],
                        '-o', str(executable)], check=True)
        subprocess.run([str(executable)], cwd=ROOT, check=True)
