#!/usr/bin/env python3
"""Validate measured wheel-guard geometry in final one-body assets."""

import argparse
import configparser
import json
import math
import os
import sys
from pathlib import Path

from pyffi.formats.nif import NifFormat


ROOT = Path(__file__).resolve().parents[1]
os.environ.setdefault("PYTHONHASHSEED", "0")
sys.path.insert(0, str(ROOT / "tools"))

from build_vehicle_onebody import transform_point, world_map
from build_truck_puncture import validate_wheel


WHEELS = ("WheelFL", "WheelFR", "WheelRL", "WheelRR")
SPECS = {
	"highwayman": {
		"profile": "Vehicle13",
		"direct": {name: [f"Highwayman{name}"] for name in WHEELS},
		"measure": {name: [f"Highwayman{name}"] for name in WHEELS},
		"policy": "all",
	},
	"patrol_car": {
		"profile": "Vehicle14",
		"direct": {name: [f"{name}_Geometry", f"{name}_Detail"] for name in WHEELS},
		"measure": {name: [f"{name}_Detail"] for name in WHEELS},
		"policy": "all",
	},
	"golf_cart": {
		"profile": "Vehicle15",
		"direct": {
			"WheelFL": ["WheelFL"], "WheelFR": [],
			"WheelRL": ["WheelRL"], "WheelRR": ["WheelRR"],
		},
		"measure": {
			"WheelFL": ["WheelFL"], "WheelFR": [],
			"WheelRL": ["WheelRL"], "WheelRR": ["WheelRR"],
		},
		"policy": "all",
		"ghost": {"WheelFR": "WheelFL"},
		"track_wheels": ("WheelRL", "WheelRR"),
	},
	"death_car": {
		"profile": "Vehicle16",
		"direct": {name: [f"DeathCar{name}"] for name in WHEELS},
		"measure": {name: [f"DeathCar{name}"] for name in WHEELS},
		"policy": "tread",
	},
}


def close(left, right, tolerance=0.02):
	return math.isclose(float(left), float(right), abs_tol=tolerance)


def block_name(block):
	return block.name.decode() if isinstance(block.name, bytes) else str(block.name)


def load(path):
	data = NifFormat.Data()
	with path.open("rb") as stream:
		data.read(stream)
	return data


def unique_node(blocks, name):
	hits = [block for block in blocks
		if isinstance(block, NifFormat.NiNode) and block.name == name.encode()]
	if len(hits) != 1:
		raise ValueError(f"{name} occurs {len(hits)} times")
	return hits[0]


def wheel_local_points(wheel, shape, worlds):
	if shape.skin_instance:
		assert shape.skin_instance.skeleton_root is wheel
		return [vertex.as_tuple() for vertex in shape.get_skin_deformation()[0]]
	rotation, translation, scale = worlds[id(wheel)]
	points = []
	for vertex in shape.data.vertices:
		world = transform_point(worlds[id(shape)], vertex)
		delta = tuple((world[axis] - translation[axis]) / scale for axis in range(3))
		points.append(tuple(sum(rotation[row][axis] * delta[row]
			for row in range(3)) for axis in range(3)))
	return points


def validate(vehicle, config):
	spec = SPECS[vehicle]
	mesh = ROOT / "mod" / "meshes" / "drivables" / vehicle \
		/ f"{vehicle}_onebody.nif"
	work = ROOT / "assets" / "work" / vehicle
	build = json.loads((work / "build_report.json").read_text(encoding="utf-8"))
	data = load(mesh)
	blocks = list(data.get_global_iterator())
	root = data.roots[0]
	worlds = world_map(root)
	parents = {id(child): parent for parent in blocks if hasattr(parent, "children")
		for child in parent.children if child}
	nodes = {name: unique_node(blocks, name) for name in
		("Bip01", "Base", "RotControl", "SteerFL", "SteerFR", *WHEELS)}
	failures = []

	for node in (root, *nodes.values()):
		if not node.rotation.is_identity() or not close(node.scale, 1.0, 1e-5):
			failures.append(f"{block_name(node)} has rotation/scale drift")
	for name, expected in {
		"SteerFL": "RotControl", "SteerFR": "RotControl",
		"WheelFL": "SteerFL", "WheelFR": "SteerFR",
		"WheelRL": "RotControl", "WheelRR": "RotControl",
	}.items():
		actual = block_name(parents[id(nodes[name])])
		if actual != expected:
			failures.append(f"{name} parent is {actual}, expected {expected}")
	for name in ("WheelFL", "WheelFR"):
		wheel = nodes[name]
		if max(abs(float(getattr(wheel.translation, axis))) for axis in "xyz") > 0.02:
			failures.append(f"{name} is not centred under its steering node")

	bodies = [block for block in blocks if type(block).__name__.startswith("bhkRigidBody")]
	if len(bodies) != 1:
		failures.append(f"one-body asset contains {len(bodies)} rigid bodies")

	wheel_report = {}
	for name in WHEELS:
		wheel = nodes[name]
		direct = [child for child in wheel.children
			if isinstance(child, NifFormat.NiTriShape)]
		for child in wheel.children:
			if isinstance(child, NifFormat.NiNode) and child.name == b"DrvTyrev1":
				rubber = [shape for shape in child.children if isinstance(shape, NifFormat.NiTriShape)]
				if len(rubber) != 1:
					failures.append(f"{name} puncture rig must own exactly one tyre shape")
					continue
				validate_wheel(wheel, rubber[0])
				direct.extend(rubber)
		direct_names = [block_name(shape) for shape in direct]
		if sorted(direct_names) != sorted(spec["direct"][name]):
			failures.append(f"{name} owns {direct_names}, expected {spec['direct'][name]}")
		for shape in direct:
			if shape.skin_instance is not None and parents[id(shape)] is wheel:
				failures.append(f"{block_name(shape)} has an unexpected direct skin")
			if not shape.rotation.is_identity() or not close(shape.scale, 1.0, 1e-5):
				failures.append(f"{block_name(shape)} has rotation/scale drift")

		centre = worlds[id(wheel)][1]
		expected_centre = build["wheel_centres"][name]
		if not all(close(actual, expected) for actual, expected
			in zip(centre, expected_centre)):
			failures.append(f"{name} centre is {centre}, expected {expected_centre}")

		measure_names = spec["measure"][name]
		if not measure_names:
			continue
		measure_shapes = [shape for shape in direct if block_name(shape) in measure_names]
		if [block_name(shape) for shape in measure_shapes] != measure_names:
			failures.append(f"{name} measurement shapes are {[block_name(s) for s in measure_shapes]}")
			continue
		points = [point for shape in measure_shapes
			for point in wheel_local_points(wheel, shape, worlds)]
		radial = [math.hypot(point[0], point[2]) for point in points]
		radial_extent = max(radial)
		width_points = points if spec["policy"] == "all" else [point
			for point, distance in zip(points, radial) if distance >= radial_extent * 0.5]
		axial_min = min(point[1] for point in width_points)
		axial_max = max(point[1] for point in width_points)
		half_width = (axial_max - axial_min) * 0.5
		axial_offset = (axial_max + axial_min) * 0.5
		vertical_extent = max(abs(point[2]) for point in points)
		authored_radius = build["wheel_radii"][name]
		if not close(half_width, build["wheel_half_widths"][name]):
			failures.append(f"{name} half-width is {half_width}, report says "
				f"{build['wheel_half_widths'][name]}")
		if abs(axial_offset) > 0.02:
			failures.append(f"{name} tread is {axial_offset} off its node axis")
		if not close(vertical_extent, authored_radius):
			failures.append(f"{name} vertical extent is {vertical_extent}, radius is {authored_radius}")
		if radial_extent - authored_radius > 1.0:
			failures.append(f"{name} radial excess {radial_extent - authored_radius} exceeds guard safety")
		wheel_report[name] = {
			"parent": block_name(parents[id(wheel)]),
			"visible_shapes": direct_names,
			"measurement_shapes": measure_names,
			"centre": list(centre),
			"half_width": half_width,
			"axial_offset": axial_offset,
			"vertical_extent": vertical_extent,
			"radial_extent": radial_extent,
			"radial_excess": radial_extent - authored_radius,
		}

	for ghost, source in spec.get("ghost", {}).items():
		if spec["direct"][ghost]:
			failures.append(f"{ghost} is no longer a marker-only node")
		wheel_report[ghost] = {
			"parent": block_name(parents[id(nodes[ghost])]),
			"visible_shapes": [],
			"measurement_source": source,
			"centre": list(worlds[id(nodes[ghost])][1]),
			"half_width": build["wheel_half_widths"][ghost],
			"vertical_extent": build["wheel_radii"][ghost],
			"radial_extent": wheel_report[source]["radial_extent"],
			"radial_excess": wheel_report[source]["radial_excess"],
		}

	profile = config[spec["profile"]]
	front_width = sum(build["wheel_half_widths"][name]
		for name in ("WheelFL", "WheelFR")) * 0.5
	rear_width = sum(build["wheel_half_widths"][name]
		for name in ("WheelRL", "WheelRR")) * 0.5
	front_radius = sum(build["wheel_radii"][name]
		for name in ("WheelFL", "WheelFR")) * 0.5
	rear_radius = sum(build["wheel_radii"][name]
		for name in ("WheelRL", "WheelRR")) * 0.5
	centres = build["wheel_centres"]
	track_wheels = spec.get("track_wheels", WHEELS)
	expected_profile = {
		"wheelHalfWidthUnitF": front_width,
		"wheelHalfWidthUnitR": rear_width,
		"wheelRadiusUnitF": front_radius,
		"wheelRadiusUnitR": rear_radius,
		"fDynamicsFrontDistance": sum(centres[name][0]
			for name in ("WheelFL", "WheelFR")) * 0.5,
		"fDynamicsRearDistance": -sum(centres[name][0]
			for name in ("WheelRL", "WheelRR")) * 0.5,
		"fDynamicsHalfTrack": sum(abs(centres[name][1])
			for name in track_wheels) / len(track_wheels),
	}
	for key, expected in expected_profile.items():
		actual = profile.getfloat(key)
		if not close(actual, expected):
			failures.append(f"{spec['profile']} {key} is {actual}, expected {expected}")

	report = {
		"passed": not failures,
		"vehicle": vehicle,
		"profile": spec["profile"],
		"onebody": str(mesh.relative_to(ROOT)),
		"width_policy": spec["policy"],
		"guard_safety": 1.0,
		"wheel_nodes": wheel_report,
		"profile_values": expected_profile,
		"failures": failures,
	}
	path = work / "wheel_guard_report.json"
	with path.open("w", encoding="utf-8", newline="\n") as stream:
		json.dump(report, stream, indent=2)
		stream.write("\n")
	print(f"{vehicle}: measured final one-body wheel guard "
		f"{'PASS' if report['passed'] else 'FAIL'}")
	for failure in failures:
		print(f"  {failure}")
	return report["passed"]


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("vehicles", nargs="*", choices=tuple(SPECS))
	args = parser.parse_args()
	config = configparser.ConfigParser(interpolation=None)
	config.read(ROOT / "config" / "NewVegasDrivables.ini")
	vehicles = args.vehicles or tuple(SPECS)
	results = [validate(vehicle, config) for vehicle in vehicles]
	if not all(results):
		raise SystemExit(1)


if __name__ == "__main__":
	main()
