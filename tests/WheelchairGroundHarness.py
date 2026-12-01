#!/usr/bin/env python3
from pathlib import Path
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
# Production dependencies: WheelchairGround.cpp, WheelClearance.cpp, VehicleNodes.cpp.
prefix = (ROOT / 'tests/BicycleGroundFitAdapter.inl').read_text().split('//PRODUCTION')[0]
prefix += '\nusing NiNode = NiAVObject;\n'
prefix = prefix.replace('bool bicycle = true, motorcycle = false, oneBody = true;',
                        'bool bicycle = false, motorcycle = false, oneBody = true, humanPowered = true, rigidDeck = true;')
prefix = prefix.replace('static int queries = 0, updates = 0;', 'static int queries = 0, updates = 0;\nstatic float ground[4] = {};')
prefix = prefix.replace('float x, float, float, uint32_t', 'float x, float y, float, uint32_t')
prefix = prefix.replace('*ground = x > 0 ? 6 : 0;', '*ground = Drivables::ground[(x < 0 ? 2 : 0) + (y < 0 ? 1 : 0)];')
source = (ROOT / 'drivables/WheelchairGround.cpp').read_text()
source = re.sub(r'^#include.*$', '', source, flags=re.MULTILINE)
nodes = (ROOT / 'drivables/VehicleNodes.cpp').read_text()
start = nodes.index('\tvoid AddWorldUpOffset(')
end = nodes.index('\n\t}', start) + len('\n\t}')
source = 'namespace Drivables {\n' + nodes[start:end] + '\n}\n' + source
main = (ROOT / 'tests/WheelchairGroundAdapter.inl').read_text()
with tempfile.TemporaryDirectory(prefix='wheelchair-ground-') as temp:
    cpp = Path(temp) / 'adapter.cpp'
    cpp.write_text(prefix + source + main)
    for name, flags in [('optimized',['-O2']),('sanitized',['-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie'])]:
        exe=Path(temp)/name
        subprocess.run(['g++','-std=c++17','-Wall','-Wextra','-Werror',*flags,'-I',str(ROOT),str(cpp),'-o',str(exe)],check=True)
        subprocess.run([str(exe)],check=True)
