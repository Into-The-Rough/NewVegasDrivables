"""Check serialized burst clocks against NiTimeController's verified first-tick contract."""
import math
from pathlib import Path
import struct
import sys

root = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(root / 'tools'))
from build_roadside_burst import APP_INIT, CYCLE_CLAMP, LIFETIME, N, OUTPUT, SPEEDS, read, variant_path


def f32(value):
    return struct.unpack('<f', struct.pack('<f', value))[0]


def scaled_times(controller, clock, fps, flags):
    #0xa6cd10 start invalidates lastTime. 0xa6cd95 chooses zero vs app time on first update.
    assert flags & 6 == CYCLE_CLAMP
    last = None
    weighted = 0
    for frame in range(math.ceil((LIFETIME + .1) * fps)):
        now = f32(clock + frame / fps)
        delta = (0 if flags & APP_INIT else now) if last is None else now - last
        weighted = f32(controller.frequency * delta + weighted)
        value = f32(weighted + controller.phase)
        yield min(controller.stop_time, max(controller.start_time, value))
        last = now


def rate_at(keys, time):
    if time <= keys[0].time:
        return keys[0].value
    for previous, current in zip(keys, keys[1:]):
        if time <= current.time:
            fraction = (time - previous.time) / (current.time - previous.time)
            return previous.value + fraction * (current.value - previous.value)
    return keys[-1].value


cases = 0
for speed in SPEEDS:
    data = read(variant_path(OUTPUT, speed).read_bytes())
    for system in data.roots[0].children:
        if not isinstance(system, N.NiParticleSystem):
            continue
        birth = system.controller
        update = birth.next_controller
        assert birth.flags & APP_INIT and update.flags & APP_INIT
        keys = list(birth.interpolator.data.data.keys)
        for clock in (0, 30, 3600, 24000):
            for fps in (30, 60, 144):
                times = list(scaled_times(birth, clock, fps, birth.flags))
                assert times[0] == 0 and 0 < times[1] < .12
                integral = sum((b-a)*rate_at(keys, (a+b)/2) for a,b in zip(times,times[1:]))
                assert 0 < integral <= system.data.bs_max_vertices
                assert rate_at(keys, times[-1]) == 0
                if clock:
                    old = list(scaled_times(birth, clock, fps, birth.flags & ~APP_INIT))
                    assert all(t == birth.stop_time and rate_at(keys,t) == 0 for t in old)
                #a pooled restart must have the same local clock even late in a play session
                restart = list(scaled_times(birth, clock + 7, fps, birth.flags))
                assert restart[0] == 0 and rate_at(keys,restart[1]) > 0
                cases += 1

print(f'PASS particle clock: {cases} asset/clock/FPS cases; spawn/restart clocks enter the emission window; old APP_TIME flags miss it')
