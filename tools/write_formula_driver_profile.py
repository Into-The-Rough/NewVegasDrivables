#!/usr/bin/env python3
"""Rewrite the Formula entry of car_driver_profiles.py from the build report.

The rig build measures the steering wheel ring, the grips, the seat pan and the
pedals, so the driver fit always follows the current geometry."""

import json
import re
from pathlib import Path

import numpy as np


ROOT = Path(__file__).resolve().parents[1]
REPORT = ROOT / "assets/work/nyc_formula/build_report.json"
PROFILES = ROOT / "tools/car_driver_profiles.py"
INI = ROOT / "config/NewVegasDrivables.ini"
SECTION = "[Vehicle34]"


def vector(values, digits):
	return "(" + ", ".join(f"{value:.{digits}f}" for value in values) + ")"


def entry(report):
	wheel = report["steering_wheel"]
	axis = np.array(wheel["axis"], dtype=float)
	axis /= np.linalg.norm(axis)
	up = np.array((0., 0., 1.)) - axis * axis[2]
	up /= np.linalg.norm(up)
	side = np.cross(up, axis)
	angle = np.radians(60.0)
	grips = {label: np.array(wheel["centre"]) + wheel["radius"] * (
		up * np.cos(angle) + sign * side * np.sin(angle)) + sign * side * 2.0
		for label, sign in (("L", 1), ("R", -1))}
	cockpit = report["cockpit"]
	return f'''	"formula": {{
		"base_low": 0x00000BBB,
		"folder": "formula",
		"body_forward": 0.0,
		"body_up": 6.0,
		"reverse_arm_motion_scale": 0.5,
		"wrist_limit": 25.0,
		"native_thumb_grip": True,
		"seat": {vector(cockpit["seat"], 1)},
		"vehicle": ROOT / "mod/meshes/drivables/formula/formula.nif",
		"visible_vehicle_meshes": ("FormulaInterior", "FormulaBody"),
		"wheel_component": {{
			"object": "FormulaInterior", "vertices": {wheel["vertices"]},
			"minimum": {vector(wheel["minimum"], 3)},
			"maximum": {vector(wheel["maximum"], 3)},
		}},
		"wheel_grips": {{
			"L": {vector(grips["L"], 6)},
			"R": {vector(grips["R"], 6)},
		}},
		"pedals": {{
			"L": {vector(cockpit["pedals"]["L"], 6)},
			"R": {vector(cockpit["pedals"]["R"], 6)},
		}},
	}},
'''


def write_seat_keys(seat, pelvis):
	#the runtime seats the driver body from the profile, the same point the clips were
	#fitted to, and the first person eye sits a seated torso above the pelvis
	text = INI.read_text(encoding="utf-8")
	start = text.index(SECTION)
	end = text.find("\n[", start)
	section = text[start:end if end >= 0 else len(text)]
	keys = {"fDriverSeatFwd": seat[0], "fDriverSeatSide": seat[1], "fDriverSeatZ": seat[2],
		"fSeat1stFwd": pelvis[0] + 5.0, "fSeat1stZ": pelvis[2] + 55.0}
	lines = [line for line in section.splitlines() if line.split("=", 1)[0] not in keys]
	anchor = next(i for i, line in enumerate(lines) if line.startswith("fSeatZOffset="))
	lines[anchor:anchor] = [f"{key}={value:.1f}" for key, value in keys.items()]
	rebuilt = "\n".join(lines) + "\n"
	INI.write_text(text[:start] + rebuilt + (text[end:].lstrip("\n") if end >= 0 else ""), encoding="utf-8", newline="\n")


def main():
	report = json.loads(REPORT.read_text(encoding="utf-8"))
	source = PROFILES.read_text(encoding="utf-8")
	pattern = re.compile(r'\t"formula": \{\n.*?\n\t\},\n', re.S)
	if not pattern.search(source):
		raise SystemExit("car_driver_profiles.py has no formula entry to rewrite")
	PROFILES.write_text(pattern.sub(lambda _: entry(report), source, count=1), encoding="utf-8", newline="\n")
	write_seat_keys(report["cockpit"]["seat"], report["cockpit"]["pelvis"])
	print("formula driver profile: seat", report["cockpit"]["seat"], "pedals", report["cockpit"]["pedals"]["L"])


if __name__ == "__main__":
	main()
