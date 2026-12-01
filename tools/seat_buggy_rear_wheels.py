#!/usr/bin/env python3
"""Seat the Buggy's rear wheels on their own tyre bottoms in the shipped meshes, build report and support hull.

The front tyres stand on z 0. Each rear wheel, its rest node and its effect nodes drop by that wheel's
own tyre bottom, the hulk's rear wheel vertices with them, and the hulk's wreck slices are refitted by
build_dynamic_wrecks. Every other byte of each NIF is kept: values are patched in place and the result
must equal the same edit made through pyffi. A second run changes nothing.
"""

import argparse
import io
import json
import math
import re
import struct
import sys
import tempfile
from pathlib import Path

import numpy as np
from pyffi.formats.nif import NifFormat

import build_dynamic_wrecks as wrecks

ROOT = Path(__file__).resolve().parents[1]
MESHES = ROOT / "mod/meshes/drivables/buggy"
ONEBODY = MESHES / "buggy_onebody.nif"
HULK = MESHES / "buggy_hulk.nif"
REPORT = ROOT / "assets/work/apocalyptic-off-road-buggy/build_report.json"
CPP = ROOT / "drivables/ParkedVehicles.cpp"
HULL = "kBuggySupportHull"
SIDES = ("RL", "RR")
SEATED = 1e-4


def name_of(block):
	value = getattr(block, "name", b"")
	return value.decode("latin1") if isinstance(value, bytes) else str(value)


def read(raw):
	data = NifFormat.Data()
	data.read(io.BytesIO(raw))
	return data


def canonical(data):
	stream = io.BytesIO()
	data.write(stream)
	return stream.getvalue()


def f32(value):
	return float(np.float32(value))


def parents_of(root):
	parents = {}
	for block in root.tree():
		for child in getattr(block, "children", ()) or ():
			if child is not None:
				parents[id(child)] = block
	return parents


def world(block, parents):
	matrix = block.get_transform()
	parent = parents.get(id(block))
	while parent is not None:
		matrix = matrix * parent.get_transform()
		parent = parents.get(id(parent))
	return matrix


def apply(matrix, v):
	return v.x * matrix.m_13 + v.y * matrix.m_23 + v.z * matrix.m_33 + matrix.m_43


def model_heights(shape, parents):
	if not shape.skin_instance:
		matrix = world(shape, parents)
		return [apply(matrix, v) for v in shape.data.vertices]
	instance = shape.skin_instance
	skin = instance.data
	heights = [0.0] * shape.data.num_vertices
	weights = [0.0] * shape.data.num_vertices
	for index, bone in enumerate(instance.bones):
		matrix = skin.get_transform() * skin.bone_list[index].get_transform() * world(bone, parents)
		for weight in skin.bone_list[index].vertex_weights:
			heights[weight.index] += apply(matrix, shape.data.vertices[weight.index]) * weight.weight
			weights[weight.index] += weight.weight
	return [height / weight for height, weight in zip(heights, weights) if weight > 0]


def tyre_bottoms(data):
	root = data.roots[0]
	parents = parents_of(root)
	bottoms = {}
	for side in ("FL", "FR") + SIDES:
		shapes = [block for block in root.tree() if isinstance(block, NifFormat.NiTriShape)
			and name_of(block) in (f"Wheel{side}Frame", f"Wheel{side}Wheels")]
		if len(shapes) != 2:
			raise SystemExit(f"Wheel{side} has {len(shapes)} shapes")
		bottoms[side] = min(min(model_heights(shape, parents)) for shape in shapes)
	for side in ("FL", "FR"):
		if abs(bottoms[side]) > SEATED:
			raise SystemExit(f"Wheel{side} tyre bottom is {bottoms[side]}, the front axle is the ground")
	return {side: bottoms[side] if abs(bottoms[side]) > SEATED else 0.0 for side in SIDES}


def transform_bytes(block):
	t, r = block.translation, block.rotation
	return struct.pack("<13f", t.x, t.y, t.z, r.m_11, r.m_21, r.m_31, r.m_12, r.m_22, r.m_32,
		r.m_13, r.m_23, r.m_33, block.scale)


def replace_all(raw, old, new, expected, label):
	count = raw.count(old)
	if count != expected:
		raise SystemExit(f"{label}: found {count} copies of its bytes, expected {expected}")
	return raw.replace(old, new)


def patch_nodes(raw, targets, label):
	"""targets maps a node path to its new z, every block with the same transform bytes must be listed"""
	data = read(raw)
	expected = read(raw)
	blocks = {}
	for block, twin in zip(data.get_global_iterator(), expected.get_global_iterator()):
		if isinstance(block, NifFormat.NiAVObject):
			blocks.setdefault(transform_bytes(block), []).append((block, twin))
	located = {}
	parents = parents_of(data.roots[0])
	for block, twin in (pair for pairs in blocks.values() for pair in pairs):
		parent = parents.get(id(block))
		key = (name_of(parent) if parent is not None else "", name_of(block))
		if key in targets:
			located.setdefault(key, []).append((block, twin))
	for key, z in targets.items():
		pairs = located.get(key, [])
		if len(pairs) != 1:
			raise SystemExit(f"{label}: {key} occurs {len(pairs)} times")
	edits = {}
	for key, z in targets.items():
		block, twin = located[key][0]
		if f32(block.translation.z) == f32(z):
			continue
		old = transform_bytes(block)
		twin.translation.z = f32(z)
		edits.setdefault(old, []).append((key, twin))
	for old, items in edits.items():
		siblings = blocks[old]
		listed = {id(twin) for _, twin in items}
		if any(id(twin) not in listed for _, twin in siblings):
			raise SystemExit(f"{label}: {[key for key, _ in items]} share transform bytes with an unlisted block")
		new = {transform_bytes(twin) for _, twin in items}
		if len(new) != 1:
			raise SystemExit(f"{label}: {[key for key, _ in items]} share bytes but move apart")
		raw = replace_all(raw, old, new.pop(), len(items), f"{label} {[key for key, _ in items]}")
	return raw, expected, sum(len(items) for items in edits.values())


def patch_hulk(raw, lifts):
	data = read(raw)
	expected = read(raw)
	changed = 0
	for block, twin in zip(data.get_global_iterator(), expected.get_global_iterator()):
		if not isinstance(block, NifFormat.NiTriShape):
			continue
		side = next((side for side in SIDES if name_of(block) in (f"Wheel{side}Frame", f"Wheel{side}Wheels")), None)
		if side is None or not lifts[side]:
			continue
		if not block.get_transform().is_identity():
			raise SystemExit(f"hulk {name_of(block)} is not in model space")
		vertices = twin.data.vertices
		old = struct.pack(f"<{3 * len(vertices)}f", *(c for v in vertices for c in (v.x, v.y, v.z)))
		for v in vertices:
			v.z = f32(v.z - lifts[side])
		new = struct.pack(f"<{3 * len(vertices)}f", *(c for v in vertices for c in (v.x, v.y, v.z)))
		raw = replace_all(raw, old, new, 1, f"hulk {name_of(block)} vertices")
		bound = twin.data
		old = struct.pack("<4f", bound.center.x, bound.center.y, bound.center.z, bound.radius)
		bound.center.z = f32(bound.center.z - lifts[side])
		new = struct.pack("<4f", bound.center.x, bound.center.y, bound.center.z, bound.radius)
		raw = replace_all(raw, old, new, 1, f"hulk {name_of(block)} bound")
		changed += 1
	return raw, expected, changed


def float_bytes(items):
	values = []
	for item in items:
		for attribute in item._get_filtered_attribute_list():
			value = getattr(item, attribute.name)
			if not isinstance(value, float):
				raise SystemExit(f"{type(item).__name__}.{attribute.name} is not a float")
			values.append(value)
	return struct.pack(f"<{len(values)}f", *values)


def rebuilt_wreck(raw):
	with tempfile.TemporaryDirectory() as folder:
		path = Path(folder) / HULK.name
		path.write_bytes(raw)
		original = wrecks.paths
		wrecks.paths = lambda vehicle: (ONEBODY, path)
		try:
			wrecks.rebuild("buggy", False)
		finally:
			wrecks.paths = original
		return read(path.read_bytes())


def patch_wreck_collision(raw):
	"""the wreck's slices are refitted by build_dynamic_wrecks, then written into the same bytes"""
	rebuilt = rebuilt_wreck(raw)
	old = read(raw).roots[0].collision_object.body
	new = rebuilt.roots[0].collision_object.body
	if old.shape.num_sub_shapes != new.shape.num_sub_shapes:
		raise SystemExit("wreck slice count changed, rebuild with build_dynamic_wrecks.py buggy")
	pairs = []
	for index, (before, after) in enumerate(zip(old.shape.sub_shapes, new.shape.sub_shapes)):
		if (before.num_vertices, before.num_normals) != (after.num_vertices, after.num_normals):
			raise SystemExit(f"wreck slice {index} changed size, rebuild with build_dynamic_wrecks.py buggy")
		pairs += [(f"slice {index} vertices", before.vertices, after.vertices),
			(f"slice {index} planes", before.normals, after.normals)]
	pairs += [("centre", [old.center], [new.center]), ("inertia", [old.inertia], [new.inertia])]
	changed = []
	for label, before, after in pairs:
		before, after = float_bytes(before), float_bytes(after)
		if before != after:
			raw = replace_all(raw, before, after, 1, f"hulk {label}")
			changed.append(label)
	if canonical(read(raw)) != canonical(rebuilt):
		raise SystemExit("hulk: the collision patch does not equal build_dynamic_wrecks output")
	return raw, changed


def verify(label, before, after, expected):
	if canonical(read(after)) != canonical(expected):
		raise SystemExit(f"{label}: the byte patch does not equal the pyffi edit")
	if len(before) != len(after):
		raise SystemExit(f"{label}: size changed")


def onebody_targets(data, lifts):
	root = data.roots[0]
	nodes = {}
	parents = parents_of(root)
	for block in root.tree():
		parent = parents.get(id(block))
		nodes[(name_of(parent) if parent is not None else "", name_of(block))] = block
	targets = {}
	for side in SIDES:
		wheel = nodes[("RotControl", f"Wheel{side}")]
		rest = nodes[(f"Wheel{side}", "DrvWheelRest")]
		if rest.translation.as_tuple() != wheel.translation.as_tuple():
			raise SystemExit(f"Wheel{side} DrvWheelRest is not the wheel's rest translation")
		for key in (("RotControl", f"Wheel{side}"), (f"Wheel{side}", "DrvWheelRest"),
				("RotControl", f"TireSmoke{side}"), ("RotControl", f"TireDust{side}"),
				("RotControl", f"DrvTyreSparks{side}")):
			targets[key] = f32(nodes[key].translation.z - lifts[side])
	return targets


def hull_owner(point, owners):
	key = tuple(f32(c) for c in point)
	names = owners.get(key)
	if not names:
		raise SystemExit(f"support hull point {point} is no hulk vertex")
	sides = {side for side in SIDES for name in names if name.startswith(f"Wheel{side}")}
	if len(sides) > 1 or (sides and len(sides) != len({name[:7] for name in names})):
		raise SystemExit(f"support hull point {point} is shared by {sorted(names)}")
	return sides.pop() if sides else None


def update_report(raw_report, hulk_before, lifts):
	text = raw_report.decode("utf-8")
	newline = "\r\n" if "\r\n" in text else "\n"
	report = json.loads(text)
	owners = {}
	for block in read(hulk_before).get_global_iterator():
		if isinstance(block, NifFormat.NiTriShape):
			for v in block.data.vertices:
				owners.setdefault((f32(v.x), f32(v.y), f32(v.z)), set()).add(name_of(block))
	hull = []
	for point in report["support_hull"]:
		side = hull_owner(point, owners)
		if side and lifts[side]:
			point = [point[0], point[1], f32(point[2] - lifts[side])]
		hull.append(point)
	report["support_hull"] = hull
	for side in SIDES:
		report["wheel_centres"][f"Wheel{side}"][2] -= lifts[side]
	return (json.dumps(report, indent=2) + "\n").replace("\n", newline).encode("utf-8"), hull


def update_cpp(text, hull):
	match = re.search(re.escape(HULL) + r"\[\] = \{.*?\};", text, re.S)
	if not match:
		raise SystemExit(f"{HULL} is missing from {CPP.name}")
	#the trailing comma keeps clang-format from folding the closing brace into the last row
	rows = "".join("\t\t{%.3ff, %.3ff, %.3ff},\n" % tuple(point) for point in hull)
	return text[:match.start()] + f"{HULL}[] = {{\n" + rows + "\t};" + text[match.end():]


def main():
	parser = argparse.ArgumentParser(description=__doc__)
	parser.add_argument("--check", action="store_true", help="fail if anything would change")
	args = parser.parse_args()

	hulk_raw = HULK.read_bytes()
	onebody_raw = ONEBODY.read_bytes()
	hulk_lifts = tyre_bottoms(read(hulk_raw))
	onebody_lifts = tyre_bottoms(read(onebody_raw))
	for side in SIDES:
		if hulk_lifts[side] and onebody_lifts[side] \
				and not math.isclose(hulk_lifts[side], onebody_lifts[side], abs_tol=1e-3):
			raise SystemExit(f"Wheel{side} sits {hulk_lifts[side]} up in the hulk and {onebody_lifts[side]} on the car")

	hulk_new, expected, hulk_shapes = patch_hulk(hulk_raw, hulk_lifts)
	verify("hulk", hulk_raw, hulk_new, expected)
	hulk_new, collision = patch_wreck_collision(hulk_new)
	onebody_new, expected, onebody_nodes = patch_nodes(onebody_raw,
		onebody_targets(read(onebody_raw), onebody_lifts), "onebody")
	verify("onebody", onebody_raw, onebody_new, expected)
	for label, raw in (("hulk", hulk_new), ("onebody", onebody_new)):
		left = tyre_bottoms(read(raw))
		if any(left.values()):
			raise SystemExit(f"{label} rear tyres still sit at {left}")

	report_raw = REPORT.read_bytes()
	report_new, hull = update_report(report_raw, hulk_raw, hulk_lifts)
	cpp_raw = CPP.read_bytes().decode("utf-8")
	cpp_new = update_cpp(cpp_raw, hull)

	outputs = ((HULK, hulk_raw, hulk_new), (ONEBODY, onebody_raw, onebody_new),
		(REPORT, report_raw, report_new),
		(CPP, cpp_raw.encode("utf-8"), cpp_new.encode("utf-8")))
	print(f"rear tyre lifts: hulk {hulk_lifts}, onebody {onebody_lifts}")
	print(f"hulk shapes {hulk_shapes}, hulk collision {collision or 'unchanged'}, "
		f"onebody nodes {onebody_nodes}")
	pending = [path for path, before, after in outputs if before != after]
	for path in pending:
		print(("would change " if args.check else "changed ") + str(path.relative_to(ROOT)))
	if not pending:
		print("buggy rear wheels already seated")
	if args.check:
		sys.exit(1 if pending else 0)
	for path, before, after in outputs:
		if before != after:
			temporary = path.with_name(path.name + ".tmp")
			temporary.write_bytes(after)
			temporary.replace(path)


if __name__ == "__main__":
	main()
