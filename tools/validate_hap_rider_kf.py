import argparse
import json
import math

from pyffi.formats.nif import NifFormat


NON_ACCUM = b"Bip01 NonAccum"
PELVIS = b"Bip01 Pelvis"
SAMPLE_FRACTIONS = (0.0, 0.25, 0.5, 0.75, 1.0)
#every vanilla actor KF carries the x-to-y wrapper on NonAccum, the engine renders
#Bip01 as identity, so the rider clips carry it too at full priority
WRAPPER_QUATERNION = (0.70710677, 0.0, 0.0, 0.70710677)
BONE_PRIORITY = 90


def load_nif(path):
	data = NifFormat.Data()
	with open(path, "rb") as stream:
		data.inspect(stream)
		stream.seek(0)
		data.read(stream)
	return data


def quaternion_matrix(quaternion):
	w, x, y, z = quaternion.w, quaternion.x, quaternion.y, quaternion.z
	return [
		[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
		[2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
		[2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)],
	]


def matrix_multiply(left, right):
	return [[sum(left[row][index] * right[index][column] for index in range(3))
		for column in range(3)] for row in range(3)]


def matrix_vector(matrix, vector):
	return [sum(matrix[row][index] * vector[index] for index in range(3))
		for row in range(3)]


def add(left, right):
	return [a + b for a, b in zip(left, right)]


def subtract(left, right):
	return [a - b for a, b in zip(left, right)]


def dot(left, right):
	return sum(a * b for a, b in zip(left, right))


def cross(left, right):
	return [
		left[1] * right[2] - left[2] * right[1],
		left[2] * right[0] - left[0] * right[2],
		left[0] * right[1] - left[1] * right[0],
	]


def normalize(vector):
	length = math.sqrt(dot(vector, vector))
	if length < 0.001:
		raise RuntimeError(f"cannot normalize rider axis {vector!r}")
	return [value / length for value in vector]


def nearest_key(keys, time):
	return min(keys, key=lambda key: abs(key.time - time))


def valid(values):
	return all(math.isfinite(value) and abs(value) < 1e20 for value in values)


def animation_pose(skeleton, sequence, time):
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
		#nif static transforms use row-vector matrix storage
		rotation = [list(row) for row in zip(*node.rotation.as_list())]
		translation = [node.translation.x, node.translation.y, node.translation.z]
		link = links.get(name)
		if link:
			interpolator = link.interpolator
			data = interpolator.data
			#poses are compared in the frame below the wrapper, NonAccum's own
			#rotation is checked against the wrapper separately
			if name == NON_ACCUM:
				pass
			elif data and data.num_rotation_keys:
				rotation = quaternion_matrix(nearest_key(data.quaternion_keys, time).value)
			else:
				values = (interpolator.rotation.w, interpolator.rotation.x,
					interpolator.rotation.y, interpolator.rotation.z)
				if valid(values):
					rotation = quaternion_matrix(interpolator.rotation)
			if data and data.translations.num_keys:
				value = nearest_key(data.translations.keys, time).value
				candidate = [value.x, value.y, value.z]
			else:
				candidate = [interpolator.translation.x, interpolator.translation.y,
					interpolator.translation.z]
			if valid(candidate):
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
		world_translation = add(parent_translation, matrix_vector(parent_rotation, translation))
		cache[name] = world_rotation, world_translation
		return cache[name]

	return evaluate


def wrapper_error_degrees(rotation):
	values = (rotation.w, rotation.x, rotation.y, rotation.z)
	if not valid(values):
		return 180.0
	length = math.sqrt(sum(value * value for value in values))
	if abs(length - 1.0) > 0.001:
		return 180.0
	dot = abs(sum(a * b / length for a, b in zip(values, WRAPPER_QUATERNION)))
	return math.degrees(2.0 * math.acos(min(1.0, dot)))


def endpoint_angle(data):
	first = data.quaternion_keys[0].value
	last = data.quaternion_keys[-1].value
	dot = abs(first.w * last.w + first.x * last.x + first.y * last.y + first.z * last.z)
	return math.degrees(2.0 * math.acos(min(1.0, dot)))


def angle_degrees(first, second):
	return math.degrees(math.acos(max(-1.0, min(1.0, dot(first, second)))))


def signed_heading_degrees(first, second, up):
	first = normalize(subtract(first, [value * dot(first, up) for value in up]))
	second = normalize(subtract(second, [value * dot(second, up) for value in up]))
	return math.degrees(math.atan2(dot(cross(first, second), up), dot(first, second)))


def rider_axes(points, pelvis_name, head_name, left_arm_name, right_arm_name):
	pelvis = points[pelvis_name]
	up = normalize(subtract(points[head_name], pelvis))
	left = subtract(points[left_arm_name], points[right_arm_name])
	left = normalize(subtract(left, [value * dot(left, up) for value in up]))
	return normalize(cross(left, up)), up


def validate_source_parity(skeleton, sequence, source_path,
		pose_axis_tolerance=2.0, heading_tolerance=2.0,
		minimum_forward_dot=0.5, require_seated_chain=True,
		limb_tolerance=10.0, require_forward_ergonomics=True, all_source_frames=False):
	with open(source_path, encoding="utf-8") as stream:
		source = json.load(stream)
	if source.get("schema") != "hap-fnv-matrix-animation-v1":
		raise RuntimeError("unexpected HAP rider source schema")
	frames = source.get("frames", ())
	if len(frames) < 2:
		raise RuntimeError("HAP rider source has too few frames")
	if abs(float(source["length"]) - sequence.stop_time) > 0.002:
		raise RuntimeError("HAP rider source and KF durations differ")

	source_names = {
		"pelvis": "R_Pelvis",
		"head": "R_Head",
		"left_arm": "R_L UpperArm",
		"right_arm": "R_R UpperArm",
		"left_knee": "R_L Calf",
		"right_knee": "R_R Calf",
		"left_ankle": "R_L Foot",
		"right_ankle": "R_R Foot",
		"left_toe": "R_L Toe0",
		"right_toe": "R_R Toe0",
		"left_hand": "R_L Hand",
		"right_hand": "R_R Hand",
	}
	target_names = {
		"non_accum": NON_ACCUM,
		"pelvis": PELVIS,
		"head": b"Bip01 Head",
		"left_arm": b"Bip01 L UpperArm",
		"right_arm": b"Bip01 R UpperArm",
		"left_knee": b"Bip01 L Calf",
		"right_knee": b"Bip01 R Calf",
		"left_ankle": b"Bip01 L Foot",
		"right_ankle": b"Bip01 R Foot",
		"left_toe": b"Bip01 L Toe0",
		"right_toe": b"Bip01 R Toe0",
		"left_hand": b"Bip01 L Hand",
		"right_hand": b"Bip01 R Hand",
	}

	def source_points(pose):
		points = {}
		for label, name in source_names.items():
			matrix = pose[name]
			#match build_hap_rider_spike's Unity handedness reflection
			points[label] = [float(matrix[0][3]), float(matrix[1][3]),
				-float(matrix[2][3])]
		return points

	rest = source_points(source["rest"])
	rest_forward, rest_up = rider_axes(
		rest, "pelvis", "head", "left_arm", "right_arm")
	rest_left = normalize(cross(rest_up, rest_forward))

	class StaticSequence:
		controlled_blocks = ()

	rest_evaluate = animation_pose(skeleton, StaticSequence(), 0.0)
	target_rest = {
		label: rest_evaluate(name)[1]
		for label, name in target_names.items()
		if label != "non_accum"
	}
	target_rest_forward, target_rest_up = rider_axes(
		target_rest, "pelvis", "head", "left_arm", "right_arm")
	target_rest_left = normalize(cross(target_rest_up, target_rest_forward))
	maximum_facing_error = 0.0
	minimum_signed_heading_error = 0.0
	maximum_signed_heading_error = 0.0
	minimum_forward = 1.0
	maximum_limb_error = 0.0
	fractions = (index / (len(frames) - 1) for index in range(len(frames))) \
		if all_source_frames else SAMPLE_FRACTIONS
	for fraction in fractions:
		frame = frames[round((len(frames) - 1) * fraction)]
		source_pose = source_points(frame)
		source_forward, source_up = rider_axes(
			source_pose, "pelvis", "head", "left_arm", "right_arm")
		evaluate = animation_pose(skeleton, sequence, sequence.stop_time * fraction)
		target_pose = {label: evaluate(name)[1] for label, name in target_names.items()}
		target_forward, target_up = rider_axes(
			target_pose, "pelvis", "head", "left_arm", "right_arm")
		source_left = normalize(cross(source_up, source_forward))
		target_left = normalize(cross(target_up, target_forward))
		source_components = (
			dot(source_forward, rest_forward),
			dot(source_forward, rest_left),
			dot(source_forward, rest_up),
		)
		expected_forward = normalize([
			source_components[0] * target_rest_forward[axis]
				+ source_components[1] * target_rest_left[axis]
				+ source_components[2] * target_rest_up[axis]
			for axis in range(3)
		])
		facing_error = angle_degrees(target_forward, expected_forward)
		maximum_facing_error = max(maximum_facing_error, facing_error)
		heading_error = signed_heading_degrees(
			expected_forward, target_forward, target_rest_up)
		minimum_signed_heading_error = min(minimum_signed_heading_error, heading_error)
		maximum_signed_heading_error = max(maximum_signed_heading_error, heading_error)
		mounted_forward = dot(target_forward, target_rest_forward)
		minimum_forward = min(minimum_forward, mounted_forward)
		if abs(heading_error) > heading_tolerance:
			raise RuntimeError(
				f"rider heading differs from authored source at {fraction:.2f}: "
				f"error={heading_error:.3f} degrees")
		if facing_error > pose_axis_tolerance:
			raise RuntimeError(
				f"rider pose axis differs from authored source at {fraction:.2f}: "
				f"error={facing_error:.3f}, expected={expected_forward!r}, "
				f"target={target_forward!r}")
		#the source may deliberately twist in the saddle, but a conversion-wide
		#90/180-degree error must never pass as authored motion
		if require_forward_ergonomics and mounted_forward < minimum_forward_dot:
			raise RuntimeError(
				f"rider no longer faces the mounted forward hemisphere at {fraction:.2f}: "
				f"forward={target_forward!r}")

		pelvis = target_pose["pelvis"]
		anchor_delta = subtract(pelvis, target_pose["non_accum"])
		anchor_horizontal = math.sqrt(anchor_delta[0] * anchor_delta[0]
			+ anchor_delta[1] * anchor_delta[1])
		if anchor_horizontal > 0.8 or abs(anchor_delta[2]) > 1.25:
			raise RuntimeError(f"pelvis is not anchored to the saddle: {pelvis!r}")
		target_height = math.sqrt(dot(
			subtract(target_pose["head"], pelvis),
			subtract(target_pose["head"], pelvis)))
		source_height = math.sqrt(dot(
			subtract(source_pose["head"], source_pose["pelvis"]),
			subtract(source_pose["head"], source_pose["pelvis"])))

		def target_forward_distance(label):
			return dot(subtract(target_pose[label], pelvis), target_forward)

		def target_height_distance(label):
			return dot(subtract(target_pose[label], pelvis), target_up)

		def source_forward_distance(label):
			return dot(subtract(source_pose[label], source_pose["pelvis"]), source_forward)

		for side in ("left", "right"):
			knee = target_forward_distance(side + "_knee")
			ankle = target_forward_distance(side + "_ankle")
			toe = target_forward_distance(side + "_toe")
			if require_seated_chain and (knee < 5.0 or ankle <= 0.0 or toe <= 0.0):
				raise RuntimeError(
					f"{side} leg does not retain a forward seated chain at {fraction:.2f}")
			knee_height = target_height_distance(side + "_knee")
			ankle_height = target_height_distance(side + "_ankle")
			if require_seated_chain \
					and not (knee_height < -5.0 and ankle_height < knee_height - 5.0):
				raise RuntimeError(
					f"{side} leg is not a seated chain at {fraction:.2f}")
			hand = target_forward_distance(side + "_hand")
			source_hand = source_forward_distance(side + "_hand")
			if require_forward_ergonomics \
					and hand < 2.0 and source_hand > source_height * 0.06:
				raise RuntimeError(
					f"{side} hand falls behind without matching authored motion at {fraction:.2f}")
			if require_forward_ergonomics and hand < -target_height * 0.10:
				raise RuntimeError(
					f"{side} hand deviates excessively behind the rider at {fraction:.2f}")
			if not require_seated_chain:
				for joint in ("knee", "ankle", "toe"):
					label = side + "_" + joint
					source_delta = normalize(subtract(source_pose[label], source_pose["pelvis"]))
					components = (
						dot(source_delta, source_forward),
						dot(source_delta, source_left),
						dot(source_delta, source_up),
					)
					expected = normalize([
						components[0] * target_forward[axis]
							+ components[1] * target_left[axis]
							+ components[2] * target_up[axis]
						for axis in range(3)
					])
					actual = normalize(subtract(target_pose[label], pelvis))
					error = angle_degrees(actual, expected)
					maximum_limb_error = max(maximum_limb_error, error)
					if error > limb_tolerance:
						raise RuntimeError(
							f"{label} differs from authored source at {fraction:.2f}: "
							f"error={error:.3f}")
	print(f"HAP rider source parity passed: max pose-axis error "
		f"{maximum_facing_error:.3f} degrees, signed heading error "
		f"{minimum_signed_heading_error:.3f}..{maximum_signed_heading_error:.3f} degrees, "
		f"minimum forward dot {minimum_forward:.3f}, "
		f"maximum limb error {maximum_limb_error:.3f} degrees")
	return {
		"maximum_pose_axis_error_degrees": maximum_facing_error,
		"minimum_signed_heading_error_degrees": minimum_signed_heading_error,
		"maximum_signed_heading_error_degrees": maximum_signed_heading_error,
		"maximum_absolute_heading_error_degrees": max(
			abs(minimum_signed_heading_error), abs(maximum_signed_heading_error)),
		"minimum_mounted_forward_dot": minimum_forward,
		"maximum_limb_error_degrees": maximum_limb_error,
	}


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--kf", required=True)
	parser.add_argument("--skeleton", required=True)
	parser.add_argument("--source-json")
	parser.add_argument("--cycle-type", choices=("loop", "clamp"), default="loop")
	parser.add_argument("--expected-duration", type=float)
	parser.add_argument("--source-pose-axis-tolerance", type=float, default=2.0)
	parser.add_argument("--source-heading-tolerance", type=float, default=2.0)
	parser.add_argument("--minimum-forward-dot", type=float, default=0.5)
	parser.add_argument("--authored-leg-chain", action="store_true")
	parser.add_argument("--authored-upper-body", action="store_true")
	parser.add_argument("--limb-tolerance", type=float, default=10.0)
	parser.add_argument("--all-source-frames", action="store_true")
	args = parser.parse_args()
	animation = load_nif(args.kf)
	skeleton = load_nif(args.skeleton)
	if len(animation.roots) != 1 or not isinstance(
		animation.roots[0], NifFormat.NiControllerSequence):
		raise RuntimeError("HAP rider KF must contain one NiControllerSequence")
	sequence = animation.roots[0]
	expected_cycle = (NifFormat.CycleType.CYCLELOOP if args.cycle_type == "loop"
		else NifFormat.CycleType.CYCLECLAMP)
	if sequence.cycle_type != expected_cycle:
		raise RuntimeError(f"HAP rider sequence must {args.cycle_type}")
	if args.expected_duration is not None \
			and abs(sequence.stop_time - args.expected_duration) > 0.002:
		raise RuntimeError("HAP rider sequence has the wrong duration")
	if len(sequence.controlled_blocks) != 53:
		raise RuntimeError(f"expected 53 HAP rider controls, found {len(sequence.controlled_blocks)}")
	links = {link.get_node_name(): link for link in sequence.controlled_blocks}
	if len(links) != len(sequence.controlled_blocks):
		raise RuntimeError("HAP rider controls contain duplicate node names")
	for name, link in links.items():
		if link.priority != BONE_PRIORITY:
			raise RuntimeError(f"unexpected priority for {name!r}: {link.priority}")
		data = link.interpolator.data
		if name == NON_ACCUM:
			if data and data.translations.num_keys:
				raise RuntimeError("Bip01 NonAccum retains translation keys")
			if data and data.num_rotation_keys:
				raise RuntimeError("Bip01 NonAccum retains rotation keys")
			if data and data.scales.num_keys:
				raise RuntimeError("Bip01 NonAccum retains scale keys")
			translation = link.interpolator.translation
			translation_values = (translation.x, translation.y, translation.z)
			if not valid(translation_values) or any(
				abs(value) > 0.001 for value in translation_values):
				raise RuntimeError("Bip01 NonAccum retains base translation")
			if wrapper_error_degrees(link.interpolator.rotation) > 0.1:
				raise RuntimeError("Bip01 NonAccum is not the x-to-y wrapper")
			if not math.isfinite(link.interpolator.scale) \
				or abs(link.interpolator.scale - 1.0) > 0.0001:
				raise RuntimeError("Bip01 NonAccum scale is not one")
			continue
		if not data or not data.num_rotation_keys:
			raise RuntimeError(f"missing rotation track for {name!r}")
		if abs(data.quaternion_keys[0].time - sequence.start_time) > 0.001:
			raise RuntimeError(f"rotation track starts late for {name!r}")
		if abs(data.quaternion_keys[-1].time - sequence.stop_time) > 0.001:
			raise RuntimeError(f"rotation track ends early for {name!r}")
		if args.cycle_type == "loop" and endpoint_angle(data) > 0.1:
			raise RuntimeError(f"rotation loop has a visible seam for {name!r}")

	if args.source_json:
		validate_source_parity(skeleton, sequence, args.source_json,
			args.source_pose_axis_tolerance, args.source_heading_tolerance,
			args.minimum_forward_dot, not args.authored_leg_chain,
			args.limb_tolerance, not args.authored_upper_body, args.all_source_frames)
		return

	pose = animation_pose(skeleton, sequence, sequence.stop_time * 0.5)
	points = {name: pose(name)[1] for name in (
		NON_ACCUM, PELVIS,
		b"Bip01 Head", b"Bip01 L UpperArm", b"Bip01 R UpperArm",
		b"Bip01 L Calf", b"Bip01 L Foot", b"Bip01 L Toe0", b"Bip01 L Hand",
		b"Bip01 R Calf", b"Bip01 R Foot", b"Bip01 R Toe0", b"Bip01 R Hand",
	)}
	pelvis = points[PELVIS]
	anchor_delta = subtract(pelvis, points[NON_ACCUM])
	anchor_distance = math.sqrt(dot(anchor_delta, anchor_delta))
	up = normalize(subtract(points[b"Bip01 Head"], pelvis))
	left = subtract(points[b"Bip01 L UpperArm"], points[b"Bip01 R UpperArm"])
	left = normalize(subtract(left, [value * dot(left, up) for value in up]))
	forward = normalize(cross(left, up))
	anchor_height = anchor_delta[2]
	if anchor_distance > 0.8 or abs(anchor_height) > 0.1:
		raise RuntimeError(f"pelvis is not anchored to the saddle: {pelvis!r}")

	def forward_distance(point):
		return dot(subtract(point, pelvis), forward)

	def height(point):
		return dot(subtract(point, pelvis), up)

	for side in ("L", "R"):
		knee = points[f"Bip01 {side} Calf".encode()]
		ankle = points[f"Bip01 {side} Foot".encode()]
		toe = points[f"Bip01 {side} Toe0".encode()]
		hand = points[f"Bip01 {side} Hand".encode()]
		if forward_distance(knee) < 5.0:
			raise RuntimeError(f"{side} thigh folds behind the rider: pelvis={pelvis!r}, knee={knee!r}")
		if forward_distance(ankle) <= 0.0 or forward_distance(toe) <= 0.0:
			raise RuntimeError(f"{side} foot chain does not face forward: ankle={ankle!r}, toe={toe!r}")
		if forward_distance(hand) < 2.0:
			raise RuntimeError(f"{side} hand falls behind the rider: pelvis={pelvis!r}, hand={hand!r}")
		if not (height(knee) < -5.0 and height(ankle) < height(knee) - 5.0):
			raise RuntimeError(f"{side} leg is not a seated chain: pelvis={pelvis!r}, knee={knee!r}, ankle={ankle!r}")
	print(f"HAP rider pose validation passed: pelvis height {anchor_height:.3f}, "
		f"knees forward {forward_distance(points[b'Bip01 L Calf']):.3f}/"
		f"{forward_distance(points[b'Bip01 R Calf']):.3f}, hands forward "
		f"{forward_distance(points[b'Bip01 L Hand']):.3f}/"
		f"{forward_distance(points[b'Bip01 R Hand']):.3f}")


if __name__ == "__main__":
	main()
