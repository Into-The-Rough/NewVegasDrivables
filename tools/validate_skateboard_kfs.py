import argparse
import math

from pyffi.formats.nif import NifFormat


ARM_CONTROLS = {
	b"Bip01 L UpperArm",
	b"Bip01 L Forearm",
	b"Bip01 L Hand",
	b"Bip01 R UpperArm",
	b"Bip01 R Forearm",
	b"Bip01 R Hand",
}
NON_ACCUM = b"Bip01 NonAccum"
IDLE_DURATION = 600.0
REQUIRED_BODY = ARM_CONTROLS | {
	b"Bip01 Pelvis",
	b"Bip01 L Thigh",
	b"Bip01 L Calf",
	b"Bip01 R Thigh",
	b"Bip01 R Calf",
}


def load_nif(path):
	data = NifFormat.Data()
	with open(path, "rb") as stream:
		data.inspect(stream)
		stream.seek(0)
		data.read(stream)
	return data


def matrix_multiply(left, right):
	return [[sum(left[row][index] * right[index][column] for index in range(3))
		for column in range(3)] for row in range(3)]


def matrix_vector(matrix, vector):
	return [sum(matrix[row][index] * vector[index] for index in range(3))
		for row in range(3)]


def quaternion_matrix(quaternion):
	w, x, y, z = quaternion.w, quaternion.x, quaternion.y, quaternion.z
	return [
		[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
		[2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
		[2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)],
	]


def animation_pose(skeleton, sequence):
	nodes = {
		block.name: block for block in skeleton.get_global_iterator()
		if isinstance(block, NifFormat.NiAVObject) and block.name
	}
	parents = {}
	for parent in nodes.values():
		if not isinstance(parent, NifFormat.NiNode):
			continue
		for child in parent.children:
			if child:
				parents[child.name] = parent.name
	links = {link.get_node_name(): link for link in sequence.controlled_blocks}
	cache = {}

	def evaluate(name):
		if name in cache:
			return cache[name]
		node = nodes[name]
		rotation = [list(row) for row in node.rotation.as_list()]
		translation = [node.translation.x, node.translation.y, node.translation.z]
		if name in links:
			interpolator = links[name].interpolator
			data = interpolator.data
			if data and data.num_rotation_keys:
				rotation = quaternion_matrix(data.quaternion_keys[0].value)
			candidate = [
				interpolator.translation.x,
				interpolator.translation.y,
				interpolator.translation.z,
			]
			if all(math.isfinite(value) and value > -1e20 for value in candidate):
				translation = candidate
		if name == NON_ACCUM:
			parent_rotation = [[1.0, 0.0, 0.0], [0.0, 1.0, 0.0], [0.0, 0.0, 1.0]]
			parent_translation = [0.0, 0.0, 0.0]
		elif name in parents:
			parent_rotation, parent_translation = evaluate(parents[name])
		else:
			parent_rotation = [[1.0, 0.0, 0.0], [0.0, 1.0, 0.0], [0.0, 0.0, 1.0]]
			parent_translation = [0.0, 0.0, 0.0]
		world_rotation = matrix_multiply(parent_rotation, rotation)
		rotated = matrix_vector(parent_rotation, translation)
		world_translation = [
			parent_translation[index] + rotated[index] for index in range(3)]
		cache[name] = world_rotation, world_translation
		return cache[name]

	return evaluate


def validate_standing_pose(body, skeleton):
	pose = animation_pose(skeleton, body.roots[0])
	points = {
		name: pose(name.encode("ascii"))[1] for name in (
			"Bip01 Pelvis", "Bip01 Head",
			"Bip01 L Calf", "Bip01 R Calf",
			"Bip01 L Foot", "Bip01 R Foot",
			"Bip01 L UpperArm", "Bip01 R UpperArm",
			"Bip01 L Hand", "Bip01 R Hand",
		)
	}
	if not 55.0 <= points["Bip01 Pelvis"][2] <= 70.0:
		raise RuntimeError(f"skateboard pelvis height is invalid: {points['Bip01 Pelvis']!r}")
	if not 98.0 <= points["Bip01 Head"][2] <= 112.0:
		raise RuntimeError(f"skateboard head height is invalid: {points['Bip01 Head']!r}")
	for side, sign in (("L", 1), ("R", -1)):
		calf = points[f"Bip01 {side} Calf"]
		foot = points[f"Bip01 {side} Foot"]
		hand = points[f"Bip01 {side} Hand"]
		upper_arm = points[f"Bip01 {side} UpperArm"]
		if sign * calf[1] < 2.0 or sign * foot[1] < 4.0:
			raise RuntimeError(f"skateboard {side} leg crosses the body: calf={calf!r}, foot={foot!r}")
		if not -1.0 <= foot[2] <= 3.0:
			raise RuntimeError(f"skateboard {side} foot misses the deck height: {foot!r}")
		if sign * hand[1] < 10.0 or abs(hand[1]) > 32.0:
			raise RuntimeError(f"skateboard {side} arm is spread like a bind pose: {hand!r}")
		if not 55.0 <= hand[2] <= 72.0 or upper_arm[2] - hand[2] < 25.0:
			raise RuntimeError(
				f"skateboard {side} arm does not hang naturally: upper={upper_arm!r}, hand={hand!r}")


def validate(path, sequence_name, expected_names=None, expected_count=None):
	data = load_nif(path)
	failures = []
	if data.version != 0x14020007:
		failures.append(f"unexpected version {data.version:#x}")
	if len(data.roots) != 1 or not isinstance(data.roots[0], NifFormat.NiControllerSequence):
		raise SystemExit(f"{path}: KF must contain one NiControllerSequence")
	sequence = data.roots[0]
	if sequence.name != sequence_name:
		failures.append(f"unexpected sequence {sequence.name!r}")
	if sequence.cycle_type != NifFormat.CycleType.CYCLELOOP:
		failures.append("sequence is not looping")
	if abs(sequence.start_time) > 0.001 or abs(sequence.stop_time - IDLE_DURATION) > 0.001:
		failures.append(f"unexpected range {sequence.start_time:.3f}-{sequence.stop_time:.3f}")
	names = [link.get_node_name() for link in sequence.controlled_blocks]
	if len(names) != len(set(names)):
		failures.append("duplicate controlled bones")
	if expected_names is not None and set(names) != expected_names:
		failures.append("controlled bones differ from the expected set")
	if expected_count is not None and len(names) != expected_count:
		failures.append(f"found {len(names)} controls, expected {expected_count}")
	for link in sequence.controlled_blocks:
		name = link.get_node_name()
		expected_priority = 0 if name == NON_ACCUM else 90
		if link.priority != expected_priority:
			failures.append(f"{name!r} priority is {link.priority}, expected {expected_priority}")
		interpolator = link.interpolator
		if not isinstance(interpolator, NifFormat.NiTransformInterpolator):
			failures.append(f"{name!r} has unsupported interpolation")
			continue
		if not all(math.isfinite(value) for value in (interpolator.translation.x, interpolator.translation.y, interpolator.translation.z, interpolator.scale)):
			failures.append(f"{name!r} has a non-finite transform")
		data_block = interpolator.data
		if not data_block or data_block.num_rotation_keys < 2:
			failures.append(f"{name!r} has no looped pose rotation")
		else:
			key_start = data_block.quaternion_keys[0].time
			key_stop = data_block.quaternion_keys[-1].time
			if abs(key_start) > 0.001 or abs(key_stop - IDLE_DURATION) > 0.001:
				failures.append(f"{name!r} rotation range is {key_start:.3f}-{key_stop:.3f}")
			if data_block.translations.num_keys or data_block.scales.num_keys:
				failures.append(f"{name!r} retains animated translation or scale")
			for key in data_block.quaternion_keys:
				values = (key.value.w, key.value.x, key.value.y, key.value.z)
				length = math.sqrt(sum(value * value for value in values))
				if not all(math.isfinite(value) for value in values) or abs(length - 1.0) > 0.002:
					failures.append(f"{name!r} has an invalid rotation quaternion")
					break
	if failures:
		raise SystemExit(path + ":\n" + "\n".join(failures))
	return set(names)


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--body", required=True)
	parser.add_argument("--arms", required=True)
	parser.add_argument("--body-template", required=True)
	parser.add_argument("--skeleton", required=True)
	args = parser.parse_args()
	template = load_nif(args.body_template)
	template_names = {link.get_node_name() for link in template.roots[0].controlled_blocks
		if link.get_node_name() != b"Weapon"}
	body_names = validate(args.body, b"SpecialIdle_DrvSkateboardRider", template_names, 62)
	missing = REQUIRED_BODY - body_names
	if missing:
		raise SystemExit("body pose is missing required controls: " + ", ".join(name.decode("ascii") for name in sorted(missing)))
	validate(args.arms, b"SpecialIdle_DrvSkateboardArms", ARM_CONTROLS, 6)
	validate_standing_pose(load_nif(args.body), load_nif(args.skeleton))
	print("skateboard KFs valid: vanilla standing body pose and 6-control first-person pose")


if __name__ == "__main__":
	main()
