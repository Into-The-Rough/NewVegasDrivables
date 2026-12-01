#!/usr/bin/env python3
from pathlib import Path
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
source = re.sub(r'^#include.*$', '', (ROOT / 'drivables/BicycleRoads.cpp').read_text(), flags=re.MULTILINE)
fixture = (ROOT / 'tests/BicycleRoadsHarness.cpp').read_text()
with tempfile.TemporaryDirectory(prefix='bicycle-roads-') as temp:
    path = Path(temp) / 'roads.cpp'
    path.write_text(fixture.replace('//PRODUCTION', source))
    for name, flags in [('optimized', ['-O2']), ('sanitized', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie'])]:
        exe = Path(temp) / name
        subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', *flags,
                        '-I', str(ROOT), str(path), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
