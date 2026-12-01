import argparse
import math

from pyffi.formats.nif import NifFormat


SEQUENCE = b"SpecialIdle_DrvMotorcycleRider"
ARMS_SEQUENCE = b"SpecialIdle_DrvMotorcycleArms"
NON_ACCUM = b"Bip01 NonAccum"
IDLE_DURATION = 2.0
ARMS_DURATION = 600.0
RIDER_ROOT_HEIGHT = 74.2
#vehicle scene frame targets in game units, measured from the niftools-evaluated
#skinned motorcycle mesh (raw pyffi skin math disagrees with the game-calibrated
#wheel radius under FrontAdjust scale 0.88, so the blender numbers are pinned)
PIVOT_SCENE = [11.0, 0.0, 0.0]
PELVIS_SCENE = [11.0, 0.0, 74.2]
WRIST_TARGETS = {"L": [-38.5, -28.0, 93.8], "R": [-38.5, 28.0, 93.8]}
ANKLE_TARGETS = {"L": [-9.0, -17.5, 38.7], "R": [-9.0, 17.5, 38.7]}
BOARD_TOP = 31.6
ARM_CONTROLS = {
	b"Bip01 L UpperArm",
	b"Bip01 L Forearm",
	b"Bip01 L Hand",
	b"Bip01 R UpperArm",
	b"Bip01 R Forearm",
	b"Bip01 R Hand",
}


def load_nif(path):
	data = NifFormat.Data()
	with open(path, "rb") as stream:
		data.inspect(stream)
		stream.seek(0)
		data.read(stream)
	return data


def close(actual, expected, tolerance=0.001):
	return abs(actual - expected) <= tolerance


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


def vehicle_point(raw_point):
	#rotcontrol rest rotation (z 180) times the engine +90 axis correction,
	#actor forward +y lands on the motorcycle scene forward -x
	return [
		PIVOT_SCENE[0] - raw_point[1],
		PIVOT_SCENE[1] + raw_point[0],
		PIVOT_SCENE[2] + raw_point[2],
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
			if interpolator.data and interpolator.data.num_rotation_keys:
				rotation = quaternion_matrix(
					interpolator.data.quaternion_keys[0].value)
			else:
				rotation = quaternion_matrix(interpolator.rotation)
			if interpolator.data and interpolator.data.translations.num_keys:
				value = interpolator.data.translations.keys[0].value
				candidate = [value.x, value.y, value.z]
			else:
				candidate = [
					interpolator.translation.x, interpolator.translation.y,
					interpolator.translation.z,
				]
			if all(math.isfinite(value) and abs(value) < 1e20 for value in candidate):
				translation = candidate
		if name == NON_ACCUM:
			parent_rotation = [
				[1.0, 0.0, 0.0], [0.0, 1.0, 0.0], [0.0, 0.0, 1.0]]
			parent_translation = [0.0, 0.0, 0.0]
		elif name in parents:
			parent_rotation, parent_translation = evaluate(parents[name])
		else:
			parent_rotation = [
				[1.0, 0.0, 0.0], [0.0, 1.0, 0.0], [0.0, 0.0, 1.0]]
			parent_translation = [0.0, 0.0, 0.0]
		world_rotation = matrix_multiply(parent_rotation, rotation)
		rotated = matrix_vector(parent_rotation, translation)
		world_translation = [
			parent_translation[index] + rotated[index] for index in range(3)]
		cache[name] = world_rotation, world_translation
		return cache[name]

	return evaluate


def check_structure(sequence, name, duration, expected_names):
	if sequence.name != name:
		raise RuntimeError(f"unexpected sequence name {sequence.name!r}")
	if sequence.cycle_type != NifFormat.CycleType.CYCLELOOP:
		raise RuntimeError(f"{name!r} must loop")
	if not close(sequence.start_time, 0.0) or not close(sequence.stop_time, duration):
		raise RuntimeError(f"{name!r} must span 0..{duration}")
	names = [link.get_node_name() for link in sequence.controlled_blocks]
	if names != expected_names or len(set(names)) != len(names):
		raise RuntimeError(f"{name!r} controls do not match the expected list")
	for forbidden in (b"Bip01", b"Camera1st", b"Camera3rd", b"Weapon"):
		if forbidden in names:
			raise RuntimeError(f"{name!r} contains forbidden control {forbidden!r}")
	for link in sequence.controlled_blocks:
		control = link.get_node_name()
		expected_priority = 0 if control == NON_ACCUM else 90
		if link.priority != expected_priority:
			raise RuntimeError(f"unexpected priority for {control!r}: {link.priority}")
		interpolator = link.interpolator
		if not isinstance(interpolator, NifFormat.NiTransformInterpolator):
			raise RuntimeError(f"unsupported interpolator for {control!r}")
		data = interpolator.data
		if not data or data.num_rotation_keys != 2:
			raise RuntimeError(f"{control!r} does not have two rotation keys")
		last = data.quaternion_keys[1].time
		if not close(data.quaternion_keys[0].time, 0.0) or last <= 0.0 or last > duration + 0.01:
			raise RuntimeError(f"unexpected rotation key times for {control!r}")
		for key in data.quaternion_keys:
			values = (key.value.w, key.value.x, key.value.y, key.value.z)
			length = math.sqrt(sum(value * value for value in values))
			if not all(math.isfinite(value) for value in values) or abs(length - 1.0) > 0.002:
				raise RuntimeError(f"{control!r} has an invalid rotation quaternion")
		if data.scales.num_keys:
			raise RuntimeError(f"{control!r} contains animated scale")
		if control == NON_ACCUM:
			if data.translations.num_keys:
				raise RuntimeError("NonAccum must carry its root height as the interpolator constant, not keys")
			t = link.interpolator.translation
			if (abs(t.x) > 0.01 or abs(t.y) > 0.01
				or not close(t.z, RIDER_ROOT_HEIGHT, 0.01)):
				raise RuntimeError("NonAccum root-height translation is invalid")
		elif data.translations.num_keys:
			raise RuntimeError(f"{control!r} contains animated translation")
		values = (
			interpolator.rotation.w, interpolator.rotation.x,
			interpolator.rotation.y, interpolator.rotation.z,
			interpolator.translation.x, interpolator.translation.y,
			interpolator.translation.z, interpolator.scale,
		)
		if not all(math.isfinite(value) for value in values):
			raise RuntimeError(f"{control!r} contains non-finite transforms")


def near(point, target, tolerance):
	return all(abs(value - wanted) <= tolerance for value, wanted in zip(point, target))


def check_pose(skeleton, sequence):
	pose = animation_pose(skeleton, sequence)
	points = {}
	for side in ("L", "R"):
		prefix = b"Bip01 " + side.encode("ascii")
		for joint, suffix in (
			("shoulder", b" UpperArm"), ("elbow", b" Forearm"), ("wrist", b" Hand"),
			("hip", b" Thigh"), ("knee", b" Calf"), ("ankle", b" Foot"),
			("toe", b" Toe0")):
			points[(side, joint)] = vehicle_point(pose(prefix + suffix)[1])
	pelvis = vehicle_point(pose(b"Bip01 Pelvis")[1])
	head = vehicle_point(pose(b"Bip01 Head")[1])
	if not near(pelvis, PELVIS_SCENE, 1.0):
		raise RuntimeError(f"pelvis is off the saddle anchor: {pelvis!r}")
	if not 95.0 <= head[2] <= 115.0:
		raise RuntimeError(f"head height is implausible: {head!r}")
	if head[0] > pelvis[0] - 4.0:
		raise RuntimeError(f"rider is not leaning to the bars: head={head!r}")
	for side in ("L", "R"):
		wrist = points[(side, "wrist")]
		if not near(wrist, WRIST_TARGETS[side], 2.5):
			raise RuntimeError(f"{side} wrist misses the grip: {wrist!r}")
		ankle = points[(side, "ankle")]
		if not near(ankle, ANKLE_TARGETS[side], 2.5):
			raise RuntimeError(f"{side} ankle misses the board: {ankle!r}")
		toe = points[(side, "toe")]
		if toe[0] >= ankle[0] or not 28.0 <= toe[2] <= 38.0:
			raise RuntimeError(f"{side} foot is not resting on the step: toe={toe!r}")
		#seated high with feet beneath, the bent knee sits forward of the ankle
		knee = points[(side, "knee")]
		if not (ankle[0] - 15.0 <= knee[0] <= pelvis[0] - 2.0
			and ankle[2] + 5.0 <= knee[2] <= pelvis[2] - 5.0):
			raise RuntimeError(f"{side} knee is not in a riding bend: {knee!r}")
		if abs(knee[1]) < 8.0:
			raise RuntimeError(f"{side} knee crosses the tank centre: {knee!r}")
		elbow = points[(side, "elbow")]
		if elbow[0] >= pelvis[0] or abs(elbow[1]) < 10.0:
			raise RuntimeError(f"{side} elbow is not reaching the bars: {elbow!r}")
	for joint in ("wrist", "ankle", "toe"):
		left = points[("L", joint)]
		right = points[("R", joint)]
		if (abs(left[0] - right[0]) > 1.5 or abs(left[1] + right[1]) > 1.5
			or abs(left[2] - right[2]) > 1.5):
			raise RuntimeError(f"{joint}s are not mirrored: L={left!r}, R={right!r}")
	return points


def check_arms(arms, body_sequence):
	if len(arms.roots) != 1 or not isinstance(
		arms.roots[0], NifFormat.NiControllerSequence):
		raise RuntimeError("arms KF must contain one NiControllerSequence")
	sequence = arms.roots[0]
	if sequence.name != ARMS_SEQUENCE:
		raise RuntimeError(f"unexpected arms sequence name {sequence.name!r}")
	if not close(sequence.start_time, 0.0) or not close(
		sequence.stop_time, ARMS_DURATION):
		raise RuntimeError("arms sequence must span 0..600")
	names = [link.get_node_name() for link in sequence.controlled_blocks]
	if set(names) != ARM_CONTROLS or len(names) != 6:
		raise RuntimeError("arms KF must contain exactly the six arm controls")
	body_links = {link.get_node_name(): link for link in body_sequence.controlled_blocks}
	for link in sequence.controlled_blocks:
		name = link.get_node_name()
		if link.priority != 90:
			raise RuntimeError(f"unexpected arms priority for {name!r}: {link.priority}")
		data = link.interpolator.data
		if not data or data.num_rotation_keys != 2:
			raise RuntimeError(f"arms control {name!r} does not have two rotation keys")
		if not close(data.quaternion_keys[0].time, 0.0) or not close(
			data.quaternion_keys[1].time, ARMS_DURATION):
			raise RuntimeError(f"unexpected arms key times for {name!r}")
		if data.translations.num_keys or data.scales.num_keys:
			raise RuntimeError(f"arms control {name!r} animates translation or scale")
		body_key = body_links[name].interpolator.data.quaternion_keys[0].value
		arms_key = data.quaternion_keys[0].value
		if any(abs(a - b) > 0.0001 for a, b in (
			(arms_key.w, body_key.w), (arms_key.x, body_key.x),
			(arms_key.y, body_key.y), (arms_key.z, body_key.z))):
			raise RuntimeError(f"arms rotation for {name!r} does not match the body pose")


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--kf", required=True)
	parser.add_argument("--arms", required=True)
	parser.add_argument("--template", required=True)
	parser.add_argument("--skeleton", required=True)
	args = parser.parse_args()

	animation = load_nif(args.kf)
	template = load_nif(args.template)
	skeleton = load_nif(args.skeleton)
	for data, label in ((animation, "body"), (load_nif(args.arms), "arms")):
		if data.version != 0x14020007:
			raise RuntimeError(f"unexpected {label} KF version {data.version:#x}")
	if len(animation.roots) != 1 or not isinstance(
		animation.roots[0], NifFormat.NiControllerSequence):
		raise RuntimeError("motorcycle KF must contain one NiControllerSequence")
	sequence = animation.roots[0]
	template_names = [link.get_node_name() for link in template.roots[0].controlled_blocks]
	if len(template_names) != 62 or b"Weapon" in template_names:
		raise RuntimeError("body template must carry 62 body controls and leave Weapon to the engine")
	check_structure(sequence, SEQUENCE, 600.0, template_names)
	check_pose(skeleton, sequence)
	check_arms(load_nif(args.arms), sequence)
	print("motorcycle rider KF validation passed")


if __name__ == "__main__":
	main()
