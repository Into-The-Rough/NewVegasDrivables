"""Tracked profiles hold their commanded full-lock yaw at speed, forwards and back, and still pivot."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory(prefix='tank-steer-') as folder:
    exe = Path(folder) / 'tank-steer'
    subprocess.run(['g++', '-std=c++17', '-O2', '-I', str(root), '-include', 'tests/msvc_compat.h',
                    'tests/TankSteerHarness.cpp', 'drivables/ProfileConfig.cpp', 'drivables/ConfigKeys.cpp',
                    '-o', str(exe)], cwd=root, check=True)
    subprocess.run([str(exe)], cwd=root, check=True)
