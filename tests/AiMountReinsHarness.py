"""The ai controllers' drive actions on a living mount's reins, each controller closed round the mount, built from the
sources it reads and run from the repository so it finds the installed patrol roads."""
import subprocess
import sys
from pathlib import Path
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[1]
#what the harness exercises, so a change to one of these is seen to need this run
SOURCES = ['dynamics/ReinLaw.h', 'dynamics/WanderSteer.h', 'dynamics/AiSteering.h', 'dynamics/FormationFollow.h',
	'drivables/AiMountReins.h', 'drivables/LivingMount.h', 'src/LaneDrive.h', 'src/LaneDrive.cpp', 'src/LaneRoad.cpp']


def main():
	for source in SOURCES:
		assert (ROOT / source).exists(), source
	with TemporaryDirectory() as folder:
		binary = Path(folder) / 'AiMountReinsHarness'
		subprocess.run(['g++', '-std=c++20', '-O2', '-I', str(ROOT), str(ROOT / 'tests/AiMountReinsHarness.cpp'),
			str(ROOT / 'src/LaneDrive.cpp'), str(ROOT / 'src/LaneRoad.cpp'), '-o', str(binary)], check=True, timeout=600)
		ran = subprocess.run([str(binary)], cwd=ROOT, capture_output=True, text=True, timeout=600)
	failed = [line for line in ran.stdout.splitlines() if line.startswith('FAIL')]
	assert ran.returncode == 0 and not failed, f'exit {ran.returncode}\n' + '\n'.join(failed) + ran.stderr[-800:]
	print('ai mount reins: reverse conventions, pace, route bends, people, and every controller reined for the turn a horse can shed passed')


if __name__ == '__main__':
	sys.exit(main())
