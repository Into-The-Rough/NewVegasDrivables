#!/usr/bin/env python3

import os
import shutil
import sys
from pathlib import Path

if os.environ.get("PYTHONHASHSEED") != "0":
	env = os.environ.copy()
	env["PYTHONHASHSEED"] = "0"
	os.execve(sys.executable, [sys.executable] + sys.argv, env)

import numpy as np
from pyffi.formats.nif import NifFormat

from build_phys_proxy import MO_QUAL_CRITICAL, MO_SYS_BOX_INERTIA, UNITS_PER_HAVOK
from build_skeleton_collision import box_shape, visual_extent_slices


ROOT = Path(__file__).resolve().parents[1]
TEMPLATE = ROOT / "mod/meshes/drivables/golf_cart/golf_cart_physproxy.nif"
BODY = ROOT / "mod/meshes/drivables/hoverbike/hoverbike.nif"
OUTPUT = ROOT / "mod/meshes/drivables/hoverbike/hoverbike_physproxy.nif"
PARKED_OUTPUT = ROOT / "mod/meshes/drivables/hoverbike/hoverbike_parkedproxy.nif"
MASS = 340.0
SLICES = 4
LOWER_LIFT = 24.0
UPPER_LIFT = 32.0


def rigid_bodies(data):
	return [block for root in data.roots for block in root.tree()
		if type(block).__name__.startswith("bhkRigidBody")]


def proxy_bounds(body):
	points = []
	for child in body.shape.sub_shapes:
		shape = child.shape
		centre = np.array([
			child.transform.m_14, child.transform.m_24, child.transform.m_34])
		half = np.array([shape.dimensions.x, shape.dimensions.y, shape.dimensions.z])
		points.extend((centre - half, centre + half))
	return np.array(points) * UNITS_PER_HAVOK


def validate(path):
	data = NifFormat.Data()
	with path.open("rb") as stream:
		data.read(stream)
	bodies = rigid_bodies(data)
	if len(bodies) != 1:
		raise SystemExit(f"{path}: expected one rigid body, found {len(bodies)}")
	body = bodies[0]
	if not isinstance(body.shape, NifFormat.bhkListShape) \
			or len(body.shape.sub_shapes) != SLICES:
		raise SystemExit(f"{path}: expected a {SLICES}-box list shape")
	if abs(body.mass - MASS) > 0.01 or body.motion_system != MO_SYS_BOX_INERTIA \
			or body.quality_type != MO_QUAL_CRITICAL:
		raise SystemExit(f"{path}: body mass, motion system, or quality is wrong")
	for collision_filter in (body.havok_col_filter, body.havok_col_filter_copy):
		if collision_filter.layer != 1 or not collision_filter.flags_and_part_number & 0x40:
			raise SystemExit(f"{path}: proxy is not authored spawn-inert on layer 1")
	for child in body.shape.sub_shapes:
		if not isinstance(child, NifFormat.bhkTransformShape) \
				or not isinstance(child.shape, NifFormat.bhkBoxShape):
			raise SystemExit(f"{path}: proxy contains a non-box child")
	bounds = proxy_bounds(body)
	lo, hi = bounds.min(axis=0), bounds.max(axis=0)
	expected_lo = np.array([-100.098, -48.450, 24.0])
	expected_hi = np.array([100.0, 48.469, 133.162])
	if np.max(np.abs(lo - expected_lo)) > 0.1 or np.max(np.abs(hi - expected_hi)) > 0.1:
		raise SystemExit(f"{path}: unexpected bounds {lo} .. {hi}")
	return lo, hi


def main():
	data = NifFormat.Data()
	with TEMPLATE.open("rb") as stream:
		data.read(stream)
	bodies = rigid_bodies(data)
	if len(bodies) != 1:
		raise SystemExit(f"template has {len(bodies)} rigid bodies")
	body = bodies[0]
	boxes = visual_extent_slices(str(BODY), SLICES)
	if len(boxes) != SLICES:
		raise SystemExit(f"body produced {len(boxes)} slices, expected {SLICES}")
	material = body.shape.material.material
	shape = NifFormat.bhkListShape()
	shape.material.material = material
	for index in range(6):
		shape.unknown_floats[index] = -0.0 if index in (2, 5) else 0.0
	adjusted = []
	for low, high in boxes:
		low = low.copy()
		high = high.copy()
		low[2] += LOWER_LIFT
		high[2] += UPPER_LIFT
		adjusted.append((low, high))
		shape.add_shape(box_shape(low, high, material))
	shape.num_unknown_ints = 0
	shape.unknown_ints.update_size()
	body.shape = shape
	body.translation.x = body.translation.y = body.translation.z = 0.0
	body.rotation.w = 1.0
	body.rotation.x = body.rotation.y = body.rotation.z = 0.0
	low = np.array([min(box[0][axis] for box in adjusted) for axis in range(3)])
	high = np.array([max(box[1][axis] for box in adjusted) for axis in range(3)])
	centre = (low + high) * 0.5 / UNITS_PER_HAVOK
	body.center.x, body.center.y, body.center.z = [float(value) for value in centre]
	x, y, z = [float(value) / UNITS_PER_HAVOK for value in high - low]
	body.inertia.m_11 = MASS / 12.0 * (y * y + z * z)
	body.inertia.m_22 = MASS / 12.0 * (x * x + z * z)
	body.inertia.m_33 = MASS / 12.0 * (x * x + y * y)
	for field in ("m_12", "m_13", "m_14", "m_21", "m_23", "m_24",
			"m_31", "m_32", "m_34"):
		setattr(body.inertia, field, 0.0)
	body.mass = MASS
	body.motion_system = MO_SYS_BOX_INERTIA
	body.quality_type = MO_QUAL_CRITICAL
	body.linear_damping = 0.0
	body.angular_damping = 0.05
	for collision_filter in (body.havok_col_filter, body.havok_col_filter_copy):
		collision_filter.layer = 1
		collision_filter.flags_and_part_number |= 0x40
	data.roots[0].name = b"HoverBike Physics Proxy"
	OUTPUT.parent.mkdir(parents=True, exist_ok=True)
	with OUTPUT.open("wb") as stream:
		data.write(stream)
	shutil.copyfile(OUTPUT, PARKED_OUTPUT)
	for path in (OUTPUT, PARKED_OUTPUT):
		lo, hi = validate(path)
		print(f"{path}: {SLICES} boxes, bounds "
			f"{lo[0]:.0f}/{lo[1]:.0f}/{lo[2]:.0f} .. "
			f"{hi[0]:.0f}/{hi[1]:.0f}/{hi[2]:.0f}, mass {MASS:.0f}")


if __name__ == "__main__":
	main()
