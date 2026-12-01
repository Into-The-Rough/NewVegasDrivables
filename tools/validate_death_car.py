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

sys.path.insert(0, str(Path(__file__).resolve().parent))

from validate_golf_cart import blocks, check_partitions, load_nif, texture_paths


def main():
	values = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
	parser = argparse.ArgumentParser()
	parser.add_argument("--source", required=True)
	parser.add_argument("--donor", required=True)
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
	if hashlib.sha256(Path(args.donor).read_bytes()).hexdigest() != build_report["wheel_source_sha256"]:
		failures.append("Hotrod wheel source hash does not match")
	if build_report.get("wheel_source") != "drivables\\hotrod\\hotrod.nif":
		failures.append(f"wheel source is {build_report.get('wheel_source')}")
	if build_report.get("removed_native_wheel_cards") != 6:
		failures.append(f"removed native wheel cards is {build_report.get('removed_native_wheel_cards')}")
	skeleton = load_nif(args.skeleton)
	body = load_nif(args.body)
	hulk = load_nif(args.hulk)
	for name, data in (("skeleton", skeleton), ("body", body), ("hulk", hulk)):
		data.validate()
		version = (int(data.version), int(data.user_version), int(data.bs_header.bs_version))
		if version != (0x14020007, 11, 34):
			failures.append(f"{name} version is {version}")

	skeleton_blocks = blocks(skeleton)
	skeleton_node_blocks = {
		str(block.name): block for block in skeleton_blocks
		if isinstance(block, NifClasses.NiNode)
	}
	skeleton_nodes = set(skeleton_node_blocks)
	required_nodes = {
		"Bip01", "Base", "RotControl", "Body", "SteerFL", "SteerFR",
		"WheelFL", "WheelFR", "WheelRL", "WheelRR",
	}
	if not required_nodes.issubset(skeleton_nodes):
		failures.append(f"skeleton nodes are {sorted(skeleton_nodes)}")
	skeleton_collisions = [
		block for block in skeleton_blocks
		if isinstance(block, NifClasses.BhkBlendCollisionObject)
	]
	skeleton_rigid_body_ts = [
		block for block in skeleton_blocks
		if isinstance(block, NifClasses.BhkRigidBodyT)
	]
	skeleton_rigid_bodies = [
		block for block in skeleton_blocks
		if isinstance(block, NifClasses.BhkRigidBody)
		and not isinstance(block, NifClasses.BhkRigidBodyT)
	]
	skeleton_lists = [
		block for block in skeleton_blocks
		if isinstance(block, NifClasses.BhkListShape)
	]
	skeleton_transforms = [
		block for block in skeleton_blocks
		if isinstance(block, NifClasses.BhkTransformShape)
	]
	skeleton_boxes = [
		block for block in skeleton_blocks
		if isinstance(block, NifClasses.BhkBoxShape)
	]
	skeleton_collision_counts = (
		len(skeleton_collisions), len(skeleton_rigid_body_ts),
		len(skeleton_rigid_bodies), len(skeleton_lists),
		len(skeleton_transforms), len(skeleton_boxes),
	)
	if skeleton_collision_counts != (2, 1, 1, 1, 3, 4):
		failures.append(f"skeleton collision is {skeleton_collision_counts}")
	for node_name in ("RotControl", "Body"):
		node = skeleton_node_blocks.get(node_name)
		if node is None or not isinstance(node.collision_object, NifClasses.BhkBlendCollisionObject):
			failures.append(f"{node_name} is missing blend collision")

	expected_bones = build_report["geometry_bones"]
	expected_wheels = {
		f"DeathCarWheel{corner}": f"Wheel{corner}"
		for corner in ("FL", "FR", "RL", "RR")
	}
	if {name: bone for name, bone in expected_bones.items() if bone.startswith("Wheel")} != expected_wheels:
		failures.append(f"Death Car wheel geometries are {expected_bones}")
	geometry_report = {}
	for geometry in [block for block in blocks(body) if isinstance(block, NifClasses.NiGeometry)]:
		name = str(geometry.name)
		bones = [str(bone.name) for bone in geometry.skin_instance.bones] if geometry.is_skin() else []
		expected = expected_bones.get(name)
		if expected is None or bones != [expected]:
			failures.append(f"{name} is skinned to {bones}, expected {expected}")
		check_partitions(geometry, name, failures)
		geometry_report[name] = {
			"vertices": int(geometry.data.num_vertices),
			"triangles": int(geometry.data.num_triangles),
			"bones": bones,
		}
	if set(geometry_report) != set(expected_bones):
		failures.append(f"body geometries are {sorted(geometry_report)}")
	trim = geometry_report.get("DeathCarTrim")
	trim_triangles = trim["triangles"] if trim else None
	if trim_triangles != 1162:
		failures.append(f"DeathCarTrim has {trim_triangles} triangles")
	triangles = sum(item["triangles"] for item in geometry_report.values())
	if triangles != build_report["render_triangles"]:
		failures.append(f"body has {triangles} triangles, report says {build_report['render_triangles']}")
	if not texture_paths(body).issubset(set(build_report["textures"])):
		failures.append(f"body textures outside report: {sorted(texture_paths(body) - set(build_report['textures']))}")
	for texture in (
		"textures\\drivables\\hotrod_wheels_d.dds",
		"textures\\drivables\\hotrod_wheels_n.dds",
	):
		if texture not in texture_paths(body):
			failures.append(f"body is missing {texture}")

	hulk_blocks = blocks(hulk)
	hulk_geometries = [block for block in hulk_blocks if isinstance(block, NifClasses.NiGeometry)]
	if len(hulk_geometries) != len(expected_bones):
		failures.append(f"hulk has {len(hulk_geometries)} geometries, expected {len(expected_bones)}")
	hulk_trim = next((block for block in hulk_geometries if str(block.name) == "DeathCarTrim"), None)
	hulk_trim_triangles = int(hulk_trim.data.num_triangles) if hulk_trim else None
	if hulk_trim_triangles != 1162:
		failures.append(f"hulk DeathCarTrim has {hulk_trim_triangles} triangles")
	collision_objects = [block for block in hulk_blocks if isinstance(block, NifClasses.BhkCollisionObject)]
	rigid_bodies = [block for block in hulk_blocks if isinstance(block, NifClasses.BhkRigidBody)]
	box_shapes = [block for block in hulk_blocks if isinstance(block, NifClasses.BhkBoxShape)]
	if not valid_hulk_collision(collision_objects, rigid_bodies, box_shapes):
		failures.append(f"hulk collision is {len(collision_objects)}/{len(rigid_bodies)}/{len(box_shapes)}")

	config = configparser.ConfigParser()
	config.read(args.config)
	profile = config["Vehicle16"]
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
			failures.append(f"Vehicle16 {key} is {actual}, expected {expected}")
	if profile.get("sForm") != "New Vegas Drivables.esm|000B17":
		failures.append(f"Vehicle16 sForm is {profile.get('sForm')}")

	esp = Path(args.esp).read_bytes()
	for needle in (
		b"DrvDeathCar\0",
		b"DrvDeathCarBodyPartData\0",
		b"DrvDeathCarHulk\0",
		b"drivables\\death_car\\skeleton.nif\0",
		b"drivables\\death_car\\death_car_onebody.nif\0",
		b"drivables\\death_car\\death_car_hulk.nif\0",
	):
		if needle not in esp:
			failures.append(f"esp is missing {needle!r}")

	report = {
		"passed": not failures,
		"failures": failures,
		"geometry": geometry_report,
		"triangles": triangles,
		"textures": sorted(texture_paths(body)),
	}
	with Path(args.report).open("w", encoding="utf-8", newline="\n") as stream:
		stream.write(json.dumps(report, indent=2) + "\n")
	print(json.dumps(report, indent=2))
	if failures:
		raise SystemExit(1)


if __name__ == "__main__":
	main()
