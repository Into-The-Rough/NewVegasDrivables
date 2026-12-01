import argparse
import configparser
import json
import math
import re
import struct
import sys
from pathlib import Path
from wreck_asset_contract import valid_hulk_collision

import nifgen.formats.nif as NifFormat
from nifgen.formats.nif import classes as NifClasses


EXPECTED_SKINS = {
	"HotrodPrimary": "Body",
	"HotrodSecondary": "Body",
	"HotrodGlass": "Body",
	"HotrodCabinPan": "Body",
	"WheelFL": "WheelFL",
	"WheelFR": "WheelFR",
	"WheelRL": "WheelRL",
	"WheelRR": "WheelRR",
}
EXPECTED_CABIN_PAN = {
	"minimum": [-96.0, -42.0, 46.0],
	"maximum": [25.0, 42.0, 58.0],
}
LIVE_TEXTURES = {
	f"textures\\drivables\\hotrod_{name}_{kind}.dds"
	for name in ("primary", "secondary", "wheels")
	for kind in ("d", "n")
}
LIVE_TEXTURES.add("textures\\drivables\\hotrod_glass_d.dds")
HULK_TEXTURES = {
	*(f"textures\\drivables\\hotrod_{name}_hulk_d.dds"
		for name in ("primary", "secondary", "wheels")),
	*(f"textures\\drivables\\hotrod_{name}_n.dds"
		for name in ("primary", "secondary", "wheels")),
}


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


def validate_version(data, name, failures):
	version = (int(data.version), int(data.user_version), int(data.bs_header.bs_version))
	if version != (0x14020007, 11, 34):
		failures.append(f"{name} version is {version}")


def validate_dds(path, fourcc, failures):
	data = path.read_bytes()
	if len(data) < 128 or data[:4] != b"DDS ":
		failures.append(f"{path.name} is not a DDS")
		return None
	height, width = struct.unpack_from("<II", data, 12)
	mipmaps = struct.unpack_from("<I", data, 28)[0]
	actual_fourcc = data[84:88]
	if (width, height) != (1024, 1024):
		failures.append(f"{path.name} is {width}x{height}")
	if mipmaps != 11:
		failures.append(f"{path.name} has {mipmaps} mip levels")
	if actual_fourcc != fourcc:
		failures.append(f"{path.name} uses {actual_fourcc!r}")
	return {"width": width, "height": height, "mipmaps": mipmaps,
		"fourcc": actual_fourcc.decode("ascii")}


def validate_glass_dds(path, failures):
	report = validate_dds(path, b"DXT5", failures)
	data = path.read_bytes()
	if report is None:
		return None
	width, height = report["width"], report["height"]
	block_count = ((width + 3) // 4) * ((height + 3) // 4)
	if len(data) < 128 + block_count * 16:
		failures.append(f"{path.name} has truncated DXT5 data")
		return report
	histogram = [0] * 256
	for offset in range(128, 128 + block_count * 16, 16):
		left, right = data[offset], data[offset + 1]
		if left > right:
			palette = [left, right] + [
				((7 - step) * left + step * right) // 7 for step in range(1, 7)]
		else:
			palette = [left, right] + [
				((5 - step) * left + step * right) // 5 for step in range(1, 5)] \
				+ [0, 255]
		indices = int.from_bytes(data[offset + 2:offset + 8], "little")
		for pixel in range(16):
			histogram[palette[(indices >> (pixel * 3)) & 7]] += 1
	minimum = next(index for index, count in enumerate(histogram) if count)
	maximum = next(index for index in range(255, -1, -1) if histogram[index])
	pixels = sum(histogram)
	mean = sum(value * count for value, count in enumerate(histogram)) / pixels
	if maximum >= 200 or mean >= 160:
		failures.append(
			f"{path.name} alpha is {minimum}..{maximum}, mean {mean:.1f}")
	if report is not None:
		report["alpha"] = {"minimum": minimum, "maximum": maximum, "mean": mean}
	return report


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--skeleton", required=True)
	parser.add_argument("--body", required=True)
	parser.add_argument("--hulk", required=True)
	parser.add_argument("--textures", required=True)
	parser.add_argument("--build-report", required=True)
	parser.add_argument("--well-report", required=True)
	parser.add_argument("--config", required=True)
	parser.add_argument("--cpp", required=True)
	parser.add_argument("--report", required=True)
	values = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
	args = parser.parse_args(values)
	failures = []
	build_report = json.loads(Path(args.build_report).read_text(encoding="utf-8"))
	well_report = json.loads(Path(args.well_report).read_text(encoding="utf-8"))
	config = configparser.ConfigParser()
	config.read(args.config)
	profile = config["Vehicle2"]
	centres = build_report["wheel_centres"]
	radii = build_report["wheel_radii"]
	half_widths = build_report["wheel_half_widths"]
	expected_profile = {
		"fDynamicsFrontDistance": centres["WheelFL"][0],
		"fDynamicsRearDistance": -centres["WheelRL"][0],
		"fDynamicsHalfTrack": sum(abs(centres[name][1]) for name in centres) * 0.25,
		"fSuspensionHalfTrackF": sum(abs(centres[name][1])
			for name in ("WheelFL", "WheelFR")) * 0.5,
		"fSuspensionHalfTrackR": sum(abs(centres[name][1])
			for name in ("WheelRL", "WheelRR")) * 0.5,
		"wheelRadiusUnitF": radii["WheelFL"],
		"wheelRadiusUnitR": radii["WheelRL"],
		"wheelHalfWidthUnitF": half_widths["WheelFL"],
		"wheelHalfWidthUnitR": half_widths["WheelRL"],
	}
	for key, expected in expected_profile.items():
		actual = profile.getfloat(key)
		if not math.isclose(actual, expected, abs_tol=0.01):
			failures.append(f"Vehicle2 {key} is {actual}, expected {expected}")
	for key, expected in (("bNodeWheels", 1), ("bCreatureAnims", 0),
			("iRolloverSupportHull", 1), ("bSuspensionRenderShadow", 1)):
		actual = profile.getint(key)
		if actual != expected:
			failures.append(f"Vehicle2 {key} is {actual}, expected {expected}")
	for key in ("bSuspensionContactAuthority", "bSuspensionBumpStop",
			"bSuspensionWrenchLimit"):
		if profile.getint(key, fallback=0) != 0:
			failures.append(f"Vehicle2 {key} must remain disabled")
	for key, expected in (("springCompressionF", 14.0),
			("springCompressionR", 14.0), ("springDroopF", 14.0),
			("springDroopR", 14.0), ("WheelTravelUpF", 8.0),
			("WheelTravelUpR", 8.0), ("WheelTravelDownF", 6.0),
			("WheelTravelDownR", 6.0), ("WheelBumpStartF", 4.75),
			("WheelBumpStartR", 7.0), ("fHkTravelGain", 1.0),
			("fHkHeaveGain", 1.0), ("fHkSuspAngularAccel", 120.0),
			("fHkSuspAngularSpeed", 90.0)):
		actual = profile.getfloat(key)
		if not math.isclose(actual, expected, abs_tol=0.001):
			failures.append(f"Vehicle2 {key} is {actual}, expected {expected}")
	if not well_report.get("passed"):
		failures.append("wheel-well report did not pass")
	if well_report.get("steer_range_degrees") != [-24.0, 24.0]:
		failures.append(
			f"wheel-well steer range is {well_report.get('steer_range_degrees')}")
	if well_report.get("measurement_role") != "soft bump-stop onset, not a hard render or support limit":
		failures.append("wheel-well report has the wrong measurement role")
	if well_report.get("droop_measurement") is not None:
		failures.append("wheel-well report claims an unapproved droop measurement")
	expected_soft = {"front": 4.75, "rear": 7.0}
	if well_report.get("recommended_axle_caps") != expected_soft:
		failures.append(
			f"wheel-well soft onsets are {well_report.get('recommended_axle_caps')}")
	for name, expected in radii.items():
		measured = well_report.get("wheels", {}).get(name, {}).get("radius")
		if measured is None or not math.isclose(measured, expected, abs_tol=0.01):
			failures.append(f"wheel-well {name} radius is {measured}, expected {expected}")
	for left, right in (("WheelFL", "WheelFR"), ("WheelRL", "WheelRR")):
		if not math.isclose(radii[left], radii[right], abs_tol=0.01):
			failures.append(f"{left}/{right} radii are {radii[left]}/{radii[right]}")
		if not math.isclose(half_widths[left], half_widths[right], abs_tol=0.01):
			failures.append(f"{left}/{right} half-widths are {half_widths[left]}/{half_widths[right]}")

	cpp = Path(args.cpp).read_text(encoding="utf-8")
	hull_section = cpp.split("kHotrodSupportHull[] = {", 1)[1].split("\n\t};", 1)[0]
	actual_hull = [tuple(float(value) for value in match) for match in re.findall(
		r"\{\s*(-?\d+\.\d+)f,\s*(-?\d+\.\d+)f,\s*(-?\d+\.\d+)f\s*\}", hull_section)]
	expected_hull = [tuple(round(value, 3) for value in point) for point in build_report["support_hull"]]
	if actual_hull != expected_hull:
		failures.append(f"C++ support hull has {len(actual_hull)} points, expected {len(expected_hull)} exact samples")
	skeleton = load_nif(args.skeleton)
	body = load_nif(args.body)
	hulk = load_nif(args.hulk)
	for name, data in (("skeleton", skeleton), ("body", body), ("hulk", hulk)):
		data.validate()
		validate_version(data, name, failures)

	skeleton_blocks = blocks(skeleton)
	skeleton_nodes = {
		str(block.name): block for block in skeleton_blocks
		if isinstance(block, NifClasses.NiNode)
	}
	required_nodes = {
		"Bip01", "Base", "RotControl", "Body", "SteerFL", "SteerFR",
		"WheelFL", "WheelFR", "WheelRL", "WheelRR",
	}
	if not required_nodes.issubset(skeleton_nodes):
		failures.append(f"skeleton nodes are {sorted(skeleton_nodes)}")
	expected_parents = {
		"WheelFL": "SteerFL",
		"WheelFR": "SteerFR",
		"WheelRL": "RotControl",
		"WheelRR": "RotControl",
	}
	for child_name, parent_name in expected_parents.items():
		parent = skeleton_nodes.get(parent_name)
		child = skeleton_nodes.get(child_name)
		if parent is None or child is None or child not in parent.children:
			failures.append(f"{child_name} is not a child of {parent_name}")
	if len(skeleton.roots) != 1 or not isinstance(skeleton.roots[0], NifClasses.BSFadeNode):
		failures.append("skeleton root is not one BSFadeNode")
	bounds = [block for block in skeleton_blocks if isinstance(block, NifClasses.BSBound)]
	bound_report = None
	if len(bounds) != 1:
		failures.append(f"skeleton has {len(bounds)} BSBound blocks")
	else:
		bound = bounds[0]
		centre = [float(bound.center.x), float(bound.center.y), float(bound.center.z)]
		dimensions = [float(bound.dimensions.x), float(bound.dimensions.y), float(bound.dimensions.z)]
		minimum = build_report["game_bounds"]["minimum"]
		maximum = build_report["game_bounds"]["maximum"]
		actor_minimum = [minimum[1], minimum[0], minimum[2]]
		actor_maximum = [maximum[1], maximum[0], maximum[2]]
		expected_centre = [(left + right) * 0.5 for left, right in zip(actor_minimum, actor_maximum)]
		expected_dimensions = [(right - left) * 0.5 for left, right in zip(actor_minimum, actor_maximum)]
		if not all(math.isclose(actual, expected, abs_tol=0.03)
				for actual, expected in zip(centre, expected_centre)):
			failures.append(f"skeleton bound centre is {centre}, expected {expected_centre}")
		if not all(math.isclose(actual, expected, abs_tol=0.03)
				for actual, expected in zip(dimensions, expected_dimensions)):
			failures.append(f"skeleton bound dimensions are {dimensions}, expected {expected_dimensions}")
		bound_report = {"centre": centre, "dimensions": dimensions}
	skeleton_collisions = [block for block in skeleton_blocks
		if isinstance(block, NifClasses.BhkBlendCollisionObject)]
	skeleton_rigid_body_ts = [block for block in skeleton_blocks
		if isinstance(block, NifClasses.BhkRigidBodyT)]
	skeleton_rigid_bodies = [block for block in skeleton_blocks
		if isinstance(block, NifClasses.BhkRigidBody)
		and not isinstance(block, NifClasses.BhkRigidBodyT)]
	skeleton_lists = [block for block in skeleton_blocks
		if isinstance(block, NifClasses.BhkListShape)]
	skeleton_transforms = [block for block in skeleton_blocks
		if isinstance(block, NifClasses.BhkTransformShape)]
	skeleton_boxes = [block for block in skeleton_blocks
		if isinstance(block, NifClasses.BhkBoxShape)]
	skeleton_collision_counts = (
		len(skeleton_collisions), len(skeleton_rigid_body_ts),
		len(skeleton_rigid_bodies), len(skeleton_lists),
		len(skeleton_transforms), len(skeleton_boxes),
	)
	if skeleton_collision_counts != (2, 1, 1, 1, 3, 4):
		failures.append(f"skeleton collision is {skeleton_collision_counts}")
	for node_name in ("RotControl", "Body"):
		node = skeleton_nodes.get(node_name)
		if node is None or not isinstance(node.collision_object, NifClasses.BhkBlendCollisionObject):
			failures.append(f"{node_name} is missing blend collision")

	body_geometries = [block for block in blocks(body) if isinstance(block, NifClasses.NiGeometry)]
	geometry_report = {}
	cabin_pan_bounds = None
	for geometry in body_geometries:
		name = str(geometry.name)
		bones = [str(bone.name) for bone in geometry.skin_instance.bones] if geometry.is_skin() else []
		expected = EXPECTED_SKINS.get(name)
		if expected is None or bones != [expected]:
			failures.append(f"{name} is skinned to {bones}, expected {expected}")
		geometry_report[name] = {
			"vertices": int(geometry.data.num_vertices),
			"triangles": int(geometry.data.num_triangles),
			"bones": bones,
			"alpha": any(isinstance(prop, NifClasses.NiAlphaProperty)
				for prop in geometry.properties),
		}
		if name == "HotrodCabinPan":
			vertices = geometry.data.vertices
			cabin_pan_bounds = {
				"minimum": [min(float(getattr(vertex, axis)) for vertex in vertices) for axis in ("x", "y", "z")],
				"maximum": [max(float(getattr(vertex, axis)) for vertex in vertices) for axis in ("x", "y", "z")],
			}
		if name == "HotrodGlass":
			if int(geometry.data.num_vertices) != 29 \
					or int(geometry.data.num_triangles) != 26:
				failures.append(
					f"HotrodGlass is {int(geometry.data.num_vertices)}v/"
					f"{int(geometry.data.num_triangles)}t")
	if set(geometry_report) != set(EXPECTED_SKINS):
		failures.append(f"body geometries are {sorted(geometry_report)}")
	alpha_shapes = {name for name, item in geometry_report.items() if item["alpha"]}
	if alpha_shapes != {"HotrodGlass"}:
		failures.append(f"body alpha geometries are {sorted(alpha_shapes)}")
	triangles = sum(item["triangles"] for item in geometry_report.values())
	vertices = sum(item["vertices"] for item in geometry_report.values())
	if triangles != 33202:
		failures.append(f"body has {triangles} triangles")
	if vertices != 28820:
		failures.append(f"body has {vertices} vertices")
	if triangles != build_report["render_triangles"]:
		failures.append(f"body has {triangles} triangles, build reported {build_report['render_triangles']}")
	if texture_paths(body) != LIVE_TEXTURES:
		failures.append(f"body textures are {sorted(texture_paths(body))}")
	if build_report.get("cabin_pan") != EXPECTED_CABIN_PAN:
		failures.append(f"cabin pan report is {build_report.get('cabin_pan')}")
	if cabin_pan_bounds is None or any(
			not math.isclose(actual, expected, abs_tol=0.03)
			for side in ("minimum", "maximum")
			for actual, expected in zip(cabin_pan_bounds[side], EXPECTED_CABIN_PAN[side])):
		failures.append(f"cabin pan bounds are {cabin_pan_bounds}")

	hulk_blocks = blocks(hulk)
	hulk_geometries = [block for block in hulk_blocks if isinstance(block, NifClasses.NiGeometry)]
	if {str(geometry.name) for geometry in hulk_geometries} != set(EXPECTED_SKINS):
		failures.append(f"hulk geometries are {sorted(str(geometry.name) for geometry in hulk_geometries)}")
	hulk_triangles = sum(int(geometry.data.num_triangles) for geometry in hulk_geometries)
	if hulk_triangles != triangles:
		failures.append(f"hulk has {hulk_triangles} triangles")
	collision_objects = [block for block in hulk_blocks if isinstance(block, NifClasses.BhkCollisionObject)]
	rigid_bodies = [block for block in hulk_blocks if isinstance(block, NifClasses.BhkRigidBody)]
	box_shapes = [block for block in hulk_blocks if isinstance(block, NifClasses.BhkBoxShape)]
	if not valid_hulk_collision(collision_objects, rigid_bodies, box_shapes):
		failures.append(f"hulk collision is {len(collision_objects)}/{len(rigid_bodies)}/{len(box_shapes)}")
	if texture_paths(hulk) != HULK_TEXTURES:
		failures.append(f"hulk textures are {sorted(texture_paths(hulk))}")

	texture_dir = Path(args.textures)
	dds_report = {}
	for name in ("primary", "secondary", "wheels"):
		for filename, fourcc in (
			(f"hotrod_{name}_d.dds", b"DXT1"),
			(f"hotrod_{name}_n.dds", b"DXT5"),
			(f"hotrod_{name}_hulk_d.dds", b"DXT1"),
		):
			dds_report[filename] = validate_dds(texture_dir / filename, fourcc, failures)
	dds_report["hotrod_glass_d.dds"] = validate_glass_dds(
		texture_dir / "hotrod_glass_d.dds", failures)

	report = {
		"passed": not failures,
		"failures": failures,
		"skeleton_nodes": sorted(skeleton_nodes),
		"skeleton_bound": bound_report,
		"geometry": geometry_report,
		"triangles": triangles,
		"vertices": vertices,
		"body_textures": sorted(texture_paths(body)),
		"cabin_pan_bounds": cabin_pan_bounds,
		"hulk_triangles": hulk_triangles,
		"hulk_collision": {
			"objects": len(collision_objects),
			"rigid_bodies": len(rigid_bodies),
			"box_shapes": len(box_shapes),
		},
		"hulk_textures": sorted(texture_paths(hulk)),
		"dds": dds_report,
		"profile": {key: profile.getfloat(key) for key in expected_profile},
		"wheel_well": {
			"steer_range_degrees": well_report.get("steer_range_degrees"),
			"soft_onsets": well_report.get("recommended_axle_caps"),
			"droop_measurement": well_report.get("droop_measurement"),
		},
		"wheel_half_widths": half_widths,
		"support_hull_points": len(actual_hull),
	}
	Path(args.report).parent.mkdir(parents=True, exist_ok=True)
	with Path(args.report).open("w", encoding="utf-8", newline="\n") as stream:
		stream.write(json.dumps(report, indent=2) + "\n")
	print(json.dumps(report, indent=2))
	if failures:
		raise RuntimeError("; ".join(failures))


if __name__ == "__main__":
	main()
