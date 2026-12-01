#!/usr/bin/env python3
from pathlib import Path
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
# Production dependencies: BicycleGroundFit.h, BicycleGroundFit.cpp.
prefix = (ROOT / 'tests/BicycleGroundFitAdapter.inl').read_text().split('//PRODUCTION')[0]
prefix = prefix.replace('NiAVObject* m_parent = nullptr;',
                        'NiAVObject* m_parent = nullptr; NiAVObject* children[2] = {};')
prefix = prefix.replace('static int queries = 0, updates = 0;',
                        'static int queries = 0, updates = 0; static float groundF = 0, groundR = 0;')
prefix = prefix.replace('*ground = x > 0 ? 6 : 0;', '*ground = x > 0 ? groundF : groundR;')
prefix = prefix.replace('object->m_transformWorld.scale *= parent.scale;', '''object->m_transformWorld.scale *= parent.scale;
        for (auto* child : object->children) if (child) UpdateSceneObject((uint8_t*)child);''')
production = re.sub(r'^#include.*$', '', (ROOT / 'drivables/BicycleGroundFit.cpp').read_text(), flags=re.MULTILINE)
main = (ROOT / 'tests/BicycleLandingAdapter.inl').read_text()
with tempfile.TemporaryDirectory(prefix='bicycle-landing-') as temp:
    adapter = Path(temp) / 'adapter.cpp'
    adapter.write_text(prefix + production + main)
    for name, flags in [('optimized', ['-O2']), ('sanitized', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie'])]:
        for source in (ROOT / 'tests/BicycleLandingHarness.cpp', adapter):
            exe = Path(temp) / (name + source.stem)
            subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', *flags,
                            '-I', str(ROOT), str(source), '-o', str(exe)], check=True)
            subprocess.run([str(exe)], check=True)
