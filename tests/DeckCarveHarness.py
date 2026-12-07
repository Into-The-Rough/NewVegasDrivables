"""Run skateboard steering and kick propulsion with the shipped vehicle profiles."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory() as temp:
    exe = Path(temp) / 'deck_carve'
    sources = [root / 'tests/DeckCarveHarness.cpp']
    sources += [root / 'drivables' / name for name in
                ('ConfigDocument.cpp', 'ConfigKeys.cpp', 'ProfileConfig.cpp', 'SteeringRuntime.cpp')]
    subprocess.run(['g++', '-O2', '-std=c++17', '-include', str(root / 'tests/msvc_compat.h'),
                    '-I', str(root), *map(str, sources), '-o', str(exe)], check=True)
    subprocess.run([str(exe), str(root / 'config/NewVegasDrivables.ini')], check=True)
