"""A car never slows, stops or backs out for a car closing on it from behind, unless its own line crosses into that car's lane."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
with TemporaryDirectory(prefix='race-rear-') as tmp:
    exe = Path(tmp)/'rear'
    subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-I.',
                    'tests/RaceRearApproachHarness.cpp', '-o', str(exe)], cwd=root, check=True)
    subprocess.run([str(exe)], cwd=root, check=True)
