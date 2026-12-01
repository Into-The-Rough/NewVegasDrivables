#!/usr/bin/env python3

import argparse
import os
from pathlib import Path

from pyffi.formats.nif import NifFormat


PROJECT = Path(__file__).resolve().parents[1]
TARGETS = {
	"go_kart": (Path("mod/meshes/drivables/go_kart/skeleton.nif"), ("FL", "FR", "RL", "RR"), -47.0),
	"bicycle": (Path("assets/game/rusty-bicycle/meshes/drivables/bicycle/skeleton.nif"), ("FL", "RL"), None),
	"buggy": (Path("mod/meshes/drivables/buggy/skeleton.nif"), ("FL", "FR", "RL", "RR"), -87.29999),
	"buggy_736": (Path("mod/meshes/drivables/buggy_736/skeleton.nif"), ("FL", "FR", "RL", "RR"), -105.75029),
	"corvega": (Path("mod/meshes/drivables/corvega/skeleton.nif"), ("FL", "FR", "RL", "RR"), 128.59085),
	"death_car": (Path("mod/meshes/drivables/death_car/skeleton.nif"), ("FL", "FR", "RL", "RR"), 159.3),
	"formula": (Path("mod/meshes/drivables/formula/skeleton.nif"), ("FL", "FR", "RL", "RR"), 60.0),
	"golf_cart": (Path("mod/meshes/drivables/golf_cart/skeleton.nif"), ("FL", "RL", "RR"), 88.0),
	"highwayman": (Path("mod/meshes/drivables/highwayman/skeleton.nif"), ("FL", "FR", "RL", "RR"), 119.5),
	"hotrod": (Path("mod/meshes/drivables/hotrod/skeleton.nif"), ("FL", "FR", "RL", "RR"), 111.6),
	"motorcycle": (Path("mod/meshes/drivables/motorcycle/skeleton.nif"), ("FL", "RL"), None),
	"motor_chariot": (Path("mod/meshes/drivables/motor_chariot/skeleton.nif"),
		("FL", "FR", "RL", "RR", "R2L", "R2R"), 10.0),
	"old_rusty_car": (Path("mod/meshes/drivables/old_rusty_car/skeleton.nif"), ("FL", "FR", "RL", "RR"), 124.57957),
	"patrol_car": (Path("mod/meshes/drivables/patrol_car/skeleton.nif"), ("FL", "FR", "RL", "RR"), 111.1),
	"pershing": (Path("mod/meshes/drivables/pershing/skeleton.nif"), ("FL", "FR", "RL", "RR"), -170.0),
	"skateboard": (Path("mod/meshes/drivables/skateboard/skeleton.nif"), ("FL", "RL"), None),
	"truck_flatbed": (Path("mod/meshes/drivables/truck_flatbed/skeleton.nif"),
		("FL", "FR", "RL", "RR", "R2L", "R2R"), 140.52370),
	"truck_army": (Path("mod/meshes/drivables/truck_army/skeleton.nif"),
		("FL", "FR", "RL", "RR", "R2L", "R2R"), 140.52370),
	"truck_fire": (Path("mod/meshes/drivables/truck_fire/skeleton.nif"),
		("FL", "FR", "RL", "RR"), 140.52370),
	"unicycle": (Path("mod/meshes/drivables/unicycle/skeleton.nif"), ("FL", "RL"), None),
	"wheelchair": (Path("mod/meshes/drivables/wheelchair/skeleton.nif"), ("FL", "FR", "RL", "RR"), None),
}
SOOT_TARGETS = {"old_rusty_car", "patrol_car", "death_car"}
EXPOSED_ENGINE_TARGETS = {"buggy", "hotrod"}
EXPOSED_ENGINE_VALUES = {"buggy": 5, "hotrod": 5}
EXPOSED_ENGINE_Z = {"buggy": 44.17493, "hotrod": 75.0}


def node_name(block):
	name = getattr(block, "name", b"")
	return name.decode("latin1") if isinstance(name, bytes) else str(name)


def read_nif(path):
	data = NifFormat.Data()
	with path.open("rb") as stream:
		data.read(stream)
	return data


def index_scene(data):
	blocks = list(data.get_global_iterator())
	nodes = {
		node_name(block): block
		for block in blocks
		if isinstance(block, NifFormat.NiNode)
	}
	parents = {
		id(child): parent
		for parent in blocks
		if hasattr(parent, "children")
		for child in parent.children
		if child
	}
	return nodes, parents


def add_child(parent, child):
	parent.num_children = len(parent.children) + 1
	parent.children.update_size()
	parent.children[-1] = child


def make_value_node(name, translation, value):
	node = NifFormat.BSValueNode()
	node.name = name.encode("ascii")
	node.flags = 14
	node.unknown_short_1 = 8
	node.unknown_byte = 0
	node.translation.x, node.translation.y, node.translation.z = translation
	for row in range(3):
		for column in range(3):
			setattr(node.rotation, f"m_{row + 1}{column + 1}",
				1.0 if row == column else 0.0)
	node.scale = 0.0
	node.value = value
	return node


def set_identity(rotation):
	for row in range(3):
		for column in range(3):
			setattr(rotation, f"m_{row + 1}{column + 1}",
				1.0 if row == column else 0.0)


def make_node(name, translation):
	node = NifFormat.NiNode()
	node.name = name.encode("ascii")
	node.flags = 14
	node.translation.x, node.translation.y, node.translation.z = translation
	set_identity(node.rotation)
	node.scale = 1.0
	return node


def same_float(left, right):
	return abs(float(left) - float(right)) < 0.0001


def node_valid(node, parent, expected_parent, translation, value):
	if not isinstance(node, NifFormat.BSValueNode) or parent is not expected_parent:
		return False
	if int(node.flags) != 14 or int(node.unknown_short_1) != 8 or int(node.unknown_byte) != 0:
		return False
	if int(node.value) != value or not same_float(node.scale, 0):
		return False
	actual = (node.translation.x, node.translation.y, node.translation.z)
	if any(not same_float(a, b) for a, b in zip(actual, translation)):
		return False
	for row in range(3):
		for column in range(3):
			expected = 1.0 if row == column else 0.0
			if not same_float(getattr(node.rotation, f"m_{row + 1}{column + 1}"), expected):
				return False
	return True


def anchor_valid(node, parent, expected_parent, translation):
	if not isinstance(node, NifFormat.NiNode) or parent is not expected_parent:
		return False
	if int(node.flags) != 14 or not same_float(node.scale, 1.0):
		return False
	actual = (node.translation.x, node.translation.y, node.translation.z)
	if any(not same_float(a, b) for a, b in zip(actual, translation)):
		return False
	for row in range(3):
		for column in range(3):
			expected = 1.0 if row == column else 0.0
			if not same_float(getattr(node.rotation,
				f"m_{row + 1}{column + 1}"), expected):
				return False
	return True


def emitter_placement(target, nodes, parents, side):
	wheel = nodes.get(f"Wheel{side}")
	if wheel is None:
		raise RuntimeError(f"missing Wheel{side}")
	if target == "motorcycle":
		if side == "RL":
			parent = nodes.get("RearAdjust")
			return parent, (-6.0, 6.0, -33.0)
		return parents.get(id(wheel)), (-6.0, 0.0, -33.0)
	return parents.get(id(wheel)), (
		wheel.translation.x - 17.0,
		wheel.translation.y,
		wheel.translation.z - 25.0,
	)


def ensure_emitter(target, nodes, parents, side, prefix, value, check):
	parent, translation = emitter_placement(target, nodes, parents, side)
	if not isinstance(parent, NifFormat.NiNode):
		raise RuntimeError(f"{side} emitter has no NiNode parent")
	name = f"{prefix}{side}"
	node = nodes.get(name)
	if node is not None:
		if not node_valid(node, parents.get(id(node)), parent, translation, value):
			if check:
				raise RuntimeError(f"invalid {name}")
			if not isinstance(node, NifFormat.BSValueNode) or parents.get(id(node)) is not parent:
				raise RuntimeError(f"{name} has incompatible type or parent")
			replacement = make_value_node(name, translation, value)
			node.flags = replacement.flags
			node.unknown_short_1 = replacement.unknown_short_1
			node.unknown_byte = replacement.unknown_byte
			node.translation = replacement.translation
			node.rotation = replacement.rotation
			node.scale = replacement.scale
			node.value = replacement.value
			return True
		return False
	if check:
		raise RuntimeError(f"missing {name}")
	node = make_value_node(name, translation, value)
	add_child(parent, node)
	nodes[name] = node
	parents[id(node)] = parent
	return True


def engine_smoke_placement(nodes, parents, engine_x):
	if engine_x is None:
		return None, None
	wheels = [nodes.get("WheelRL"), nodes.get("WheelRR")]
	if any(wheel is None for wheel in wheels):
		raise RuntimeError("rear wheels are missing")
	parent = parents.get(id(wheels[0]))
	if not isinstance(parent, NifFormat.NiNode) or parents.get(id(wheels[1])) is not parent:
		raise RuntimeError("rear wheels do not share a NiNode parent")
	translation = (engine_x, 0.0,
		sum(float(wheel.translation.z) for wheel in wheels) * 0.5 + 5.0)
	return parent, translation


def ensure_engine_smoke(nodes, parents, engine_x, check):
	parent, translation = engine_smoke_placement(nodes, parents, engine_x)
	if parent is None:
		return False
	node = nodes.get("EngineSmoke")
	if node is not None:
		if not node_valid(node, parents.get(id(node)), parent, translation, 5):
			if check:
				raise RuntimeError("invalid EngineSmoke")
			if not isinstance(node, NifFormat.BSValueNode) or parents.get(id(node)) is not parent:
				raise RuntimeError("EngineSmoke has incompatible type or parent")
			replacement = make_value_node("EngineSmoke", translation, 5)
			node.flags = replacement.flags
			node.unknown_short_1 = replacement.unknown_short_1
			node.unknown_byte = replacement.unknown_byte
			node.translation = replacement.translation
			node.rotation = replacement.rotation
			node.scale = replacement.scale
			node.value = replacement.value
			return True
		return False
	if check:
		raise RuntimeError("missing EngineSmoke")
	node = make_value_node("EngineSmoke", translation, 5)
	add_child(parent, node)
	return True


def ensure_exposed_engine_smoke(target, nodes, parents, engine_x, check):
	parent, translation = engine_smoke_placement(nodes, parents, engine_x)
	if parent is None:
		return False
	if target in EXPOSED_ENGINE_Z:
		translation = (translation[0], translation[1], EXPOSED_ENGINE_Z[target])
	value = EXPOSED_ENGINE_VALUES[target]
	anchor = nodes.get("##ExposedEngineSmoke")
	smoke = nodes.get("EngineSmoke")
	valid = anchor_valid(anchor, parents.get(id(anchor)), parent, translation) \
		and node_valid(smoke, parents.get(id(smoke)), anchor, (0, 0, 0), value)
	if valid:
		return False
	if check:
		raise RuntimeError("invalid exposed engine smoke branch")
	if anchor is not None and not isinstance(anchor, NifFormat.NiNode):
		raise RuntimeError("##ExposedEngineSmoke has incompatible type")
	if smoke is not None and not isinstance(smoke, NifFormat.BSValueNode):
		raise RuntimeError("EngineSmoke has incompatible type")
	if anchor is None:
		anchor = make_node("##ExposedEngineSmoke", translation)
	else:
		old_parent = parents.get(id(anchor))
		if old_parent is not None and old_parent is not parent:
			old_parent.remove_child(anchor)
		anchor.flags = 14
		anchor.translation.x, anchor.translation.y, anchor.translation.z = translation
		set_identity(anchor.rotation)
		anchor.scale = 1.0
	if parents.get(id(anchor)) is not parent:
		add_child(parent, anchor)
	parents[id(anchor)] = parent
	if smoke is None:
		smoke = make_value_node("EngineSmoke", (0, 0, 0), value)
	else:
		old_parent = parents.get(id(smoke))
		if old_parent is not None and old_parent is not anchor:
			old_parent.remove_child(smoke)
		replacement = make_value_node("EngineSmoke", (0, 0, 0), value)
		smoke.flags = replacement.flags
		smoke.unknown_short_1 = replacement.unknown_short_1
		smoke.unknown_byte = replacement.unknown_byte
		smoke.translation = replacement.translation
		smoke.rotation = replacement.rotation
		smoke.scale = replacement.scale
		smoke.value = replacement.value
	if parents.get(id(smoke)) is not anchor:
		add_child(anchor, smoke)
	parents[id(smoke)] = anchor
	return True


def process_target(target, check, engine_x, onebody=False):
	relative, sides, default_engine_x = TARGETS[target]
	if engine_x is None:
		engine_x = default_engine_x
	if onebody:
		relative = Path("mod/meshes/drivables") / target / f"{target}_onebody.nif"
	path = PROJECT / relative
	data = read_nif(path)
	nodes, parents = index_scene(data)
	changed = []
	for side in sides:
		hotrod_anchor = nodes.get("##Exhaust01" if side == "FL" else "##Exhaust02") \
			if onebody and target == "hotrod" and side in ("FL", "FR") else None
		if hotrod_anchor is not None:
			smoke = nodes.get(f"TireSmoke{side}")
			if not node_valid(smoke, parents.get(id(smoke)), hotrod_anchor,
				(0, 0, 0), 24):
				raise RuntimeError(f"invalid exhaust-owned TireSmoke{side}")
		elif ensure_emitter(target, nodes, parents, side, "TireSmoke", 24, check):
			changed.append(f"TireSmoke{side}")
		if ensure_emitter(target, nodes, parents, side, "TireDust", 4, check):
			changed.append(f"TireDust{side}")
	soot_anchor = nodes.get("##ExhaustSoot01") if onebody and target in SOOT_TARGETS else None
	if soot_anchor is not None:
		smoke = nodes.get("EngineSmoke")
		if not node_valid(smoke, parents.get(id(smoke)), soot_anchor, (0, 0, 0), 5):
			raise RuntimeError("invalid exhaust-owned EngineSmoke")
	elif target in EXPOSED_ENGINE_TARGETS \
		and ensure_exposed_engine_smoke(target, nodes, parents, engine_x, check):
		changed.append("##ExposedEngineSmoke")
	elif target not in EXPOSED_ENGINE_TARGETS \
		and ensure_engine_smoke(nodes, parents, engine_x, check):
		changed.append("EngineSmoke")
	if changed and not check:
		temporary = path.with_suffix(".nif.tmp")
		with temporary.open("wb") as stream:
			data.write(stream)
		os.replace(temporary, path)
	if not check:
		process_target(target, True, engine_x, onebody)
	return changed


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--check", action="store_true")
	parser.add_argument("--onebody", action="store_true")
	parser.add_argument("--engine-x", type=float)
	parser.add_argument("targets", nargs="*", choices=sorted(TARGETS))
	args = parser.parse_args()
	targets = args.targets or list(TARGETS)
	if args.engine_x is not None and len(targets) != 1:
		parser.error("--engine-x requires one target")
	for target in targets:
		changed = process_target(target, args.check, args.engine_x, args.onebody)
		status = "valid" if args.check else ", ".join(changed) if changed else "unchanged"
		print(f"{target}: {status}")


if __name__ == "__main__":
	main()
