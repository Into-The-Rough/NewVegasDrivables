import argparse
from io import BytesIO
import hashlib
import json
from pathlib import Path
import subprocess

import numpy as np

from build_hap_horse_creature_test import ROOT, NifFormat, named_nodes, read_nif
from validate_hap_horse_orientation import quaternion_matrix


def baseline_bytes(path, revision):
	content = subprocess.check_output(
		["git", "show", f"{revision}:{path.relative_to(ROOT).as_posix()}"], cwd=ROOT)
	if content.startswith(b"version https://git-lfs.github.com/spec/v1\n"):
		oid = next(line.split(b"sha256:")[1].decode()
			for line in content.splitlines() if line.startswith(b"oid sha256:"))
		objects = Path(subprocess.check_output(
			["git", "rev-parse", "--git-path", "lfs/objects"], cwd=ROOT, text=True).strip())
		content = (ROOT / objects / oid[:2] / oid[2:4] / oid).read_bytes()
		assert hashlib.sha256(content).hexdigest() == oid
	return content


def baseline(path, revision):
	data = NifFormat.Data()
	data.read(BytesIO(baseline_bytes(path, revision)))
	return data


def packed(block, data):
	stream = BytesIO()
	block.write(stream, data)
	return stream.getvalue()


def vector(value):
	return np.array((value.x, value.y, value.z))


def quaternion(value):
	return np.array((value.w, value.x, value.y, value.z))


def check_close(actual, expected, label, tolerance=0.00003):
	error = float(np.max(np.abs(np.asarray(actual) - np.asarray(expected))))
	if not np.isfinite(error) or error > tolerance:
		raise RuntimeError(f"{label}: difference {error}")
	return error


def staging_displacement(data):
	#0xC7BCB0 substitutes the template Bip01 transform for NonAccum before Init
	nodes = named_nodes(data)
	root = data.roots[0]
	before = {name: np.array(bone.get_transform(root).as_list())
		for name, bone in nodes.items() if bone.collision_object}
	non_accum = nodes[b"Bip01 NonAccum"]
	saved = non_accum.get_transform()
	non_accum.set_transform(nodes[b"Bip01"].get_transform())
	distance = {name.decode(): float(np.linalg.norm(
		np.array(nodes[name].get_transform(root).as_list())[3, :3] - pose[3, :3]))
		for name, pose in before.items()}
	for name, pose in before.items():
		if max(distance.values()) < 0.00003:
			check_close(nodes[name].get_transform(root).as_list(), pose, name)
	non_accum.set_transform(saved)
	return distance


def validate(asset_root, revision):
	path = asset_root / "skeleton.nif"
	old, new = baseline(path, revision), read_nif(path)
	old_nodes, new_nodes = named_nodes(old), named_nodes(new)
	assert old_nodes.keys() == new_nodes.keys()
	bind_error = 0.0
	body_count = 0
	#populate reference indices for exact block serialization comparisons
	old.write(BytesIO())
	new.write(BytesIO())
	for name, node in new_nodes.items():
		previous = old_nodes[name]
		if name != b"Bip01 NonAccum":
			bind_error = max(bind_error, check_close(
				node.get_transform(new.roots[0]).as_list(),
				previous.get_transform(old.roots[0]).as_list(), name))
		if node.collision_object:
			body = node.collision_object.body
			old_body = previous.collision_object.body
			for current_block, old_block in [(body, old_body), (body.shape, old_body.shape)]:
				assert packed(current_block, new) == packed(old_block, old), name
			for current_joint, old_joint in zip(body.constraints, old_body.constraints):
				assert packed(current_joint, new) == packed(old_joint, old), name
			body_count += 1
	old_staging, new_staging = staging_displacement(old), staging_displacement(new)
	assert old_staging["Bip01 Head"] > 90.0, old_staging
	assert max(new_staging.values()) < 0.00003, new_staging
	assert body_count == 22, body_count
	rotation_error = translation_error = 0.0
	clips = rotation_keys = translation_keys = unchanged_tracks = 0
	for path in sorted(asset_root.rglob("*.kf")):
		old, new = baseline(path, revision), read_nif(path)
		old.write(BytesIO())
		new.write(BytesIO())
		a, b = old.roots[0], new.roots[0]
		assert (a.name, a.target_name, a.start_time, a.stop_time, a.cycle_type,
			a.frequency) == (b.name, b.target_name, b.start_time, b.stop_time,
			b.cycle_type, b.frequency), path
		assert packed(a.text_keys, old) == packed(b.text_keys, new), path
		assert len(a.controlled_blocks) == len(b.controlled_blocks), path
		old_links = {link.node_name: link for link in a.controlled_blocks}
		if b"Bip01 Spine0" not in old_links:
			assert path.read_bytes() == baseline_bytes(path, revision)
			continue
		wrapper = np.array(quaternion_matrix(
			old_links[b"Bip01 NonAccum"].interpolator.rotation))
		for old_link, link in zip(a.controlled_blocks, b.controlled_blocks):
			assert (old_link.node_name, old_link.priority, old_link.controller_type) == (
				link.node_name, link.priority, link.controller_type), path
			before, after = old_link.interpolator, link.interpolator
			assert before.scale == after.scale, path
			if link.node_name == b"Bip01 NonAccum":
				check_close(quaternion_matrix(after.rotation), np.eye(3), path)
				check_close(vector(after.translation), np.zeros(3), path)
				assert packed(before.data, old) == packed(after.data, new), path
				continue
			if link.node_name != b"Bip01 Spine0":
				assert np.array_equal(vector(before.translation), vector(after.translation)), path
				assert np.array_equal(quaternion(before.rotation), quaternion(after.rotation)), path
				assert packed(before.data, old) == packed(after.data, new), path
				unchanged_tracks += 1
				continue
			ad, bd = before.data, after.data
			assert (ad.rotation_type, ad.num_rotation_keys, ad.translations.num_keys,
				ad.translations.interpolation) == (bd.rotation_type, bd.num_rotation_keys,
				bd.translations.num_keys, bd.translations.interpolation), path
			assert packed(ad.scales, old) == packed(bd.scales, new), path
			pairs = [(before.rotation, after.rotation)]
			for x, y in zip(ad.quaternion_keys, bd.quaternion_keys):
				assert x.time == y.time, path
				pairs.append((x.value, y.value))
				rotation_keys += 1
			for x, y in pairs:
				rotation_error = max(rotation_error, check_close(quaternion_matrix(y),
					np.array(quaternion_matrix(x)) @ wrapper, path))
			#constant unit-quaternion composition preserves interpolation and key signs
			for (x0, y0), (x1, y1) in zip(pairs, pairs[1:]):
				check_close(quaternion(x0) @ quaternion(x1),
					quaternion(y0) @ quaternion(y1), path)
			pairs = [(before.translation, after.translation)]
			for x, y in zip(ad.translations.keys, bd.translations.keys):
				assert x.time == y.time, path
				pairs.append((x.value, y.value))
				translation_keys += 1
			for x, y in pairs:
				translation_error = max(translation_error,
					check_close(vector(y), vector(x) @ wrapper, path))
		clips += 1
	return {"baseline": revision, "clips": clips, "rotation_keys": rotation_keys,
		"translation_keys": translation_keys, "unchanged_tracks": unchanged_tracks,
		"unchanged_bodies": body_count, "max_bind_matrix_error": bind_error,
		"max_rotation_matrix_error": rotation_error,
		"max_translation_error": translation_error,
		"old_staging_displacement": old_staging, "new_staging_displacement": new_staging}


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--asset-root", type=Path,
		default=ROOT / "mod/meshes/drivables/hap_horse")
	parser.add_argument("--baseline", default="12733ce9")
	args = parser.parse_args()
	print(json.dumps(validate(args.asset_root.resolve(), args.baseline), indent=2))


if __name__ == "__main__":
	main()
