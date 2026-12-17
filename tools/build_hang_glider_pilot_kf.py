"""Author the prone hang-glider pilot pose (SpecialIdle_DrvHangGliderPilot.kf) with hands fitted to the A-frame bar.

usage: python3 tools/build_hang_glider_pilot_kf.py [--preview-json assets/work/hang_glider/pilot_preview.json]

glider frame: +X forward, +Y left, +Z up; control bar grips at (46, +-24, 26), wing keel at z ~ 118.
skeleton frame: +Y forward, +X right, +Z up; driver seat offset in [Vehicle65]:
  fDriverSeatFwd=-10, fDriverSeatSide=0, fDriverSeatZ=-18
so glider (gx, gy, gz) maps to skeleton (sx = -gy, sy = gx - (-10), sz = gz - (-18)).
"""
import argparse
import json
import math
from pathlib import Path

import numpy as np
from pyffi.formats.nif import NifFormat
from scipy.spatial.transform import Rotation

from validate_motorcycle_rider_kf import animation_pose, close, load_nif

ROOT = Path(__file__).resolve().parents[1]
DONOR = ROOT / "mod/meshes/characters/_male/idleanims/drivables/SpecialIdle_DrvMotorcycleRider.kf"
OUTPUT = DONOR.with_name("SpecialIdle_DrvHangGliderPilot.kf")
SKELETON = ROOT / "assets/work/wheelchair/rider_sources/vanilla_skeleton.nif"
SEQUENCE = b"SpecialIdle_DrvHangGliderPilot"

#driver seat offsets authored in config/NewVegasDrivables.ini [Vehicle65]
SEAT_FWD = -10.0
SEAT_Z = -18.0


def glider_to_skel(gx, gy, gz):
	return np.array([-gy, gx - SEAT_FWD, gz - SEAT_Z], float)


def skel_to_glider(p):
	return np.array([p[1] + SEAT_FWD, -p[0], p[2] + SEAT_Z], float)


def set_rotation(link, matrix):
	x, y, z, w = Rotation.from_matrix(matrix).as_quat()
	values = [link.interpolator.rotation]
	values.extend(key.value for key in link.interpolator.data.quaternion_keys)
	for value in values:
		value.w, value.x, value.y, value.z = w, x, y, z


def fit_limb(sequence, skeleton, names, parent, target, pole):
	links = {link.get_node_name(): link for link in sequence.controlled_blocks}
	upper_name, lower_name, end_name = names
	pose = animation_pose(skeleton, sequence)
	hip, knee, ankle = [np.array(pose(name)[1]) for name in names]
	upper, lower = np.linalg.norm(knee - hip), np.linalg.norm(ankle - knee)
	direction = target - hip
	distance = np.linalg.norm(direction)
	max_reach = (upper + lower) * 0.992
	if distance >= max_reach:
		direction = direction / distance * max_reach
		target = hip + direction
		distance = max_reach
	assert abs(upper - lower) < distance < upper + lower, f"{names}: dist={distance:.2f} vs ({upper:.2f}, {lower:.2f})"
	direction /= distance
	bend = pole - hip
	bend -= direction * np.dot(bend, direction)
	bend /= np.linalg.norm(bend)
	along = (upper * upper - lower * lower + distance * distance) / (2.0 * distance)
	joint = hip + direction * along + bend * np.sqrt(max(1e-6, upper * upper - along * along))
	for name, child, par, wanted in [(upper_name, lower_name, parent, joint), (lower_name, end_name, upper_name, target)]:
		pose = animation_pose(skeleton, sequence)
		rotation, origin = pose(name)
		current = np.array(pose(child)[1]) - origin
		desired = wanted - origin
		current /= np.linalg.norm(current)
		desired /= np.linalg.norm(desired)
		axis = np.cross(current, desired)
		sine = np.linalg.norm(axis)
		if sine > 1e-6:
			delta = Rotation.from_rotvec(axis / sine * np.arctan2(sine, np.dot(current, desired))).as_matrix()
			parent_rotation = np.array(pose(par)[0])
			set_rotation(links[name], parent_rotation.T @ delta @ rotation)
	pose = animation_pose(skeleton, sequence)
	err = np.linalg.norm(np.array(pose(end_name)[1]) - target)
	assert err < 0.05, f"{end_name} IK error {err:.3f}"


def aim_bone(sequence, skeleton, bone, child, parent, desired_dir, twist_deg=0.0):
	links = {link.get_node_name(): link for link in sequence.controlled_blocks}
	pose = animation_pose(skeleton, sequence)
	rot, origin = pose(bone)
	cur = np.array(pose(child)[1]) - origin
	cur /= np.linalg.norm(cur)
	des = np.asarray(desired_dir, float)
	des /= np.linalg.norm(des)
	axis = np.cross(cur, des)
	sine = np.linalg.norm(axis)
	delta = Rotation.from_rotvec(axis / sine * np.arctan2(sine, np.dot(cur, des))).as_matrix() if sine > 1e-6 else np.eye(3)
	if abs(twist_deg) > 1e-4:
		delta = Rotation.from_rotvec(des * math.radians(twist_deg)).as_matrix() @ delta
	parent_rot = np.array(pose(parent)[0])
	set_rotation(links[bone], parent_rot.T @ delta @ rot)


def build_pose(preview_json=None):
	data, skeleton = load_nif(DONOR), load_nif(SKELETON)
	sequence = data.roots[0]
	sequence.name = SEQUENCE
	links = {link.get_node_name(): link for link in sequence.controlled_blocks}

	#0. Hold Bip01 NonAccum at priority 90 (like DrvSmallPlanePilot / DrvVertibirdPilot) so the engine's
	#standing idle (~64.7) never overrides our authored 74.2 root height and drops hands 9.5 units below the bar
	links[b"Bip01 NonAccum"].priority = 90

	#1. Prone torso: pitch Spine forward into a sleek ~65-deg prone hang-glider posture under the keel
	pose = animation_pose(skeleton, sequence)
	spine_rot = np.array(pose(b"Bip01 Spine")[0])
	parent_rot = np.array(pose(b"Bip01 NonAccum")[0])
	set_rotation(links[b"Bip01 Spine"], parent_rot.T @ Rotation.from_euler("x", -34, degrees=True).as_matrix() @ spine_rot)

	pose = animation_pose(skeleton, sequence)
	spine2_rot = np.array(pose(b"Bip01 Spine2")[0])
	spine1_rot = np.array(pose(b"Bip01 Spine1")[0])
	set_rotation(links[b"Bip01 Spine2"], spine1_rot.T @ Rotation.from_euler("x", -10, degrees=True).as_matrix() @ spine2_rot)

	#2. Lift Neck and Head smoothly so pilot looks straight ahead under the nose gusset (not at the dirt!)
	pose = animation_pose(skeleton, sequence)
	neck_rot = np.array(pose(b"Bip01 Neck")[0])
	spine2_rot = np.array(pose(b"Bip01 Spine2")[0])
	set_rotation(links[b"Bip01 Neck"], spine2_rot.T @ Rotation.from_euler("x", 36, degrees=True).as_matrix() @ neck_rot)

	pose = animation_pose(skeleton, sequence)
	head_rot = np.array(pose(b"Bip01 Head")[0])
	neck1_rot = np.array(pose(b"Bip01 Neck1")[0])
	set_rotation(links[b"Bip01 Head"], neck1_rot.T @ Rotation.from_euler("x", 18, degrees=True).as_matrix() @ head_rot)

	#3. Legs cleanly together trailing horizontally aft in the slipstream (natural slight prone knee bend)
	for side, sign in [("L", -1), ("R", 1)]:
		thigh, calf, foot, toe = [f"Bip01 {side} {p}".encode() for p in ("Thigh", "Calf", "Foot", "Toe0")]
		ankle_target = glider_to_skel(-67.0, -sign * 7.5, 51.0)
		knee_pole = glider_to_skel(-38.0, -sign * 8.5, 42.0)
		fit_limb(sequence, skeleton, (thigh, calf, foot), b"Bip01 Pelvis", ankle_target, knee_pole)
		#point toes sleekly backward in the slipstream
		aim_bone(sequence, skeleton, foot, toe, calf, desired_dir=(0.0, -0.96, -0.25))

	#4. Arms and hands reaching down-forward cleanly onto the horizontal control bar grips at glider (46, +-24, 26)
	original = animation_pose(skeleton, load_nif(DONOR).roots[0])
	for side, sign in [("L", -1), ("R", 1)]:
		clavicle, upper, forearm, hand, finger = [
			f"Bip01 {side} {p}".encode() for p in ("Clavicle", "UpperArm", "Forearm", "Hand", "Finger1")
		]
		#roll clavicles slightly forward-down toward the control bar
		pose = animation_pose(skeleton, sequence)
		set_rotation(
			links[clavicle],
			np.array(pose(b"Bip01 Neck")[0]).T
			@ Rotation.from_euler("x", -14, degrees=True).as_matrix()
			@ Rotation.from_euler("z", sign * 12, degrees=True).as_matrix()
			@ pose(clavicle)[0],
		)
		#orient hand palms facing downward wrapping cleanly over the top-front of the horizontal grip tape
		hand_world = Rotation.from_euler("x", -34, degrees=True).as_matrix() @ original(hand)[0]
		pose = animation_pose(skeleton, sequence)
		set_rotation(links[hand], np.array(pose(forearm)[0]).T @ hand_world)
		pose = animation_pose(skeleton, sequence)
		finger_offset = np.array(pose(finger)[1]) - np.array(pose(hand)[1])

		#target grip centered on the wrapped control-bar tape (x=46, y=+-22.5, z=26, radius=2.65 -> top-front at z=28.0)
		grip_target = glider_to_skel(46.5, -sign * 22.5, 28.0)
		wrist_target = grip_target - finger_offset * 0.85
		elbow_pole = glider_to_skel(30.0, -sign * 29.0, 44.0)
		fit_limb(sequence, skeleton, (upper, forearm, hand), clavicle, wrist_target, elbow_pole)
		pose = animation_pose(skeleton, sequence)
		set_rotation(links[hand], np.array(pose(forearm)[0]).T @ hand_world)

	with OUTPUT.open("wb") as stream:
		data.write(stream)

	#validate structure (including Bip01 NonAccum priority == 90) and print final glider-space joint coordinates
	donor = load_nif(DONOR).roots[0]
	result = load_nif(OUTPUT).roots[0]
	names = [link.get_node_name() for link in donor.controlled_blocks]
	assert result.name == SEQUENCE, f"unexpected sequence name {result.name!r}"
	assert result.cycle_type == NifFormat.CycleType.CYCLELOOP, "pilot pose must loop"
	assert close(result.start_time, 0.0) and close(result.stop_time, 600.0), "unexpected clip span"
	assert [link.get_node_name() for link in result.controlled_blocks] == names, "controlled blocks mismatch"
	for link in result.controlled_blocks:
		assert link.priority == 90, f"unexpected priority for {link.get_node_name()!r}: {link.priority}"
		interp = link.interpolator
		assert isinstance(interp, NifFormat.NiTransformInterpolator)
		if link.get_node_name() == b"Bip01 NonAccum":
			assert not interp.data.translations.num_keys
			assert close(interp.translation.z, 74.2, 0.01)

	pose = animation_pose(skeleton, result)
	print("=== Hang Glider Pilot Pose (Glider Coordinates: +X fwd, +Y left, +Z up) ===")
	bones_to_print = [
		b"Bip01 Pelvis", b"Bip01 Spine2", b"Bip01 Neck", b"Bip01 Head",
		b"Bip01 L UpperArm", b"Bip01 L Forearm", b"Bip01 L Hand", b"Bip01 L Finger1",
		b"Bip01 L Finger11", b"Bip01 L Finger12", b"Bip01 L Thumb11",
		b"Bip01 R UpperArm", b"Bip01 R Forearm", b"Bip01 R Hand", b"Bip01 R Finger1",
		b"Bip01 R Finger11", b"Bip01 R Finger12", b"Bip01 R Thumb11",
		b"Bip01 L Calf", b"Bip01 L Foot", b"Bip01 R Calf", b"Bip01 R Foot",
	]
	joints = {}
	for bn in bones_to_print:
		gp = skel_to_glider(np.array(pose(bn)[1]))
		joints[bn.decode()] = [round(float(c), 2) for c in gp]
		print(f"  {bn.decode():18s}: x={gp[0]:6.1f}  y={gp[1]:6.1f}  z={gp[2]:6.1f}")

	#safety checks: head stays cleanly below wing keel (z < 92), feet close together (|y| < 12), hands on bar
	assert joints["Bip01 Head"][2] < 92.0, f"Head too high ({joints['Bip01 Head'][2]}), will clip sail!"
	assert abs(joints["Bip01 L Foot"][1]) < 12.0 and abs(joints["Bip01 R Foot"][1]) < 12.0, "Feet still straddled!"
	for side, sy in (("L", 22.5), ("R", -22.5)):
		hp = np.array(joints[f"Bip01 {side} Finger1"])
		dist = np.linalg.norm(hp - np.array([46.0, sy, 26.0]))
		print(f"  {side} grip distance to bar (46, {sy:+.1f}, 26): {dist:.1f} units")
		assert dist < 5.0, f"{side} hand too far from control bar ({dist:.1f})"

	if preview_json:
		preview_json.parent.mkdir(parents=True, exist_ok=True)
		preview_json.write_text(json.dumps(joints, indent=2) + "\n")
	print(f"wrote {OUTPUT}")


if __name__ == "__main__":
	parser = argparse.ArgumentParser(description=__doc__)
	parser.add_argument("--preview-json", type=Path, default=ROOT / "assets/work/hang_glider/pilot_preview.json")
	args = parser.parse_args()
	build_pose(args.preview_json)
