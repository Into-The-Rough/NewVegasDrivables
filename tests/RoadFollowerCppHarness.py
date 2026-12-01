"""The road follower's and the journey schedule's own C++ harnesses are compiled and run with the rest, and every installed
journey road is accepted by the follower along its whole centre course."""
import subprocess
import sys
from pathlib import Path
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[1]
#what each harness exercises, so a change to one of these is seen to need this run
SOURCES = {
	'RoadSectionFollowHarness': 'dynamics/RoadSectionFollow.h',
	'JourneyScheduleHarness': 'drivables/JourneySchedule.h',
	'GeneratedJourneyHarness': 'dynamics/RoadSectionFollow.h',
}


def build(name, folder):
	assert (ROOT / SOURCES[name]).exists(), SOURCES[name]
	binary = Path(folder) / name
	subprocess.run(['g++', '-std=c++20', '-O2', '-I', str(ROOT), str(ROOT / 'tests' / (name + '.cpp')), '-o', str(binary)], check=True, timeout=600)
	return binary


def main():
	with TemporaryDirectory() as folder:
		for name in ('RoadSectionFollowHarness', 'JourneyScheduleHarness'):
			ran = subprocess.run([str(build(name, folder))], capture_output=True, text=True, timeout=600)
			failed = [line for line in ran.stdout.splitlines() if line.startswith('FAIL')]
			assert ran.returncode == 0 and not failed, f'{name}: exit {ran.returncode}\n' + '\n'.join(failed) + ran.stderr[-800:]
		roads = sorted(str(road) for road in (ROOT / 'config/drivables/journeys').glob('*/trip-*.txt'))
		assert len(roads) >= 80, len(roads)
		ran = subprocess.run([str(build('GeneratedJourneyHarness', folder)), *roads], capture_output=True, text=True, timeout=1800)
		lines = ran.stdout.splitlines()
		refused = [line for line in lines if 'controller accepts the full centre course' not in line]
		assert ran.returncode == 0 and len(lines) == len(roads) and not refused, f'exit {ran.returncode}\n' + '\n'.join(refused[:10])
	print(f'road follower and journey schedule harnesses passed, the follower accepts all {len(roads)} installed journey roads')


if __name__ == '__main__':
	sys.exit(main())
