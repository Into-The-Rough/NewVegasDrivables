"""Exercise authored BicycleCoast.h gestures and their BicycleLife.h admission."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory(prefix='bicycle-coast-') as folder:
    exe = Path(folder) / 'coast'
    for options in (['-O2'], ['-O1', '-g', '-fsanitize=address,undefined', '-no-pie']):
        subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', *options,
                        str(root / 'tests/BicycleCoastHarness.cpp'), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
