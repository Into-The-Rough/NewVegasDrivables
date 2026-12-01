"""Run the bike profiles through production config, load penalties and dynamics."""
from pathlib import Path
import subprocess

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT / 'build/light_bike_audit'
WORK.mkdir(parents=True, exist_ok=True)
source = (ROOT / 'drivables/RiderFitness.cpp').read_text()
profile = source[source.index('\tstatic Profile ReadProfile('):source.index('\n\tstatic bool ReadMount(')]
scale = source[source.index('\tvoid ScaleDynamics('):source.index('\n\tfloat Wobble(')]
fixture = '#include "drivables/Config.h"\n#include "dynamics/RiderFitnessPolicy.h"\n'
fixture += 'namespace Drivables::RiderFitness { using namespace ::RiderFitness;\n'
fixture += profile.replace('static Profile ReadProfile', 'Profile ReadProfile') + scale + '\n}\n'
fixture += 'void Log(const char*, ...) {}\n'
cpp = WORK / 'fitness.cpp'
cpp.write_text(fixture)
sources = [ROOT / 'tests/LightMotorcycleDynamicsHarness.cpp', cpp]
sources += [ROOT / 'drivables' / name for name in ('ConfigDocument.cpp', 'ConfigKeys.cpp', 'ProfileConfig.cpp')]
for mode, flags in (('optimized', ['-O2']), ('sanitized', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie'])):
	exe = WORK / ('dynamics_' + mode)
	subprocess.run(['g++', '-std=c++17', *flags, '-I', str(ROOT), '-include',
		str(ROOT / 'tests/msvc_compat.h'), *map(str, sources), '-o', str(exe)], check=True)
	subprocess.run([str(exe)], cwd=ROOT, check=True)
