"""Run the authored REPCONN route with production kart dynamics and navigation."""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from tempfile import TemporaryDirectory
import os
import re
import subprocess

SEEDS = 64
LIMIT = 180.0
# a race whose longest wait for progress stays under this had no stall
STALL = 5.0
# 8-kart races allowed over the limit per step: the navigation ran 19 of 256 seeds over at
# dt 1/30, the worse step (11 at 0.02), and 10 is the 99th percentile of Binomial(64, 19/256)
OVER_ALLOWANCE = 10

root = Path(__file__).resolve().parents[1]
result = re.compile(r'dt ([\d.]+) cars (\d+) obstacle \d+ finished (\d+) time ([\d.]+) longest recovery ([\d.]+)')


def run(exe, seed, cars):
    env = os.environ.copy()
    for key in ('CORNER', 'LAPS', 'TRACE'):
        env.pop(key, None)
    env.update(SEED=str(seed), CARS=str(cars))
    out = subprocess.run([str(exe)], cwd=root, env=env, capture_output=True, text=True)
    assert out.returncode == 0, f'seed {seed} cars {cars} failed\n{out.stdout}{out.stderr}'
    races = [m.groups() for m in map(result.search, out.stdout.splitlines()) if m]
    assert len(races) == 2, out.stdout
    return [(seed, float(dt), int(n), int(f), float(t), float(r)) for dt, n, f, t, r in races]


with TemporaryDirectory(prefix='kart-race-') as tmp:
    exe = Path(tmp)/'race'
    subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-fsanitize=address,undefined',
                    '-fno-omit-frame-pointer', '-I.', '-include', 'tests/msvc_compat.h',
                    'tests/KartRaceNavigationHarness.cpp', 'drivables/VehicleAddonProfiles.cpp',
                    'drivables/ProfileConfig.cpp', 'drivables/ConfigKeys.cpp', '-o', str(exe)],
                   cwd=root, check=True)
    jobs = [(seed, cars) for seed in range(3) for cars in (1, 4)] + [(seed, 8) for seed in range(SEEDS)]
    with ThreadPoolExecutor(os.cpu_count() or 4) as pool:
        races = [race for batch in pool.map(lambda job: run(exe, *job), jobs) for race in batch]

for seed, dt, cars, finished, time, stall in races:
    if cars < 8:
        assert time < LIMIT, f'seed {seed} dt {dt:.3f} {cars} karts took {time:.1f} s'
for step in sorted({race[1] for race in races}):
    field = [race for race in races if race[2] == 8 and race[1] == step]
    over = [race for race in field if race[4] >= LIMIT]
    clean = [race for race in field if race[5] < STALL]
    print(f'8 karts dt {step:.3f}: {len(field)} seeds, {len(over)} over {LIMIT:.0f} s (allowance {OVER_ALLOWANCE}), '
          f'{len(field)-len(clean)} with a stall, slowest without one {max(race[4] for race in clean):.1f} s, '
          f'longest stall {max(race[5] for race in field):.1f} s')
    for seed, _, _, _, time, stall in over:
        print(f'  seed {seed}: {time:.1f} s, longest stall {stall:.1f} s')
    assert len(field) == SEEDS and all(race[3] == 8 for race in field)
    slow = [race[0] for race in clean if race[4] >= LIMIT]
    assert not slow, f'dt {step:.3f}: seeds {slow} took {LIMIT:.0f} s or more without a stall'
    assert len(over) <= OVER_ALLOWANCE, f'dt {step:.3f}: {len(over)} races over {LIMIT:.0f} s'
