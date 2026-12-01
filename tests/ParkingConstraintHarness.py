from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory(prefix='drivables-parking-') as folder:
    for name, flags in [('release', ['-O2']), ('sanitized', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie'])]:
        binary = Path(folder) / name
        subprocess.run(['g++', '-std=c++17', *flags, '-I', str(root),
                        str(root / 'tests/ParkingConstraintHarness.cpp'), '-o', str(binary)], check=True)
        subprocess.run([str(binary)], cwd=root, check=True)
