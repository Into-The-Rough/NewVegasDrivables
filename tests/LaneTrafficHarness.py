"""The lane traffic model's C++ harness is compiled and every one of its tests run on its own, each named in the output with
its result, so one failing test never hides the rest."""
import subprocess
import sys
from pathlib import Path
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[1]
#what the harness exercises, so a change to one of these is seen to need this run
SOURCES = ['src/LaneRoad.cpp', 'src/LaneDrive.cpp', 'src/LaneRoad.h', 'src/LaneDrive.h', 'src/LaneTraffic.h', 'dynamics/DriverModel.h',
	'dynamics/RoadSections.h', 'dynamics/RoadCorridor.h', 'dynamics/RecoveryLadder.h', 'dynamics/RoadOverlay.h', 'dynamics/MineKeepOut.h']


def main():
	for source in SOURCES:
		assert (ROOT / source).exists(), source
	with TemporaryDirectory() as folder:
		binary = Path(folder) / 'LaneTrafficHarness'
		subprocess.run(['g++', '-std=c++20', '-O2', '-I', str(ROOT), str(ROOT / 'tests/LaneTrafficHarness.cpp'), str(ROOT / 'src/LaneRoad.cpp'),
			str(ROOT / 'src/LaneDrive.cpp'), '-o', str(binary)], check=True, timeout=600)
		names = subprocess.run([str(binary)], capture_output=True, text=True, timeout=60, check=True).stdout.split()
		assert len(names) >= 20, names
		failed = []
		for name in names:
			ran = subprocess.run([str(binary), name], cwd=ROOT, capture_output=True, text=True, timeout=900)
			said = (ran.stdout.strip().splitlines() or [''])[-1]
			if ran.returncode:
				failed.append(name)
				print(f'FAIL {name}: {(ran.stderr.strip().splitlines() or ["exit " + str(ran.returncode)])[-1]}')
			else:
				print(f'pass {name}' + (f': {said}' if said else ''))
	assert not failed, 'lane traffic tests failed: ' + ', '.join(failed)
	print(f'lane traffic harness passed, all {len(names)} tests')


if __name__ == '__main__':
	sys.exit(main())
