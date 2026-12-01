"""Run the recovery permission, breadcrumb and avoid-list policy."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
with TemporaryDirectory() as directory:
    for flags, name in ((['-O2', '-Wall', '-Wextra', '-Werror'], 'release'),
                        (['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer'], 'sanitized')):
        binary = Path(directory) / name
        subprocess.run(['g++', '-std=c++17', *flags, '-I', str(root),
                        str(root / 'tests/RecoveryPolicyHarness.cpp'), '-o', str(binary)], check=True)
        subprocess.run([str(binary)], check=True)
