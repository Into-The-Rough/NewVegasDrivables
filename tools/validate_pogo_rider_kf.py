import argparse
import math

import numpy as np
from scipy.spatial.transform import Rotation
from pyffi.formats.nif import NifFormat

from author_motorcycle_grips import matrix, palm_offset
from build_bicycle_hand_grip import native_grip
from pogo_hand_grip import bone_frames

from validate_motorcycle_rider_kf import animation_pose, load_nif


SEQUENCE = b"SpecialIdle_DrvPogoRider"
NON_ACCUM = b"Bip01 NonAccum"
IDLE_DURATION = 600.0
RUNTIME_SEAT_HEIGHT = 31.0


def close(actual, expected, tolerance=0.001):
	return abs(actual - expected) <= tolerance


def node(data, name):
	encoded = name.encode("ascii")
	return next((block for block in data.get_global_iterator()
		if isinstance(block, NifFormat.NiAVObject) and block.name == encoded), None)


def point(block):
	return [block.translation.x, block.translation.y, block.translation.z]


def near(actual, expected, tolerance):
	return all(abs(value - wanted) <= tolerance for value, wanted in zip(actual, expected))


def vehicle_point(raw_point, pivot):
	return [
		pivot[0] - raw_point[1],
		pivot[1] + raw_point[0],
		pivot[2] + raw_point[2],
	]


def check_structure(sequence, expected_names, root_height):
	if sequence.name != SEQUENCE:
		raise RuntimeError(f"unexpected sequence name {sequence.name!r}")
	if sequence.cycle_type != NifFormat.CycleType.CYCLELOOP:
		raise RuntimeError("Pogo rider idle must loop")
	if not close(sequence.start_time, 0.0) or not close(sequence.stop_time, 600.0):
		raise RuntimeError("Pogo rider idle must span 0..600")
	names = [link.get_node_name() for link in sequence.controlled_blocks]
	if names != expected_names or len(set(names)) != len(names):
		raise RuntimeError("Pogo rider controls do not match the body template")
	for forbidden in (b"Bip01", b"Camera1st", b"Camera3rd"):
		if forbidden in names:
			raise RuntimeError(f"Pogo rider contains forbidden control {forbidden!r}")
	for link in sequence.controlled_blocks:
		name = link.get_node_name()
		if link.priority != 90:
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
			length = math.sqrt(sum(value * value for value in values))
			if not all(math.isfinite(value) for value in values) or abs(length - 1.0) > 0.002:
				raise RuntimeError(f"{name!r} has an invalid rotation quaternion")
		if any(abs(a - b) > 0.0001 for a, b in (
				(first.w, last.w), (first.x, last.x),
				(first.y, last.y), (first.z, last.z))):
			raise RuntimeError(f"{name!r} does not hold the same pose across the loop")
		if data.translations.num_keys or data.scales.num_keys:
			raise RuntimeError(f"{name!r} animates translation or scale")
		if name == NON_ACCUM:
			if any(abs(getattr(interpolator.rotation, axis) - getattr(first, axis)) > 1e-5
					for axis in "wxyz"):
				raise RuntimeError("Pogo root rotation changes on its first sample")
			translation = interpolator.translation
			if abs(translation.x) > 0.01 or abs(translation.y) > 0.01 \
					or not close(translation.z, root_height, 0.01):
				raise RuntimeError("Pogo rider root translation does not match PogoPelvis")


def check_pose(player_skeleton, sequence, pogo_skeleton):
	target_nodes = {name: node(pogo_skeleton, name) for name in (
		"PogoPelvis", "PogoGripL", "PogoGripR", "PogoFootL", "PogoFootR")}
	if any(value is None for value in target_nodes.values()):
		raise RuntimeError("Pogo skeleton is missing rider target nodes")
	targets = {name: point(value) for name, value in target_nodes.items()}
	targets["PogoPelvis"][0] = 12.0
	pivot = [
		targets["PogoPelvis"][0],
		targets["PogoPelvis"][1],
		RUNTIME_SEAT_HEIGHT,
	]
	pose = animation_pose(player_skeleton, sequence)
	position = lambda name: vehicle_point(pose(name)[1], pivot)
	pelvis = position(b"Bip01 Pelvis")
	head = position(b"Bip01 Head")
	if not near(pelvis, targets["PogoPelvis"], 1.0):
		raise RuntimeError(f"pelvis misses PogoPelvis: {pelvis!r}")
	if not targets["PogoGripL"][2] + 10.0 <= head[2] <= targets["PogoGripL"][2] + 40.0:
		raise RuntimeError(f"Pogo rider head height is implausible: {head!r}")
	if not 2 < pelvis[0] - head[0] < 14:
		raise RuntimeError(f"Pogo rider torso is outside the balanced forward stance: {head!r}")

	points = {}
	for side in ("L", "R"):
		prefix = b"Bip01 " + side.encode("ascii")
		for joint, suffix in (
			("shoulder", b" UpperArm"), ("elbow", b" Forearm"),
			("wrist", b" Hand"), ("finger", b" Finger1"),
			("hip", b" Thigh"), ("knee", b" Calf"),
			("ankle", b" Foot"), ("toe", b" Toe0")):
			points[(side, joint)] = position(prefix + suffix)
		foot = targets["PogoFoot" + side].copy()
		foot[0] += 4.5
		foot[2] += 3.5
		if not near(points[(side, "ankle")], foot, 0.1):
			raise RuntimeError(f"{side} ankle misses the runtime peg target: {points[(side, 'ankle')]!r}")
		knee = points[(side, "knee")]
		if not (knee[0] < pelvis[0] and foot[2] + 8.0 < knee[2] < pelvis[2] - 4.0):
			raise RuntimeError(f"{side} leg is not in a forward riding bend: {knee!r}")
		elbow = points[(side, "elbow")]
		if not targets["PogoGripL"][2] - 2.0 <= elbow[2] <= head[2] - 3.0:
			raise RuntimeError(f"{side} elbow is not reaching down to the handles: {elbow!r}")
	for joint in ("wrist", "toe", "knee"):
		left = points[("L", joint)]
		right = points[("R", joint)]
		if abs(left[0] - right[0]) > 1.5 or abs(left[1] + right[1]) > 1.5 \
				or abs(left[2] - right[2]) > 1.5:
			raise RuntimeError(f"Pogo rider {joint}s are not mirrored")
	return targets


def check_bounce_reach(player, sequence, model):
	frame = bone_frames(player, sequence)
	seat = np.array([-12, 0, RUNTIME_SEAT_HEIGHT])

	def joint(name):
		return frame("Bip01 " + name)[:3, 3] + seat

	spine = joint("Spine")
	axis = joint("L UpperArm") - joint("R UpperArm")
	axis /= np.linalg.norm(axis)
	parent = node(model, "RotControl")
	for side, peg in (("L", "PogoFootR"), ("R", "PogoFootL")):
		grip = matrix(node(model, "DrvGrip" + side), parent)[:3, 3]
		ankle = matrix(node(model, peg), parent)[:3, 3] + [-4.5, 0, 3.5]
		for bones, target in [(("UpperArm", "Forearm", "Hand"), grip), (("Thigh", "Calf", "Foot"), ankle)]:
			a, b, c = [joint(side + " " + bone) for bone in bones]
			upper = np.linalg.norm(a - b)
			lower = np.linalg.norm(b - c)
			#RiderIK::SolveTwoBone keeps both limits 0.05 units inside full extension or fold
			minimum = abs(upper - lower) + 0.05
			maximum = upper + lower - 0.05
			reserve = maximum
			#the rider pivot travels 12 units either way and the spine pitches with the bounce
			for lift in np.linspace(-12, 12, 97):
				start = a
				if bones[0] == "UpperArm" and abs(lift) > 0.2:
					rotation = Rotation.from_rotvec(axis * (-0.016 * lift))
					start = spine + rotation.apply(a - spine)
				distance = np.linalg.norm(target - start - [0, 0, lift])
				reserve = min(reserve, maximum - distance, distance - minimum)
			if reserve < 0:
				raise RuntimeError(f"{side} {bones[-1]} runs out of reach during bounce ({reserve:.2f} units)")
			print(f"{side} {bones[-1]} has at least {reserve:.2f} game units of reach in reserve")


def check_grips(player, sequence, model, archive):
	frame = bone_frames(player, sequence)
	parent = node(model, "RotControl")
	fingers, _ = native_grip(archive)
	parents = {child.name.decode(): bone.name.decode()
		for bone in player.get_global_iterator() if isinstance(bone, NifFormat.NiNode)
		for child in bone.children if child and child.name}
	for side, bar in (("L", "PogoGripR"), ("R", "PogoGripL")):
		prefix = f"Bip01 {side} "
		for name, rotation in fingers.items():
			if not name.startswith(prefix):
				continue
			local = frame(parents[name])[:3, :3].T @ frame(name)[:3, :3]
			if not np.allclose(local, rotation, atol=0.001):
				raise RuntimeError(f"{name} differs from the in-game grip")
		wrist = frame(prefix + "Hand")
		wrist[:3, 3] += [-12, 0, RUNTIME_SEAT_HEIGHT]
		socket = node(model, "DrvGrip" + side)
		if socket not in parent.children:
			raise RuntimeError(f"{side} wrist socket must follow the handlebar")
		actual = matrix(socket, parent)
		centre = np.array(point(node(model, bar)))
		if not np.allclose(actual, wrist, atol=0.035):
			raise RuntimeError(f"{side} authored wrist misses runtime socket: {wrist[:3, 3]} vs {actual[:3, 3]}")
		grasp = actual[:3, :3] @ palm_offset(frame, side) + actual[:3, 3]
		error = np.linalg.norm(grasp - centre)
		if error > 0.035:
			raise RuntimeError(f"{side} closed hand misses rubber grip by {error:.3f} units")
		print(f"{side} grip error {error:.4f}, authored wrist to runtime socket {np.linalg.norm(actual[:3, 3] - wrist[:3, 3]):.4f} game units")


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--kf", required=True)
	parser.add_argument("--template", required=True)
	parser.add_argument("--skeleton", required=True)
	parser.add_argument("--pogo-skeleton", required=True)
	parser.add_argument("--model", required=True)
	parser.add_argument("--archive", required=True)
	args = parser.parse_args()

	animation = load_nif(args.kf)
	template = load_nif(args.template)
	player_skeleton = load_nif(args.skeleton)
	pogo_skeleton = load_nif(args.pogo_skeleton)
	if animation.version != 0x14020007:
		raise RuntimeError(f"unexpected Pogo rider KF version {animation.version:#x}")
	if len(animation.roots) != 1 or not isinstance(
			animation.roots[0], NifFormat.NiControllerSequence):
		raise RuntimeError("Pogo rider KF must contain one NiControllerSequence")
	sequence = animation.roots[0]
	template_names = [link.get_node_name() for link in template.roots[0].controlled_blocks]
	if len(template_names) != 62 or b"Weapon" in template_names:
		raise RuntimeError("body template must carry 62 body controls and leave Weapon to the engine")
	pelvis_node = node(pogo_skeleton, "PogoPelvis")
	if pelvis_node is None:
		raise RuntimeError("Pogo skeleton has no PogoPelvis target")
	check_structure(sequence, template_names,
		pelvis_node.translation.z - RUNTIME_SEAT_HEIGHT)
	check_pose(player_skeleton, sequence, pogo_skeleton)
	model = load_nif(args.model)
	check_grips(player_skeleton, sequence, model, args.archive)
	check_bounce_reach(player_skeleton, sequence, model)
	print("Pogo rider KF validation passed")


if __name__ == "__main__":
	main()
