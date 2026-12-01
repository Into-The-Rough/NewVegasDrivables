import os
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def main():
	with tempfile.TemporaryDirectory(prefix='lane-narrow-cache-') as tmp:
		binary = Path(tmp) / 'narrows'
		sources = [ROOT / 'tests/LaneNarrowCacheHarness.cpp', ROOT / 'src/LaneDrive.cpp', ROOT / 'src/LaneRoad.cpp']
		subprocess.run([os.environ.get('CXX', 'g++'), '-std=c++17', '-O1', '-Wall', '-I', str(ROOT), *map(str, sources), '-o', str(binary)], check=True)
		subprocess.run([str(binary)], check=True, cwd=ROOT)


if __name__ == '__main__':
	main()
