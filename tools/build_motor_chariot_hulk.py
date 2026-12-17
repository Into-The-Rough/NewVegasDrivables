#!/usr/bin/env python3
"""Motor chariot wreck hulk from the decorated one-body.

The hulk keeps the rigid visual under its bone nodes so build_dynamic_wrecks.py
can fit the compound collision, swaps every diffuse for its charred twin, and
drops the runtime-only branches: lamp cones and lenses, brake and reverse glows,
smoke emitters, the rider marker nodes and the tyre puncture rigs. Every wheel
shape is written as rigid wheel-local geometry, which is the puncture rig's bind
pose, so the hulk is the same whether it is built before or after that pass."""

import os
import sys
from pathlib import Path

if os.environ.get("PYTHONHASHSEED") != "0":
	env = os.environ.copy()
	env["PYTHONHASHSEED"] = "0"
	os.execve(sys.executable, [sys.executable] + sys.argv, env)

from pyffi.formats.nif import NifFormat

from build_truck_puncture import local_points, local_vectors, unique, world_map
from build_vehicle_onebody import load, set_bound


ROOT = Path(__file__).resolve().parents[1]
ONEBODY = ROOT / "mod/meshes/drivables/motor_chariot/motor_chariot_onebody.nif"
HULK = ROOT / "mod/meshes/drivables/motor_chariot/motor_chariot_hulk.nif"
DROPPED_PREFIXES = ("HeadlightCone", "HeadlampDead", "HeadlampGlow", "Headlight",
	"BrakeLights", "ReverseLights", "RearLamp", "TireSmoke", "TireDust", "EngineSmoke",
	"Chariot", "MotorChariotInstruments", "DrvTyre", "DrvWheelRest")
WHEELS = ("WheelFL", "WheelFR", "WheelRL", "WheelRR", "WheelR2L", "WheelR2R")
HULK_TEXTURES = {
	"textures\\drivables\\motor_chariot_cart_d.dds": "textures\\drivables\\motor_chariot_cart_hulk_d.dds",
	"textures\\drivables\\motor_chariot_tyres_d.dds": "textures\\drivables\\motor_chariot_tyres_hulk_d.dds",
	"textures\\drivables\\motorcycle\\fallout_moto_d.dds": "textures\\drivables\\motor_chariot_moto_hulk_d.dds",
	"textures\\vehicles\\motorcycle01.dds": "textures\\drivables\\motor_chariot_bike_hulk_d.dds",
	"textures\\clutter\\skeleton\\brahminskeleton.dds": "textures\\drivables\\motor_chariot_skull_hulk_d.dds",
	"textures\\creatures\\brahmin\\brahmin.dds": "textures\\drivables\\motor_chariot_brahmin_hulk_d.dds",
	"textures\\dungeons\\utility\\utilitywalkways01.dds": "textures\\drivables\\motor_chariot_rail_hulk_d.dds",
	"textures\\architecture\\wasteland\\nvjacobstownwall.dds": "textures\\drivables\\motor_chariot_wood_hulk_d.dds",
}


def rigid_wheels(root):
	worlds = world_map(root)
	for name in WHEELS:
		wheel = unique(root, name.encode())
		for shape in [block for block in wheel.tree() if isinstance(block, NifFormat.NiTriShape)]:
			if sum(getattr(block, "data", None) is shape.data for block in root.tree()) != 1:
				raise SystemExit(f"{name}: wheel vertex data is shared")
			if shape.skin_instance:
				shape.skin_instance = None
				for prop in shape.get_properties():
					if isinstance(prop, NifFormat.BSShaderPPLightingProperty):
						prop.shader_flags.sf_skinned = 0
			else:
				for vertex, point in zip(shape.data.vertices, local_points(shape, wheel, worlds)):
					vertex.x, vertex.y, vertex.z = point
				for attribute in ("normals", "tangents", "bitangents"):
					vectors = getattr(shape.data, attribute)
					for vector, value in zip(vectors, local_vectors(vectors, shape, wheel, worlds)):
						vector.x, vector.y, vector.z = value
				shape.translation.x = shape.translation.y = shape.translation.z = 0
				shape.rotation.set_identity()
				shape.scale = 1
				set_bound(shape.data)
			parent = next(node for node in wheel.tree()
				if isinstance(node, NifFormat.NiNode) and shape in node.children)
			if parent is not wheel:
				parent.remove_child(shape)
				wheel.add_child(shape)


def prune(node):
	kept = []
	for child in node.children:
		if child is None:
			continue
		name = child.name.decode() if child.name else ""
		if name.startswith(DROPPED_PREFIXES):
			continue
		if isinstance(child, NifFormat.NiNode):
			prune(child)
		kept.append(child)
	node.num_children = len(kept)
	node.children.update_size()
	for index, child in enumerate(kept):
		node.children[index] = child


def main():
	data = load(ONEBODY)
	root = data.roots[0]
	rigid_wheels(root)
	prune(root)
	swapped = 0
	for block in root.tree():
		if not isinstance(block, NifFormat.BSShaderTextureSet):
			continue
		current = block.textures[0].decode()
		if current not in HULK_TEXTURES:
			raise SystemExit(f"no hulk texture for {current}")
		block.textures[0] = HULK_TEXTURES[current].encode()
		swapped += 1
	for shape in root.tree():
		if isinstance(shape, NifFormat.NiTriShape):
			for prop in shape.properties:
				if isinstance(prop, NifFormat.BSShaderPPLightingProperty):
					#the wreck has no chrome left to reflect the sky
					prop.shader_flags.sf_environment_mapping = 0
	names = {block.name.decode() for block in root.tree() if isinstance(block, NifFormat.NiAVObject) and block.name}
	if any(name.startswith(DROPPED_PREFIXES) for name in names):
		raise SystemExit("runtime branches survived the prune")
	if root.collision_object is None:
		raise SystemExit("one-body has no root collision for the wreck to inherit")
	with HULK.open("wb") as stream:
		data.write(stream)
	check = load(HULK)
	shapes = sum(1 for block in check.roots[0].tree() if isinstance(block, NifFormat.NiTriShape))
	print(f"{HULK.name}: {shapes} rigid shapes, {swapped} charred texture sets")


if __name__ == "__main__":
	main()
