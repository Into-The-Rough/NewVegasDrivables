"""zero-phase periodic smoothing for the fitted gallop's vertical body path."""
import math

SEAT_CLEARANCE_PAD = 0.35


def body_offsets(heights, subdivisions=1, bounce_scale=1.0):
    if len(heights) < 5 * subdivisions + 1 or any(not math.isfinite(value) for value in heights):
        raise ValueError("expected a finite complete gait cycle")
    if abs(heights[0] - heights[-1]) > 0.001:
        raise ValueError("gait endpoints must already meet")
    if subdivisions not in (1, 4) or (len(heights) - 1) % subdivisions:
        raise ValueError("expected complete 30 or 120 Hz samples")
    if not math.isfinite(bounce_scale) or not 0.5 <= bounce_scale <= 1:
        raise ValueError("bounce scale must be between half and full motion")
    source = heights[:-1]
    smooth = source[::subdivisions]
    for _ in range(2):
        smooth = [sum(weight * smooth[(i + j - 2) % len(smooth)]
                      for j, weight in enumerate((1, 4, 6, 4, 1))) / 16
                  for i in range(len(smooth))]
    previous_lift = max(a - b for a, b in zip(source[::subdivisions], smooth))
    centre = sum(smooth) / len(smooth)
    smooth = [centre + bounce_scale * (value - centre) for value in smooth]
    if subdivisions > 1:
        #periodic monotone tangents round reversals without overshooting the seat path
        slopes = [smooth[(i + 1) % len(smooth)] - value for i, value in enumerate(smooth)]
        tangents = [2 * a * b / (a + b) if a * b > 0 else 0
                    for a, b in zip(slopes[-1:] + slopes[:-1], slopes)]
        samples = []
        for i, start in enumerate(smooth):
            end = smooth[(i + 1) % len(smooth)]
            for step in range(subdivisions):
                t = step / subdivisions
                samples.append((2*t**3 - 3*t**2 + 1) * start
                               + (t**3 - 2*t**2 + t) * tangents[i]
                               + (-2*t**3 + 3*t**2) * end
                               + (t**3 - t**2) * tangents[(i + 1) % len(smooth)])
        smooth = samples
    delta = [b - a for a, b in zip(source, smooth)]
    #a small pad clears the fitted pelvis and thighs; every pose still needs mesh checks
    lift = -min(delta) if bounce_scale == 1 else previous_lift + centre - sum(smooth) / len(smooth) + SEAT_CLEARANCE_PAD
    offsets = [value + lift for value in delta]
    if min(offsets) < -4 or max(offsets) > (4 if bounce_scale == 1 else 8):
        raise ValueError("smoothing exceeds the seat travel limit")
    return offsets + offsets[:1]
