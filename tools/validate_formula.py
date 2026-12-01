#!/usr/bin/env python3
"""Check the Formula racer's rig, one-body, wreck and textures against the build report."""

import argparse
import json
import math
import os
import sys
from pathlib import Path

if os.environ.get("PYTHONHASHSEED") != "0":
	env = os.environ.copy()
	env["PYTHONHASHSEED"] = "0"
	os.execve(sys.executable, [sys.executable] + sys.argv, env)

from pyffi.formats.nif import NifFormat

from build_fleet_punctures import selected
from build_truck_puncture import validate_wheel


WHEEL_NODES = ("WheelFL", "WheelFR", "WheelRL", "WheelRR")
RIG_NODES = ("Bip01", "Base", "RotControl", "Body", "SteerFL", "SteerFR", *WHEEL_NODES)
SHAPES = {
	"FormulaBody": "Body", "FormulaInterior": "Body", "FormulaGlass": "Body",
	"FormulaArmFL": "Body", "FormulaArmFR": "Body", "FormulaArmRL": "Body", "FormulaArmRR": "Body",
	"FormulaKnuckleFL": "SteerFL", "FormulaKnuckleFR": "SteerFR",
	"WheelFL": "WheelFL", "WheelFR": "WheelFR", "WheelRL": "WheelRL", "WheelRR": "WheelRR",
}
TEXTURES = {
	"formula_body_d.dds": "DXT1", "formula_body_n.dds": "DXT5", "formula_body_hulk_d.dds": "DXT1",
	"formula_interior_d.dds": "DXT1", "formula_interior_n.dds": "DXT5", "formula_interior_hulk_d.dds": "DXT1",
	"formula_wheels_d.dds": "DXT1", "formula_wheels_n.dds": "DXT5", "formula_wheels_hulk_d.dds": "DXT1",
	"formula_glass_d.dds": "DXT5",
}
MASS = 900.0
LENGTH_RANGE = (276.0, 284.0)
WHEEL_RADIUS_RANGE = (27.5, 29.5)


def load(path):
	data = NifFormat.Data()
	with open(path, "rb") as stream:
		data.read(stream)
	return data


def name_of(block):
	name = getattr(block, "name", b"")
	return name.decode("latin1") if isinstance(name, bytes) else str(name)


def nodes_by_name(data):
	return {name_of(block): block for block in data.get_global_iterator()
		if isinstance(block, NifFormat.NiNode) and block.name}


def world_translation(root, target):
	def walk(node, parent):
		local = node.get_transform()
		world = local * parent
		if node is target:
			return world
		for child in getattr(node, "children", []):
			if child is not None:
				found = walk(child, world)
				if found is not None:
					return found
		return None
	transform = walk(root, NifFormat.Matrix44())
	translation = transform.get_translation()
	return (translation.x, translation.y, translation.z)


def check_skeleton(data, report, failures):
	nodes = nodes_by_name(data)
	if missing := set(RIG_NODES) - set(nodes):
		failures.append("skeleton is missing " + ", ".join(sorted(missing)))
		return
	#the actor skeleton turns Bip01 to identity, so the vehicle frame starts at RotControl
	for wheel in WHEEL_NODES:
		expected = report["wheel_centres"][wheel]
		actual = world_translation(nodes["RotControl"], nodes[wheel])
		if max(abs(a - b) for a, b in zip(actual, expected)) > 0.05:
			failures.append(f"{wheel} sits at {actual}, report says {expected}")
	for side in "LR":
		if nodes[f"WheelF{side}"] not in nodes[f"SteerF{side}"].children:
			failures.append(f"WheelF{side} is not parented to SteerF{side}")
	for name in ("TireSmokeFL", "TireDustRR", "EngineSmoke"):
		if name not in nodes:
			failures.append(f"skeleton is missing {name}")
	bounds = [block for block in data.get_global_iterator() if isinstance(block, NifFormat.BSBound)]
	if len(bounds) != 1:
		failures.append("skeleton needs exactly one BSBound")


def check_body(data, failures):
	shapes = {name_of(block): block for block in data.get_global_iterator()
		if isinstance(block, NifFormat.NiTriShape)}
	if set(shapes) != set(SHAPES):
		failures.append(f"body shapes are {sorted(shapes)}")
		return
	for name, bone_name in SHAPES.items():
		shape = shapes[name]
		bones = [name_of(bone) for bone in shape.skin_instance.bones] if shape.skin_instance else []
		if bones != [bone_name]:
			failures.append(f"{name} is skinned to {bones}, expected {bone_name}")
	glass = shapes["FormulaGlass"]
	if not any(isinstance(prop, NifFormat.NiAlphaProperty) for prop in glass.get_properties()):
		failures.append("FormulaGlass has no alpha property")


def check_onebody(data, report, failures):
	root = data.roots[0] if data.roots else None
	if not isinstance(root, NifFormat.BSFadeNode):
		failures.append("one-body root is not a BSFadeNode")
		return
	bodies = [block for block in data.get_global_iterator() if type(block).__name__.startswith("bhkRigidBody")]
	if len(bodies) != 1 or abs(bodies[0].mass - MASS) > 0.01 or bodies[0].havok_col_filter.layer != 35:
		failures.append(f"one-body hull does not carry one {MASS:.0f} kg layer 35 body")
	nodes = nodes_by_name(data)
	if missing := set(RIG_NODES) - set(nodes):
		failures.append("one-body rig nodes absent: " + ", ".join(sorted(missing)))
	tyres = []
	try:
		rigs = list(selected(root, "formula"))
		for wheel, shape, _, prefix in rigs:
			validate_wheel(wheel, shape, prefix)
			tyres.append(shape)
	except (AssertionError, ValueError, StopIteration) as error:
		failures.append(f"tyre puncture rigs are invalid: {error!r}")
		rigs = []
	if len(rigs) != len(WHEEL_NODES):
		failures.append(f"one-body has {len(rigs)} tyre puncture rigs, expected {len(WHEEL_NODES)}")
	stray = [name_of(block) for block in data.get_global_iterator()
		if isinstance(block, NifFormat.NiGeometry) and block.skin_instance and block not in tyres]
	if stray:
		failures.append("one-body has skinned geometry outside the tyre rigs: " + ", ".join(stray))
	total = sum(block.data.num_triangles for block in data.get_global_iterator()
		if isinstance(block, NifFormat.NiTriShape))
	if total != report["render_triangles"]:
		failures.append(f"one-body has {total} triangles, report says {report['render_triangles']}")
	present = {name_of(block) for block in data.get_global_iterator() if isinstance(block, NifFormat.NiAVObject)}
	for name in ("TireSmokeFL", "EngineSmoke"):
		if name not in present:
			failures.append(f"one-body is missing {name}")


def check_hulk(data, failures):
	root = data.roots[0] if data.roots else None
	if not isinstance(root, NifFormat.BSFadeNode):
		failures.append("hulk root is not a BSFadeNode")
		return
	shapes = [block for block in data.get_global_iterator() if isinstance(block, NifFormat.NiTriShape)]
	if len(shapes) != len(SHAPES):
		failures.append(f"hulk has {len(shapes)} shapes, expected {len(SHAPES)}")
	if any(shape.skin_instance for shape in shapes):
		failures.append("hulk is skinned")
	textures = {block.textures[0].decode().split("\\")[-1] for block in data.get_global_iterator()
		if isinstance(block, NifFormat.BSShaderTextureSet)}
	if any(not name.endswith("_hulk_d.dds") for name in textures):
		failures.append(f"hulk diffuse set is {sorted(textures)}")
	if root.collision_object is None:
		failures.append("hulk has no collision")


def check_textures(folder, failures):
	for name, fourcc in TEXTURES.items():
		path = Path(folder) / name
		if not path.is_file():
			failures.append(f"missing texture {name}")
			continue
		with path.open("rb") as stream:
			header = stream.read(128)
		if header[84:88] != fourcc.encode():
			failures.append(f"{name} is {header[84:88]!r}, expected {fourcc}")
		if int.from_bytes(header[28:32], "little") < 2:
			failures.append(f"{name} has no mip chain")


def check_report(report, failures):
	length = report["dimensions"][0]
	if not LENGTH_RANGE[0] <= length <= LENGTH_RANGE[1]:
		failures.append(f"car length {length:.1f} outside {LENGTH_RANGE}")
	for wheel in WHEEL_NODES:
		radius = report["wheel_radii"][wheel]
		if not WHEEL_RADIUS_RANGE[0] <= radius <= WHEEL_RADIUS_RANGE[1]:
			failures.append(f"{wheel} radius {radius:.2f} outside {WHEEL_RADIUS_RANGE}")
	centres = report["wheel_centres"]
	if centres["WheelFL"][1] <= 0 or centres["WheelFR"][1] >= 0:
		failures.append("left wheels must sit on game +Y")
	if centres["WheelFL"][0] <= centres["WheelRL"][0]:
		failures.append("front wheels must sit ahead of the rear wheels")
	grips = report["wheel_grips"]
	if grips["L"][1] <= grips["R"][1]:
		failures.append("left steering grip must sit on game +Y")
	if not 0 < report["cockpit"]["pelvis"][2] < report["steering_wheel"]["centre"][2]:
		failures.append("driver pelvis must sit below the steering wheel")


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--skeleton", required=True)
	parser.add_argument("--body", required=True)
	parser.add_argument("--onebody", required=True)
	parser.add_argument("--hulk", required=True)
	parser.add_argument("--textures", required=True)
	parser.add_argument("--build-report", required=True)
	parser.add_argument("--report", required=True)
	args = parser.parse_args()
	with open(args.build_report, encoding="utf-8") as stream:
		report = json.load(stream)
	failures = []
	check_report(report, failures)
	check_skeleton(load(args.skeleton), report, failures)
	check_body(load(args.body), failures)
	check_onebody(load(args.onebody), report, failures)
	check_hulk(load(args.hulk), failures)
	check_textures(args.textures, failures)
	result = {"passed": not failures, "failures": failures, "render_triangles": report["render_triangles"]}
	with open(args.report, "w", encoding="utf-8", newline="\n") as stream:
		json.dump(result, stream, indent=2)
		stream.write("\n")
	if failures:
		print("formula validation failed:\n  " + "\n  ".join(failures))
		sys.exit(1)
	print(f"formula validation passed: {len(SHAPES)} shapes, {report['render_triangles']} triangles")


if __name__ == "__main__":
	main()
