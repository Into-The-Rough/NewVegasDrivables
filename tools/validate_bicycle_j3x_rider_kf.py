import argparse
import math

from pyffi.formats.nif import NifFormat


SEQUENCE = b"SpecialIdle_DrvBicycleRider"
ARMS_SEQUENCE = b"SpecialIdle_DrvBicycleHandlebars"
NON_ACCUM = b"Bip01 NonAccum"
IDLE_DURATION = 2.0
ARMS_DURATION = 600.0
NONACCUM_HEIGHT = 80.0
ANCHOR = [-26.0, 0.0, -8.0]	#RotControl origin + rz90(0, -26, -8), pose fwd +y = model +x
CRANK = [-8.4804, 0.0, 20.0797]
CRANK_ARM = 13.36
PEDAL_SIDE = 7.0
SADDLE_TOP = 68.03
ARM_CONTROLS = {
	b"Bip01 L UpperArm", b"Bip01 L Forearm", b"Bip01 L Hand",
	b"Bip01 R UpperArm", b"Bip01 R Forearm", b"Bip01 R Hand",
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


def quat_matrix(w, x, y, z):
	return [
		[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
		[2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
		[2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)],
	]


def transpose(matrix):
	return [[matrix[col][row] for col in range(3)] for row in range(3)]


def matrix_multiply(left, right):
	return [[sum(left[row][index] * right[index][column] for index in range(3))
		for column in range(3)] for row in range(3)]


def matrix_vector(matrix, vector):
	return [sum(matrix[row][index] * vector[index] for index in range(3))
		for row in range(3)]


def add(left, right):
	return [a + b for a, b in zip(left, right)]


def model_point(pose_point):
	#engine pose space fwd +y and left -x map to bicycle model fwd +x and left +y
	return [pose_point[1] + ANCHOR[0], -pose_point[0] + ANCHOR[1], pose_point[2] + ANCHOR[2]]


def skeleton_graph(skeleton):
	nodes, parents = {}, {}
	for block in skeleton.get_global_iterator():
		if isinstance(block, NifFormat.NiAVObject) and block.name:
			nodes[block.name] = block
	for parent in nodes.values():
		if not isinstance(parent, NifFormat.NiNode):
			continue
		for child in parent.children:
			if child:
				parents[child.name] = parent.name
	return nodes, parents


def animation_pose(skeleton, sequence):
	nodes, parents = skeleton_graph(skeleton)
	link_map = {link.get_node_name(): link for link in sequence.controlled_blocks}
	cache = {}

	def evaluate(name):
		if name in cache:
			return cache[name]
		node = nodes[name]
		#nif matrices store the row-vector convention, world position needs the transpose
		rotation = transpose([list(row) for row in node.rotation.as_list()])
		translation = [node.translation.x, node.translation.y, node.translation.z]
		if name in link_map:
			interpolator = link_map[name].interpolator
			data = interpolator.data
			if not data or data.num_rotation_keys < 1:
				raise RuntimeError(f"missing rotation keys for {name!r}")
			key = data.quaternion_keys[0].value
			rotation = quat_matrix(key.w, key.x, key.y, key.z)
			if data.translations.num_keys:
				value = data.translations.keys[0].value
				translation = [value.x, value.y, value.z]
			elif name == NON_ACCUM:
				value = interpolator.translation
				translation = [value.x, value.y, value.z]
		if name == NON_ACCUM:
			parent_rotation = [[1.0, 0.0, 0.0], [0.0, 1.0, 0.0], [0.0, 0.0, 1.0]]
			parent_translation = [0.0, 0.0, 0.0]
		elif name in parents:
			parent_rotation, parent_translation = evaluate(parents[name])
		else:
			parent_rotation = [[1.0, 0.0, 0.0], [0.0, 1.0, 0.0], [0.0, 0.0, 1.0]]
			parent_translation = [0.0, 0.0, 0.0]
		world_rotation = matrix_multiply(parent_rotation, rotation)
		world_translation = add(
			parent_translation, matrix_vector(parent_rotation, translation))
		cache[name] = world_rotation, world_translation
		return cache[name]

	return evaluate


def grip_positions(bicycle_skeleton):
	nodes, parents = skeleton_graph(bicycle_skeleton)
	def model(name):
		chain = []
		current = name
		while current in nodes:
			chain.append(current)
			current = parents.get(current)
		rotation = [[1.0, 0.0, 0.0], [0.0, 1.0, 0.0], [0.0, 0.0, 1.0]]
		translation = [0.0, 0.0, 0.0]
		for node_name in reversed(chain):
			block = nodes[node_name]
			if node_name == b"Base":
				continue	#base holds the actor axis conversion, grips are wanted in model space
			local = transpose([list(row) for row in block.rotation.as_list()])
			translation = add(translation, matrix_vector(
				rotation, [block.translation.x, block.translation.y, block.translation.z]))
			rotation = matrix_multiply(rotation, local)
		return translation
	return {"L": model(b"BicycleGripL"), "R": model(b"BicycleGripR")}


def within(point, centre, tolerance):
	return all(abs(a - b) <= t for a, b, t in zip(point, centre, tolerance))


def check_body(animation, template, skeleton, grips):
	if animation.version != 0x14020007:
		raise RuntimeError(f"unexpected KF version {animation.version:#x}")
	if len(animation.roots) != 1 or not isinstance(
		animation.roots[0], NifFormat.NiControllerSequence):
		raise RuntimeError("bicycle rider KF must contain one NiControllerSequence")
	sequence = animation.roots[0]
	if sequence.name != SEQUENCE:
		raise RuntimeError(f"unexpected sequence name {sequence.name!r}")
	if sequence.cycle_type != NifFormat.CycleType.CYCLELOOP:
		raise RuntimeError("bicycle rider sequence must loop")
	if not close(sequence.start_time, 0.0) or not close(sequence.stop_time, 600.0):
		raise RuntimeError("bicycle rider sequence must span 0..600")

	names = [link.get_node_name() for link in sequence.controlled_blocks]
	template_names = [link.get_node_name() for link in template.roots[0].controlled_blocks]
	if names != template_names or len(names) != 62 or len(set(names)) != len(names):
		raise RuntimeError("bicycle rider controls do not match the 62-control body template")
	for forbidden in (b"Bip01", b"Camera1st", b"Camera3rd", b"Weapon"):
		if forbidden in names:
			raise RuntimeError(f"bicycle rider KF contains forbidden control {forbidden!r}")

	for link in sequence.controlled_blocks:
		name = link.get_node_name()
		expected_priority = 0 if name == NON_ACCUM else 90
		if link.priority != expected_priority:
			raise RuntimeError(f"unexpected priority for {name!r}: {link.priority}")
		interpolator = link.interpolator
		if not isinstance(interpolator, NifFormat.NiTransformInterpolator):
			raise RuntimeError(f"unsupported interpolator for {name!r}")
		data = interpolator.data
		if not data or data.num_rotation_keys != 2:
			raise RuntimeError(f"{name!r} does not have two rotation keys")
		if not close(data.quaternion_keys[0].time, 0.0) or not close(
			data.quaternion_keys[1].time, IDLE_DURATION) and not close(
			data.quaternion_keys[1].time, 600.0):
			raise RuntimeError(f"unexpected rotation key times for {name!r}")
		if data.scales.num_keys:
			raise RuntimeError(f"{name!r} contains animated scale")
		if name == NON_ACCUM:
			if data.translations.num_keys:
				raise RuntimeError("NonAccum must carry its seat height as the interpolator constant, not keys")
			t = interpolator.translation
			if (abs(t.x) > 0.01 or abs(t.y) > 0.01
				or not close(t.z, NONACCUM_HEIGHT, 0.01)):
				raise RuntimeError("NonAccum seat-height translation is invalid")
		elif data.translations.num_keys:
			raise RuntimeError(f"{name!r} contains animated translation")
		values = [interpolator.rotation.w, interpolator.rotation.x,
			interpolator.rotation.y, interpolator.rotation.z,
			interpolator.translation.x, interpolator.translation.y,
			interpolator.translation.z, interpolator.scale]
		for key in data.quaternion_keys:
			values += [key.value.w, key.value.x, key.value.y, key.value.z]
		if not all(math.isfinite(value) for value in values):
			raise RuntimeError(f"{name!r} contains non-finite transforms")

	pose = animation_pose(skeleton, sequence)
	points = {}
	for name in (b"Bip01 NonAccum", b"Bip01 Pelvis", b"Bip01 Head",
		b"Bip01 L Hand", b"Bip01 R Hand", b"Bip01 L Calf", b"Bip01 R Calf",
		b"Bip01 L Foot", b"Bip01 R Foot", b"Bip01 L Toe0", b"Bip01 R Toe0"):
		points[name] = model_point(pose(name)[1])

	pelvis = points[b"Bip01 Pelvis"]
	if not within(pelvis, [-26.0, 0.0, NONACCUM_HEIGHT + ANCHOR[2]], (1.0, 1.0, 1.0)):
		raise RuntimeError(f"pelvis is off the saddle: {pelvis!r}")
	if pelvis[2] - SADDLE_TOP < 1.0 or pelvis[2] - SADDLE_TOP > 9.0:
		raise RuntimeError(f"pelvis height vs saddle top is implausible: {pelvis!r}")
	head = points[b"Bip01 Head"]
	if not (100.0 <= head[2] <= 128.0 and -32.0 <= head[0] <= 4.0 and abs(head[1]) < 4.0):
		raise RuntimeError(f"head is not in a seated riding position: {head!r}")

	hand_tuning = [0.0, 0.0, 17.0]	#in-game seat calibration offset baked into the wrist targets
	for side in ("L", "R"):
		grip = [a + b for a, b in zip(grips[side], hand_tuning)]
		hand = points[b"Bip01 " + side.encode() + b" Hand"]
		delta = [abs(a - b) for a, b in zip(hand, grip)]
		if max(delta) > 6.0:
			raise RuntimeError(f"{side} hand is not at its grip: hand={hand!r} grip={grip!r}")
		if (hand[1] > 0) != (grip[1] > 0):
			raise RuntimeError(f"{side} hand crossed the frame centre: {hand!r}")
		sign = 1.0 if side == "L" else -1.0
		spindle = [CRANK[0] + sign * CRANK_ARM, sign * PEDAL_SIDE, CRANK[2]]
		toe = points[b"Bip01 " + side.encode() + b" Toe0"]
		if not within(toe, [spindle[0] + 1.0, spindle[1], spindle[2] + 2.0], (6.0, 3.5, 4.0)):
			raise RuntimeError(f"{side} ball is not on its pedal: toe={toe!r} spindle={spindle!r}")
		foot = points[b"Bip01 " + side.encode() + b" Foot"]
		if not (2.0 <= foot[2] - spindle[2] <= 12.0):
			raise RuntimeError(f"{side} ankle height over the pedal is wrong: {foot!r}")
		knee = points[b"Bip01 " + side.encode() + b" Calf"]
		if not (foot[2] + 8.0 <= knee[2] <= pelvis[2] + 2.0):
			raise RuntimeError(f"{side} knee is not in a seated bend: knee={knee!r}")
		if knee[1] * sign <= 1.0:
			raise RuntimeError(f"{side} knee crossed the frame centre: {knee!r}")
	return {link.get_node_name(): link for link in sequence.controlled_blocks}


def check_arms(arms, body_links):
	if len(arms.roots) != 1 or not isinstance(arms.roots[0], NifFormat.NiControllerSequence):
		raise RuntimeError("arms KF must contain one NiControllerSequence")
	sequence = arms.roots[0]
	if sequence.name != ARMS_SEQUENCE:
		raise RuntimeError(f"unexpected arms sequence name {sequence.name!r}")
	if sequence.cycle_type != NifFormat.CycleType.CYCLELOOP:
		raise RuntimeError("arms sequence must loop")
	if not close(sequence.start_time, 0.0) or not close(sequence.stop_time, ARMS_DURATION):
		raise RuntimeError("arms sequence must span 0..600")
	names = {link.get_node_name() for link in sequence.controlled_blocks}
	if names != ARM_CONTROLS:
		raise RuntimeError(f"arms KF controls are wrong: {sorted(names)!r}")
	for link in sequence.controlled_blocks:
		if link.priority != 90:
			raise RuntimeError(f"arms priority must be 90 for {link.get_node_name()!r}")
		data = link.interpolator.data
		if not data or data.num_rotation_keys != 2:
			raise RuntimeError("arms controls need two rotation keys")
		if not close(data.quaternion_keys[0].time, 0.0) or not close(
			data.quaternion_keys[1].time, ARMS_DURATION):
			raise RuntimeError("arms rotation key times are wrong")
		if data.translations.num_keys or data.scales.num_keys:
			raise RuntimeError("arms controls must be rotation only")
		body_key = body_links[link.get_node_name()].interpolator.data.quaternion_keys[0].value
		arm_key = data.quaternion_keys[0].value
		dot = (body_key.w * arm_key.w + body_key.x * arm_key.x
			+ body_key.y * arm_key.y + body_key.z * arm_key.z)
		if abs(dot) < 0.999:
			raise RuntimeError(
				f"arms rotation diverges from the body pose for {link.get_node_name()!r}")


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--kf", required=True)
	parser.add_argument("--arms", required=True)
	parser.add_argument("--template", required=True)
	parser.add_argument("--skeleton", required=True)
	parser.add_argument("--bicycle-skeleton", required=True)
	args = parser.parse_args()

	grips = grip_positions(load_nif(args.bicycle_skeleton))
	for side, expected in (("L", [-7.207294, 14.347306, 74.881668]),
		("R", [-7.207295, -14.347305, 74.881668])):
		if not within(grips[side], expected, (0.05, 0.05, 0.05)):
			raise RuntimeError(f"grip {side} moved in the bicycle skeleton: {grips[side]!r}")

	body_links = check_body(load_nif(args.kf), load_nif(args.template),
		load_nif(args.skeleton), grips)
	check_arms(load_nif(args.arms), body_links)
	print("bicycle rider KF validation passed")


if __name__ == "__main__":
	main()
