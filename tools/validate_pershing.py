#!/usr/bin/env python3
"""Check the Pershing's rig, one-body, wreck and textures against the build report."""

import argparse
import json
import os
import sys
from pathlib import Path

if os.environ.get("PYTHONHASHSEED") != "0":
	env = os.environ.copy()
	env["PYTHONHASHSEED"] = "0"
	os.execve(sys.executable, [sys.executable] + sys.argv, env)

from pyffi.formats.nif import NifFormat


WHEEL_NODES = ("WheelFL", "WheelFR", "WheelRL", "WheelRR")
RIG_NODES = ("Bip01", "Base", "RotControl", "Body", "SteerFL", "SteerFR", *WHEEL_NODES,
	"Turret", "Gun", "ProjectileNode")
LINKS = 46
WHEELS = 13
RIGID_SHAPES = {"PershingHull": "Body", "Turret": "Turret", "Gun": "Gun"}
BELTS = {"TrackL": "L", "TrackR": "R"}
TEXTURES = {"pershing_d.dds": "DXT1", "pershing_n.dds": "DXT5", "pershing_m.dds": "DXT1",
	"pershing_hulk_d.dds": "DXT1"}
MASS = 42000.0
LENGTH_RANGE = (610.0, 640.0)
TRACK_WIDTH_RANGE = (240.0, 250.0)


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


def expected_shapes():
	shapes = dict(RIGID_SHAPES)
	for side in "LR":
		for index in range(1, WHEELS + 1):
			shapes[f"TrkWhl{side}{index:02d}"] = f"TrkWhl{side}{index:02d}"
	return shapes


def check_skeleton(data, report, failures):
	nodes = nodes_by_name(data)
	if missing := set(RIG_NODES) - set(nodes):
		failures.append("skeleton is missing " + ", ".join(sorted(missing)))
		return
	for side in "LR":
		links = [name for name in nodes if name.startswith(f"Trk{side}") and not name.startswith("TrkWhl")]
		if len(links) != LINKS:
			failures.append(f"skeleton has {len(links)} Trk{side} link bones, expected {LINKS}")
		wheels = [name for name in nodes if name.startswith(f"TrkWhl{side}")]
		if len(wheels) != WHEELS:
			failures.append(f"skeleton has {len(wheels)} TrkWhl{side} bones, expected {WHEELS}")
		if nodes[f"WheelF{side}"] not in nodes[f"SteerF{side}"].children:
			failures.append(f"WheelF{side} is not parented to SteerF{side}")
	if nodes["Gun"] not in nodes["Turret"].children or nodes["ProjectileNode"] not in nodes["Gun"].children:
		failures.append("the gun chain must be Turret > Gun > ProjectileNode")
	for name in ("Turret", "Gun"):
		if not nodes[name].rotation.is_identity():
			failures.append(f"{name} must rest at identity, the plugin writes absolute rotations")
	muzzle = nodes["ProjectileNode"]
	if muzzle.translation.x <= 200.0:
		failures.append(f"ProjectileNode sits {muzzle.translation.x:.1f} ahead of the trunnion, expected the muzzle")
	for name in ("TireDustFL", "TireDustRR", "EngineSmoke"):
		if name not in nodes:
			failures.append(f"skeleton is missing {name}")
	bounds = [block for block in data.get_global_iterator() if isinstance(block, NifFormat.BSBound)]
	if len(bounds) != 1:
		failures.append("skeleton needs exactly one BSBound")


def check_body(data, failures):
	shapes = {name_of(block): block for block in data.get_global_iterator()
		if isinstance(block, NifFormat.NiTriShape)}
	wanted = expected_shapes()
	if set(shapes) != set(wanted) | set(BELTS):
		failures.append(f"body shapes are {sorted(shapes)}")
		return
	for name, bone_name in wanted.items():
		shape = shapes[name]
		bones = [name_of(bone) for bone in shape.skin_instance.bones] if shape.skin_instance else []
		if bones != [bone_name]:
			failures.append(f"{name} is skinned to {bones}, expected {bone_name}")
	for name, side in BELTS.items():
		shape = shapes[name]
		bones = sorted(name_of(bone) for bone in shape.skin_instance.bones) if shape.skin_instance else []
		if bones != [f"Trk{side}{i:02d}" for i in range(LINKS)]:
			failures.append(f"{name} is skinned to {len(bones)} bones, expected the {LINKS} links")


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
	skinned = {name_of(block) for block in data.get_global_iterator()
		if isinstance(block, NifFormat.NiGeometry) and block.skin_instance}
	if skinned != set(BELTS):
		failures.append(f"one-body skinned geometry is {sorted(skinned)}, expected the belts")
	total = sum(block.data.num_triangles for block in data.get_global_iterator()
		if isinstance(block, NifFormat.NiTriShape))
	if total != report["render_triangles"]:
		failures.append(f"one-body has {total} triangles, report says {report['render_triangles']}")
	shaders = [block for block in data.get_global_iterator() if isinstance(block, NifFormat.BSShaderPPLightingProperty)]
	unfinished = [block for block in shaders if block.texture_set is not None
		and bytes(block.texture_set.textures[0]).endswith(b"pershing_d.dds")
		and not block.shader_flags.sf_environment_mapping]
	if unfinished:
		failures.append(f"{len(unfinished)} one-body shaders lack the environment finish")


def check_hulk(data, failures):
	root = data.roots[0] if data.roots else None
	if not isinstance(root, NifFormat.BSFadeNode):
		failures.append("hulk root is not a BSFadeNode")
		return
	shapes = [block for block in data.get_global_iterator() if isinstance(block, NifFormat.NiTriShape)]
	if len(shapes) != len(expected_shapes()) + len(BELTS):
		failures.append(f"hulk has {len(shapes)} shapes")
	if any(shape.skin_instance for shape in shapes):
		failures.append("hulk is skinned")
	textures = {bytes(block.textures[0]).decode().split("\\")[-1] for block in data.get_global_iterator()
		if isinstance(block, NifFormat.BSShaderTextureSet)}
	if textures != {"pershing_hulk_d.dds"}:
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
		failures.append(f"tank length {length:.1f} outside {LENGTH_RANGE}")
	width = report["dimensions"][1]
	if not TRACK_WIDTH_RANGE[0] <= width <= TRACK_WIDTH_RANGE[1]:
		failures.append(f"track width {width:.1f} outside {TRACK_WIDTH_RANGE}")
	for belt, info in report["belts"].items():
		if info["links"] != LINKS:
			failures.append(f"{belt} has {info['links']} links")
		if not 15.0 <= info["pitch"] <= 25.0:
			failures.append(f"{belt} pitch {info['pitch']:.2f} is not a link")
	front = report["road_wheels"]["front"]
	if front["L"][1] <= 0 or front["R"][1] >= 0:
		failures.append("left road wheels must sit on game +Y")
	if front["L"][0] <= report["road_wheels"]["rear"]["L"][0]:
		failures.append("front road wheels must sit ahead of the rear ones")
	if report["muzzle"][0] <= report["gun_pivot"][0] + 200.0:
		failures.append("the muzzle must sit well ahead of the trunnion")
	if report["gun_pivot"][2] <= report["turret_pivot"][2]:
		failures.append("the trunnion must sit above the turret ring")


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
		print("pershing validation failed:\n  " + "\n  ".join(failures))
		sys.exit(1)
	print(f"pershing validation passed: {report['render_triangles']} triangles")


if __name__ == "__main__":
	main()
