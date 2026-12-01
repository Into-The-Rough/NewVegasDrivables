"""periodic smoothing must not change the cycle or lower the fitted seat."""
import math
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from horse_gait_smoothing import body_offsets

flat = [10.0] * 19
assert body_offsets(flat) == [0.0] * 19
wave = [3 * math.sin(i * math.tau / 18) for i in range(18)]
wave.append(wave[0])
offset = body_offsets(wave)
assert len(offset) == len(wave) and offset[0] == offset[-1]
assert min(offset) == 0 and max(offset) <= 4
smoothed = [a + b for a, b in zip(wave, offset)]
assert smoothed.index(max(smoothed)) == wave.index(max(wave))
for shift in range(18):
    moved = wave[shift:-1] + wave[:shift]
    moved.append(moved[0])
    expected = offset[shift:-1] + offset[:shift]
    actual = body_offsets(moved)
    assert all(abs(a - b) < 1e-10 for a, b in zip(actual[:-1], expected))
for bad in ([], [0] * 5, [0, 0, float("nan"), 0, 0, 0], [0, 0, 0, 0, 0, 1], [0, 0, 100, 0, 0, 0]):
    try:
        body_offsets(bad)
    except ValueError:
        pass
    else:
        raise AssertionError("invalid or excessive correction accepted")
print("gallop smoothing: phase, periodicity, seat floor, bounds and invalid inputs passed")

fine = [wave[i] + (wave[i + 1] - wave[i]) * j / 4
        for i in range(18) for j in range(4)] + wave[-1:]
offset = body_offsets(fine, 4, 0.75)
reduced = [a + b for a, b in zip(fine, offset)]
assert abs((max(reduced) - min(reduced)) / (max(smoothed) - min(smoothed)) - 0.75) < 1e-10
assert abs(reduced[smoothed.index(max(smoothed)) * 4] - max(reduced)) < 1e-10
assert abs(reduced[smoothed.index(min(smoothed)) * 4] - min(reduced)) < 1e-10
assert min(offset) >= -4 and max(offset) <= 8 and offset[0] == offset[-1]
assert abs(sum(reduced[:-1]) / 72 - sum(smoothed[:-1]) / 18 - 0.35) < 1e-10
linear = [smoothed[i] + (smoothed[i + 1] - smoothed[i]) * j / 4
          for i in range(18) for j in range(4)]
def velocity_steps(values):
    speeds = [(values[(i + 1) % len(values)] - value) * 120 for i, value in enumerate(values)]
    return max(abs(speed - speeds[i - 1]) for i, speed in enumerate(speeds))
assert velocity_steps(reduced[:-1]) < velocity_steps(linear) * 0.6
for shift in range(18):
    moved = fine[shift * 4:-1] + fine[:shift * 4]
    actual = body_offsets(moved + moved[:1], 4, 0.75)
    expected = offset[shift * 4:-1] + offset[:shift * 4]
    assert all(abs(a - b) < 1e-10 for a, b in zip(actual[:-1], expected))
assert all(abs(a - b) < 1e-10 for a, b in zip(offset, body_offsets([h + 100 for h in fine], 4, 0.75)))
print("reduced bounce: 25% amplitude reduction, preserved mean height and extrema timing, and gentler velocity changes passed")
