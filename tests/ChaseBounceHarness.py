"""Run tools/chase_bounce_bench.py on its rolling road and on traces in the recorder's own schema."""
import importlib.util
import math
import re
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("chase_bounce_bench", ROOT / "tools/chase_bounce_bench.py")
bench = importlib.util.module_from_spec(spec)
spec.loader.exec_module(bench)

recorder = (ROOT / "camera/CameraLookDiagnostics.cpp").read_text()
names = re.search(r'kValues\[\] = \{(.*?)\};', recorder, re.S).group(1)
values = re.findall(r'"(\w+)"', names)
version = re.search(r'#camera_look_trace,(\d+)', recorder).group(1)
for key in ["drive_dt", "pivot_in_x", "pivot_in_y"] + [key for _, key in bench.STAGES if key != "rendered_z"]:
    assert key in values, f"the recorder writes {key}"

steady = bench.Steady()
rates, table, climbs = bench.rolling_road(steady)
ground = table[(80, 0)]
assert ground[rates.index(0.5)] > 0.85, "slow swells stay with the ride"
assert ground[rates.index(2.0)] < 0.3 and ground[rates.index(8.0)] < 0.05, "suspension bounce and chatter are shed"
assert all(a >= b - 0.01 for a, b in zip(ground, ground[1:])), "the faster the bumps the less comes through"
assert all(abs(a - b) < 0.03 for a, b in zip(table[(60, 0)], table[(144, 0)])), "the share does not depend on frame rate"
assert all(a >= g for a, g in zip(table[(80, 1)], ground)), "an airborne ride is followed more closely"
assert climbs[100.0][1] < 0.3, "a gentle climb sheds bumps as level ground does"

def trace(path, mode):
    header = ("elapsed_s,frame,logic,stage,flags,camera_flags,mouse_x,mouse_y,node,parent,live,clearance_status,"
              "clearance_frame,clearance_owner,queries,hit_ref,native_hit_ref,vats_mode,actor_skips").split(",") + values
    for pose in ("local", "world", "rendered"):
        header += [f"{pose}_r{i}" for i in range(9)] + [f"{pose}_{axis}" for axis in ("x", "y", "z", "scale")]
    dt, frames = 1.0 / 80, 80 * 6
    road = [(dt, 900.0 * i * dt, 0.0, 8000 + 40 * i * dt + 6 * math.sin(2 * math.pi * 3 * i * dt), 0) for i in range(frames)]
    out = steady.follow(road) if mode == 2 else [(x, y, z) for _, x, y, z, _ in road]
    lines = [f"#camera_look_trace,{version}", "#tuning,delay,rate,max_rate_deg_s,yaw_follow,motion_mode,heading_follow",
             f"#tuning,2,1.5,90,4,{mode},1", ",".join(header)]
    for i, (sample, pivot) in enumerate(zip(road, out)):
        row = dict.fromkeys(header, "0")
        row.update(elapsed_s="%.6f" % (i * dt), frame=str(i), stage="camera_after", flags="259", drive_dt="%.6f" % dt,
                   hull_z="%.4f" % (sample[3] - 90), pivot_in_x="%.4f" % sample[1], pivot_in_z="%.4f" % sample[3],
                   pivot_out_z="%.4f" % pivot[2], orbit_z="%.4f" % (pivot[2] + 120), rendered_z="%.4f" % (pivot[2] + 120))
        lines.append(",".join(row[name] for name in header))
        other = dict(row, stage="camera_before")
        lines.append(",".join(other[name] for name in header))
    path.write_text("\n".join(lines) + "\n")

with tempfile.TemporaryDirectory(prefix="drivables-chase-bounce-test-") as directory:
    work = Path(directory)
    trace(work / "steady.csv", 2)
    trace(work / "reduced.csv", 1)
    result = bench.trace_report(steady, work / "steady.csv")
    assert result["replay error"] < 0.05, "a Steady drive replays onto its own recorded orbit centre"
    assert result["orbit centre"][1] < 0.5 * result["hull"][1], "the Steady orbit centre sheds 3 bumps/s"
    assert "Steady replay" not in result
    result = bench.trace_report(steady, work / "reduced.csv")
    assert abs(result["drawn camera"][1] - result["hull"][1]) < 0.01, "a rigid camera carries the hull's bounce whole"
    assert result["Steady replay"][1] < 0.5 * result["hull"][1], "the same drive replayed through Steady sheds it"
    (work / "old.csv").write_text((work / "steady.csv").read_text().replace(f"#camera_look_trace,{version}", "#camera_look_trace,4"))
    try:
        bench.trace_report(steady, work / "old.csv")
        raise AssertionError("a trace without the chase plan columns is refused")
    except SystemExit:
        pass
print("PASS chase bounce bench: rolling road shares, recorder schema, Steady replay, stage table")
