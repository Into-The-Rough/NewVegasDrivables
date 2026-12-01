#!/usr/bin/env python3
from pathlib import Path
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / 'drivables/BicycleRenderDiagnostics.cpp').read_text()
source = re.sub(r'^#include.*$', '', source, flags=re.MULTILINE)
source = source.replace('(UInt32)Hook', '(uintptr_t)Hook')
fixture = (ROOT / 'tests/BicycleRenderDiagnosticsHarness.cpp').read_text()
with tempfile.TemporaryDirectory(prefix='bicycle-render-') as temp:
    path = Path(temp) / 'render.cpp'
    path.write_text(fixture.replace('//PRODUCTION', source))
    for name, flags in [('optimized', ['-O2']), ('sanitized', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie'])]:
        exe = Path(temp) / name
        subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', *flags,
                        '-I', str(ROOT), str(path), '-o', str(exe)], check=True)
        for mode in ('normal', 'fail'):
            subprocess.run([str(exe), mode], check=True)
