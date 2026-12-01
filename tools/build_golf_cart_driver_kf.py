import argparse
import json
import math
import sys
from pathlib import Path

import bpy
from mathutils import Matrix, Quaternion


SEQUENCE = "SpecialIdle_DrvGolfCartDriver"
SOURCE_FIRST = 99
SOURCE_LAST = 331
LEG_WIDTH_SCALE = {"L": 0.35, "R": 0.55}


def parse_args():
	arguments = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
	parser = argparse.ArgumentParser()
	parser.add_argument("--source", required=True)
	parser.add_argument("--skeleton", required=True)
	parser.add_argument("--body", required=True)
	parser.add_argument("--retarget-tools", required=True)
	parser.add_argument("--blend", required=True)
	parser.add_argument("--raw-kf", required=True)
	parser.add_argument("--preview", required=True)
	parser.add_argument("--report", required=True)
	return parser.parse_args(arguments)


def correction_matrix(current, first, last, amount):
	current_location, current_rotation, current_scale = current.decompose()
	first_location, first_rotation, unused = first.decompose()
	last_location, last_rotation, unused = last.decompose()
	rotation_delta = first_rotation @ last_rotation.inverted()
	rotation = Quaternion((1.0, 0.0, 0.0, 0.0)).slerp(rotation_delta, amount)
	location = current_location + (first_location - last_location) * amount
	return Matrix.LocRotScale(location, rotation @ current_rotation, current_scale)


def set_global_rotation(pose_bone, rotation):
	matrix = rotation.to_4x4()
	matrix.translation = pose_bone.head.copy()
	pose_bone.matrix = matrix


def aim_bone(pose_bone, child_position, target_position):
	origin = pose_bone.head.copy()
	current = child_position - origin
	desired = target_position - origin
	delta = current.rotation_difference(desired)
	set_global_rotation(pose_bone, delta.to_matrix() @ pose_bone.matrix.to_3x3())
	bpy.context.view_layer.update()


def solve_chain(armature, root_name, middle_name, end_name, target, pole_hint):
	root = armature.pose.bones[root_name]
	middle = armature.pose.bones[middle_name]
	end = armature.pose.bones[end_name]
	start = root.head.copy()
	upper_length = (middle.head - start).length
	lower_length = (end.head - middle.head).length
	direction = target - start
	distance = direction.length
	direction.normalize()
	distance = min(distance, upper_length + lower_length - 0.001)
	distance = max(distance, abs(upper_length - lower_length) + 0.001)
	along = (
		upper_length * upper_length - lower_length * lower_length + distance * distance
	) / (2.0 * distance)
	height = math.sqrt(max(0.0, upper_length * upper_length - along * along))
	pole = pole_hint - start
	pole -= direction * pole.dot(direction)
	pole.normalize()
	knee_target = start + direction * along + pole * height
	aim_bone(root, middle.head.copy(), knee_target)
	aim_bone(middle, end.head.copy(), target)


def narrow_legs(armature, target_basis):
	left = target_basis.col[1].normalized()
	center = armature.pose.bones["Bip01 Pelvis"].head.copy()
	for side in ("L", "R"):
		thigh = f"Bip01 Thigh.{side}"
		calf = f"Bip01 Calf.{side}"
		foot = armature.pose.bones[f"Bip01 Foot.{side}"]
		foot_rotation = foot.matrix.to_3x3().copy()
		ankle = foot.head.copy()
		knee = armature.pose.bones[calf].head.copy()
		scale = LEG_WIDTH_SCALE[side]
		ankle -= left * (ankle - center).dot(left) * (1.0 - scale)
		knee -= left * (knee - center).dot(left) * (1.0 - scale)
		solve_chain(armature, thigh, calf, foot.name, ankle, knee)
		set_global_rotation(foot, foot_rotation)
		bpy.context.view_layer.update()


def main():
	args = parse_args()
	sys.path.insert(0, args.retarget_tools)
	import retarget_object_root_fbx_to_fnv as retarget

	retarget.MAPPING["Bip01 Spine2"] = "Spine3"
	retarget.MAPPING["Bip01 Neck1"] = "Neck1"
	retarget.MAPPING["Bip01 Thigh.L"] = "LeftUpLeg"
	retarget.MAPPING["Bip01 Calf.L"] = "LeftLeg"
	retarget.MAPPING["Bip01 Thigh.R"] = "RightUpLeg"
	retarget.MAPPING["Bip01 Calf.R"] = "RightLeg"
	original_sample = retarget._sample_animation

	def sample_loop(armature):
		name, start, end, frames = original_sample(armature)
		if start > SOURCE_FIRST or end < SOURCE_LAST:
			raise RuntimeError(f"source action only covers {start}-{end}")
		selected = frames[SOURCE_FIRST - start:SOURCE_LAST - start + 1]
		first = selected[0]
		last = selected[-1]
		count = len(selected)
		corrected = []
		for index, frame in enumerate(selected):
			u = index / (count - 1)
			amount = u * u * (3.0 - 2.0 * u)
			corrected.append({
				name: correction_matrix(matrix, first[name], last[name], amount)
				for name, matrix in frame.items()
			})
		return name, SOURCE_FIRST, SOURCE_LAST, corrected

	retarget._sample_animation = sample_loop
	original_offsets = retarget._apply_arm_ik_offsets

	def apply_offsets(armature, target_basis, controlled_names, *offsets, **named_offsets):
		original_offsets(armature, target_basis, controlled_names, *offsets, **named_offsets)
		positions = {
			name: armature.pose.bones[name].head.copy()
			for name in (
				"Bip01 Pelvis", "Bip01 Head",
				"Bip01 UpperArm.L", "Bip01 UpperArm.R",
			)
		}
		basis = retarget._anatomy_basis(
			positions, "Bip01 Pelvis", "Bip01 Head",
			"Bip01 UpperArm.L", "Bip01 UpperArm.R")
		narrow_legs(armature, basis if basis.determinant() else target_basis)

	retarget._apply_arm_ik_offsets = apply_offsets
	report = retarget.retarget_object_root_fbx_to_fnv(
		args.source,
		args.skeleton,
		args.body,
		args.blend,
		args.raw_kf,
		args.preview,
		args.report,
		SEQUENCE,
		"CYCLE_LOOP",
		"none",
		0.0,
		0.0,
		True,
	)
	report["loop_correction"] = "distributed endpoint closure"
	report["leg_width_scale"] = LEG_WIDTH_SCALE
	Path(args.report).write_text(json.dumps(report, indent=2), encoding="utf-8")
	print(report)


if __name__ == "__main__":
	main()
