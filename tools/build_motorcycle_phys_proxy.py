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
from fit_motorcycle_collision import envelope, fit
from build_vehicle_onebody import load

from build_phys_proxy import (
	MO_QUAL_CRITICAL,
	MO_SYS_BOX_INERTIA,
	convex_shape,
	validate_written,
)


ROOT = Path(__file__).resolve().parent.parent
TEMPLATE = ROOT / "mod/meshes/drivables/golf_cart/golf_cart_physproxy.nif"
OUTPUT = ROOT / "mod/meshes/drivables/motorcycle/motorcycle_physproxy.nif"
MASS = 300.0
POINTS = np.array([
	[-50.0, -15.0, 20.0], [-50.0, 15.0, 20.0],
	[-42.0, -15.0, 68.0], [-42.0, 15.0, 68.0],
	[60.0, -15.0, 68.0], [60.0, 15.0, 68.0],
	[71.0, -15.0, 20.0], [71.0, 15.0, 20.0],
], dtype=float)


def main():
	data = NifFormat.Data()
	with TEMPLATE.open("rb") as stream:
		data.read(stream)
	bodies = [block for root in data.roots for block in root.tree()
		if type(block).__name__.startswith("bhkRigidBody")]
	if len(bodies) != 1:
		raise SystemExit(f"template has {len(bodies)} rigid bodies")
	body = bodies[0]
	material = body.shape.material.material
	shape, vertices, faces = convex_shape(POINTS, material)
	body.shape = shape
	body.translation.x = body.translation.y = body.translation.z = 0.0
	body.rotation.w = 1.0
	body.rotation.x = body.rotation.y = body.rotation.z = 0.0
	centroid = (vertices.min(axis=0) + vertices.max(axis=0)) * 0.5
	body.center.x, body.center.y, body.center.z = [float(value) for value in centroid]
	x, y, z = [float(value) for value in vertices.max(axis=0) - vertices.min(axis=0)]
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
	body.angular_damping = 0.05
	fit(body, envelope(load(ROOT / "mod/meshes/drivables/motorcycle/motorcycle_onebody.nif").roots[0]))
	data.roots[0].name = b"Motorcycle Physics Proxy"
	OUTPUT.parent.mkdir(parents=True, exist_ok=True)
	with OUTPUT.open("wb") as stream:
		data.write(stream)
	validate_written(str(OUTPUT), MASS, 0, 0, False)
	print(f"motorcycle: {body.shape.num_vertices} collision vertices, mass {MASS:.0f}")
	print(f"written -> {OUTPUT}")


if __name__ == "__main__":
	main()
