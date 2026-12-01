"""Compare the production flooding lifecycle with its pre-extraction baseline."""
from pathlib import Path
import re
import subprocess

root = Path(__file__).resolve().parents[1]
build = root / 'build/water_runtime'
build.mkdir(parents=True, exist_ok=True)
baseline = subprocess.check_output(['git', 'show', 'e4059996:Drivables.cpp'], cwd=root, text=True)
start = baseline.index('\tnamespace VehicleWaterRuntime\n')
end = baseline.index('\n\tstatic bool MountWaterBlocked', start)
before = baseline[start:end].replace('namespace VehicleWaterRuntime', 'namespace Before::VehicleWaterRuntime', 1)
header = (root / 'drivables/VehicleWaterRuntime.h').read_text()
header = header[header.index('namespace Drivables::VehicleWaterRuntime'):]
source = (root / 'drivables/VehicleWaterRuntime.cpp').read_text()
source = re.sub(r'^#include.*\n', '', source, flags=re.M)
after = (header + source).replace('namespace Drivables::VehicleWaterRuntime', 'namespace After::VehicleWaterRuntime')
(build / 'WaterRuntime.inc').write_text(before + '\n' + after)
for flags in [['-O2'], ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie']]:
    exe = build / 'water-runtime'
    subprocess.run(['g++', '-std=c++17', *flags, '-I' + str(build),
                    str(root / 'tests/VehicleWaterRuntimeHarness.cpp'), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
