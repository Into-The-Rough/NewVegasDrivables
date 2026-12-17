"""How much of a ride's vertical bounce reaches the third-person chase camera.

No arguments: a rolling road of even bumps is fed through the chase pivot as each camera mode follows it.
With drivables_camera_*.csv traces (bCameraLookTrace=1, trace version 5): the bounce at every stage of each
recorded drive, and the same drive's followed point replayed through the Steady pivot.
A name:axis:from:to argument (humps:y:26140:27760) also reports that stretch of each drive on its own.
"""
import math
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
WINDOWS = (0.1, 0.2, 0.5, 1.0)
KICK = 60.0
STAGES = (("hull", "hull_z"), ("followed point", "pivot_in_z"), ("orbit centre", "pivot_out_z"),
          ("planned camera", "orbit_z"), ("drawn camera", "rendered_z"))

REPLAY = r'''
#include <cstdio>
#include "camera/SteadyChasePolicy.h"
int main()
{
	SteadyChasePolicy::PivotState state;
	double dt;
	float x, y, z;
	int air;
	uint32_t frame = 0;
	while (std::scanf("%lf %f %f %f %d", &dt, &x, &y, &z, &air) == 5) {
		SteadyChasePolicy::Vec out = SteadyChasePolicy::StepPivot(state, 7, ++frame, {x, y, z}, (float)dt, air != 0,
			SteadyChasePolicy::Axes::Height);
		std::printf("%.5f %.5f %.5f\n", out.x, out.y, out.z);
	}
}
'''


class Steady:
    def __init__(self):
        self.dir = tempfile.TemporaryDirectory(prefix="drivables-chase-bounce-")
        source = Path(self.dir.name) / "replay.cpp"
        source.write_text(REPLAY)
        self.exe = Path(self.dir.name) / "replay"
        subprocess.run(["g++", "-std=c++17", "-O2", "-I", str(ROOT), str(source), "-o", str(self.exe)], check=True)

    def follow(self, samples):
        """samples: (dt, x, y, z, airborne) per frame, returns the Steady pivot's (x, y, z) per frame"""
        feed = "".join("%.9f %.4f %.4f %.4f %d\n" % s for s in samples)
        out = subprocess.run([str(self.exe)], input=feed, capture_output=True, text=True, check=True).stdout
        return [tuple(map(float, line.split())) for line in out.splitlines()]


def rms(values):
    return math.sqrt(sum(v * v for v in values) / len(values)) if values else 0.0


def bounce(t, z, window):
    """rms of z about its own running mean over the window, the slow terrain following drops out"""
    out, lo, hi, n = [], 0, 0, len(t)
    for i in range(n):
        while t[i] - t[lo] > window / 2:
            lo += 1
        while hi < n - 1 and t[hi + 1] - t[i] <= window / 2:
            hi += 1
        out.append(z[i] - sum(z[lo:hi + 1]) / (hi + 1 - lo))
    return rms(out)


def kicks(t, z):
    """frames a second whose vertical speed changes by more than KICK units/s"""
    v = [(z[i + 1] - z[i]) / max(t[i + 1] - t[i], 1e-4) for i in range(len(z) - 1)]
    span = t[-1] - t[0]
    return sum(1 for i in range(len(v) - 1) if abs(v[i + 1] - v[i]) > KICK) / span if span > 0 else 0.0


def rolling_road(steady):
    amplitude, speed = 6.0, 900.0
    print("rolling road: %.0f unit bumps under a ride at %.0f units/s, share of the bounce the orbit centre keeps" % (amplitude, speed))
    print("  Full and Reduced carry the orbit centre rigidly on the hull, so they keep 100% at every rate")
    rates = (0.5, 1.0, 1.5, 2.0, 3.0, 4.0, 6.0, 8.0, 12.0)
    print("  bumps/s   " + "".join("%7.1f" % r for r in rates))
    table = {}
    for fps in (60, 80, 144):
        for air in (0, 1):
            row = []
            for rate in rates:
                dt, seconds = 1.0 / fps, 8.0
                frames = int(seconds * fps)
                road = [(dt, speed * i * dt, 0.0, amplitude * math.sin(2 * math.pi * rate * i * dt), air) for i in range(frames)]
                out = steady.follow(road)
                tail = [o[2] for o in out[frames // 2:]]
                row.append((max(tail) - min(tail)) / (2 * amplitude))
            table[(fps, air)] = row
            print("  Steady %3d fps %s" % (fps, "air   " if air else "ground") + "".join("%6.0f%%" % (100 * g) for g in row))
    dt = 1.0 / 80
    step = 12.0
    kerb = [(dt, speed * i * dt, 0.0, step if i >= 80 else 0.0, 0) for i in range(80 * 5)]
    z = [o[2] for o in steady.follow(kerb)]
    settle = next((i for i in range(80, len(z)) if all(abs(v - step) < 0.1 * step for v in z[i:])), len(z)) - 80
    print("  a %.0f unit kerb at 80 fps: Steady peaks at %.1f units and holds within 10%% after %.2f s, Full and Reduced step with it"
          % (step, max(z), settle * dt))
    climbs = {}
    for climb in (100.0, 300.0, 500.0):
        frames = 80 * 6
        ramp = [(dt, speed * i * dt, 0.0, climb * i * dt + amplitude * math.sin(2 * math.pi * 2.0 * i * dt), 0) for i in range(frames)]
        out = steady.follow(ramp)
        tail = [out[i][2] - climb * i * dt for i in range(frames // 2, frames)]
        climbs[climb] = (-sum(tail) / len(tail), (max(tail) - min(tail)) / (2 * amplitude))
        print("  2 bumps/s on a %.0f units/s climb or drop: Steady trails the hull by %.0f units and keeps %.0f%% of the bounce"
              % (climb, climbs[climb][0], 100 * climbs[climb][1]))
    return rates, table, climbs


def read_trace(path):
    lines = Path(path).read_text().splitlines()
    version = next((l.split(",")[1] for l in lines if l.startswith("#camera_look_trace,")), "?")
    if version != "5":
        raise SystemExit("%s: camera trace version %s, the chase plan columns need version 5" % (path, version))
    tuning = [l for l in lines if l.startswith("#tuning,") and not l.startswith("#tuning,delay")][0].split(",")
    header = next(l for l in lines if l.startswith("elapsed_s")).split(",")
    at = {name: i for i, name in enumerate(header)}
    rows = []
    for line in lines:
        if not line or line[0] == "#" or line.startswith("elapsed_s"):
            continue
        cells = line.split(",")
        if cells[at["stage"]] != "camera_after":
            continue
        flags, camera = int(cells[at["flags"]]), int(cells[at["camera_flags"]])
        value = lambda name: float(cells[at[name]])
        #third person, the chase orbit reshaped this frame, no transition, mount or shot owns the view
        if not flags & 1 or camera & (1 | 2 | 128 | 256) or value("orbit_z") == 0:
            continue
        rows.append({"t": value("elapsed_s"), "dt": value("drive_dt"), "air": 1 if flags & 512 else 0,
                     "x": value("pivot_in_x"), "y": value("pivot_in_y"), "look": value("rendered_r6"),
                     **{key: value(key) for _, key in STAGES}})
    return int(float(tuning[5])), rows


def moving(rows):
    """the frames where the ride covers ground, with the stretch they span"""
    keep = [False] * len(rows)
    for i in range(1, len(rows)):
        gap = rows[i]["t"] - rows[i - 1]["t"]
        if 0 < gap < 0.25:
            keep[i] = math.hypot(rows[i]["x"] - rows[i - 1]["x"], rows[i]["y"] - rows[i - 1]["y"]) / gap > 150
    return keep


def bounce_table(title, mode, rows, replay):
    t = [r["t"] for r in rows]
    seconds = sum(min(b - a, 0.05) for a, b in zip(t, t[1:]))
    distance = sum(math.hypot(b["x"] - a["x"], b["y"] - a["y"]) for a, b in zip(rows, rows[1:]))
    print("%s, %.1f s of third-person driving, %.0f units at %.0f units/s" % (title, seconds, distance, distance / seconds))
    print("  bounce in units rms over a window of" + "".join("%8.1f s" % w for w in WINDOWS) + "   kicks/s")
    hull = [bounce(t, [r["hull_z"] for r in rows], w) for w in WINDOWS]
    result = {}
    series = [(label, [r[key] for r in rows]) for label, key in STAGES]
    if mode != 2:
        series.append(("Steady replay", [p[2] for p in replay]))
    for label, z in series:
        row = [bounce(t, z, w) for w in WINDOWS]
        result[label] = row
        print("  %-16s" % label + "".join("%6.2f %3.0f%%" % (b, 100 * b / h if h else 0) for b, h in zip(row, hull))
              + "   %6.1f" % kicks(t, z))
    pitch = [math.degrees(math.asin(max(-1.0, min(1.0, r["look"])))) for r in rows]
    print("  the view's pitch wobbles %.2f degrees rms over 0.5 s" % bounce(t, pitch, 0.5))
    return result


def trace_report(steady, path, stretches=()):
    """stretches are (name, axis, from, to): a part of the drive by where the ride was, reported on its own"""
    mode, rows = read_trace(path)
    name = ("Full", "Reduced", "Steady")[mode] if mode < 3 else str(mode)
    replay = steady.follow([(r["dt"], r["x"], r["y"], r["pivot_in_z"], r["air"]) for r in rows])
    keep = moving(rows)
    rows = [r for r, k in zip(rows, keep) if k]
    replay = [p for p, k in zip(replay, keep) if k]
    if len(rows) < 80:
        print("%s: %s, too little third-person driving to read (%d frames)" % (Path(path).name, name, len(rows)))
        return None
    result = bounce_table("%s: recorded in %s" % (Path(path).name, name), mode, rows, replay)
    if mode == 2:
        error = max(abs(p[2] - r["pivot_out_z"]) for p, r in zip(replay, rows))
        print("  the replayed Steady pivot stays within %.2f units of the recorded orbit centre" % error)
        result["replay error"] = error
    for stretch, axis, start, end in stretches:
        part = [k for k, r in enumerate(rows) if min(start, end) <= r[axis] < max(start, end)]
        if len(part) < 40:
            print("%s in %s: too few frames to read (%d)" % (stretch, name, len(part)))
            continue
        result[stretch] = bounce_table("%s in %s" % (stretch, name), mode, [rows[k] for k in part], [replay[k] for k in part])
    return result


def main(arguments):
    steady = Steady()
    stretches, paths = [], []
    for argument in arguments:
        #name:axis:from:to names a part of the drive, anything else is a trace
        parts = argument.split(":")
        if len(parts) == 4 and parts[1] in ("x", "y"):
            stretches.append((parts[0], parts[1], float(parts[2]), float(parts[3])))
        else:
            paths.append(argument)
    if not paths:
        rolling_road(steady)
    for path in paths:
        trace_report(steady, path, stretches)


if __name__ == "__main__":
    main(sys.argv[1:])
