#!/usr/bin/env python3

import sys
import re
from pathlib import Path

from pyffi.formats.nif import NifFormat

from build_vehicle_onebody import load


ROOT = Path(__file__).resolve().parents[1]
MOVABLE_STATIC_LAYER = 10
SPECS = {
	"hotrod": 45.0,
	"old_rusty_car": 45.0,
	"corvega": 55.0,
	"truck_flatbed": 85.0,
	"highwayman": 50.0,
	"death_car": 50.0,
	"patrol_car": 45.0,
}


def fail(message):
	print(f"door prop validation: FAIL: {message}", file=sys.stderr)
	raise SystemExit(1)


def main():
	from build_vehicle_door_props import collision_lateral_bounds
	death = load(ROOT / 'mod/meshes/drivables/death_car/death_car_onebody.nif')
	minimum, maximum = collision_lateral_bounds(death)
	row = next(line for line in (ROOT / 'drivables/GeneratedDoorProfiles.h').read_text().splitlines()
		if '{0x000B17,' in line)
	values = [float(v) for v in re.findall(r'(-?\d+\.\d+)f', row)]
	if values[4] < maximum + 1.99 or values[10] > minimum - 1.99:
		fail('Death Car door regions do not reach the current collision shell')
	count = 0
	for vehicle, expected_mass in SPECS.items():
		for side in (("left",) if vehicle == "patrol_car" else ("left", "right")):
			count += 1
			path = ROOT / "mod" / "meshes" / "drivables" / vehicle \
				/ f"{vehicle}_door_{side}.nif"
			if not path.is_file():
				fail(f"missing {path.relative_to(ROOT)}")
			model = load(path)
			blocks = list(model.get_global_iterator())
			bodies = [block for block in blocks
				if type(block).__name__.startswith("bhkRigidBody")]
			shapes = [block for block in blocks
				if isinstance(block, NifFormat.NiTriShape)]
			if len(bodies) != 1 or not shapes:
				fail(f"{path.name} must contain one body and visible geometry")
			body = bodies[0]
			if (not isinstance(model.roots[0], NifFormat.BSFadeNode)
					or type(body) is not NifFormat.bhkRigidBody
					or abs(body.mass - expected_mass) > 0.01
					or body.motion_system != 4 or body.quality_type != 3
					or body.collision_response != 1
					or body.havok_col_filter.layer != MOVABLE_STATIC_LAYER
					or body.havok_col_filter_copy.layer != MOVABLE_STATIC_LAYER
					or not isinstance(body.shape, NifFormat.bhkBoxShape)):
				fail(f"{path.name} does not use the authored dynamic box body")
			if any(shape.skin_instance for shape in shapes):
				fail(f"{path.name} retained skin data")
			if any(prop.shader_flags.sf_skinned for shape in shapes
					for prop in shape.get_properties()
					if isinstance(prop, NifFormat.BSShaderPPLightingProperty)):
				fail(f"{path.name} retained a skinned shader flag")
	print(f"door prop validation: PASS ({count} dynamic props)")


if __name__ == "__main__":
	main()
