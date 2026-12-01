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


def check_partitions(geometry, name, failures):
	if not geometry.is_skin():
		return
	partition = geometry.skin_instance.skin_partition
	if partition is None:
		return
	part_blocks = getattr(partition, "partitions", None) or getattr(partition, "skin_partition_blocks", [])
	part_vertices = sum(int(block.num_vertices) for block in part_blocks)
	part_triangles = sum(int(block.num_triangles) for block in part_blocks)
	if part_vertices != int(geometry.data.num_vertices) or part_triangles != int(geometry.data.num_triangles):
		failures.append(
			f"{name} skin partition covers {part_vertices}v/{part_triangles}t"
			f" of {int(geometry.data.num_vertices)}v/{int(geometry.data.num_triangles)}t")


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
	skeleton = load_nif(args.skeleton)
	body = load_nif(args.body)
	hulk = load_nif(args.hulk)
	for name, data in (("skeleton", skeleton), ("body", body), ("hulk", hulk)):
		data.validate()
		version = (int(data.version), int(data.user_version), int(data.bs_header.bs_version))
		if version != (0x14020007, 11, 34):
			failures.append(f"{name} version is {version}")

	skeleton_nodes = {
		str(block.name) for block in blocks(skeleton)
		if isinstance(block, NifClasses.NiNode)
	}
	required_nodes = {
		"Bip01", "Base", "RotControl", "Body", "SteerFL", "SteerFR",
		"WheelFL", "WheelFR", "WheelRL", "WheelRR",
	}
	if not required_nodes.issubset(skeleton_nodes):
		failures.append(f"skeleton nodes are {sorted(skeleton_nodes)}")

	expected_bones = build_report["geometry_bones"]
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
	triangles = sum(item["triangles"] for item in geometry_report.values())
	if triangles != build_report["render_triangles"]:
		failures.append(f"body has {triangles} triangles, report says {build_report['render_triangles']}")
	if not texture_paths(body).issubset(set(build_report["textures"])):
		failures.append(f"body textures outside report: {sorted(texture_paths(body) - set(build_report['textures']))}")

	hulk_blocks = blocks(hulk)
	hulk_geometries = [block for block in hulk_blocks if isinstance(block, NifClasses.NiGeometry)]
	if len(hulk_geometries) != 1:
		failures.append(f"hulk has {len(hulk_geometries)} geometries")
	collision_objects = [block for block in hulk_blocks if isinstance(block, NifClasses.BhkCollisionObject)]
	rigid_bodies = [block for block in hulk_blocks if isinstance(block, NifClasses.BhkRigidBody)]
	box_shapes = [block for block in hulk_blocks if isinstance(block, NifClasses.BhkBoxShape)]
	if not valid_hulk_collision(collision_objects, rigid_bodies, box_shapes):
		failures.append(f"hulk collision is {len(collision_objects)}/{len(rigid_bodies)}/{len(box_shapes)}")

	config = configparser.ConfigParser()
	config.read(args.config)
	profile = config["Vehicle15"]
	centres = build_report["wheel_centres"]
	radii = build_report["wheel_radii"]
	half_widths = build_report["wheel_half_widths"]
	expected_profile = {
		"fDynamicsFrontDistance": centres["WheelFL"][0],
		"fDynamicsRearDistance": -(centres["WheelRL"][0] + centres["WheelRR"][0]) * 0.5,
		"fDynamicsHalfTrack": (abs(centres["WheelRL"][1]) + abs(centres["WheelRR"][1])) * 0.5,
		"wheelRadiusUnitF": radii["WheelFL"],
		"wheelRadiusUnitR": (radii["WheelRL"] + radii["WheelRR"]) * 0.5,
		"wheelHalfWidthUnitF": (half_widths["WheelFL"] + half_widths["WheelFR"]) * 0.5,
		"wheelHalfWidthUnitR": (half_widths["WheelRL"] + half_widths["WheelRR"]) * 0.5,
		"fProbeFrontPosX": centres["WheelFL"][0],
		"fProbeRearPosX": (centres["WheelRL"][0] + centres["WheelRR"][0]) * 0.5,
	}
	for key, expected in expected_profile.items():
		actual = profile.getfloat(key)
		if not math.isclose(actual, expected, abs_tol=0.01):
			failures.append(f"Vehicle15 {key} is {actual}, expected {expected}")
	if profile.get("sForm") != "New Vegas Drivables.esm|000B14":
		failures.append(f"Vehicle15 sForm is {profile.get('sForm')}")

	esp = Path(args.esp).read_bytes()
	for needle in (
		b"DrvGolfCart\0",
		b"DrvGolfCartBodyPartData\0",
		b"DrvGolfCartHulk\0",
		b"drivables\\golf_cart\\skeleton.nif\0",
		b"drivables\\golf_cart\\golf_cart_onebody.nif\0",
		b"drivables\\golf_cart\\golf_cart_hulk.nif\0",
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
	Path(args.report).write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
	print(json.dumps(report, indent=2))
	if failures:
		raise SystemExit(1)


if __name__ == "__main__":
	main()
