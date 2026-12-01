"""Run the complete introduction coordinator with explicit engine/menu boundaries."""
from pathlib import Path
import re
import subprocess
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / 'drivables/VehicleServiceRuntime.cpp').read_text()


def function(start):
    opening = source.index('{', start)
    depth = 1
    for end in range(opening + 1, len(source)):
        depth += (source[end] == '{') - (source[end] == '}')
        if not depth:
            return source[start:end + 1]
    raise AssertionError('service context function')


# the range algorithm remains production code while its session IDs are explicit test inputs
signature = re.search(r'bool ServiceContextMatches\(TESObjectREFR\* vehicle,\s*UInt32 playerCellID,\s*UInt32 vehicleCellID\)', source)
assert signature, 'shared service context overload is required'
context = function(signature.start())
fixture = (ROOT / 'tests/VehicleIntroductionHarness.cpp').read_text().replace('/*service_context*/', context)
with TemporaryDirectory(prefix='vehicle-introduction-') as directory:
    cpp = Path(directory) / 'test.cpp'
    cpp.write_text(fixture)
    for name, flags in [('release', ['-O2']), ('sanitised', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie'])]:
        exe = Path(directory) / name
        subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-I', str(ROOT), *flags, str(cpp), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
