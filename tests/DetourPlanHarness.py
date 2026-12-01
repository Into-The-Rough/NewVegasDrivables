"""The detour planner's own C++ harness is compiled and run: synthetic worlds read through its callbacks."""
import subprocess
import sys
from pathlib import Path
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[1]
#what the harness exercises, so a change to it is seen to need this run
SOURCES = ('dynamics/DetourPlan.h', 'tests/DetourPlanHarness.cpp')


def main():
	for source in SOURCES:
		assert (ROOT / source).exists(), source
	with TemporaryDirectory() as folder:
		binary = Path(folder) / 'DetourPlanHarness'
		for flags in (['-O2'], ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer']):
			subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', *flags, '-I', str(ROOT), str(ROOT / SOURCES[1]), '-o', str(binary)], check=True, timeout=600)
			ran = subprocess.run([str(binary)], capture_output=True, text=True, timeout=600)
			failed = [line for line in ran.stdout.splitlines() if line.startswith('FAIL')]
			passed = [line for line in ran.stdout.splitlines() if line.startswith('PASS')]
			assert ran.returncode == 0 and not failed and len(passed) >= 34, f'exit {ran.returncode}\n' + '\n'.join(failed) + ran.stderr[-800:]
	print(f'detour plan: {len(passed)} checks passed, ways round barriers, pockets, ledges and gaps, re-plans, budgets, first moves and reverse gear')


if __name__ == '__main__':
	sys.exit(main())
