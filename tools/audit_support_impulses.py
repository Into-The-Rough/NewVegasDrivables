"""Compare recorded hull impulses with momentum changes for a sphere-motion body."""

import argparse
import hashlib
import json
import math
import re
from pathlib import Path


def vector(value):
	result = [float(v) for v in value.split("/")]
	if len(result) != 3 or not all(math.isfinite(v) for v in result):
		raise ValueError(f"invalid vector: {value}")
	return result


def field(line, name):
	match = re.search(r"\b" + re.escape(name) + r" ([^ ]+)", line)
	if not match:
		raise ValueError(f"missing {name}: {line}")
	return match[1]


def audit(path, mass, inertia, reference=None, frames=()):
	data = path.read_bytes()
	groups, scales = {}, {}
	for line in data.decode("utf-8", errors="replace").splitlines():
		if line.startswith("support energy:"):
			ref = line.split()[2]
			scales[ref] = float(field(line, "scale"))
			continue
		match = re.match(r"support (energy worst|impulses worst): ([0-9A-F]+) (?:loss_frame|frame) (\d+) ", line)
		if not match:
			continue
		kind, ref, frame = match[1], match[2], int(match[3])
		if (reference and ref != reference) or (frames and frame not in frames):
			continue
		group = groups.setdefault((ref, frame), {})
		group[kind] = line
		group["scale"] = scales.get(ref)
	results, skipped = [], []
	for (ref, frame), group in sorted(groups.items()):
		if "energy worst" not in group or "impulses worst" not in group:
			skipped.append({"ref": ref, "frame": frame, "reason": "missing paired energy/impulse record"})
			continue
		energy, impulse = group["energy worst"], group["impulses worst"]
		if field(energy, "part") != "between":
			skipped.append({"ref": ref, "frame": frame, "reason": "energy interval is not between frames"})
			continue
		before_v, after_v = map(vector, field(energy, "native-v").split(">"))
		before_w, after_w = map(vector, field(energy, "angular").split(">"))
		linear = vector(field(impulse, "linear"))
		angular = vector(field(impulse, "angular_jacobian"))
		gravity = vector(field(energy, "gravity"))
		dv = [b - a for a, b in zip(before_v, after_v)]
		dw = [b - a for a, b in zip(before_w, after_w)]
		residual_v = [v - j / mass for v, j in zip(dv, linear)]
		residual_w = [w - j / inertia for w, j in zip(dw, angular)]
		gravity_square = sum(g * g for g in gravity)
		gravity_dt = sum(r * g for r, g in zip(residual_v, gravity)) / gravity_square if gravity_square else None
		results.append({
			"ref": ref, "frame": frame,
			"capture_flags": {name: int(field(impulse, name)) for name in
				("available", "matched", "row_drop", "scan_budget", "unsupported", "invalid", "busy", "stale")},
			"native_velocity_delta": dv,
			"native_linear_impulse_over_mass": [j / mass for j in linear],
			"native_velocity_residual": residual_v,
			"gravity_equivalent_seconds": gravity_dt,
			"gravity_orthogonal_residual": [r - g * gravity_dt for r, g in zip(residual_v, gravity)] if gravity_dt is not None else None,
			"angular_delta_rad_s": dw,
			"angular_impulse_over_sphere_inertia": [j / inertia for j in angular],
			"angular_residual_rad_s": residual_w,
			"work_kj_using_logged_velocity_scale": float(field(energy, "work")) / group["scale"] ** 2 if group["scale"] else None,
			"source_lines": [energy, impulse],
		})
	return {
		"source_name": path.name, "source_sha256": hashlib.sha256(data).hexdigest(),
		"assumptions": {"mass_kg": mass, "isotropic_native_inertia": inertia,
			"gravity_fit": "time is inferred from residual, not an independent timestep measurement",
			"scope": "sphere-motion hypothesis only; residuals also include damping and printed-value rounding; no handling verdict is inferred automatically"},
		"events": results, "skipped": skipped,
	}


def positive(value):
	number = float(value)
	if not math.isfinite(number) or number <= 0:
		raise argparse.ArgumentTypeError("must be finite and positive")
	return number


def main():
	parser = argparse.ArgumentParser(description=__doc__)
	parser.add_argument("log", type=Path)
	parser.add_argument("--mass", type=positive, required=True)
	parser.add_argument("--sphere-inertia", type=positive, required=True)
	parser.add_argument("--ref", type=str.upper)
	parser.add_argument("--frame", type=int, action="append", default=[])
	args = parser.parse_args()
	result = audit(args.log, args.mass, args.sphere_inertia, args.ref, args.frame)
	print(json.dumps(result, indent="\t", allow_nan=False))
	return 0 if result["events"] else 1


if __name__ == "__main__":
	raise SystemExit(main())
