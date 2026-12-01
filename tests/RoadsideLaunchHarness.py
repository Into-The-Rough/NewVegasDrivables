"""Bound serialized launch velocities using the native emitter's random ranges."""
import math
from pathlib import Path
import re
import sys

root = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(root / 'tools'))
from build_roadside_burst import FORWARD_KICK, N, OUTPUT, SPEEDS, read, variant_path

header = (root / 'drivables/RoadsideFx.h').read_text()
bands = int(re.search(r'kBandCount = (\d+)', header)[1])
step = float(re.search(r'kSpeedStep = ([\d.]+)', header)[1])
kick = float(re.search(r'kForwardKick = ([\d.]+)', header)[1])
paths = re.findall(r'"drivables\\\\effects\\\\(plant_crush[^"\\]*\.nif)"', header)
assert len(paths) == bands == len(SPEEDS)
assert list(SPEEDS) == [i * step for i in range(bands)] and kick == FORWARD_KICK


def launch_floor(emitter, side):
    #0xc220c0: speed +/- half variation, angles +/- variation, 512-entry trig tables
    quantum = math.tau / 512
    speed = emitter.speed - emitter.speed_variation * .5
    theta = [emitter.declination + sign * (emitter.declination_variation + quantum) for sign in (-1, 1)]
    phi = [emitter.planar_angle + sign * (emitter.planar_angle_variation + quantum) for sign in (-1, 1)]
    assert 0 < theta[0] <= theta[1] < math.pi / 2
    assert 0 < phi[0] <= phi[1] < math.pi
    planar = speed * min(math.sin(t) for t in theta)
    return (planar * min(side * math.cos(p) for p in phi),
            planar * min(math.sin(p) for p in phi),
            speed * min(math.cos(t) for t in theta))


worst = math.inf
count = 0
for band, name in zip(SPEEDS, paths):
    path = variant_path(OUTPUT, band)
    assert path.name == name
    data = read(path.read_bytes())
    for system in data.roots[0].children:
        if not isinstance(system, N.NiParticleSystem):
            continue
        emitter = next(m for m in system.modifiers if isinstance(m, N.NiPSysEmitter))
        if system.name == b'Dust':
            assert emitter.speed == 45 and emitter.declination == 0
            continue
        side = -1 if system.name.endswith(b'Left') else 1
        x, y, z = launch_floor(emitter, side)
        upper_car_speed = band + step * .5
        clearance = y / 70 - upper_car_speed
        assert clearance > 1, (band, system.name, clearance)
        assert x > 100 and z > 100, (band, system.name, x, z)
        worst = min(worst, clearance)
        count += 1

for speed in (11.46, 13.89):
    band = min(bands-1, int(speed / step + .5))
    data = read((OUTPUT.parent / paths[band]).read_bytes())
    for system in data.roots[0].children:
        if not isinstance(system, N.NiParticleSystem):
            continue
        if system.name == b'Dust':
            continue
        emitter = next(m for m in system.modifiers if isinstance(m, N.NiPSysEmitter))
        side = -1 if system.name.endswith(b'Left') else 1
        assert launch_floor(emitter, side)[1] / 70 > speed
    #the old 70%-of-band forward component fails even before random variation
    assert band * step * .7 < speed

print(f'PASS launch: {count} fragment systems, all band upper edges through {SPEEDS[-1]+step*.5:g} m/s; '
      f'worst initial forward margin {worst:.2f} m/s; outward/upward floors, static dust, recorded-hit regressions')
