import argparse
import configparser
import hashlib
import json
import math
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


def main():
	values = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
	parser = argparse.ArgumentParser()
	parser.add_argument("--source", required=True)
	parser.add_argument("--skeleton", required=True)
	parser.add_argument("--body", required=True)
	parser.add_argument("--hulk", required=True)
	parser.add_argument("--build-report", required=True)
	parser.add_argument("--config", required=True)
	parser.add_argument("--esp", required=True)
	parser.add_argument("--report", required=True)
	args = parser.parse_args(values)
	failures = []
	build_report = json.loads(Path(args.build_report).read_text(encoding="utf-8"))

	if hashlib.sha256(Path(args.source).read_bytes()).hexdigest() != build_report["source_sha256"]:
		failures.append("vanilla source hash does not match")
	source = load_nif(args.source)
	skeleton = load_nif(args.skeleton)
	body = load_nif(args.body)
	hulk = load_nif(args.hulk)
	for name, data in (("source", source), ("skeleton", skeleton), ("body", body), ("hulk", hulk)):
		data.validate()
		version = (int(data.version), int(data.user_version), int(data.bs_header.bs_version))
		if version != (0x14020007, 11, 34):
			failures.append(f"{name} version is {version}")

	skeleton_nodes = {
		str(block.name): block for block in blocks(skeleton)
		if isinstance(block, NifClasses.NiNode)
	}
	required_nodes = {
		"Bip01", "Base", "RotControl", "Body", "SteerFL", "SteerFR",
		"WheelFL", "WheelFR", "WheelRL", "WheelRR",
	}
	if not required_nodes.issubset(skeleton_nodes):
		failures.append(f"skeleton nodes are {sorted(skeleton_nodes)}")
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
		partition = geometry.skin_instance.skin_partition if geometry.is_skin() else None
		if partition is not None:
			part_blocks = getattr(partition, "partitions", None) or getattr(partition, "skin_partition_blocks", [])
			part_vertices = sum(int(block.num_vertices) for block in part_blocks)
			part_triangles = sum(int(block.num_triangles) for block in part_blocks)
			if part_vertices != int(geometry.data.num_vertices) or part_triangles != int(geometry.data.num_triangles):
				failures.append(
					f"{name} skin partition covers {part_vertices}v/{part_triangles}t"
					f" of {int(geometry.data.num_vertices)}v/{int(geometry.data.num_triangles)}t")
		geometry_report[name] = {
			"vertices": int(geometry.data.num_vertices),
			"triangles": int(geometry.data.num_triangles),
			"bones": bones,
		}
	if set(geometry_report) != set(expected_bones):
		failures.append(f"body geometries are {sorted(geometry_report)}")
	if "PatrolCarBadge" not in geometry_report or "PatrolCarGlass" in geometry_report:
		failures.append("patrol door badge is not named PatrolCarBadge")
	triangles = sum(item["triangles"] for item in geometry_report.values())
	vertices = sum(item["vertices"] for item in geometry_report.values())
	if triangles != build_report["render_triangles"]:
		failures.append(f"body has {triangles} triangles, report says {build_report['render_triangles']}")
	if vertices != build_report["render_vertices"]:
		failures.append(f"body has {vertices} vertices")
	body_textures = texture_paths(body)
	report_textures = set(build_report["textures"])
	if not body_textures.issubset(report_textures):
		failures.append(f"body textures outside report: {sorted(body_textures - report_textures)}")
	for required in (
		"textures\\drivables\\old_rusty_car_d.dds",
		"textures\\drivables\\old_rusty_car_detail_d.dds",
		"textures\\vehicles\\NV_CHP-Patrol-Car01.dds",
	):
		if required not in body_textures:
			failures.append(f"body is missing {required}")
	if any(isinstance(block, (NifClasses.BhkCollisionObject, NifClasses.BhkRigidBody,
			NifClasses.BhkShape)) for block in blocks(body)):
		failures.append("body contains Havok")

	hulk_blocks = blocks(hulk)
	hulk_geometries = [block for block in hulk_blocks if isinstance(block, NifClasses.NiGeometry)]
	if len(hulk_geometries) != 3:
		failures.append(f"hulk has {len(hulk_geometries)} geometries")
	hulk_textures = texture_paths(hulk)
	if not hulk_textures.issubset(report_textures):
		failures.append(f"hulk textures outside report: {sorted(hulk_textures - report_textures)}")
	collision_objects = [block for block in hulk_blocks if isinstance(block, NifClasses.BhkCollisionObject)]
	rigid_bodies = [block for block in hulk_blocks if isinstance(block, NifClasses.BhkRigidBody)]
	box_shapes = [block for block in hulk_blocks if isinstance(block, NifClasses.BhkBoxShape)]
	if not valid_hulk_collision(collision_objects, rigid_bodies, box_shapes):
		failures.append(f"hulk collision is {len(collision_objects)}/{len(rigid_bodies)}/{len(box_shapes)}")

	config = configparser.ConfigParser()
	config.read(args.config)
	profile = config["Vehicle14"]
	centres = build_report["wheel_centres"]
	radii = build_report["wheel_radii"]
	half_widths = build_report["wheel_half_widths"]
	expected_profile = {
		"fDynamicsFrontDistance": (centres["WheelFL"][0] + centres["WheelFR"][0]) * 0.5,
		"fDynamicsRearDistance": -(centres["WheelRL"][0] + centres["WheelRR"][0]) * 0.5,
		"fDynamicsHalfTrack": sum(abs(value[1]) for value in centres.values()) * 0.25,
		"wheelRadiusUnitF": (radii["WheelFL"] + radii["WheelFR"]) * 0.5,
		"wheelRadiusUnitR": (radii["WheelRL"] + radii["WheelRR"]) * 0.5,
		"wheelHalfWidthUnitF": (half_widths["WheelFL"] + half_widths["WheelFR"]) * 0.5,
		"wheelHalfWidthUnitR": (half_widths["WheelRL"] + half_widths["WheelRR"]) * 0.5,
		"fProbeFrontPosX": (centres["WheelFL"][0] + centres["WheelFR"][0]) * 0.5,
		"fProbeRearPosX": (centres["WheelRL"][0] + centres["WheelRR"][0]) * 0.5,
	}
	for key, expected in expected_profile.items():
		actual = profile.getfloat(key)
		if not math.isclose(actual, expected, abs_tol=0.01):
			failures.append(f"Vehicle14 {key} is {actual}, expected {expected}")
	for key, expected in (("bNodeWheels", 1), ("bCreatureAnims", 0), ("bHavokDrive", 1)):
		if profile.getint(key) != expected:
			failures.append(f"Vehicle14 {key} is {profile.getint(key)}")
	spec = profile.get("sForm")
	if spec != "New Vegas Drivables.esm|000B10":
		failures.append(f"Vehicle14 sForm is {spec}")

	esp = Path(args.esp).read_bytes()
	for needle in (
		b"DrvPatrolCar\0",
		b"DrvPatrolCarBodyPartData\0",
		b"DrvPatrolCarHulk\0",
		b"drivables\\patrol_car\\skeleton.nif\0",
		b"drivables\\patrol_car\\patrol_car_onebody.nif\0",
		b"drivables\\patrol_car\\patrol_car_hulk.nif\0",
	):
		if needle not in esp:
			failures.append(f"esp is missing {needle!r}")

	report = {
		"passed": not failures,
		"failures": failures,
		"skeleton_nodes": sorted(skeleton_nodes),
		"geometry": geometry_report,
		"triangles": triangles,
		"vertices": vertices,
		"textures": sorted(body_textures),
		"hulk_geometries": len(hulk_geometries),
		"hulk_textures": sorted(hulk_textures),
		"hulk_collision": {
			"objects": len(collision_objects),
			"rigid_bodies": len(rigid_bodies),
			"box_shapes": len(box_shapes),
		},
	}
	Path(args.report).write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
	print(json.dumps(report, indent=2))
	if failures:
		raise SystemExit(1)


if __name__ == "__main__":
	main()
