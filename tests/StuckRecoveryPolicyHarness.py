"""Run the stuck recovery search policy against recorded and synthetic ground."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
with TemporaryDirectory() as directory:
    for flags, name in ((['-O2', '-Wall', '-Wextra', '-Werror'], 'release'),
                        (['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer'], 'sanitized')):
        binary = Path(directory) / name
        subprocess.run(['g++', '-std=c++17', *flags, '-I', str(root),
                        str(root / 'tests/StuckRecoveryPolicyHarness.cpp'), '-o', str(binary)], check=True)
        subprocess.run([str(binary)], check=True)
