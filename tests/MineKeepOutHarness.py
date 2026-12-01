"""The keep-out a live mine puts in a journey ride's lane: which mines cut the swept lane, where, and the box the pass is measured round."""
import subprocess
import sys
from pathlib import Path
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[1]


def main():
	assert (ROOT / 'dynamics/MineKeepOut.h').exists()
	with TemporaryDirectory() as folder:
		binary = Path(folder) / 'MineKeepOutHarness'
		for flags in (['-O2'], ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer']):
			subprocess.run(['g++', '-std=c++20', '-Wall', '-Wextra', '-Werror', *flags, '-I', str(ROOT), str(ROOT / 'tests/MineKeepOutHarness.cpp'), '-o', str(binary)], check=True, timeout=600)
			ran = subprocess.run([str(binary)], capture_output=True, text=True, timeout=600)
			failed = [line for line in ran.stdout.splitlines() if line.startswith('FAIL')]
			assert ran.returncode == 0 and not failed, f'exit {ran.returncode}\n' + '\n'.join(failed) + ran.stderr[-800:]
	print(ran.stdout.splitlines()[-1])


if __name__ == '__main__':
	sys.exit(main())
