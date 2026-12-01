"""graft the proven hoverbike heat haze and tyre-smoke emitters onto the hotrod."""

import argparse
from pathlib import Path

from pyffi.formats.nif import NifFormat


PROJECT = Path(__file__).resolve().parents[1]
OUTLETS = ((32.764, 63.110, 49.161), (32.764, -63.109, 49.161))
SMOKE_NAMES = ("TireSmokeFL", "TireSmokeFR")


def read_nif(path):
	data = NifFormat.Data()
	with Path(path).open("rb") as stream:
		data.read(stream)
	return data


def name(block):
	value = getattr(block, "name", b"")
	return value.decode("ascii", "replace") if isinstance(value, bytes) else str(value)


def find(root, wanted):
	for block in root.tree():
		if name(block) == wanted:
			return block
	return None


def find_all(root, wanted):
	return [block for block in root.tree() if name(block) == wanted]


def find_parent(root, target):
	for block in root.tree():
		if target in getattr(block, "children", ()):
			return block
	return None


def make_anchor(index, translation):
	anchor = NifFormat.NiNode()
	anchor.name = f"##Exhaust{index:02d}".encode("ascii")
	anchor.flags = 14
	anchor.translation.x, anchor.translation.y, anchor.translation.z = translation
	anchor.scale = 1.0
	r = anchor.rotation
	r.m_11 = 0.0
	r.m_12 = 0.0
	r.m_13 = -1.0
	r.m_21 = 0.0
	r.m_22 = 1.0
	r.m_23 = 0.0
	r.m_31 = 1.0
	r.m_32 = 0.0
	r.m_33 = 0.0
	return anchor


def clone_heat(path, index):
	data = read_nif(path)
	source = find(data.roots[0], "##JetL" if index == 1 else "##JetR")
	if source is None:
		raise RuntimeError("hoverbike heat branch is missing")
	for child in list(source.children):
		if "JetFlames" in name(child):
			source.remove_child(child)
	if not any("RefractCloudMesh" in name(child) for child in source.children):
		raise RuntimeError("hoverbike refraction branch is missing")
	source.name = f"##ExhaustHeat{index:02d}".encode("ascii")
	source.translation.x = source.translation.y = source.translation.z = 0.0
	source.scale = 0.001
	return source


def prepare_smoke(root, index, node):
	if node is None:
		node = NifFormat.BSValueNode()
	else:
		parent = find_parent(root, node)
		if parent is not None:
			parent.remove_child(node)
	node.name = SMOKE_NAMES[index - 1].encode("ascii")
	node.flags = 14
	node.unknown_short_1 = 8
	node.unknown_byte = 0
	node.translation.x = node.translation.y = node.translation.z = 0.0
	for row in range(3):
		for column in range(3):
			setattr(node.rotation, f"m_{row + 1}{column + 1}",
				1.0 if row == column else 0.0)
	node.scale = 0.0
	node.value = 24
	return node


def close(a, b, tolerance=0.01):
	return abs(float(a) - float(b)) <= tolerance


def validate(root):
	body = find(root, "Body")
	if not isinstance(body, NifFormat.NiNode):
		raise RuntimeError("hotrod Body node is missing")
	for index, translation in enumerate(OUTLETS, 1):
		anchor = find(root, f"##Exhaust{index:02d}")
		if not isinstance(anchor, NifFormat.NiNode) or anchor not in body.children:
			raise RuntimeError(f"invalid exhaust anchor {index}")
		actual = anchor.translation
		if not all(close(getattr(actual, axis), expected)
				for axis, expected in zip("xyz", translation)):
			raise RuntimeError(f"exhaust anchor {index} moved")
		heat = find(anchor, f"##ExhaustHeat{index:02d}")
		smoke_name = SMOKE_NAMES[index - 1]
		smoke = find(anchor, smoke_name)
		if heat is None or smoke is None:
			raise RuntimeError(f"exhaust children {index} are missing")
		if len(find_all(root, smoke_name)) != 1:
			raise RuntimeError(f"exhaust smoke {index} is not uniquely named")
		if not close(heat.scale, 0.001, 0.0001) or not close(smoke.scale, 0.0, 0.0001):
			raise RuntimeError(f"exhaust children {index} have unsafe starting scale")
		if not any("RefractCloudMesh" in name(block) for block in heat.tree()):
			raise RuntimeError(f"exhaust heat {index} has no refraction mesh")
		if not isinstance(smoke, NifFormat.BSValueNode) or int(smoke.flags) != 14 \
				or int(smoke.unknown_short_1) != 8 or int(smoke.unknown_byte) != 0 \
				or int(smoke.value) != 24:
			raise RuntimeError(f"exhaust smoke {index} is not a tyre-smoke emitter")
		for row in range(3):
			for column in range(3):
				expected = 1.0 if row == column else 0.0
				if not close(getattr(smoke.rotation,
						f"m_{row + 1}{column + 1}"), expected, 0.0001):
					raise RuntimeError(f"exhaust smoke {index} rotated inside its anchor")
		if list(getattr(smoke, "children", ())):
			raise RuntimeError(f"exhaust smoke {index} has unexpected children")
	return True


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--target", default=PROJECT / "mod/meshes/drivables/hotrod/hotrod_onebody.nif")
	parser.add_argument("--heat", default=PROJECT / "mod/meshes/drivables/hoverbike/hoverbike_onebody.nif")
	parser.add_argument("--check", action="store_true")
	args = parser.parse_args()
	target_path = Path(args.target)
	target = read_nif(target_path)
	root = target.roots[0]
	existing = [find(root, f"##Exhaust{index:02d}") for index in (1, 2)]
	smoke_nodes = [find(root, smoke_name) for smoke_name in SMOKE_NAMES]
	if any(existing):
		if not all(existing):
			raise RuntimeError("hotrod has a partial exhaust authoring")
		try:
			validate(root)
			print(f"validated {target_path}")
			return
		except RuntimeError:
			if args.check:
				raise
			body = find(root, "Body")
			for anchor in existing:
				body.remove_child(anchor)
	if args.check:
		raise RuntimeError("hotrod exhaust is missing")
	body = find(root, "Body")
	if not isinstance(body, NifFormat.NiNode):
		raise RuntimeError("hotrod Body node is missing")
	for index, translation in enumerate(OUTLETS, 1):
		anchor = make_anchor(index, translation)
		anchor.add_child(clone_heat(args.heat, index))
		anchor.add_child(prepare_smoke(root, index, smoke_nodes[index - 1]))
		body.add_child(anchor)
	temporary = target_path.with_suffix(".nif.tmp")
	with temporary.open("wb") as stream:
		target.write(stream)
	temporary.replace(target_path)
	verify = read_nif(target_path)
	validate(verify.roots[0])
	print(f"authored and validated {target_path}")


if __name__ == "__main__":
	main()
