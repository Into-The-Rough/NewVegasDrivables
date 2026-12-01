import argparse
import configparser
import hashlib
import json
import math
import re
import os
import sys
from pathlib import Path
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from wreck_asset_contract import valid_hulk_collision

import nifgen.formats.nif as NifFormat
from nifgen.formats.nif import classes as NifClasses


def load_nif(path):
	with open(path, "rb") as stream:
		return NifFormat.NifFile.from_stream(stream)


def blocks(data):
	return [block for root in data.roots for block in root.tree(unique=True)]


def texture_paths(data):
	return {
		str(texture)
		for block in blocks(data)
		if isinstance(block, NifClasses.BSShaderTextureSet)
		for texture in block.textures
		if str(texture)
	}


#profile section and parked support hull symbol per truck
#profile section, parked support hull symbol, support hull id and rear axle names per truck
PROFILES = {
	"truck_flatbed": ("Vehicle11", "kTruckFlatbedSupportHull", 5, ("R", "R2")),
	"truck_army": ("Vehicle55", "kTruckArmySupportHull", 6, ("R", "R2")),
	"truck_fire": ("Vehicle56", "kTruckFireSupportHull", 7, ("R",)),
}


def main():
	values = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
	parser = argparse.ArgumentParser()
	parser.add_argument("--source", required=True)
	parser.add_argument("--tire-source", required=True)
	parser.add_argument("--skeleton", required=True)
	parser.add_argument("--body", required=True)
	parser.add_argument("--hulk", required=True)
	parser.add_argument("--build-report", required=True)
	parser.add_argument("--config", required=True)
	parser.add_argument("--cpp", required=True)
	parser.add_argument("--report", required=True)
	parser.add_argument("--vehicle", default="truck_flatbed", choices=tuple(PROFILES))
	args = parser.parse_args(values)
	section, hull_symbol, hull_id, axles = PROFILES[args.vehicle]
	rear_wheels = tuple(f"Wheel{axle}{side}" for axle in axles for side in "LR")
	all_wheels = ("WheelFL", "WheelFR", *rear_wheels)
	failures = []
	build_report = json.loads(Path(args.build_report).read_text(encoding="utf-8"))

	if hashlib.sha256(Path(args.source).read_bytes()).hexdigest() != build_report["source_sha256"]:
		failures.append("vanilla source hash does not match")
	if hashlib.sha256(Path(args.tire_source).read_bytes()).hexdigest() \
			!= build_report["tire_donor"]["sha256"]:
		failures.append("Tire04 donor hash does not match")
	source = load_nif(args.source)
	tire_source = load_nif(args.tire_source)
	skeleton = load_nif(args.skeleton)
	body = load_nif(args.body)
	hulk = load_nif(args.hulk)
	for name, data in (("source", source), ("tire source", tire_source),
			("skeleton", skeleton), ("body", body), ("hulk", hulk)):
		data.validate()
		version = (int(data.version), int(data.user_version), int(data.bs_header.bs_version))
		if version != (0x14020007, 11, 34):
			failures.append(f"{name} version is {version}")

	source_collision = [block for block in blocks(source)
		if isinstance(block, NifClasses.BhkCollisionObject)]
	if len(source_collision) != 1:
		failures.append(f"vanilla source has {len(source_collision)} collision objects")
	tire_source_geometry = [block for block in blocks(tire_source)
		if isinstance(block, NifClasses.NiGeometry)]
	if len(tire_source_geometry) != 1 \
			or int(tire_source_geometry[0].data.num_triangles) \
			!= build_report["tire_donor"]["source_triangles"]:
		failures.append("Tire04 donor geometry does not match the build report")

	skeleton_nodes = {
		str(block.name): block for block in blocks(skeleton)
		if isinstance(block, NifClasses.NiNode)
	}
	required_nodes = {"Bip01", "Base", "RotControl", "Body", "SteerFL", "SteerFR", *all_wheels}
	if not required_nodes.issubset(skeleton_nodes):
		failures.append(f"skeleton nodes are {sorted(skeleton_nodes)}")
	expected_parents = {"WheelFL": "SteerFL", "WheelFR": "SteerFR", **{wheel: "RotControl" for wheel in rear_wheels}}
	for child_name, parent_name in expected_parents.items():
		parent = skeleton_nodes.get(parent_name)
		child = skeleton_nodes.get(child_name)
		if parent is None or child is None or child not in parent.children:
			failures.append(f"{child_name} is not a child of {parent_name}")
	if len(skeleton.roots) != 1 or not isinstance(skeleton.roots[0], NifClasses.BSFadeNode):
		failures.append("skeleton root is not one BSFadeNode")
	if any(isinstance(block, (NifClasses.BhkCollisionObject, NifClasses.BhkRigidBody,
			NifClasses.BhkShape)) for block in blocks(skeleton)):
		failures.append("skeleton contains Havok")

	bounds = [block for block in blocks(skeleton) if isinstance(block, NifClasses.BSBound)]
	if len(bounds) != 1:
		failures.append(f"skeleton has {len(bounds)} BSBound blocks")
	else:
		minimum = build_report["game_bounds"]["minimum"]
		maximum = build_report["game_bounds"]["maximum"]
		expected_centre = [
			(minimum[1] + maximum[1]) * 0.5,
			(minimum[0] + maximum[0]) * 0.5,
			(minimum[2] + maximum[2]) * 0.5,
		]
		expected_dimensions = [
			(maximum[1] - minimum[1]) * 0.5,
			(maximum[0] - minimum[0]) * 0.5,
			(maximum[2] - minimum[2]) * 0.5,
		]
		actual_centre = [float(bounds[0].center.x), float(bounds[0].center.y), float(bounds[0].center.z)]
		actual_dimensions = [float(bounds[0].dimensions.x), float(bounds[0].dimensions.y), float(bounds[0].dimensions.z)]
		if not all(math.isclose(actual, expected, abs_tol=0.03)
				for actual, expected in zip(actual_centre, expected_centre)):
			failures.append(f"bound centre is {actual_centre}, expected {expected_centre}")
		if not all(math.isclose(actual, expected, abs_tol=0.03)
				for actual, expected in zip(actual_dimensions, expected_dimensions)):
			failures.append(f"bound dimensions are {actual_dimensions}, expected {expected_dimensions}")

	expected_bones = build_report["geometry_bones"]
	geometry_report = {}
	for geometry in [block for block in blocks(body) if isinstance(block, NifClasses.NiGeometry)]:
		name = str(geometry.name)
		bones = [str(bone.name) for bone in geometry.skin_instance.bones] if geometry.is_skin() else []
		expected = expected_bones.get(name)
		if expected is None or bones != [expected]:
			failures.append(f"{name} is skinned to {bones}, expected {expected}")
		geometry_report[name] = {
			"vertices": int(geometry.data.num_vertices),
			"triangles": int(geometry.data.num_triangles),
			"bones": bones,
		}
	if set(geometry_report) != set(expected_bones):
		failures.append(f"body geometries are {sorted(geometry_report)}")
	triangles = sum(item["triangles"] for item in geometry_report.values())
	vertices = sum(item["vertices"] for item in geometry_report.values())
	expected_triangles = build_report["source_triangles"] - len(all_wheels) * 264 \
		+ len(all_wheels) * build_report["tire_donor"]["triangles"]
	if triangles != expected_triangles or triangles != build_report["render_triangles"]:
		failures.append(f"body has {triangles} triangles")
	for name in all_wheels:
		geometry = geometry_report.get(f"{name}_Tire")
		if geometry is None or geometry["triangles"] != build_report["tire_donor"]["triangles"]:
			failures.append(f"{name} does not contain one intact Tire04 donor mesh")
	if vertices != build_report["render_vertices"]:
		failures.append(f"body has {vertices} vertices")
	if texture_paths(body) != set(build_report["textures"]):
		failures.append(f"body textures are {sorted(texture_paths(body))}")
	if any(isinstance(block, (NifClasses.BhkCollisionObject, NifClasses.BhkRigidBody,
			NifClasses.BhkShape)) for block in blocks(body)):
		failures.append("body contains Havok")

	hulk_blocks = blocks(hulk)
	hulk_geometries = [block for block in hulk_blocks if isinstance(block, NifClasses.NiGeometry)]
	if {str(geometry.name) for geometry in hulk_geometries} != set(expected_bones):
		failures.append(f"hulk geometries are {sorted(str(geometry.name) for geometry in hulk_geometries)}")
	hulk_triangles = sum(int(geometry.data.num_triangles) for geometry in hulk_geometries)
	if hulk_triangles != triangles:
		failures.append(f"hulk has {hulk_triangles} triangles")
	if texture_paths(hulk) != set(build_report["textures"]):
		failures.append(f"hulk textures are {sorted(texture_paths(hulk))}")
	collision_objects = [block for block in hulk_blocks if isinstance(block, NifClasses.BhkCollisionObject)]
	rigid_bodies = [block for block in hulk_blocks if isinstance(block, NifClasses.BhkRigidBody)]
	box_shapes = [block for block in hulk_blocks if isinstance(block, NifClasses.BhkBoxShape)]
	if not valid_hulk_collision(collision_objects, rigid_bodies, box_shapes):
		failures.append(f"hulk collision is {len(collision_objects)}/{len(rigid_bodies)}/{len(box_shapes)}")

	config = configparser.ConfigParser()
	config.read(args.config)
	profile = config[section]
	centres = build_report["wheel_centres"]
	tire_centres = build_report["wheel_tire_centres"]
	tire_dimensions = build_report["wheel_tire_dimensions"]
	radii = build_report["wheel_radii"]
	half_widths = build_report["wheel_half_widths"]
	rear_radius = sum(radii[name] for name in rear_wheels) / len(rear_wheels)
	expected_profile = {
		"fDynamicsFrontDistance": (centres["WheelFL"][0] + centres["WheelFR"][0]) * 0.5,
		"fDynamicsRearDistance": -build_report["rear_bogie_centre"],
		"fDynamicsHalfTrack": sum(abs(value[1]) for value in centres.values()) / len(centres),
		"wheelRadiusUnitF": (radii["WheelFL"] + radii["WheelFR"]) * 0.5,
		"wheelRadiusUnitR": rear_radius,
		"wheelHalfWidthUnitF": (half_widths["WheelFL"] + half_widths["WheelFR"]) * 0.5,
		"wheelHalfWidthUnitR": sum(half_widths[name] for name in rear_wheels) / len(rear_wheels),
		"fProbeFrontPosX": (centres["WheelFL"][0] + centres["WheelFR"][0]) * 0.5,
		"fProbeRearPosX": (centres["WheelRL"][0] + centres["WheelRR"][0]) * 0.5,
		"fProbeHalfWidth": sum(abs(value[1]) for value in centres.values()) / len(centres),
		"WheelUpF": -(profile.getfloat("restLengthF") + profile.getfloat("springTravelF"))
			+ 58.0 - (radii["WheelFL"] + radii["WheelFR"]) * 0.5,
		"WheelUpR": -(profile.getfloat("restLengthR") + profile.getfloat("springTravelR"))
			+ 58.0 - rear_radius,
	}
	if "R2" in axles:
		expected_profile["fProbeRear2PosX"] = (centres["WheelR2L"][0] + centres["WheelR2R"][0]) * 0.5
	for key, expected in expected_profile.items():
		actual = profile.getfloat(key, fallback=float("nan"))
		if not math.isclose(actual, expected, abs_tol=0.01):
			failures.append(f"{section} {key} is {actual}, expected {expected}")
	for key, expected in (("bNodeWheels", 1), ("bCreatureAnims", 0), ("bTandemRear", 1 if "R2" in axles else 0),
			("iRolloverSupportHull", hull_id)):
		if profile.getint(key) != expected:
			failures.append(f"{section} {key} is {profile.getint(key)}")
	for left, right in (("WheelFL", "WheelFR"), *((f"Wheel{axle}L", f"Wheel{axle}R") for axle in axles)):
		if not math.isclose(radii[left], radii[right], abs_tol=0.01):
			failures.append(f"{left}/{right} radii are {radii[left]}/{radii[right]}")
		if not math.isclose(half_widths[left], half_widths[right], abs_tol=0.01):
			failures.append(f"{left}/{right} half-widths are {half_widths[left]}/{half_widths[right]}")
	for name in centres:
		if max(abs(a - b) for a, b in zip(centres[name], tire_centres[name])) > 0.01:
			failures.append(f"{name} tyre centre misses its wheel node")
		dimensions = tire_dimensions[name]
		if not math.isclose(dimensions[0], dimensions[2], abs_tol=0.01):
			failures.append(f"{name} tyre is not circular in the rolling plane: {dimensions}")

	cpp = Path(args.cpp).read_text(encoding="utf-8")
	hull_section = cpp.split(hull_symbol + "[] = {", 1)[1].split("\n\t};", 1)[0]
	actual_hull = [tuple(float(value) for value in match) for match in re.findall(
		r"\{\s*(-?\d+\.\d+)f,\s*(-?\d+\.\d+)f,\s*(-?\d+\.\d+)f\s*\}", hull_section)]
	expected_hull = [tuple(round(value, 3) for value in point) for point in build_report["support_hull"]]
	if actual_hull != expected_hull:
		failures.append(f"support hull has {len(actual_hull)} points, expected {len(expected_hull)}")

	report = {
		"passed": not failures,
		"failures": failures,
		"skeleton_nodes": sorted(skeleton_nodes),
		"geometry": geometry_report,
		"triangles": triangles,
		"vertices": vertices,
		"textures": sorted(texture_paths(body)),
		"hulk_triangles": hulk_triangles,
		"hulk_textures": sorted(texture_paths(hulk)),
		"hulk_collision": {
			"objects": len(collision_objects),
			"rigid_bodies": len(rigid_bodies),
			"box_shapes": len(box_shapes),
		},
		"profile": {key: profile.getfloat(key, fallback=float("nan"))
			for key in expected_profile},
		"wheel_tire_centres": tire_centres,
		"wheel_tire_dimensions": tire_dimensions,
		"wheel_half_widths": half_widths,
		"tire_donor": build_report["tire_donor"],
	}
	with open(args.report, "w", encoding="utf-8", newline="\n") as stream:
		stream.write(json.dumps(report, indent=2) + "\n")
	print(json.dumps(report, indent=2))
	if failures:
		raise SystemExit(1)


if __name__ == "__main__":
	main()
