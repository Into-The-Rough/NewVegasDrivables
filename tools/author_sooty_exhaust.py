"""move the canonical dark engine-smoke emitter to approved old-car outlets."""

import argparse
from pathlib import Path

from pyffi.formats.nif import NifFormat


PROJECT = Path(__file__).resolve().parents[1]
TARGETS = {
	"old_rusty_car": (-219.55, -33.24, 22.62),
	"patrol_car": (-188.0, -38.0, 19.0),
	"death_car": (-218.0, -40.0, 18.0),
}


def read_nif(path):
	data = NifFormat.Data()
	with path.open("rb") as stream:
		data.read(stream)
	return data


def name(block):
	value = getattr(block, "name", b"")
	return value.decode("ascii", "replace") if isinstance(value, bytes) else str(value)


def find_all(root, wanted):
	return [block for block in root.tree() if name(block) == wanted]


def find(root, wanted):
	hits = find_all(root, wanted)
	return hits[0] if hits else None


def find_parent(root, target):
	for block in root.tree():
		if target in getattr(block, "children", ()):
			return block
	return None


def close(left, right, tolerance=0.01):
	return abs(float(left) - float(right)) <= tolerance


def identity(rotation):
	for row in range(3):
		for column in range(3):
			expected = 1.0 if row == column else 0.0
			if not close(getattr(rotation, f"m_{row + 1}{column + 1}"),
				expected, 0.0001):
				return False
	return True


def set_identity(rotation):
	for row in range(3):
		for column in range(3):
			setattr(rotation, f"m_{row + 1}{column + 1}",
				1.0 if row == column else 0.0)


def make_anchor(translation):
	anchor = NifFormat.NiNode()
	anchor.name = b"##ExhaustSoot01"
	anchor.flags = 14
	anchor.translation.x, anchor.translation.y, anchor.translation.z = translation
	set_identity(anchor.rotation)
	anchor.scale = 1.0
	return anchor


def prepare_smoke(root, smoke):
	parent = find_parent(root, smoke)
	if parent is not None:
		parent.remove_child(smoke)
	smoke.name = b"EngineSmoke"
	smoke.flags = 14
	smoke.unknown_short_1 = 8
	smoke.unknown_byte = 0
	smoke.translation.x = smoke.translation.y = smoke.translation.z = 0.0
	set_identity(smoke.rotation)
	smoke.scale = 0.0
	smoke.value = 5
	return smoke


def validate(root, target, translation):
	body = find(root, "Body")
	if not isinstance(body, NifFormat.NiNode):
		raise RuntimeError(f"{target} Body node is missing")
	anchors = find_all(root, "##ExhaustSoot01")
	if len(anchors) != 1 or anchors[0] not in body.children:
		raise RuntimeError(f"{target} has an invalid soot anchor")
	anchor = anchors[0]
	actual = anchor.translation
	if not all(close(getattr(actual, axis), expected)
		for axis, expected in zip("xyz", translation)):
		raise RuntimeError(f"{target} soot outlet moved")
	if int(anchor.flags) != 14 or not identity(anchor.rotation) \
		or not close(anchor.scale, 1.0, 0.0001):
		raise RuntimeError(f"{target} soot anchor transform is invalid")
	smoke_nodes = find_all(root, "EngineSmoke")
	if len(smoke_nodes) != 1 or smoke_nodes[0] not in anchor.children:
		raise RuntimeError(f"{target} canonical EngineSmoke is not exhaust-owned")
	smoke = smoke_nodes[0]
	if not isinstance(smoke, NifFormat.BSValueNode) or int(smoke.flags) != 14 \
		or int(smoke.unknown_short_1) != 8 or int(smoke.unknown_byte) != 0 \
		or int(smoke.value) != 5 or not close(smoke.scale, 0.0, 0.0001):
		raise RuntimeError(f"{target} soot emitter contract is invalid")
	if not close(smoke.translation.x, 0, 0.0001) \
		or not close(smoke.translation.y, 0, 0.0001) \
		or not close(smoke.translation.z, 0, 0.0001) \
		or not identity(smoke.rotation) or list(getattr(smoke, "children", ())):
		raise RuntimeError(f"{target} soot emitter transform is invalid")


def process(target, check):
	path = PROJECT / "mod" / "meshes" / "drivables" / target \
		/ f"{target}_onebody.nif"
	data = read_nif(path)
	root = data.roots[0]
	translation = TARGETS[target]
	try:
		validate(root, target, translation)
		print(f"validated {path}")
		return
	except RuntimeError:
		if check:
			raise
	body = find(root, "Body")
	smoke_nodes = find_all(root, "EngineSmoke")
	if not isinstance(body, NifFormat.NiNode) or len(smoke_nodes) != 1:
		raise RuntimeError(f"{target} cannot be authored safely")
	for anchor in find_all(root, "##ExhaustSoot01"):
		parent = find_parent(root, anchor)
		if parent is not None:
			parent.remove_child(anchor)
	anchor = make_anchor(translation)
	anchor.add_child(prepare_smoke(root, smoke_nodes[0]))
	body.add_child(anchor)
	temporary = path.with_suffix(".nif.tmp")
	with temporary.open("wb") as stream:
		data.write(stream)
	temporary.replace(path)
	validate(read_nif(path).roots[0], target, translation)
	print(f"authored and validated {path}")


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("targets", nargs="*", choices=sorted(TARGETS))
	parser.add_argument("--check", action="store_true")
	args = parser.parse_args()
	for target in args.targets or TARGETS:
		process(target, args.check)


if __name__ == "__main__":
	main()
