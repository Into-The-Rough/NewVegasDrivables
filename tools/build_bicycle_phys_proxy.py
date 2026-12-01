#!/usr/bin/env python3

import os
import sys
from pathlib import Path

if os.environ.get("PYTHONHASHSEED") != "0":
	env = os.environ.copy()
	env["PYTHONHASHSEED"] = "0"
	os.execve(sys.executable, [sys.executable] + sys.argv, env)

import numpy as np
from pyffi.formats.nif import NifFormat
from build_vehicle_onebody import load, hull_points
from fit_cycle_collision import replacement

from build_phys_proxy import (
	UNITS_PER_HAVOK,
	MO_QUAL_CRITICAL,
	MO_SYS_BOX_INERTIA,
	validate_written,
)


ROOT = Path(__file__).resolve().parent.parent
TEMPLATE = ROOT / "mod/meshes/drivables/golf_cart/golf_cart_physproxy.nif"
OUTPUT = ROOT / "mod/meshes/drivables/bicycle/bicycle_physproxy.nif"
MASS = 30.0
#mass properties of the full frame box, independent of the contact hull
MASS_LOW = np.array([-70.0, -6.0, 4.0])
MASS_HIGH = np.array([70.0, 6.0, 68.0])


def main():
	data = NifFormat.Data()
	with TEMPLATE.open("rb") as stream:
		data.read(stream)
	bodies = [block for root in data.roots for block in root.tree()
		if type(block).__name__.startswith("bhkRigidBody")]
	if len(bodies) != 1:
		raise SystemExit(f"template has {len(bodies)} rigid bodies")
	body = bodies[0]
	body.translation.x = body.translation.y = body.translation.z = 0.0
	body.rotation.w = 1.0
	body.rotation.x = body.rotation.y = body.rotation.z = 0.0
	low, high = MASS_LOW / UNITS_PER_HAVOK, MASS_HIGH / UNITS_PER_HAVOK
	centroid = (low + high) * 0.5
	body.center.x, body.center.y, body.center.z = [float(value) for value in centroid]
	x, y, z = [float(value) for value in high - low]
	inertia = body.inertia
	inertia.m_11 = MASS / 12.0 * (y * y + z * z)
	inertia.m_22 = MASS / 12.0 * (x * x + z * z)
	inertia.m_33 = MASS / 12.0 * (x * x + y * y)
	for field in ("m_12", "m_13", "m_14", "m_21", "m_23", "m_24",
		"m_31", "m_32", "m_34"):
		setattr(inertia, field, 0.0)
	body.mass = MASS
	body.motion_system = MO_SYS_BOX_INERTIA
	body.quality_type = MO_QUAL_CRITICAL
	body.havok_col_filter.flags_and_part_number |= 0x40
	body.linear_damping = 0.0
	body.angular_damping = 0.08
	body.shape = replacement(load(ROOT / 'mod/meshes/drivables/bicycle/bicycle_onebody.nif').roots[0], 'bicycle')
	data.roots[0].name = b"Bicycle Physics Proxy"
	OUTPUT.parent.mkdir(parents=True, exist_ok=True)
	with OUTPUT.open("wb") as stream:
		data.write(stream)
	validate_written(str(OUTPUT), MASS, 0, 0, False)
	vertices = np.array(hull_points(body)) * UNITS_PER_HAVOK
	span = vertices.max(axis=0) - vertices.min(axis=0)
	print(f"bicycle: {body.shape.num_sub_shapes} collision pieces, "
		f"span {span[0]:.0f}x{span[1]:.0f}x{span[2]:.0f}, mass {MASS:.0f}")
	print(f"written -> {OUTPUT}")


if __name__ == "__main__":
	main()
