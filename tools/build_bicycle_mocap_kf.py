import argparse
import json
import math
import os
import sys

import bpy
from mathutils import Matrix, Vector


MAPPING = {
	"Bip01 Pelvis": "Pelvis_J",
	"Bip01 Spine": "Spline_01_J",
	"Bip01 Spine1": "Spline_02_J",
	"Bip01 Spine2": "Chest_J",
	"Bip01 Neck1": "Neck_J",
	"Bip01 Clavicle.L": "L_Clavicle_J",
	"Bip01 UpperArm.L": "L_Arm_J",
	"Bip01 Forearm.L": "L_Elbow_J",
	"Bip01 Hand.L": "L_Wrist_J",
	"Bip01 Clavicle.R": "R_Clavicle_J",
	"Bip01 UpperArm.R": "R_Arm_J",
	"Bip01 Forearm.R": "R_Elbow_J",
	"Bip01 Hand.R": "R_Wrist_J",
	"Bip01 Thigh.L": "L_Hip_J",
	"Bip01 Calf.L": "L_Knee_J",
	"Bip01 Foot.L": "L_Ankle_J",
	"Bip01 Toe0.L": "L_Ball_J",
	"Bip01 Thigh.R": "R_Hip_J",
	"Bip01 Calf.R": "R_Knee_J",
	"Bip01 Foot.R": "R_Ankle_J",
	"Bip01 Toe0.R": "R_Ball_J",
}


def parse_args():
	argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
	parser = argparse.ArgumentParser()
	parser.add_argument("--fbx", required=True)
	parser.add_argument("--blend", required=True)
	parser.add_argument("--raw-kf", required=True)
	parser.add_argument("--report", required=True)
	parser.add_argument("--target", default="RiderConstraintPreview")
	parser.add_argument("--frames", type=int, default=163)
	parser.add_argument("--loops", type=int, default=5)
	return parser.parse_args(argv)


def action_fcurves(action):
	for layer in action.layers:
		for strip in layer.strips:
			for slot in action.slots:
				try:
					bag = strip.channelbag(slot)
				except RuntimeError:
					bag = None
				if bag:
					yield from bag.fcurves


def evaluate_location(obj, frame, fallback):
	values = list(fallback)
	action = obj.animation_data.action if obj.animation_data else None
	if not action:
		return Vector(values)
	for curve in action_fcurves(action):
		if curve.data_path == "location" and 0 <= curve.array_index < 3:
			values[curve.array_index] = curve.evaluate(frame)
	return Vector(values)


def set_global_rotation(pose_bone, rotation):
	matrix = rotation.to_4x4()
	matrix.translation = pose_bone.head.copy()
	pose_bone.matrix = matrix


def aim_bone(pose_bone, child_position, target_position):
	origin = pose_bone.head.copy()
	current = child_position - origin
	desired = target_position - origin
	if current.length < 0.0001 or desired.length < 0.0001:
		return False
	delta = current.rotation_difference(desired)
	set_global_rotation(pose_bone, delta.to_matrix() @ pose_bone.matrix.to_3x3())
	bpy.context.view_layer.update()
	return True


def aim_bone_stable(pose_bone, child_position, target_position):
	direction = target_position - pose_bone.head
	if direction.length < 0.0001:
		return False
	y_axis = direction.normalized()
	z_axis = Vector((0.0, 1.0, 0.0))
	z_axis -= y_axis * z_axis.dot(y_axis)
	if z_axis.length < 0.0001:
		return False
	z_axis.normalize()
	x_axis = y_axis.cross(z_axis).normalized()
	rotation = Matrix((x_axis, y_axis, z_axis)).transposed()
	set_global_rotation(pose_bone, rotation)
	bpy.context.view_layer.update()
	return True


def solve_chain(armature, root_name, middle_name, end_name, target_position, pole_hint, stable=False):
	root = armature.pose.bones[root_name]
	middle = armature.pose.bones[middle_name]
	end = armature.pose.bones[end_name]
	start = root.head.copy()
	joint = middle.head.copy()
	tip = end.head.copy()
	upper_length = (joint - start).length
	lower_length = (tip - joint).length
	direction = target_position - start
	distance = direction.length
	if upper_length < 0.001 or lower_length < 0.001 or distance < 0.001:
		return 999.0
	direction.normalize()
	distance = min(distance, upper_length + lower_length - 0.001)
	distance = max(distance, abs(upper_length - lower_length) + 0.001)
	along = (
		upper_length * upper_length - lower_length * lower_length + distance * distance
	) / (2.0 * distance)
	height = math.sqrt(max(0.0, upper_length * upper_length - along * along))
	pole = pole_hint - start
	pole -= direction * pole.dot(direction)
	if pole.length < 0.001:
		pole = Vector((0.0, 1.0, 0.0))
		pole -= direction * pole.dot(direction)
	if pole.length < 0.001:
		pole = Vector((0.0, 0.0, 1.0))
		pole -= direction * pole.dot(direction)
	pole.normalize()
	joint_target = start + direction * along + pole * height
	aim = aim_bone_stable if stable else aim_bone
	aim(root, middle.head.copy(), joint_target)
	aim(middle, end.head.copy(), target_position)
	return (end.head - target_position).length


def bone_depth(bone):
	depth = 0
	while bone.parent:
		depth += 1
		bone = bone.parent
	return depth


def main():
	args = parse_args()
	for path in (args.blend, args.raw_kf, args.report):
		os.makedirs(os.path.dirname(path), exist_ok=True)

	scene = bpy.context.scene
	target = bpy.data.objects[args.target]
	hand_locations = {
		name: bpy.data.objects[name].location.copy()
		for name in ("RiderIK_HandL", "RiderIK_HandR")
	}
	animated_targets = {
		name: (bpy.data.objects[name], bpy.data.objects[name].location.copy())
		for name in ("RiderIK_AnkleL", "RiderIK_AnkleR", "RiderIK_FootL", "RiderIK_FootR")
	}

	scene.frame_set(0)
	base_basis = {
		bone.name: bone.matrix_basis.copy()
		for bone in target.pose.bones
	}
	target_reference = {
		name: target.pose.bones[name].matrix.to_3x3()
		for name in MAPPING
	}
	old_action = target.animation_data.action
	if old_action and old_action.name == "SpecialIdle_DrvBicycleRider":
		old_action.name = "SpecialIdle_DrvBicycleRider_PreMocap"

	before = set(bpy.context.scene.objects)
	actions_before = set(bpy.data.actions)
	bpy.ops.import_scene.fbx(filepath=args.fbx)
	imported = set(bpy.context.scene.objects) - before
	donor_actions = set(bpy.data.actions) - actions_before
	source = next(
		obj for obj in imported
		if obj.type == "ARMATURE" and "Pelvis_J" in obj.data.bones
	)
	source_action = source.animation_data.action
	if not source_action:
		raise RuntimeError("donor FBX has no rider action")
	source_start, source_end = source_action.frame_range

	if not target.animation_data:
		target.animation_data_create()
	target.animation_data.action = None
	for pose_bone in target.pose.bones:
		pose_bone.rotation_mode = "QUATERNION"
		pose_bone.matrix_basis = base_basis[pose_bone.name]
	bpy.context.view_layer.update()

	scene.frame_set(math.floor(source_start), subframe=source_start - math.floor(source_start))
	source_reference = {
		name: source.pose.bones[name].matrix.to_3x3()
		for name in MAPPING.values()
	}
	source_space = source.matrix_world.to_3x3().normalized()
	target_space = target.matrix_world.to_3x3().normalized()
	source_to_target = target_space.inverted() @ source_space
	target_to_source = source_to_target.inverted()

	action = bpy.data.actions.new("SpecialIdle_DrvBicycleRider")
	action.use_frame_range = True
	action.frame_start = 0
	action.frame_end = args.frames
	action["nifanimation.sequence_name"] = "SpecialIdle_DrvBicycleRider"
	action["nifanimation.cycle_type"] = "CYCLE_LOOP"
	action.nifanimation.cycle_type = "CYCLE_LOOP"
	target.animation_data.action = action
	scene.frame_start = 0
	scene.frame_end = args.frames
	scene.render.fps = 30

	ordered = sorted(MAPPING, key=lambda name: bone_depth(target.data.bones[name]))
	target_inverse = target.matrix_world.inverted()
	previous = {}
	residuals = {"hand_l": [], "hand_r": [], "ankle_l": [], "ankle_r": []}

	for output_frame in range(args.frames + 1):
		phase = ((output_frame * args.loops) / args.frames) % 1.0
		source_frame = source_start + (source_end - source_start) * phase
		pedal_frame = args.frames * phase
		whole = math.floor(source_frame)
		scene.frame_set(whole, subframe=source_frame - whole)
		desired_rotations = {}
		for target_name, source_name in MAPPING.items():
			source_delta = source.pose.bones[source_name].matrix.to_3x3() @ source_reference[source_name].inverted()
			target_delta = source_to_target @ source_delta @ target_to_source
			desired_rotations[target_name] = target_delta @ target_reference[target_name]

		for pose_bone in target.pose.bones:
			pose_bone.matrix_basis = base_basis[pose_bone.name]
		bpy.context.view_layer.update()
		for target_name in ordered:
			set_global_rotation(target.pose.bones[target_name], desired_rotations[target_name])
			bpy.context.view_layer.update()

		ankle_l = target_inverse @ evaluate_location(
			animated_targets["RiderIK_AnkleL"][0], pedal_frame,
			animated_targets["RiderIK_AnkleL"][1],
		)
		ankle_r = target_inverse @ evaluate_location(
			animated_targets["RiderIK_AnkleR"][0], pedal_frame,
			animated_targets["RiderIK_AnkleR"][1],
		)
		hand_l = target_inverse @ hand_locations["RiderIK_HandL"]
		hand_r = target_inverse @ hand_locations["RiderIK_HandR"]

		pole_l = target.pose.bones["Bip01 Thigh.L"].head + Vector((100.0, 0.0, 0.0))
		pole_r = target.pose.bones["Bip01 Thigh.R"].head + Vector((100.0, 0.0, 0.0))
		residuals["ankle_l"].append(solve_chain(
			target, "Bip01 Thigh.L", "Bip01 Calf.L", "Bip01 Foot.L", ankle_l, pole_l, True
		))
		residuals["ankle_r"].append(solve_chain(
			target, "Bip01 Thigh.R", "Bip01 Calf.R", "Bip01 Foot.R", ankle_r, pole_r, True
		))
		pole_l = target.pose.bones["Bip01 Forearm.L"].head.copy()
		pole_r = target.pose.bones["Bip01 Forearm.R"].head.copy()
		residuals["hand_l"].append(solve_chain(
			target, "Bip01 UpperArm.L", "Bip01 Forearm.L", "Bip01 Hand.L", hand_l, pole_l
		))
		residuals["hand_r"].append(solve_chain(
			target, "Bip01 UpperArm.R", "Bip01 Forearm.R", "Bip01 Hand.R", hand_r, pole_r
		))
		set_global_rotation(target.pose.bones["Bip01 Hand.L"], desired_rotations["Bip01 Hand.L"])
		set_global_rotation(target.pose.bones["Bip01 Hand.R"], desired_rotations["Bip01 Hand.R"])
		bpy.context.view_layer.update()

		for pose_bone in target.pose.bones:
			quaternion = pose_bone.rotation_quaternion.copy()
			if pose_bone.name in previous and quaternion.dot(previous[pose_bone.name]) < 0:
				quaternion.negate()
				pose_bone.rotation_quaternion = quaternion
			previous[pose_bone.name] = quaternion
			pose_bone.keyframe_insert("rotation_quaternion", frame=output_frame, group=pose_bone.name)
		target.pose.bones["Bip01 NonAccum"].keyframe_insert(
			"location", frame=output_frame, group="Bip01 NonAccum"
		)

	for curve in action_fcurves(action):
		for key in curve.keyframe_points:
			key.interpolation = "LINEAR"

	report = {
		"source": os.path.abspath(args.fbx),
		"source_action": source_action.name,
		"source_range": [source_start, source_end],
		"output_range": [0, args.frames],
		"output_loops": args.loops,
		"mapped_bones": MAPPING,
		"max_residuals": {name: max(values) for name, values in residuals.items()},
		"mean_residuals": {
			name: sum(values) / len(values) for name, values in residuals.items()
		},
	}
	with open(args.report, "w", encoding="utf-8") as stream:
		json.dump(report, stream, indent=2)

	for obj in imported:
		if obj.name in bpy.data.objects:
			bpy.data.objects.remove(obj, do_unlink=True)
	for action in donor_actions:
		if action.name in bpy.data.actions:
			bpy.data.actions.remove(action)
	bpy.data.orphans_purge(do_local_ids=True, do_linked_ids=False, do_recursive=True)
	bpy.ops.wm.save_as_mainfile(filepath=args.blend)
	bpy.ops.object.mode_set(mode="OBJECT") if bpy.context.object and bpy.context.object.mode != "OBJECT" else None
	bpy.ops.object.select_all(action="DESELECT")
	target.select_set(True)
	bpy.context.view_layer.objects.active = target
	result = bpy.ops.export_scene.kf(
		filepath=args.raw_kf,
		use_selected=True,
		scale_correction=0.1,
	)
	if "FINISHED" not in result:
		raise RuntimeError(f"KF export failed: {result}")
	print(json.dumps(report, indent=2))


if __name__ == "__main__":
	main()
