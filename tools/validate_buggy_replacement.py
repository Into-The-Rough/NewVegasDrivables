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
	return {
		"width": width,
		"height": height,
		"mipmaps": mipmaps,
		"fourcc": actual_fourcc.decode("ascii"),
	}


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--skeleton", required=True)
	parser.add_argument("--body", required=True)
	parser.add_argument("--hulk", required=True)
	parser.add_argument("--textures", required=True)
	parser.add_argument("--build-report", required=True)
	parser.add_argument("--well-report")
	parser.add_argument("--config", required=True)
	parser.add_argument("--profile", required=True)
	parser.add_argument("--cpp", required=True)
	parser.add_argument("--hull-name", required=True)
	parser.add_argument("--hull-id", type=int, required=True)
	parser.add_argument("--skeleton-collision", action="store_true")
	parser.add_argument("--vehicle-fx", action="store_true")
	parser.add_argument("--report", required=True)
	values = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
	args = parser.parse_args(values)
	failures = []
	build_report = json.loads(Path(args.build_report).read_text(encoding="utf-8"))
	config = configparser.ConfigParser()
	config.read(args.config)
	profile = config[args.profile]
	centres = build_report["wheel_centres"]
	radii = build_report.get("wheel_tire_radii", build_report["wheel_radii"])
	half_widths = build_report.get("wheel_half_widths")
	tire_centres = build_report.get("wheel_tire_centres")
	tire_dimensions = build_report.get("wheel_tire_dimensions")
	wheel_well = None
	if args.profile == "Vehicle1":
		if not args.well_report:
			failures.append("Vehicle1 open-wheel report is missing")
		else:
			wheel_well = json.loads(Path(args.well_report).read_text(encoding="utf-8"))
	expected_profile = {
		"fDynamicsFrontDistance": (centres["WheelFL"][0] + centres["WheelFR"][0]) * 0.5,
		"fDynamicsRearDistance": -(centres["WheelRL"][0] + centres["WheelRR"][0]) * 0.5,
		"fDynamicsHalfTrack": sum(abs(centres[name][1]) for name in centres) * 0.25,
		"wheelRadiusUnitF": (radii["WheelFL"] + radii["WheelFR"]) * 0.5,
		"wheelRadiusUnitR": (radii["WheelRL"] + radii["WheelRR"]) * 0.5,
	}
	if args.profile == "Vehicle1":
		expected_profile.update({
			"fSuspensionHalfTrackF": (abs(centres["WheelFL"][1])
				+ abs(centres["WheelFR"][1])) * 0.5,
			"fSuspensionHalfTrackR": (abs(centres["WheelRL"][1])
				+ abs(centres["WheelRR"][1])) * 0.5,
		})
	if half_widths:
		expected_profile.update({
			"wheelHalfWidthUnitF": (half_widths["WheelFL"] + half_widths["WheelFR"]) * 0.5,
			"wheelHalfWidthUnitR": (half_widths["WheelRL"] + half_widths["WheelRR"]) * 0.5,
		})
	for key, expected in expected_profile.items():
		actual = profile.getfloat(key)
		if not math.isclose(actual, expected, abs_tol=0.02):
			failures.append(f"{args.profile} {key} is {actual}, expected {expected}")
	if half_widths and tire_centres and tire_dimensions:
		for name in centres:
			if max(abs(left - right) for left, right in zip(centres[name], tire_centres[name])) > 0.02:
				failures.append(f"{name} tyre centre {tire_centres[name]} misses pivot {centres[name]}")
			dimensions = tire_dimensions[name]
			if not math.isclose(dimensions[0], dimensions[2], abs_tol=0.02):
				failures.append(f"{name} tyre is not circular: {dimensions}")
			if not math.isclose(radii[name], max(dimensions[0], dimensions[2]) * 0.5, abs_tol=0.01):
				failures.append(f"{name} tyre radius {radii[name]} disagrees with {dimensions}")
			if not math.isclose(half_widths[name], dimensions[1] * 0.5, abs_tol=0.01):
				failures.append(f"{name} tyre half-width {half_widths[name]} disagrees with {dimensions}")
		for left, right in (("WheelFL", "WheelFR"), ("WheelRL", "WheelRR")):
			if not math.isclose(radii[left], radii[right], abs_tol=0.01):
				failures.append(f"{left}/{right} tyre radii are {radii[left]}/{radii[right]}")
			if not math.isclose(half_widths[left], half_widths[right], abs_tol=0.01):
				failures.append(f"{left}/{right} tyre half-widths are {half_widths[left]}/{half_widths[right]}")
	for key, expected in (("bNodeWheels", 1), ("bCreatureAnims", 0),
			("iRolloverSupportHull", args.hull_id)):
		actual = profile.getint(key)
		if actual != expected:
			failures.append(f"{args.profile} {key} is {actual}, expected {expected}")
	if args.profile == "Vehicle1":
		if profile.getint("bSuspensionRenderShadow", fallback=0) != 1:
			failures.append("Vehicle1 suspension render shadow is not enabled")
		for key in ("bSuspensionContactAuthority", "bSuspensionBumpStop",
				"bSuspensionWrenchLimit"):
			if profile.getint(key, fallback=0) != 0:
				failures.append(f"Vehicle1 {key} must remain disabled")
		for key, expected in (("WheelTravelUpF", 8.0), ("WheelTravelUpR", 8.0),
				("WheelTravelDownF", 6.0), ("WheelTravelDownR", 6.0),
				("WheelBumpStartF", 8.0), ("WheelBumpStartR", 8.0),
				("springCompressionF", 30.0), ("springCompressionR", 30.0),
				("springDroopF", 30.0), ("springDroopR", 30.0),
				("fHkTravelGain", 1.0), ("fHkHeaveGain", 1.0),
				("fHkSuspAngularAccel", 120.0), ("fHkSuspAngularSpeed", 90.0)):
			if not math.isclose(profile.getfloat(key, fallback=-1), expected, abs_tol=0.001):
				failures.append(f"Vehicle1 {key} does not match the open-linkage visual contract")
		if wheel_well:
			if not wheel_well.get("passed"):
				failures.append("Vehicle1 open-wheel report did not pass")
			if wheel_well.get("expected_open_wheels") is not True:
				failures.append("Vehicle1 report does not declare the open-wheel contract")
			if wheel_well.get("open_wheels") != ["WheelFL", "WheelFR", "WheelRL", "WheelRR"]:
				failures.append(f"Vehicle1 open wheels are {wheel_well.get('open_wheels')}")
			if wheel_well.get("steer_range_degrees") != [-24.0, 24.0]:
				failures.append(f"Vehicle1 measured steer range is {wheel_well.get('steer_range_degrees')}")
			if not math.isclose(wheel_well.get("maximum_tested_travel", -1), 30.0,
					abs_tol=0.001):
				failures.append("Vehicle1 open-wheel sweep does not cover physical travel")
			if wheel_well.get("recommended_axle_caps") != {"front": None, "rear": None}:
				failures.append("Vehicle1 open-wheel report invented an arch cap")
			if not all(wheel_well.get("wheel_assemblies", {}).get(name, {})
					.get("single_bone_rigid") for name in centres):
				failures.append("Vehicle1 wheel assemblies are not proven rigidly skinned")
			for name in centres:
				objects = wheel_well.get("wheel_assemblies", {}).get(name, {}).get("objects", [])
				actual = {item.get("name") for item in objects}
				expected = {f"{name}Frame", f"{name}Wheels"}
				if actual != expected:
					failures.append(f"Vehicle1 {name} linkage objects are {sorted(actual)}")
			envelope = wheel_well.get("reviewed_linkage_envelope") or {}
			if not math.isclose(envelope.get("compression", -1), 8.0, abs_tol=0.001) \
					or not math.isclose(envelope.get("droop", -1), 6.0, abs_tol=0.001):
				failures.append(f"Vehicle1 reviewed linkage envelope is {envelope}")
			for name, expected in radii.items():
				measured = wheel_well.get("wheels", {}).get(name, {}).get("radius")
				if measured is None or not math.isclose(measured, expected, abs_tol=0.01):
					failures.append(f"Vehicle1 {name} open-wheel radius is {measured}, expected {expected}")

	cpp = Path(args.cpp).read_text(encoding="utf-8")
	marker = f"{args.hull_name}[] = {{"
	if marker not in cpp:
		failures.append(f"C++ support hull {args.hull_name} is missing")
		actual_hull = []
	else:
		hull_section = cpp.split(marker, 1)[1].split("\n\t};", 1)[0]
		actual_hull = [tuple(float(value) for value in match) for match in re.findall(
			r"\{\s*(-?\d+\.\d+)f,\s*(-?\d+\.\d+)f,\s*(-?\d+\.\d+)f\s*\}", hull_section)]
	expected_hull = [tuple(round(value, 3) for value in point)
		for point in build_report["support_hull"]]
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
	parents = {
		str(child.name): str(parent.name)
		for parent in skeleton_blocks if isinstance(parent, NifClasses.NiNode)
		for child in parent.children if child and getattr(child, "name", None)
	}
	expected_parents = {
		"Base": "Bip01", "RotControl": "Base", "Body": "RotControl",
		"SteerFL": "RotControl", "SteerFR": "RotControl",
		"WheelFL": "SteerFL", "WheelFR": "SteerFR",
		"WheelRL": "RotControl", "WheelRR": "RotControl",
	}
	for name, expected in expected_parents.items():
		if parents.get(name) != expected:
			failures.append(f"{name} parent is {parents.get(name)}, expected {expected}")
	for name in required_nodes:
		node = skeleton_nodes.get(name)
		if node is not None and not math.isclose(float(node.scale), 1.0, abs_tol=1e-5):
			failures.append(f"{name} scale is {float(node.scale)}")
		if name != "Base" and node is not None and not node.rotation.is_identity():
			failures.append(f"{name} rotation is not identity")
	base = skeleton_nodes.get("Base")
	base_rotation = tuple(float(value) for value in (
		base.rotation.m_11, base.rotation.m_12, base.rotation.m_13,
		base.rotation.m_21, base.rotation.m_22, base.rotation.m_23,
		base.rotation.m_31, base.rotation.m_32, base.rotation.m_33,
	)) if base is not None else ()
	expected_base_rotation = (0, 1, 0, -1, 0, 0, 0, 0, 1)
	if len(base_rotation) != 9 or any(not math.isclose(actual, expected, abs_tol=1e-5)
			for actual, expected in zip(base_rotation, expected_base_rotation)):
		failures.append(f"Base rotation is {base_rotation}")
	for name in ("WheelFL", "WheelFR"):
		node = skeleton_nodes.get(name)
		if node is not None and max(abs(float(value)) for value in
				(node.translation.x, node.translation.y, node.translation.z)) > 0.02:
			failures.append(f"{name} is not centred below its steering parent")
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
		controller_bounds = build_report.get("controller_bounds", build_report["game_bounds"])
		minimum = controller_bounds["minimum"]
		maximum = controller_bounds["maximum"]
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
	skeleton_havok = [block for block in skeleton_blocks
		if isinstance(block, (NifClasses.BhkCollisionObject, NifClasses.BhkRigidBody, NifClasses.BhkShape))]
	skeleton_collision = {
		"objects": sum(isinstance(block, NifClasses.BhkCollisionObject) for block in skeleton_blocks),
		"rigid_bodies": sum(isinstance(block, NifClasses.BhkRigidBody) for block in skeleton_blocks),
		"list_shapes": sum(isinstance(block, NifClasses.BhkListShape) for block in skeleton_blocks),
		"transform_shapes": sum(isinstance(block, NifClasses.BhkTransformShape) for block in skeleton_blocks),
		"box_shapes": sum(isinstance(block, NifClasses.BhkBoxShape) for block in skeleton_blocks),
	}
	if args.skeleton_collision:
		expected_collision = {
			"objects": 2,
			"rigid_bodies": 2,
			"list_shapes": 1,
			"transform_shapes": 3,
			"box_shapes": 4,
		}
		if skeleton_collision != expected_collision:
			failures.append(f"skeleton collision is {skeleton_collision}, expected {expected_collision}")
		for node_name in ("RotControl", "Body"):
			node = skeleton_nodes.get(node_name)
			if node is None or node.collision_object is None:
				failures.append(f"{node_name} has no collision object")
	elif skeleton_havok:
		failures.append("skeleton contains an unexpected Havok body")

	skeleton_fx = {}
	for node_name, expected_value in (("TireSmokeRL", 24), ("TireSmokeRR", 24), ("EngineSmoke", 5)):
		node = next((block for block in skeleton_blocks
			if isinstance(block, NifClasses.BSValueNode) and str(block.name) == node_name), None)
		if node is not None:
			skeleton_fx[node_name] = {"value": int(node.value), "scale": float(node.scale)}
		if args.vehicle_fx and (node is None or int(node.value) != expected_value or float(node.scale) != 0.0):
			failures.append(f"{node_name} is missing or invalid")

	expected_skins = build_report["geometry_bones"]
	body_geometries = [block for block in blocks(body) if isinstance(block, NifClasses.NiGeometry)]
	geometry_report = {}
	for geometry in body_geometries:
		name = str(geometry.name)
		bones = [str(bone.name) for bone in geometry.skin_instance.bones] if geometry.is_skin() else []
		expected = expected_skins.get(name)
		if expected is None or bones != [expected]:
			failures.append(f"{name} is skinned to {bones}, expected {expected}")
		geometry_report[name] = {
			"vertices": int(geometry.data.num_vertices),
			"triangles": int(geometry.data.num_triangles),
			"bones": bones,
			"alpha": any(isinstance(prop, NifClasses.NiAlphaProperty)
				for prop in geometry.properties),
		}
	if set(geometry_report) != set(expected_skins):
		failures.append(f"body geometries are {sorted(geometry_report)}")
	wheel_roundness = {}
	for wheel_name, repair in build_report.get("wheel_repairs", {}).items():
		if repair.get("rings") != 7 or repair.get("vertices_adjusted") != 6:
			failures.append(f"{wheel_name} repair is {repair}")
		geometry = next((item for item in body_geometries
			if str(item.name).startswith(wheel_name)), None)
		if geometry is None:
			failures.append(f"{wheel_name} geometry is missing")
			continue
		centre = centres[wheel_name]
		vertices = [(float(vertex.x), float(vertex.z)) for vertex in geometry.data.vertices]
		radii = [math.hypot(x - centre[0], z - centre[2]) for x, z in vertices]
		outer_radius = max(radii)
		outer = sorted(math.atan2(z - centre[2], x - centre[0])
			for (x, z), radius in zip(vertices, radii) if outer_radius - radius < 0.02)
		angles = []
		for angle in outer:
			if not angles or angle - angles[-1] > 0.001:
				angles.append(angle)
		if len(angles) > 1 and angles[0] + math.tau - angles[-1] < 0.001:
			angles.pop()
		gaps = [right - left for left, right in zip(angles, angles[1:])]
		if angles:
			gaps.append(angles[0] + math.tau - angles[-1])
		expected_gap = math.tau / 14.0
		if len(angles) != 14 or any(abs(gap - expected_gap) > 0.002 for gap in gaps):
			failures.append(f"{wheel_name} has {len(angles)} regular outer vertices")
		outer_radii = [radius for radius in radii if outer_radius - radius < 0.02]
		spread = max(outer_radii) - min(outer_radii)
		if spread > 0.001:
			failures.append(f"{wheel_name} outer radius spread is {spread}")
		wheel_roundness[wheel_name] = {
			"outer_vertices": len(angles),
			"outer_radius": outer_radius,
			"outer_radius_spread": spread,
		}
	alpha_shapes = {name for name, item in geometry_report.items() if item["alpha"]}
	expected_alpha_shapes = {name for name, material in build_report["geometry_materials"].items()
		if material == "glass"}
	if alpha_shapes != expected_alpha_shapes:
		failures.append(f"alpha geometries are {sorted(alpha_shapes)}, expected {sorted(expected_alpha_shapes)}")
	triangles = sum(item["triangles"] for item in geometry_report.values())
	vertices = sum(item["vertices"] for item in geometry_report.values())
	if triangles != build_report["render_triangles"]:
		failures.append(f"body has {triangles} triangles, build reported {build_report['render_triangles']}")
	if vertices != build_report["render_vertices"]:
		failures.append(f"body has {vertices} vertices, build reported {build_report['render_vertices']}")
	if texture_paths(body) != set(build_report["live_textures"]):
		failures.append(f"body textures are {sorted(texture_paths(body))}")

	hulk_blocks = blocks(hulk)
	hulk_geometries = [block for block in hulk_blocks if isinstance(block, NifClasses.NiGeometry)]
	if {str(geometry.name) for geometry in hulk_geometries} != set(expected_skins):
		failures.append(f"hulk geometries are {sorted(str(geometry.name) for geometry in hulk_geometries)}")
	hulk_triangles = sum(int(geometry.data.num_triangles) for geometry in hulk_geometries)
	if hulk_triangles != triangles:
		failures.append(f"hulk has {hulk_triangles} triangles")
	if any(isinstance(prop, NifClasses.NiAlphaProperty)
			for geometry in hulk_geometries for prop in geometry.properties):
		failures.append("hulk contains an unexpected alpha property")
	collision_objects = [block for block in hulk_blocks if isinstance(block, NifClasses.BhkCollisionObject)]
	rigid_bodies = [block for block in hulk_blocks if isinstance(block, NifClasses.BhkRigidBody)]
	box_shapes = [block for block in hulk_blocks if isinstance(block, NifClasses.BhkBoxShape)]
	if not valid_hulk_collision(collision_objects, rigid_bodies, box_shapes):
		failures.append(f"hulk collision is {len(collision_objects)}/{len(rigid_bodies)}/{len(box_shapes)}")
	if texture_paths(hulk) != set(build_report["hulk_textures"]):
		failures.append(f"hulk textures are {sorted(texture_paths(hulk))}")

	texture_dir = Path(args.textures)
	prefix = build_report["prefix"]
	dds_report = {}
	for name in build_report["materials"]:
		for filename, fourcc in (
			(f"{prefix}_{name}_d.dds", b"DXT5" if name == "glass" else b"DXT1"),
			(f"{prefix}_{name}_n.dds", b"DXT5"),
			(f"{prefix}_{name}_hulk_d.dds", b"DXT1"),
		):
			dds_report[filename] = validate_dds(texture_dir / filename, fourcc, failures)

	report = {
		"passed": not failures,
		"failures": failures,
		"skeleton_nodes": sorted(skeleton_nodes),
		"skeleton_bound": bound_report,
		"skeleton_collision": skeleton_collision,
		"skeleton_fx": skeleton_fx,
		"geometry": geometry_report,
		"triangles": triangles,
		"vertices": vertices,
		"body_textures": sorted(texture_paths(body)),
		"hulk_triangles": hulk_triangles,
		"hulk_collision": {
			"objects": len(collision_objects),
			"rigid_bodies": len(rigid_bodies),
			"box_shapes": len(box_shapes),
		},
		"hulk_textures": sorted(texture_paths(hulk)),
		"dds": dds_report,
		"profile": {key: profile.getfloat(key) for key in expected_profile},
		"suspension_render_shadow": profile.getint("bSuspensionRenderShadow", fallback=0),
		"suspension_contact_authority": profile.getint("bSuspensionContactAuthority", fallback=0),
		"suspension_bump_stop": profile.getint("bSuspensionBumpStop", fallback=0),
		"suspension_wrench_limit": profile.getint("bSuspensionWrenchLimit", fallback=0),
		"wheel_well": wheel_well,
		"support_hull_points": len(actual_hull),
		"wheel_roundness": wheel_roundness,
		"wheel_tire_centres": tire_centres,
		"wheel_tire_dimensions": tire_dimensions,
		"wheel_half_widths": half_widths,
		"wheel_node_parents": {name: parents.get(name) for name in expected_parents},
		"base_rotation": base_rotation,
		"wheel_chain_identity_rotations": all(skeleton_nodes.get(name) is not None
			and skeleton_nodes[name].rotation.is_identity()
			for name in required_nodes if name != "Base"),
	}
	Path(args.report).parent.mkdir(parents=True, exist_ok=True)
	with open(args.report, "w", encoding="utf-8", newline="\n") as stream:
		json.dump(report, stream, indent=2)
		stream.write("\n")
	print(json.dumps(report, indent=2))
	if failures:
		raise RuntimeError("; ".join(failures))


if __name__ == "__main__":
	main()
