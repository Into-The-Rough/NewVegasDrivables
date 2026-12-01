#!/usr/bin/env python3
from pathlib import Path
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / 'drivables/BicycleRoadPatch.cpp').read_text()
source = re.sub(r'^#include.*$', '', source, flags=re.MULTILINE)
# The production Win32 stream layout is asserted by MSVC, the fixture uses host pointers.
source = re.sub(r'^\s*static_assert\(.*VertexStream.*\);', '', source, flags=re.MULTILINE)
fixture = (ROOT / 'tests/BicycleRoadPatchHarness.cpp').read_text()
with tempfile.TemporaryDirectory(prefix='bicycle-patch-') as temp:
    path = Path(temp) / 'patch.cpp'
    path.write_text(fixture.replace('//PRODUCTION', source))
    for name, flags in [('optimized', ['-O2']), ('sanitized', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie'])]:
        exe = Path(temp) / name
        subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-Wno-missing-field-initializers', *flags,
                        '-I', str(ROOT), str(path), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
