#!/usr/bin/env python3
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory
root = Path(__file__).resolve().parents[1]
with TemporaryDirectory(prefix='garage-manage-') as tmp:
    exe = Path(tmp) / 'harness'
    subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-I', str(root), str(root / 'tests/GarageManagePolicyHarness.cpp'), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
