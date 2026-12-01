import argparse
import json
import math
import os
import sys

import bpy
from mathutils import Matrix, Quaternion, Vector


REFERENCE_SEQUENCE = "SpecialIdle_DrvCar_Driver_Idle"
DEFAULT_FIT_NAME = "buggy_736"
DEFAULT_SEAT = Vector((-16.0, 29.4, 24.0))
CHAIR_ROOT = Vector((0.0, 0.0, 36.84960174560547))
DEFAULT_WHEEL_GRIPS = {
	"L": Vector((40.139, 38.684, 80.068)),
	"R": Vector((42.102, 18.858, 83.228)),
}
DEFAULT_PEDALS = {
	"L": Vector((62.76, 34.04, 31.59)),
	"R": Vector((62.76, 18.77, 31.59)),
}
PEDAL_ANKLE_FORWARD = -13.0
PEDAL_ANKLE_UP = 3.5
MAX_CONTACT_RESIDUAL = 1.0
ARM_BONES = {
	"L": ("Bip01 UpperArm.L", "Bip01 Forearm.L", "Bip01 Hand.L", "Bip01 Finger1.L"),
	"R": ("Bip01 UpperArm.R", "Bip01 Forearm.R", "Bip01 Hand.R", "Bip01 Finger1.R"),
}
LEG_BONES = {
	"L": ("Bip01 Thigh.L", "Bip01 Calf.L", "Bip01 Foot.L", "Bip01 Toe0.L"),
	"R": ("Bip01 Thigh.R", "Bip01 Calf.R", "Bip01 Foot.R", "Bip01 Toe0.R"),
}


def parse_args():
	arguments = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
	parser = argparse.ArgumentParser()
	parser.add_argument("--output", required=True)
	parser.add_argument("--blend", required=True)
	parser.add_argument("--report", required=True)
	parser.add_argument("--sequence", required=True)
	parser.add_argument("--reference-blend", required=True)
	parser.add_argument("--body-forward", required=True, type=float)
	parser.add_argument("--torso-pitch", required=True, type=float)
	parser.add_argument("--arm-motion-scale", type=float)
	parser.add_argument("--wrist-limit", type=float)
	parser.add_argument("--knee-pole-l", nargs=3, type=float)
	parser.add_argument("--knee-pole-r", nargs=3, type=float)
	parser.add_argument("--square-hips", action="store_true")
	parser.add_argument("--idle-motion-scale", type=float, default=1.0)
	parser.add_argument("--preserve-source-motion", action="store_true")
	parser.add_argument("--seated-end", choices=("start", "end"))
	parser.add_argument("--preview")
	parser.add_argument("--vehicle")
	parser.add_argument("--fit-name", default=DEFAULT_FIT_NAME)
	parser.add_argument("--seat", nargs=3, type=float, default=tuple(DEFAULT_SEAT))
	parser.add_argument("--wheel-grip-l", nargs=3, type=float,
		default=tuple(DEFAULT_WHEEL_GRIPS["L"]))
	parser.add_argument("--wheel-grip-r", nargs=3, type=float,
		default=tuple(DEFAULT_WHEEL_GRIPS["R"]))
	parser.add_argument("--pedal-l", nargs=3, type=float,
		default=tuple(DEFAULT_PEDALS["L"]))
	parser.add_argument("--pedal-r", nargs=3, type=float,
		default=tuple(DEFAULT_PEDALS["R"]))
	parser.add_argument("--visible-vehicle-mesh", action="append")
	return parser.parse_args(arguments)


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


def set_global_rotation(pose_bone, rotation):
	matrix = rotation.to_4x4()
	matrix.translation = pose_bone.head.copy()
	pose_bone.matrix = matrix
	pose_bone.scale = (1.0, 1.0, 1.0)
	bpy.context.view_layer.update()


def rotate_global(pose_bone, radians, axis):
	delta = Matrix.Rotation(radians, 4, axis)
	set_global_rotation(pose_bone, delta.to_3x3() @ pose_bone.matrix.to_3x3())


def aim_bone(pose_bone, child_position, target_position):
	origin = pose_bone.head.copy()
	current = child_position - origin
	desired = target_position - origin
	if current.length < 0.001 or desired.length < 0.001:
		raise RuntimeError(f"cannot aim {pose_bone.name}")
	delta = current.rotation_difference(desired)
	set_global_rotation(pose_bone, delta.to_matrix() @ pose_bone.matrix.to_3x3())


def solve_chain(armature, root_name, middle_name, end_name, target, pole_hint):
	root = armature.pose.bones[root_name]
	middle = armature.pose.bones[middle_name]
	end = armature.pose.bones[end_name]
	start = root.head.copy()
	upper_length = (middle.head - start).length
	lower_length = (end.head - middle.head).length
	direction = target - start
	distance = direction.length
	if min(upper_length, lower_length, distance) < 0.001:
		raise RuntimeError(f"cannot solve {root_name}")
	direction.normalize()
	solve_distance = min(distance, upper_length + lower_length - 0.01)
	solve_distance = max(solve_distance, abs(upper_length - lower_length) + 0.01)
	along = (
		upper_length * upper_length - lower_length * lower_length
		+ solve_distance * solve_distance
	) / (2.0 * solve_distance)
	height = math.sqrt(max(0.0, upper_length * upper_length - along * along))
	pole = pole_hint - start
	pole -= direction * pole.dot(direction)
	if pole.length < 0.001:
		pole = Vector((0.0, 0.0, -1.0))
		pole -= direction * pole.dot(direction)
	if pole.length < 0.001:
		raise RuntimeError(f"invalid pole for {root_name}")
	pole.normalize()
	joint_target = start + direction * along + pole * height
	aim_bone(root, middle.head.copy(), joint_target)
	aim_bone(middle, end.head.copy(), target)
	return {
		"requested_distance": distance,
		"solved_distance": solve_distance,
		"reach": upper_length + lower_length,
		"residual": (armature.pose.bones[end_name].head - target).length,
		"root": list(start),
		"target": list(target),
	}


def chain_reach(armature, root_name, middle_name, end_name):
	root = armature.pose.bones[root_name]
	middle = armature.pose.bones[middle_name]
	end = armature.pose.bones[end_name]
	return (middle.head - root.head).length + (end.head - middle.head).length


def clamped_motion_target(origin, base, motion, scale, reach):
	target = base + motion * scale
	limit = reach - 0.01
	if (target - origin).length <= limit or motion.length < 0.001:
		return target, scale
	low = 0.0
	high = scale
	for _ in range(24):
		middle = (low + high) * 0.5
		if (base + motion * middle - origin).length <= limit:
			low = middle
		else:
			high = middle
	return base + motion * low, low


def game_to_blender(vector):
	return Vector((-vector.y, vector.x, vector.z))


def blender_to_game(vector):
	return Vector((vector.y, -vector.x, vector.z))


def vehicle_targets(pelvis, recentre, body_forward, seat, wheel_grips, pedals):
	pelvis_vehicle = seat + CHAIR_ROOT + Vector((body_forward, 0.0, 0.0)) + recentre
	grips = {
		side: pelvis + game_to_blender(point - pelvis_vehicle)
		for side, point in wheel_grips.items()
	}
	#the ankle sits above and behind the pedal so the ball of the foot lands on it
	ankles = {
		side: pelvis + game_to_blender(
			point + Vector((PEDAL_ANKLE_FORWARD, 0.0, PEDAL_ANKLE_UP))
			- pelvis_vehicle)
		for side, point in pedals.items()
	}
	return pelvis_vehicle, grips, ankles


def key_rotation(pose_bone, frame, previous):
	pose_bone.rotation_mode = "QUATERNION"
	quaternion = pose_bone.rotation_quaternion.copy()
	if pose_bone.name in previous and quaternion.dot(previous[pose_bone.name]) < 0.0:
		quaternion.negate()
		pose_bone.rotation_quaternion = quaternion
	previous[pose_bone.name] = quaternion
	pose_bone.keyframe_insert("rotation_quaternion", frame=frame, group=pose_bone.name)


def soften_idle(armature, action, scale):
	if scale == 1.0:
		return
	if action.name != REFERENCE_SEQUENCE or not 0 <= scale <= 1:
		raise ValueError("idle motion scale requires the driver idle and a value in 0..1")
	names = sorted({curve.data_path.split('"')[1] for curve in action_fcurves(action)
		if curve.data_path.startswith('pose.bones["') and curve.data_path.endswith('.rotation_quaternion')})
	samples = []
	for frame in range(int(bpy.context.scene.frame_start), int(bpy.context.scene.frame_end) + 1):
		bpy.context.scene.frame_set(frame)
		samples.append((frame, {name: armature.pose.bones[name].rotation_quaternion.copy() for name in names}))
	reference = samples[0][1]
	previous = {}
	for frame, rotations in samples:
		bpy.context.scene.frame_set(frame)
		for name in names:
			bone = armature.pose.bones[name]
			bone.rotation_quaternion = reference[name].slerp(rotations[name], scale)
			key_rotation(bone, frame, previous)


def capture_pose(armature):
	bones = armature.pose.bones
	return {
		"pelvis": bones["Bip01 Pelvis"].head.copy(),
		"recentre": blender_to_game(bones["Bip01 NonAccum"].location),
		"arms": {
			side: {
				"finger": bones[names[3]].head.copy(),
				"hand_rotation": bones[names[2]].matrix.to_3x3().copy(),
			}
			for side, names in ARM_BONES.items()
		},
		"legs": {
			side: {
				"foot": bones[names[2]].head.copy(),
				"toe": bones[names[3]].head.copy(),
				"foot_rotation": bones[names[2]].matrix.to_3x3().copy(),
			}
			for side, names in LEG_BONES.items()
		},
	}


def flattened_foot_rotation(pose):
	direction = pose["toe"] - pose["foot"]
	desired = direction.copy()
	desired.z = 0.0
	if direction.length < 0.001 or desired.length < 0.001:
		return pose["foot_rotation"]
	desired.normalize()
	desired *= direction.length
	delta = direction.rotation_difference(desired)
	return delta.to_matrix() @ pose["foot_rotation"]


def calibrated_hand_rotation(reference, source, torso_pitch, motion_scale):
	calibrated = (Matrix.Rotation(math.radians(-torso_pitch), 3, "X")
		@ reference["hand_rotation"])
	motion = (reference["hand_rotation"].inverted()
		@ source["hand_rotation"]).to_quaternion()
	if motion.w < 0.0:
		motion.negate()
	motion = Quaternion((1.0, 0.0, 0.0, 0.0)).slerp(motion, motion_scale)
	return calibrated @ motion.to_matrix()


def blended_rotation(source, target, weight):
	source_quaternion = source.to_quaternion()
	target_quaternion = target.to_quaternion()
	if source_quaternion.dot(target_quaternion) < 0.0:
		target_quaternion.negate()
	return source_quaternion.slerp(target_quaternion, weight).to_matrix()


def seated_weight(action, frame, seated_end):
	if not seated_end:
		return 1.0
	start, end = action.frame_range
	progress = (frame - start) / max(end - start, 1.0)
	progress = min(max(progress, 0.0), 1.0)
	if seated_end == "start":
		progress = 1.0 - progress
	return progress * progress * (3.0 - 2.0 * progress)


def capture_reference_pose(armature, action, path):
	loaded = None
	if action.name == REFERENCE_SEQUENCE:
		reference_action = action
	else:
		with bpy.data.libraries.load(path, link=False) as (available, requested):
			if REFERENCE_SEQUENCE not in available.actions:
				raise RuntimeError(
					f"reference blend has no action {REFERENCE_SEQUENCE}: {path}")
			requested.actions = [REFERENCE_SEQUENCE]
		loaded = requested.actions[0]
		if loaded is None:
			raise RuntimeError(f"failed to load reference action from {path}")
		reference_action = loaded
	armature.animation_data.action = reference_action
	frame = round(reference_action.frame_range[0])
	bpy.context.scene.frame_set(frame)
	bpy.context.view_layer.update()
	reference = capture_pose(armature)
	for pose in reference["legs"].values():
		pose["flat_rotation"] = flattened_foot_rotation(pose)
	armature.animation_data.action = action
	bpy.context.scene.frame_set(round(action.frame_range[0]))
	bpy.context.view_layer.update()
	if loaded is not None:
		bpy.data.actions.remove(loaded)
	return reference


def solve_frame(armature, grips, ankles, reference, arm_motion_scale,
		torso_pitch, preserve_source_motion, preserve_root_motion, fit_weight,
		frame, previous, wrist_limit=None, knee_poles=None, square_hips=False):
	bpy.context.scene.frame_set(frame)
	bpy.context.view_layer.update()
	source = capture_pose(armature)
	spine = armature.pose.bones["Bip01 Spine"]
	rotate_global(spine, math.radians(-torso_pitch * fit_weight), "X")
	if square_hips:
		pelvis = armature.pose.bones["Bip01 Pelvis"]
		axis = armature.pose.bones["Bip01 Thigh.L"].head - armature.pose.bones["Bip01 Thigh.R"].head
		turn = Quaternion().slerp(axis.rotation_difference(Vector((-1, 0, 0))), fit_weight)
		set_global_rotation(pelvis, turn.to_matrix() @ pelvis.matrix.to_3x3())
	metrics = {}
	for side, names in ARM_BONES.items():
		upper_name, forearm_name, hand_name, finger_name = names
		hand = armature.pose.bones[hand_name]
		finger = armature.pose.bones[finger_name]
		source_offset = source["arms"][side]["finger"] \
			- reference["arms"][side]["finger"] \
			if preserve_source_motion else Vector((0.0, 0.0, 0.0))
		if preserve_source_motion:
			fitted_rotation = calibrated_hand_rotation(
				reference["arms"][side], source["arms"][side],
				torso_pitch, arm_motion_scale)
			hand_rotation = blended_rotation(
				source["arms"][side]["hand_rotation"], fitted_rotation,
				fit_weight)
			set_global_rotation(hand, hand_rotation)
		else:
			hand_rotation = hand.matrix.to_3x3().copy()
		finger_offset = finger.head - hand.head
		upper = armature.pose.bones[upper_name]
		root_motion = source["pelvis"] - reference["pelvis"] \
			if preserve_root_motion else Vector((0.0, 0.0, 0.0))
		limb_motion = source_offset - root_motion
		fitted_hand_target, effective_scale = clamped_motion_target(
			upper.head, grips[side] + root_motion - finger_offset, limb_motion,
			arm_motion_scale,
			chain_reach(armature, upper_name, forearm_name, hand_name))
		fitted_finger_target = fitted_hand_target + finger_offset
		finger_target = source["arms"][side]["finger"] * (1.0 - fit_weight) \
			+ fitted_finger_target * fit_weight
		hand_target = finger_target - finger_offset
		pole = armature.pose.bones[forearm_name].head.copy()
		metrics[f"arm_{side}"] = solve_chain(
			armature, upper_name, forearm_name, hand_name,
			hand_target, pole)
		set_global_rotation(hand, hand_rotation)
		if wrist_limit is not None:
			limit = math.radians(wrist_limit)
			forearm = armature.pose.bones[forearm_name]
			knuckles = [armature.pose.bones[f"Bip01 Finger{i}.{side}"] for i in range(1, 5)]
			axis = sum((b.head for b in knuckles), Vector()) / 4 - hand.head
			angle = (hand.head - forearm.head).angle(axis)
			#wheel contact ends before the boarding gesture folds the arm toward the body
			wrist_weight = max(0.0, (fit_weight - .9) / .1)
			wrist_weight = wrist_weight * wrist_weight * (3.0 - 2.0 * wrist_weight)
			limit += max(0.0, angle - limit) * (1.0 - wrist_weight)
			for _ in range(40):
				axis = sum((b.head for b in knuckles), Vector()) / 4 - hand.head
				forward = hand.head - forearm.head
				angle = forward.angle(axis)
				if angle <= limit + math.radians(.05):
					break
				turn = Quaternion().slerp(axis.rotation_difference(forward),
					.8 * (1.0 - limit / angle))
				set_global_rotation(hand, turn.to_matrix() @ hand.matrix.to_3x3())
				hand_rotation = hand.matrix.to_3x3().copy()
				finger_offset = finger.head - hand.head
				metrics[f"arm_{side}"] = solve_chain(armature, upper_name,
					forearm_name, hand_name, finger_target - finger_offset, pole)
				set_global_rotation(hand, hand_rotation)
			axis = sum((b.head for b in knuckles), Vector()) / 4 - hand.head
			angle = (hand.head - forearm.head).angle(axis)
			metrics[f"arm_{side}"]["wrist_bend"] = math.degrees(angle)
			if angle > limit + math.radians(.1):
				raise RuntimeError(f"frame {frame} {side}: wrist did not settle: "
					f"{math.degrees(angle)} > {math.degrees(limit)}")
		metrics[f"arm_{side}"]["residual"] = (
			finger.head - finger_target).length
		metrics[f"arm_{side}"]["source_motion"] = (
			source_offset.length)
		metrics[f"arm_{side}"]["source_offset"] = list(source_offset)
		metrics[f"arm_{side}"]["motion_scale"] = effective_scale
		metrics[f"arm_{side}"]["fit_weight"] = fit_weight

	for side, names in LEG_BONES.items():
		thigh_name, calf_name, foot_name, _toe_name = names
		source_offset = source["legs"][side]["foot"] \
			- reference["legs"][side]["foot"] \
			if preserve_source_motion else Vector((0.0, 0.0, 0.0))
		thigh = armature.pose.bones[thigh_name]
		root_motion = source["pelvis"] - reference["pelvis"] \
			if preserve_root_motion else Vector((0.0, 0.0, 0.0))
		limb_motion = source_offset - root_motion
		fitted_leg_target, effective_scale = clamped_motion_target(
			thigh.head, ankles[side] + root_motion, limb_motion, 1.0,
			chain_reach(armature, thigh_name, calf_name, foot_name))
		leg_target = source["legs"][side]["foot"] * (1.0 - fit_weight) \
			+ fitted_leg_target * fit_weight
		pole = knee_poles[side] + root_motion if knee_poles else armature.pose.bones[calf_name].head.copy()
		metrics[f"leg_{side}"] = solve_chain(
			armature, thigh_name, calf_name, foot_name, leg_target, pole)
		foot = armature.pose.bones[foot_name]
		set_global_rotation(foot, blended_rotation(
			source["legs"][side]["foot_rotation"],
			reference["legs"][side]["flat_rotation"], fit_weight))
		metrics[f"leg_{side}"]["residual"] = (
			foot.head - leg_target).length
		metrics[f"leg_{side}"]["source_motion"] = (
			source_offset.length)
		metrics[f"leg_{side}"]["source_offset"] = list(source_offset)
		metrics[f"leg_{side}"]["motion_scale"] = effective_scale
		metrics[f"leg_{side}"]["fit_weight"] = fit_weight

	changed = ["Bip01 Spine"]
	if square_hips:
		changed.append("Bip01 Pelvis")
	for names in ARM_BONES.values():
		changed.extend(names[:3])
	for names in LEG_BONES.values():
		changed.extend(names[:3])
	for name in changed:
		key_rotation(armature.pose.bones[name], frame, previous)
	return metrics


def material(name, colour, metallic=0.0):
	result = bpy.data.materials.new(name)
	result.diffuse_color = (*colour, 1.0)
	result.use_nodes = True
	shader = result.node_tree.nodes.get("Principled BSDF")
	shader.inputs["Base Color"].default_value = (*colour, 1.0)
	shader.inputs["Roughness"].default_value = 0.65
	shader.inputs["Metallic"].default_value = metallic
	return result


def look_at(obj, target):
	obj.rotation_euler = (Vector(target) - obj.location).to_track_quat("-Z", "Y").to_euler()


def sphere(name, location, radius, mat):
	bpy.ops.mesh.primitive_ico_sphere_add(subdivisions=2, radius=radius, location=location)
	bpy.context.object.name = name
	bpy.context.object.data.materials.append(mat)


def render_preview(armature, vehicle_path, output, pelvis_vehicle, pelvis_anchor,
		body_forward, fit_weight, wheel_grips, pedals, visible_vehicle, frame):
	rider_meshes = [obj for obj in bpy.context.scene.objects if obj.type == "MESH"]
	before = set(bpy.context.scene.objects)
	bpy.context.scene.niftools_scene.game = "FALLOUT_NV"
	bpy.context.scene.niftools_scene.scale_correction = 1.0
	bpy.ops.import_scene.nif(filepath=vehicle_path)
	imported_meshes = [obj for obj in bpy.context.scene.objects
		if obj not in before and obj.type == "MESH"]
	visible_vehicle = set(visible_vehicle or (
		"Type73600Interior", "Type73601Interior", "Type73603Chassis"))
	vehicle_meshes = [obj for obj in imported_meshes if obj.name in visible_vehicle]
	for obj in imported_meshes:
		obj.hide_render = obj not in vehicle_meshes
	rider_material = material("driver preview", (0.06, 0.38, 0.95))
	vehicle_material = material("vehicle preview", (0.42, 0.46, 0.5), 0.2)
	for obj in rider_meshes:
		obj.data.materials.clear()
		obj.data.materials.append(rider_material)
	for obj in vehicle_meshes:
		obj.data.materials.clear()
		obj.data.materials.append(vehicle_material)

	bpy.context.scene.frame_set(frame)
	bpy.context.view_layer.update()
	rotation = Matrix.Rotation(math.radians(-90.0), 4, "Z")
	preview_pelvis = pelvis_vehicle \
		- Vector((body_forward * (1.0 - fit_weight), 0.0, 0.0))
	rotation.translation = preview_pelvis - rotation.to_3x3() @ pelvis_anchor
	armature.matrix_world = rotation
	bpy.context.view_layer.update()
	target_material = material("contact targets", (1.0, 0.16, 0.02))
	for side in ("L", "R"):
		sphere(f"WheelGrip{side}", wheel_grips[side], 1.25, target_material)
		sphere(f"Pedal{side}", pedals[side], 1.25, target_material)

	view_centre = (pelvis_vehicle + wheel_grips["L"] + wheel_grips["R"]) / 3.0
	for location, energy, size in (
			(view_centre + Vector((0.0, -205.0, 110.0)), 3400, 120),
			(view_centre + Vector((-125.0, 95.0, 45.0)), 2200, 90)):
		bpy.ops.object.light_add(type="AREA", location=location)
		bpy.context.object.data.energy = energy
		bpy.context.object.data.size = size
		look_at(bpy.context.object, view_centre)
	bpy.ops.mesh.primitive_plane_add(size=800, location=(0.0, 0.0, -46.6))
	bpy.context.object.data.materials.append(material("preview ground", (0.035, 0.035, 0.035)))

	bpy.ops.object.camera_add(location=view_centre + Vector((30.0, 330.0, 65.0)))
	camera = bpy.context.object
	look_at(camera, view_centre)
	camera.data.lens = 58.0
	bpy.context.scene.camera = camera
	scene = bpy.context.scene
	scene.render.engine = "BLENDER_EEVEE"
	scene.render.resolution_x = 1200
	scene.render.resolution_y = 800
	scene.render.resolution_percentage = 100
	scene.render.image_settings.file_format = "PNG"
	scene.render.filepath = output
	scene.world.color = (0.025, 0.025, 0.025)
	bpy.ops.render.render(write_still=True)


def main():
	args = parse_args()
	seat = Vector(args.seat)
	wheel_grips = {
		"L": Vector(args.wheel_grip_l),
		"R": Vector(args.wheel_grip_r),
	}
	pedals = {"L": Vector(args.pedal_l), "R": Vector(args.pedal_r)}
	armatures = [obj for obj in bpy.context.scene.objects if obj.type == "ARMATURE"]
	if len(armatures) != 1:
		raise RuntimeError(f"expected one FNV armature, found {len(armatures)}")
	armature = armatures[0]
	if not armature.animation_data or not armature.animation_data.action:
		raise RuntimeError("retarget blend has no active action")
	action = armature.animation_data.action
	if action.name != args.sequence:
		raise RuntimeError(f"unexpected action {action.name}; expected {args.sequence}")
	for names in tuple(ARM_BONES.values()) + tuple(LEG_BONES.values()):
		for name in names:
			if name not in armature.pose.bones:
				raise RuntimeError(f"missing FNV bone {name}")

	soften_idle(armature, action, args.idle_motion_scale)
	reference = capture_reference_pose(armature, action, args.reference_blend)
	pelvis_vehicle, grips, ankles = vehicle_targets(
		reference["pelvis"], reference["recentre"], args.body_forward,
		seat, wheel_grips, pedals)
	if bool(args.knee_pole_l) != bool(args.knee_pole_r):
		raise ValueError("both knee poles are required")
	knee_poles = {side: reference["pelvis"] + game_to_blender(Vector(point) - pelvis_vehicle)
		for side, point in (("L", args.knee_pole_l), ("R", args.knee_pole_r))} if args.knee_pole_l else None
	reference_grip_span = (
		reference["arms"]["L"]["finger"]
		- reference["arms"]["R"]["finger"]).length
	if reference_grip_span < 0.001:
		raise RuntimeError("reference driver pose has coincident hand contacts")
	arm_motion_scale = args.arm_motion_scale
	if arm_motion_scale is None:
		arm_motion_scale = min((grips["L"] - grips["R"]).length / reference_grip_span, 1.0)
	if not 0.0 <= arm_motion_scale <= 1.0:
		raise RuntimeError(f"invalid arm motion scale: {arm_motion_scale}")
	previous = {}
	metrics = []
	for frame in range(int(bpy.context.scene.frame_start), int(bpy.context.scene.frame_end) + 1):
		fit_weight = seated_weight(action, frame, args.seated_end)
		metrics.append(solve_frame(
			armature, grips, ankles, reference, arm_motion_scale, args.torso_pitch,
			args.preserve_source_motion, args.seated_end is not None, fit_weight,
			frame, previous, args.wrist_limit, knee_poles, args.square_hips))
	for curve in action_fcurves(action):
		for key in curve.keyframe_points:
			key.interpolation = "LINEAR"

	maximum_residuals = {}
	minimum_margins = {}
	maximum_source_motion = {}
	minimum_motion_scales = {}
	worst_reach = {}
	for label in ("arm_L", "arm_R", "leg_L", "leg_R"):
		maximum_residuals[label] = max(frame[label]["residual"] for frame in metrics)
		minimum_margins[label] = min(
			frame[label]["reach"] - frame[label]["requested_distance"] for frame in metrics)
		maximum_source_motion[label] = max(
			frame[label]["source_motion"] for frame in metrics)
		minimum_motion_scales[label] = min(
			frame[label]["motion_scale"] for frame in metrics)
		worst_index, worst = min(enumerate(metrics),
			key=lambda item: item[1][label]["reach"]
				- item[1][label]["requested_distance"])
		worst_reach[label] = {
			"frame": int(bpy.context.scene.frame_start) + worst_index,
			**worst[label],
		}
	if max(maximum_residuals.values()) > MAX_CONTACT_RESIDUAL:
		raise RuntimeError(
			f"{args.fit_name} contact fit missed: {maximum_residuals}; "
			f"margins: {minimum_margins}; worst: {worst_reach}")

	os.makedirs(os.path.dirname(args.output), exist_ok=True)
	bpy.context.scene.frame_set(0)
	bpy.ops.object.select_all(action="DESELECT")
	armature.select_set(True)
	bpy.context.view_layer.objects.active = armature
	result = bpy.ops.export_scene.kf(
		filepath=args.output,
		use_selected=True,
		scale_correction=0.1,
	)
	if "FINISHED" not in result:
		raise RuntimeError(f"KF export failed: {result}")
	bpy.ops.wm.save_as_mainfile(filepath=args.blend)
	report = {
		"schema": "drivables-car-driver-fit-v3",
		"fit": args.fit_name,
		"sequence": args.sequence,
		"frames": len(metrics),
		"body_forward": args.body_forward,
		"torso_pitch_degrees": args.torso_pitch,
		"wrist_limit_degrees": args.wrist_limit,
		"maximum_wrist_bend": {side: max(row[f"arm_{side}"].get("wrist_bend", 0)
			for row in metrics) for side in ("L", "R")},
		"preserve_source_motion": args.preserve_source_motion,
		"seated_end": args.seated_end,
		"arm_motion_scale": arm_motion_scale,
		"seat": list(seat),
		"recentre": list(reference["recentre"]),
		"pelvis_vehicle": list(pelvis_vehicle),
		"wheel_grips": {side: list(point) for side, point in wheel_grips.items()},
		"pedals": {side: list(point) for side, point in pedals.items()},
		"reference_contacts": {
			"fingers": {
				side: list(pose["finger"])
				for side, pose in reference["arms"].items()
			},
			"feet": {
				side: list(pose["foot"])
				for side, pose in reference["legs"].items()
			},
		},
		"maximum_residuals": maximum_residuals,
		"minimum_reach_margins": minimum_margins,
		"maximum_source_motion": maximum_source_motion,
		"minimum_motion_scales": minimum_motion_scales,
		"worst_reach": worst_reach,
	}
	with open(args.report, "w", encoding="utf-8", newline="\n") as stream:
		json.dump(report, stream, indent=2)
	if args.preview:
		if not args.vehicle:
			raise RuntimeError("preview requires --vehicle")
		preview_frame = round((bpy.context.scene.frame_start + bpy.context.scene.frame_end) * 0.5) \
			if args.preserve_source_motion else bpy.context.scene.frame_start
		render_preview(
			armature, args.vehicle, args.preview, pelvis_vehicle,
			reference["pelvis"], args.body_forward,
			seated_weight(action, preview_frame, args.seated_end), wheel_grips,
			pedals, args.visible_vehicle_mesh, preview_frame)
	print(json.dumps(report))


if __name__ == "__main__":
	try:
		main()
	except Exception:
		import traceback
		traceback.print_exc()
		os._exit(1)
