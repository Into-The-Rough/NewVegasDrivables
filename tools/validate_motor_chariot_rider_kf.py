import argparse
import json
import math

from pyffi.formats.nif import NifFormat

from validate_motorcycle_rider_kf import animation_pose, load_nif


SEQUENCE = b"SpecialIdle_DrvChariotRider"
VARIANT_SUFFIX = {"": b"", "left": b"Left", "right": b"Right"}
NON_ACCUM = b"Bip01 NonAccum"
IDLE_DURATION = 600.0
ENGINE_BIND_OFFSET = 24.0


def close(actual, expected, tolerance=0.001):
	return abs(actual - expected) <= tolerance


def node(data, name):
	encoded = name.encode("ascii")
	return next((block for block in data.get_global_iterator()
		if isinstance(block, NifFormat.NiAVObject) and block.name == encoded), None)


def point(block):
	return [block.translation.x, block.translation.y, block.translation.z]


def sub(a, b):
	return [x - y for x, y in zip(a, b)]


def dot(a, b):
	return sum(x * y for x, y in zip(a, b))


def length(a):
	return math.sqrt(dot(a, a))


def check_structure(sequence, expected_names, root_height):
	if sequence.name != SEQUENCE:
		raise RuntimeError(f"unexpected sequence name {sequence.name!r}")
	if sequence.cycle_type != NifFormat.CycleType.CYCLELOOP:
		raise RuntimeError("chariot rider idle must loop")
	if not close(sequence.start_time, 0.0) or not close(sequence.stop_time, 600.0):
		raise RuntimeError("chariot rider idle must span 0..600")
	names = [link.get_node_name() for link in sequence.controlled_blocks]
	if names != expected_names or len(set(names)) != len(names):
		raise RuntimeError("chariot rider controls do not match the body template")
	for forbidden in (b"Bip01", b"Camera1st", b"Camera3rd", b"Weapon"):
		if forbidden in names:
			raise RuntimeError(f"chariot rider contains forbidden control {forbidden!r}")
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
		if not close(data.quaternion_keys[0].time, 0.0) \
				or not close(data.quaternion_keys[1].time, IDLE_DURATION):
			raise RuntimeError(f"unexpected rotation key times for {name!r}")
		first = data.quaternion_keys[0].value
		last = data.quaternion_keys[1].value
		for quaternion in (first, last):
			values = (quaternion.w, quaternion.x, quaternion.y, quaternion.z)
			norm = math.sqrt(sum(value * value for value in values))
			if not all(math.isfinite(value) for value in values) or abs(norm - 1.0) > 0.002:
				raise RuntimeError(f"{name!r} has an invalid rotation quaternion")
		if any(abs(a - b) > 0.0001 for a, b in (
				(first.w, last.w), (first.x, last.x),
				(first.y, last.y), (first.z, last.z))):
			raise RuntimeError(f"{name!r} does not hold the same pose across the loop")
		if data.translations.num_keys or data.scales.num_keys:
			raise RuntimeError(f"{name!r} animates translation or scale")
		if name == NON_ACCUM:
			translation = interpolator.translation
			if abs(translation.x) > 0.01 or abs(translation.y) > 0.01 \
					or not close(translation.z, root_height, 0.01):
				raise RuntimeError("chariot rider root translation does not match ChariotPelvis")


def check_pose(player_skeleton, sequence, chariot_skeleton, report_targets):
	target_nodes = {name: node(chariot_skeleton, name) for name in (
		"ChariotPelvis", "ChariotGripL", "ChariotGripR", "ChariotFootL", "ChariotFootR")}
	if any(value is None for value in target_nodes.values()):
		raise RuntimeError("chariot skeleton is missing rider target nodes")
	targets = {name: point(value) for name, value in target_nodes.items()}
	if report_targets:
		#a steer-pull variant moves the hands off the skeleton's rest grips
		for name, key in (("ChariotPelvis", "pelvis"), ("ChariotGripL", "grip_l"),
				("ChariotGripR", "grip_r"), ("ChariotFootL", "foot_l"), ("ChariotFootR", "foot_r")):
			targets[name] = list(report_targets[key])
	pose = animation_pose(player_skeleton, sequence)
	raw = lambda name: pose(name)[1]
	#the kf's own feet and hips give its forward and left axes, the same reading the
	#builder used, so vehicle offsets compare without assuming the template facing
	forward = [0.0, 0.0, 0.0]
	for side in (b"L", b"R"):
		toe = raw(b"Bip01 " + side + b" Toe0")
		foot = raw(b"Bip01 " + side + b" Foot")
		forward = [f + t - a for f, t, a in zip(forward, toe, foot)]
	forward[2] = 0.0
	left = sub(raw(b"Bip01 L Thigh"), raw(b"Bip01 R Thigh"))
	left[2] = 0.0
	if length(forward) < 0.1 or length(left) < 0.1:
		raise RuntimeError("chariot rider feet or hips do not define a facing")
	forward = [value / length(forward) for value in forward]
	hips = [value / length(left) for value in left]
	#the hips only confirm the side, the builder used the same orthonormal basis
	left = [-forward[1], forward[0], 0.0]
	if dot(left, hips) < 0.9:
		raise RuntimeError("chariot rider feet and hips disagree about the facing")
	pelvis_raw = raw(b"Bip01 Pelvis")
	pelvis_target = targets["ChariotPelvis"]

	def vehicle(name):
		delta = sub(raw(name), pelvis_raw)
		return [pelvis_target[0] + dot(delta, forward), pelvis_target[1] + dot(delta, left),
			pelvis_target[2] + delta[2]]

	head = vehicle(b"Bip01 Head")
	if not pelvis_target[2] + 30.0 <= head[2] <= pelvis_target[2] + 50.0:
		raise RuntimeError(f"chariot rider head height is implausible: {head!r}")
	if not pelvis_target[0] - 2.0 <= head[0] <= pelvis_target[0] + 14.0:
		raise RuntimeError(f"chariot rider is not leaning gently into the reins: {head!r}")
	points = {}
	for side in ("L", "R"):
		prefix = b"Bip01 " + side.encode("ascii")
		for joint, suffix in (
			("shoulder", b" UpperArm"), ("elbow", b" Forearm"),
			("wrist", b" Hand"), ("finger", b" Finger1"),
			("hip", b" Thigh"), ("knee", b" Calf"),
			("ankle", b" Foot"), ("toe", b" Toe0")):
			points[(side, joint)] = vehicle(prefix + suffix)
		grip = targets["ChariotGripL" if side == "L" else "ChariotGripR"]
		if any(abs(a - b) > 1.5 for a, b in zip(points[(side, "finger")], grip)):
			raise RuntimeError(f"{side} hand misses the chariot reins: {points[(side, 'finger')]!r}")
		foot = targets["ChariotFootL" if side == "L" else "ChariotFootR"].copy()
		foot[2] += 1.0
		if any(abs(a - b) > 1.5 for a, b in zip(points[(side, "toe")], foot)):
			raise RuntimeError(f"{side} foot misses the chariot deck: {points[(side, 'toe')]!r}")
		knee = points[(side, "knee")]
		if not (knee[0] > pelvis_target[0] - 4.0 and foot[2] + 8.0 < knee[2] < pelvis_target[2] - 4.0):
			raise RuntimeError(f"{side} leg is not a braced standing bend: {knee!r}")
		elbow = points[(side, "elbow")]
		shoulder = points[(side, "shoulder")]
		#the upper arm hangs from the shoulder whether the hand rests on the rein or pulls it
		if not shoulder[2] - 14.0 <= elbow[2] <= shoulder[2] - 2.0:
			raise RuntimeError(f"{side} elbow is not hanging from the shoulder: {elbow!r}")
	#the stance is staggered, so the knees only need to sit at mirrored widths
	for joint, height_tolerance in (("finger", 1.5), ("shoulder", 1.5), ("knee", 6.0)):
		if report_targets and joint == "finger":
			continue	#the pulled hand is meant to sit higher
		left_point = points[("L", joint)]
		right_point = points[("R", joint)]
		if abs(left_point[1] + right_point[1]) > 1.5 \
				or abs(left_point[2] - right_point[2]) > height_tolerance:
			raise RuntimeError(f"chariot rider {joint}s are not mirrored")
	return targets


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--kf", required=True)
	parser.add_argument("--template", required=True)
	parser.add_argument("--skeleton", required=True)
	parser.add_argument("--chariot-skeleton", required=True)
	parser.add_argument("--seat-height", type=float, required=True)
	parser.add_argument("--variant", default="", choices=sorted(VARIANT_SUFFIX))
	parser.add_argument("--targets-report")
	args = parser.parse_args()
	global SEQUENCE
	SEQUENCE = SEQUENCE + VARIANT_SUFFIX[args.variant]
	report_targets = None
	if args.variant:
		if not args.targets_report:
			raise SystemExit("a steer-pull variant needs --targets-report")
		with open(args.targets_report, encoding="utf-8") as stream:
			report_targets = json.load(stream)[f"rider_targets_{args.variant}"]
	kf = load_nif(args.kf)
	template = load_nif(args.template)
	player_skeleton = load_nif(args.skeleton)
	chariot_skeleton = load_nif(args.chariot_skeleton)
	if len(kf.roots) != 1 or not isinstance(kf.roots[0], NifFormat.NiControllerSequence):
		raise RuntimeError("chariot rider kf must contain one NiControllerSequence")
	sequence = kf.roots[0]
	expected_names = [link.get_node_name() for link in template.roots[0].controlled_blocks]
	pelvis = node(chariot_skeleton, "ChariotPelvis")
	if pelvis is None:
		raise RuntimeError("chariot skeleton is missing ChariotPelvis")
	root_height = pelvis.translation.z - args.seat_height - ENGINE_BIND_OFFSET
	check_structure(sequence, expected_names, root_height)
	targets = check_pose(player_skeleton, sequence, chariot_skeleton, report_targets)
	print(f"chariot rider idle validated: {len(sequence.controlled_blocks)} controls, "
		f"root height {root_height:.2f}, targets {json.dumps(targets)}")


if __name__ == "__main__":
	main()
