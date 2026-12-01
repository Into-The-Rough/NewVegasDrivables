import argparse
import json
from pathlib import Path

import numpy as np

from build_hap_horse_creature_test import (
	ROOT, bake_root_interpolator, named_nodes,
	read_nif, write_nif,
)
from validate_hap_horse_orientation import (
	IDENTITY_ROTATION, WRAPPER_ROTATION, matrix_values, quaternion_matrix,
	rotation_difference_degrees, validate_non_accum,
)


def bake_skeleton(path):
	data = read_nif(path)
	nodes = named_nodes(data)
	non_accum = nodes[b"Bip01 NonAccum"]
	rotation = matrix_values(non_accum.rotation)
	if rotation_difference_degrees(rotation, IDENTITY_ROTATION) < 0.001:
		return False
	if rotation_difference_degrees(rotation, WRAPPER_ROTATION) > 0.001:
		raise RuntimeError(f"unexpected horse basis: {path}")
	root = nodes[b"Bip01 Spine0"]
	if list(non_accum.children) != [root]:
		raise RuntimeError(f"unexpected horse hierarchy: {path}")
	before = {name: np.array(bone.get_transform(data.roots[0]).as_list())
		for name, bone in nodes.items() if name != b"Bip01 NonAccum"}
	root.set_transform(root.get_transform() * non_accum.get_transform())
	non_accum.set_transform(nodes[b"Bip01"].get_transform())
	for name, expected in before.items():
		actual = np.array(nodes[name].get_transform(data.roots[0]).as_list())
		if not np.allclose(actual, expected, atol=0.00002, rtol=0):
			raise RuntimeError(f"baking changed {name!r}: {path}")
	write_nif(data, path)
	return True


def bake_clip(path):
	data = read_nif(path)
	links = {block.node_name: block for block in data.roots[0].controlled_blocks}
	root = links.get(b"Bip01 Spine0")
	wrapper = links.get(b"Bip01 NonAccum")
	if root is None and wrapper is None:
		return False
	if root is None or wrapper is None:
		raise RuntimeError(f"incomplete horse root controls: {path}")
	rotation = quaternion_matrix(wrapper.interpolator.rotation)
	if rotation_difference_degrees(rotation, IDENTITY_ROTATION) < 0.001:
		validate_non_accum(wrapper, str(path), IDENTITY_ROTATION)
		return False
	validate_non_accum(wrapper, str(path), WRAPPER_ROTATION)
	bake_root_interpolator(root.interpolator)
	rotation = wrapper.interpolator.rotation
	rotation.w, rotation.x, rotation.y, rotation.z = 1.0, 0.0, 0.0, 0.0
	write_nif(data, path)
	return True


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--asset-root", type=Path,
		default=ROOT / "mod/meshes/drivables/hap_horse")
	args = parser.parse_args()
	skeleton = bake_skeleton(args.asset_root / "skeleton.nif")
	clips = sum(bake_clip(path) for path in sorted(args.asset_root.rglob("*.kf")))
	report_path = args.asset_root / "creature_test_report.json"
	if report_path.is_file() and (skeleton or clips):
		report = json.loads(report_path.read_text())
		report["non_accum_rotation"] = [1.0, 0.0, 0.0, 0.0]
		report["forward_axis_bone"] = "Bip01 Spine0"
		report_path.write_text(json.dumps(report, indent=2) + "\n")
	print(f"baked horse basis: {int(skeleton)} skeleton, {clips} clips")


if __name__ == "__main__":
	main()
