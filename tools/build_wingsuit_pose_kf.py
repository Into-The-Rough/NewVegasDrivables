"""Author the spread-eagle wingsuit flight JumpLoop*.kf clips and export Bip01 Spine2-local joint anchors.

usage: python3 tools/build_wingsuit_pose_kf.py
outputs:
  mod/meshes/characters/_male/idleanims/drivables/wingsuit/glide/JumpLoop{,Forward,Backward,Left,Right}.kf
  assets/work/wingsuit/pose_joints.json
"""
import json
import math
from copy import deepcopy
from pathlib import Path

import numpy as np
from pyffi.formats.nif import NifFormat
from scipy.spatial.transform import Rotation

from validate_motorcycle_rider_kf import animation_pose, load_nif

ROOT = Path(__file__).resolve().parents[1]
DONOR = ROOT / "mod/meshes/characters/_male/idleanims/drivables/SpecialIdle_DrvMotorcycleRider.kf"
OUT_DIR = ROOT / "mod/meshes/characters/_male/idleanims/drivables/wingsuit/glide"
SKELETON = ROOT / "assets/work/wheelchair/rider_sources/vanilla_skeleton.nif"
JOINTS_JSON = ROOT / "assets/work/wingsuit/pose_joints.json"

VARIANTS = ("JumpLoop", "JumpLoopForward", "JumpLoopBackward", "JumpLoopLeft", "JumpLoopRight")


def set_rotation(link, matrix):
	x, y, z, w = Rotation.from_matrix(matrix).as_quat()
	values = [link.interpolator.rotation]
	if link.interpolator.data and link.interpolator.data.num_rotation_keys:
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
	direction /= distance
	bend = pole - hip
	bend -= direction * np.dot(bend, direction)
	bn = np.linalg.norm(bend)
	bend = bend / bn if bn > 1e-6 else np.array([0.0, 0.0, -1.0])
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


def aim_bone(sequence, skeleton, bone, child, parent, desired_dir):
	links = {link.get_node_name(): link for link in sequence.controlled_blocks}
	pose = animation_pose(skeleton, sequence)
	rot, origin = pose(bone)
	cur = np.array(pose(child)[1]) - origin
	cur /= np.linalg.norm(cur)
	des = np.asarray(desired_dir, float)
	des /= np.linalg.norm(des)
	axis = np.cross(cur, des)
	sine = np.linalg.norm(axis)
	if sine > 1e-6:
		delta = Rotation.from_rotvec(axis / sine * np.arctan2(sine, np.dot(cur, des))).as_matrix()
		parent_rot = np.array(pose(parent)[0])
		set_rotation(links[bone], parent_rot.T @ delta @ rot)


def build_pose(skeleton):
	data = load_nif(DONOR)
	sequence = data.roots[0]
	sequence.cycle_type = NifFormat.CycleType.CYCLELOOP
	sequence.start_time = 0.0
	sequence.stop_time = 2.0
	links = {link.get_node_name(): link for link in sequence.controlled_blocks}

	for link in sequence.controlled_blocks:
		link.priority = 90
		if link.interpolator.data and link.interpolator.data.num_rotation_keys >= 2:
			link.interpolator.data.quaternion_keys[0].time = 0.0
			link.interpolator.data.quaternion_keys[1].time = 2.0

	#1. Pitch entire body horizontal (prone head-first along +Y in FNV actor space, +X right, +Z up)
	#compose over the donor's Bip01 NonAccum orientation so hips and shoulders stay level and symmetric
	pose = animation_pose(skeleton, sequence)
	orig_na_rot = np.array(pose(b"Bip01 NonAccum")[0])
	na = links[b"Bip01 NonAccum"]
	na.interpolator.translation.x = 0.0
	na.interpolator.translation.y = 0.0
	na.interpolator.translation.z = 68.0
	na_rot = Rotation.from_euler("x", -80.0, degrees=True).as_matrix() @ orig_na_rot
	set_rotation(na, na_rot)

	#2. Straighten spine with a slight heroic skydiver arch (back slightly arched, head forward along +Y)
	pose = animation_pose(skeleton, sequence)
	set_rotation(links[b"Bip01 Spine"], np.array(pose(b"Bip01 NonAccum")[0]).T @ Rotation.from_euler("x", 18.0, degrees=True).as_matrix() @ np.array(pose(b"Bip01 Spine")[0]))
	pose = animation_pose(skeleton, sequence)
	set_rotation(links[b"Bip01 Spine2"], np.array(pose(b"Bip01 Spine1")[0]).T @ Rotation.from_euler("x", 10.0, degrees=True).as_matrix() @ np.array(pose(b"Bip01 Spine2")[0]))

	#3. Lift Neck and Head so pilot looks straight ahead into the slipstream (+Y)
	pose = animation_pose(skeleton, sequence)
	set_rotation(links[b"Bip01 Neck"], np.array(pose(b"Bip01 Spine2")[0]).T @ Rotation.from_euler("x", 36.0, degrees=True).as_matrix() @ np.array(pose(b"Bip01 Neck")[0]))
	pose = animation_pose(skeleton, sequence)
	set_rotation(links[b"Bip01 Head"], np.array(pose(b"Bip01 Neck1")[0]).T @ Rotation.from_euler("x", 22.0, degrees=True).as_matrix() @ np.array(pose(b"Bip01 Head")[0]))

	#4. Spread legs sleekly aft (-Y) with ~22-deg V-spread to tension the leg-wing
	pose = animation_pose(skeleton, sequence)
	pelvis_p = np.array(pose(b"Bip01 Pelvis")[1])
	for side, sign in (("L", -1.0), ("R", 1.0)):
		thigh, calf, foot, toe = [f"Bip01 {side} {p}".encode() for p in ("Thigh", "Calf", "Foot", "Toe0")]
		ankle_target = pelvis_p + np.array([sign * 21.0, -56.0, 2.0])
		knee_pole = pelvis_p + np.array([sign * 14.0, -28.0, -5.0])
		fit_limb(sequence, skeleton, (thigh, calf, foot), b"Bip01 Pelvis", ankle_target, knee_pole)
		aim_bone(sequence, skeleton, foot, toe, calf, desired_dir=(sign * 0.25, -0.96, 0.05))

	#5. Arms swept cleanly out and back into a symmetric ~38-deg delta wingsuit span
	pose = animation_pose(skeleton, sequence)
	spine2_p = np.array(pose(b"Bip01 Spine2")[1])
	for side, sign in (("L", -1.0), ("R", 1.0)):
		clavicle, upper, forearm, hand, finger = [
			f"Bip01 {side} {p}".encode() for p in ("Clavicle", "UpperArm", "Forearm", "Hand", "Finger1")
		]
		#align both clavicles symmetrically outward along +-X
		aim_bone(sequence, skeleton, clavicle, upper, b"Bip01 Neck", desired_dir=(sign * 0.94, 0.25, -0.10))
		wrist_target = spine2_p + np.array([sign * 47.0, -14.0, 2.0])
		elbow_pole = spine2_p + np.array([sign * 30.0, 4.0, 5.0])
		fit_limb(sequence, skeleton, (upper, forearm, hand), clavicle, wrist_target, elbow_pole)
		aim_bone(sequence, skeleton, hand, finger, forearm, desired_dir=(sign * 0.72, -0.68, 0.0))

	return data


def main():
	skeleton = load_nif(SKELETON)
	OUT_DIR.mkdir(parents=True, exist_ok=True)
	#the rider pivot supplies pitch and bank for every direction
	base_data = build_pose(skeleton)
	for name in VARIANTS:
		base_data.roots[0].name = name.encode()
		with (OUT_DIR / (name + ".kf")).open("wb") as stream:
			base_data.write(stream)

	#export exact bone coordinates in Bip01 Spine2 local frame for build_wingsuit_nifs.py
	pose = animation_pose(skeleton, base_data.roots[0])
	s2_rot, s2_pos = [np.array(x) for x in pose(b"Bip01 Spine2")]
	bones = [
		b"Bip01 Pelvis", b"Bip01 Spine", b"Bip01 Spine1", b"Bip01 Spine2", b"Bip01 Neck", b"Bip01 Head",
		b"Bip01 L Clavicle", b"Bip01 L UpperArm", b"Bip01 L Forearm", b"Bip01 L Hand", b"Bip01 L Finger1",
		b"Bip01 R Clavicle", b"Bip01 R UpperArm", b"Bip01 R Forearm", b"Bip01 R Hand", b"Bip01 R Finger1",
		b"Bip01 L Thigh", b"Bip01 L Calf", b"Bip01 L Foot",
		b"Bip01 R Thigh", b"Bip01 R Calf", b"Bip01 R Foot",
	]
	out = {"world": {}, "spine2_local": {}, "spine2_world_pos": [round(float(c), 3) for c in s2_pos], "spine2_world_rot": [[round(float(c), 5) for c in row] for row in s2_rot]}
	print("=== Wingsuit Glide Pose (Actor Space: +X right, +Y fwd, +Z up) ===")
	for bn in bones:
		wp = np.array(pose(bn)[1])
		lp = s2_rot.T @ (wp - s2_pos)
		out["world"][bn.decode()] = [round(float(c), 3) for c in wp]
		out["spine2_local"][bn.decode()] = [round(float(c), 3) for c in lp]
		print(f"  {bn.decode():18s}: world=({wp[0]:6.1f},{wp[1]:6.1f},{wp[2]:6.1f})  s2_local=({lp[0]:6.1f},{lp[1]:6.1f},{lp[2]:6.1f})")

	JOINTS_JSON.parent.mkdir(parents=True, exist_ok=True)
	JOINTS_JSON.write_text(json.dumps(out, indent=2) + "\n")
	print(f"wrote {len(VARIANTS)} wingsuit JumpLoop KFs to {OUT_DIR}")


if __name__ == "__main__":
	main()
